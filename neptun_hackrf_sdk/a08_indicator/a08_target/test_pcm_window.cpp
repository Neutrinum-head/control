#include "pcm_window_dsp.hpp"
#include "pcm_schedule.hpp"
#include <cassert>
#include <cstdio>
#include <vector>
#include <algorithm>
#include <initializer_list>
using namespace neptun_indicator;
namespace pw=pcm_window;
namespace sd=simple_demod;
// Frozen per-IQ arithmetic from #745: independent batch equivalence oracle.
namespace reference {
using namespace pcm_window;
class ReferenceDecoder {
    simple_demod::WindowDemod demod_{};
    simple_demod::Mode mode_{simple_demod::Mode::Off};
    uint32_t rate_{},next_{},skip_{},phase_{},frame_{};
    int32_t sum_i_{},sum_q_{},shift_{};
    unsigned count_{};
    void gap(unsigned start){
        const unsigned k=rate_/1000u;
        frame_=(start*24u+k-1u)/k;
        skip_=(frame_*k+23u)/24u;
        phase_=(skip_*384u)%k;
        sum_i_=sum_q_=0;count_=0;next_=start;
        demod_.begin(mode_,384000u);
    }
public:
    bool begin(simple_demod::Mode mode,uint32_t rate,int32_t shift){
        mode_=simple_demod::Mode::Off;
        if(!rate_valid(rate)||(shift!=0&&shift!=256&&shift!=-256)||
           (mode!=simple_demod::Mode::AM&&mode!=simple_demod::Mode::FM))return false;
        mode_=mode;rate_=rate;shift_=shift;gap(0);return true;
    }
    // Work on a local copy of Decoder and Batch. The DMA owner commits
    // both only after the source block remains immutable through the read.
    template<class Reader>
    bool feed(unsigned start,unsigned n,Reader read,Batch& out){
        out.used=0;
        if(mode_==simple_demod::Mode::Off||!n||n>chunk||start>samples(rate_)||n>samples(rate_)-start||start<next_)return false;
        if(start!=next_)gap(start);
        out.first=frame_;
        const unsigned rate_k=rate_/1000u;
        for(unsigned j=0;j<n;++j){
            const unsigned pos=start+j;
            const auto v=read(j);
            if(v.i<=-128||v.i>=127||v.q<=-128||v.q>=127)return false;
            if(pos<skip_)continue;
            int32_t i=v.i,q=v.q;
            if(shift_){
                const unsigned ph=(shift_>0?pos:0u-pos)&7u;
                if(ph&1u){const int32_t x=(i+q)*181;q=(q-i)*181;i=x;}
                else{i*=256;q*=256;}
                if(ph&2u){const int32_t x=i;i=q;q=-x;}
                if(ph&4u){i=-i;q=-q;}
            }
            sum_i_+=i;sum_q_+=q;++count_;phase_+=384u;
            if(phase_<rate_k)continue;
            phase_-=rate_k;
            const float inv=1.0f/float(count_*(shift_?256u:1u));
            const float fi=float(sum_i_)*inv,fq=float(sum_q_)*inv,p=fi*fi+fq*fq;
            sum_i_=sum_q_=0;count_=0;
            const uint32_t env=mode_==simple_demod::Mode::AM?uint32_t(std::sqrt(p)*256.0f+0.5f):0u;
            int16_t y=0;bool ready=false;
            if(!demod_.push(fi,fq,p,env,y,ready))return false;
            if(ready){
                if(out.used>=21||frame_>=frames)return false;
                out.pcm[out.used++]=y;++frame_;
            }
        }
        next_=start+n;return true;
    }
};
}
int main(){
    unsigned long long ownership=0,signals=0,scheduling=0;
    double worst=1.0;
    constexpr double pi=3.14159265358979323846;
    for(unsigned rate:{5000000u,10000000u,20000000u}){
        unsigned total=pw::chunks(rate),sum=0;
        for(unsigned k=0;k<total;++k){const auto n=pw::length(rate,k);assert(n&&!(n&1)&&n<=pw::chunk);sum+=n;}
        assert(sum==pw::samples(rate)&&total<=pw::max_chunks);
        for(unsigned b=0;b<=total;++b)for(unsigned a=0;a<=total;++a)for(unsigned k=0;k<total;++k){
            bool expected=k<b&&b<=a;
            if(expected)for(unsigned newer=k+pw::slots;newer<total&&newer<=a;newer+=pw::slots)expected=false;
            assert(pw::admitted(k,b,a,total)==expected);++ownership;
        }
        for(auto mode:{sd::Mode::AM,sd::Mode::FM})for(int shift:{-256,0,256}){
            std::vector<pw::IQ> iq(sum);double phase=0;
            for(unsigned j=0;j<sum;++j){
                const double m=std::sin(2*pi*1000*j/rate);
                if(mode==sd::Mode::FM)phase+=2*pi*25000*m/rate;
                const double a=mode==sd::Mode::AM?60+25*m:60;
                const double p=phase+shift/256*2*pi*(j%8)/8;
                iq[j]={int16_t(std::lround(a*std::cos(p))),int16_t(std::lround(a*std::sin(p)))};
            }
            auto decode=[&](auto d,unsigned size,int omit){
                assert(d.begin(mode,rate,shift));std::vector<int16_t> result(pw::frames);unsigned used=0,prior=0;
                for(unsigned start=0,block=0;start<sum;start+=size,++block){
                    unsigned n=std::min(size,sum-start);if(int(block)==omit)continue;
                    pw::Batch b{};assert(d.feed(start,n,[&](unsigned j){return iq[start+j];},b));
                    assert(b.first>=prior&&b.first+b.used<=pw::frames);
                    for(unsigned j=0;j<b.used;++j)result[b.first+j]=b.pcm[j];
                    used+=b.used;prior=b.first+b.used;
                }
                if(omit<0)assert(used==pw::frames);else assert(used<pw::frames);
                return result;
            };
            auto a=decode(pw::Decoder{},4096,-1),b=decode(pw::Decoder{},1024,-1);assert(a==b);
            assert(a==decode(reference::ReferenceDecoder{},4096,-1));
            double ss=0,cc=0,yy=0;unsigned n=0;
            for(unsigned k=24;k<a.size();++k){double p=2*pi*1000*k/24000;ss+=a[k]*std::sin(p);cc+=a[k]*std::cos(p);yy+=double(a[k])*a[k];++n;}
            const double score=std::sqrt(2*(ss*ss+cc*cc)/(n*yy));assert(score>0.90);worst=std::min(worst,score);
            auto g=decode(pw::Decoder{},4096,1);assert(g==decode(reference::ReferenceDecoder{},4096,1));const unsigned l=4096u*24000ull/rate,r=(8192u*24000ull+rate-1)/rate;
            for(unsigned k=l;k<r;++k)assert(g[k]==0);
            pw::Decoder d;pw::Batch o{};assert(d.begin(mode,rate,shift));
            assert(!d.feed(0,1,[](unsigned){return pw::IQ{127,0};},o));++signals;
        }
    }
    for(unsigned mask=1;mask<64;++mask)for(unsigned pcm=1;pcm<64;++pcm){
        pcm_schedule::Schedule s;unsigned enabled=0;for(unsigned j=0;j<6;++j)enabled+=(mask>>j)&1u;
        unsigned last=10000,served[6]{};unsigned visit=0;
        for(unsigned round=0;round<30;++round)for(unsigned j=0;j<6;++j)if(mask&(1u<<j)){
            bool a=s.select(j,6,[&](unsigned k){return bool((mask&pcm)&(1u<<k));});
            if(a){assert(last==10000||visit-last>=enabled);last=visit;++served[j];}
            s.retire(j,6,enabled,a);++visit;++scheduling;
        }
        for(unsigned j=0;j<6;++j)if((mask&pcm)&(1u<<j))assert(served[j]);else assert(!served[j]);
    }
    // All IQ8 pairs in either packed half; compare against #750 scalar
    // extraction, and preserve the exact rail rejection predicate.
    for(unsigned w=0;w<=65535u;++w){
        const int i=int(w&255u),q=int(w>>8);
        for(unsigned half=0;half<2;++half){
            const auto v=pw::unpack(half?w<<16:w,half);
            assert(v.i==(i>=128?i-256:i)&&v.q==(q>=128?q-256:q));
            assert((unsigned(int(v.i)+127)>253u||unsigned(int(v.q)+127)>253u)==
                   (v.i<=-128||v.i>=127||v.q<=-128||v.q>=127));
        }
    }
    // All possible peak magnitudes and every AM gain threshold, with
    // original R1 bounded gain rule as independent reference.
    for(unsigned peak=0;peak<=32768u;++peak){
        int16_t pcm[pw::frames];for(auto& v:pcm)v=int16_t(-int32_t(peak));
        pw::Playable run;run.append(0,pw::frames);run.shape(pcm,true);
        unsigned gain=1;
        if(peak>=32)while(gain<4&&peak*gain<=4096)gain*=2;
        assert(pcm[16]==-int32_t(peak*gain)&&pcm[0]==0&&pcm[239]==0);
    }
    std::puts("PCM_COMPACT_EQUIVALENCE_PASS unpack=131072 gain=32769");
    unsigned shaped=0;
    // Exhaust every contiguous run length/location, and split/gap cases.
    for(unsigned first=0;first<pw::frames;++first)for(unsigned n=1;n<=pw::frames-first;++n){
        pw::Playable run;run.append(first,n);
        assert(run.first==first&&run.best==n&&run.size()==(n>=120?n:0));
        int16_t pcm[pw::frames];for(auto& x:pcm)x=1000;
        run.shape(pcm,true);
        for(unsigned k=0;k<pw::frames;++k){
            int expected=1000;
            if(n>=120&&k>=first&&k<first+n){
                unsigned ramp=std::min({16u,k-first,first+n-1-k});
                expected=int(4000*ramp/16);
            }
            assert(pcm[k]==expected);
        }
        ++shaped;
    }
    for(unsigned gap=1;gap<=60;++gap){
        pw::Playable run;run.append(0,60);run.append(60+gap,120);
        assert(run.first==60+gap&&run.size()==120);
    }
    {pw::Playable run;run.append(0,120);run.append(120,120);
     assert(run.first==0&&run.size()==240);
     int16_t pcm[pw::frames];for(auto& x:pcm)x=-32768;
     run.shape(pcm,false);assert(pcm[0]==0&&pcm[16]==-32768&&pcm[239]==0);}
    std::printf("PCM_CONTIGUOUS_SHAPE_PASS cases=%u\n",shaped);
    std::printf("PCM_WINDOW_HOST_PASS ownership=%llu signals=%llu schedule=%llu min_correlation=%.8f decoder=%zu\n",ownership,signals,scheduling,worst,sizeof(pw::Decoder));
}

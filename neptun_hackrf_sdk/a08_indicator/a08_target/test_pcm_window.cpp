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
            auto decode=[&](unsigned size,int omit){
                pw::Decoder d;assert(d.begin(mode,rate,shift));std::vector<int16_t> result(pw::frames);unsigned used=0,prior=0;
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
            auto a=decode(4096,-1),b=decode(1024,-1);assert(a==b);
            double ss=0,cc=0,yy=0;unsigned n=0;
            for(unsigned k=24;k<a.size();++k){double p=2*pi*1000*k/24000;ss+=a[k]*std::sin(p);cc+=a[k]*std::cos(p);yy+=double(a[k])*a[k];++n;}
            const double score=std::sqrt(2*(ss*ss+cc*cc)/(n*yy));assert(score>0.90);worst=std::min(worst,score);
            auto g=decode(4096,1);const unsigned l=4096u*24000ull/rate,r=(8192u*24000ull+rate-1)/rate;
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
    std::printf("PCM_WINDOW_HOST_PASS ownership=%llu signals=%llu schedule=%llu min_correlation=%.8f decoder=%zu\n",ownership,signals,scheduling,worst,sizeof(pw::Decoder));
}

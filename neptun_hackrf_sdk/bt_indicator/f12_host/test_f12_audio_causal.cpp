#include "f12_audio_causal.hpp"
#include "f12_pcm_blocks.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
using namespace neptun::f12;
using namespace neptun::f12::audio;
constexpr double pi=3.14159265358979323846;
static std::vector<int16_t> wave(double hz,unsigned chunk,unsigned count=800000){
    CausalPcm a; FeatureTransaction f;std::vector<int16_t> v;
    PcmBlocks blocks;assert(blocks.open(1,true));size_t checked=0;int16_t pcm[32];
    Context ctx{1,4000000,400,2200,10};unsigned pos=0,seq=0;
    while(pos<count){unsigned n=std::min(chunk,count-pos);BlockKey k{++seq,ctx,pos,uint16_t(n)};
        assert(a.begin(k,pos!=0)&&f.begin(k,pos!=0));
        for(unsigned j=0;j<n;++j){uint16_t env=uint16_t(std::lround(1448.0+579.2*std::sin(2*pi*hz*(pos+j)/4000000.0)));assert(a.push(env)&&f.push(env));}
        BlockEvidence e{seq,1,true,true,true,true};assert(f.finish(e)&&a.finish(e));
        Features feat{};assert(f.read(seq,1,feat)&&feat.scope.count==n);unsigned m=0;const auto* out=a.read(seq,1,m);assert(out&&m<=16);assert(blocks.append(1,v.size(),out,m,true));v.insert(v.end(),out,out+m);
        while(blocks.pending()>=PcmBlocks::block_frames){
            assert(blocks.read(1,pcm,32,true)==PcmBlocks::Read::Audio);
            for(unsigned i=0;i<32;++i)assert(pcm[i]==v[checked++]);
        }
        pos+=n;
    }assert(checked+blocks.pending()==v.size()&&blocks.pending()<32);assert(blocks.close(1,true,true));return v;
}
static double amplitude(const std::vector<int16_t>& a,double f){double re=0,im=0;unsigned n=0;for(unsigned j=1200;j+600<a.size();++j){double z=a[j]/32768.0;re+=z*std::cos(2*pi*f*j/24000);im+=z*std::sin(2*pi*f*j/24000);++n;}return 2*std::hypot(re,im)/n;}
static double rms(const std::vector<int16_t>& a){double s=0;unsigned n=0;for(unsigned j=1200;j+600<a.size();++j){double z=a[j]/32768.0;s+=z*z;++n;}return std::sqrt(s/n);}
int main(){auto ref=wave(400,2048);assert(ref.size()==4796);for(unsigned k:{1u,127u,398u,2034u})assert(wave(400,k)==ref);
    const auto dc=wave(0,2048),hi=wave(60000,2048),lo=wave(4000,2048);
    for(auto x:dc){assert(x==0);}
    double amp=amplitude(ref,400),stop=rms(hi),pass=amplitude(lo,4000);
    assert(std::abs(amp-0.2)<0.005&&stop<0.0005&&pass>0.17&&pass<0.21);
    double worst=0.0,worst_hz=0.0;
    for(double hz:{12000.,14000.,16000.,18000.,20000.,22000.,24000.,26000.,28000.,32000.,36000.,48000.,60000.,96000.,100000.,1000000.}){
        const double x=rms(wave(hz,2048));if(x>worst){worst=x;worst_hz=hz;}assert(x<0.0005);
    }
    unsigned tests=0;
    for(unsigned scenario=0;scenario<7;++scenario){CausalPcm a;Context c{1,4000000,1,2000,10};BlockKey k{1,c,0,1000};assert(a.begin(k,false));for(unsigned j=0;j<1000;++j)assert(a.push(1448));BlockEvidence e{1,1,true,true,true,true};
        if(scenario==0)e.valid=false;
        if(scenario==1)e.immutable=false;
        if(scenario==2)e.complete=false;
        if(scenario==3)e.sequence=2;
        if(scenario==4)e.epoch=2;
        if(scenario==5)e.ownership_known=false;
        unsigned n=0;
        if(scenario<6){assert(!a.finish(e));assert(!a.read(1,1,n)&&!n);}
        else{assert(a.finish(e));assert(a.read(1,1,n));assert(!a.read(2,1,n));a.gap();assert(!a.read(1,1,n));}
        ++tests;}
    // Overrange, incomplete block, ownership fault sticky and gap reset.
    {CausalPcm a;Context c{1,4000000,1,2000,10};assert(a.begin({1,c,0,10},false));assert(!a.push(2897));unsigned n=1;assert(!a.read(1,1,n)&&n==0);++tests;}
    {CausalPcm a;Context c{1,4000000,1,2000,10};assert(a.begin({1,c,0,10},false));assert(a.push(12));assert(!a.finish({1,1,true,true,true,true}));++tests;}
    {CausalPcm a;Context c{1,4000000,1,2000,10};assert(a.begin({1,c,0,1},false));assert(a.push(12));assert(!a.finish({1,1,true,true,true,false}));assert(!a.begin({2,c,1,1},true));++tests;}
    {CausalPcm a;Context c{1,4000000,1,2000,10};for(unsigned seq=1;seq<=2;++seq){assert(a.begin({seq,c,uint64_t(seq-1)*2048,2048},false));for(unsigned j=0;j<2048;++j)assert(a.push(seq==1?2896:0));assert(a.finish({seq,1,true,true,true,true}));unsigned n=0;auto p=a.read(seq,1,n);assert(p&&n);for(unsigned j=0;j<n;++j)assert(!p[j]);}++tests;}
    std::printf("AUDIO_CAUSAL_PASS samples=%zu amplitude400=%.8f amplitude4000=%.8f rms60000=%.8f gap_negative=%u host_size=%zu partition_equivalence=4 stopband_points=16 worst_rms=%.8f worst_hz=%.0f\n",ref.size(),amp,pass,stop,tests,sizeof(CausalPcm),worst,worst_hz);
}

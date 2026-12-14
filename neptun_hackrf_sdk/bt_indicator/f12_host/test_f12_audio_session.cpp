#include "f12_audio_session.hpp"
#include <cassert>
#include <cstdio>
#include <vector>
using namespace neptun::f12;
using namespace neptun::f12::audio;
static unsigned checks=0;
static void expect(bool b){assert(b);++checks;}
static constexpr Context c{1,4000000,100,2200,10};
static BlockEvidence evidence(unsigned seq){return {seq,1,true,true,true,true};}
static void feed(Session& a,const BlockKey& k,bool continuous){
    expect(a.begin(k,continuous,true));
    for(unsigned i=0;i<k.count;++i)expect(a.push(uint16_t(500+(k.first+i)%1000)));
    expect(a.finish(evidence(k.sequence)));
}
int main(){
    // Actual composed pipeline must match the previously qualified direct filter.
    for(unsigned chunk:{127u,398u,2034u,2048u}){
        Session a; CausalPcm ref; std::vector<int16_t> expected; unsigned pos=0,seq=0,read=0;
        int16_t out[32];expect(a.open(1,true,true));
        for(unsigned block=0;block<64;++block){
            BlockKey k{++seq,c,pos,uint16_t(chunk)};
            expect(ref.begin(k,block!=0));
            for(unsigned i=0;i<chunk;++i)expect(ref.push(uint16_t(500+(pos+i)%1000)));
            expect(ref.finish(evidence(seq)));unsigned n=0;auto pcm=ref.read(seq,1,n);expect(pcm!=nullptr);
            expected.insert(expected.end(),pcm,pcm+n);feed(a,k,block!=0);pos+=chunk;
            while(a.pending()>=32){expect(a.take(out,32,true)==PcmBlocks::Read::Audio);for(auto v:out)expect(v==expected[read++]);}
        }
        expect(read+a.pending()==expected.size());expect(a.close(true,true));expect(a.open(2,true,true));expect(a.pending()==0);feed(a,{++seq,c,pos,uint16_t(chunk)},false);expect(a.close(true,true));
    }
    // Independent finite captures must not manufacture a continuous audio block.
    {Session a;expect(a.open(1,true,true));int16_t out[32];
     for(unsigned seq=1;seq<=16;++seq){feed(a,{seq,c,uint64_t(seq-1)*2048,2048},false);expect(a.pending()<32);expect(a.take(out,32,true)==PcmBlocks::Read::Silence);for(auto v:out)expect(v==0);}
     expect(a.close(true,true));}
    // Invalid evidence, explicit gap, and missing sequences drop all pending data.
    for(unsigned mode=0;mode<3;++mode){Session a;expect(a.open(1,true,true));feed(a,{1,c,0,2048},false);expect(a.pending()>0);
        if(mode==0){expect(a.begin({2,c,2048,2},true,true));expect(a.push(100));expect(a.push(100));auto e=evidence(2);e.valid=false;expect(!a.finish(e));expect(a.pending()==0);}
        if(mode==1){expect(a.gap(true));expect(a.pending()==0);}
        if(mode==2){expect(a.begin({3,c,4096,1},true,true));expect(a.pending()==0);expect(a.push(100));expect(a.finish(evidence(3)));}
        expect(a.state()==Session::State::Ready);expect(a.close(true,true));}
    for(unsigned mode=0;mode<5;++mode){Session a;int16_t out[32];for(auto&v:out)v=1234;expect(a.open(1,true,true));
        if(mode==0)expect(!a.begin({1,c,0,1},false,false));
        if(mode==1)expect(a.take(out,32,false)==PcmBlocks::Read::Fault);
        if(mode==2)expect(!a.close(false,true));
        if(mode==3)expect(!a.close(true,false));
        if(mode==4){expect(a.begin({1,c,0,1},false,true));expect(a.push(100));auto e=evidence(1);e.ownership_known=false;expect(!a.finish(e));}
        expect(a.state()==Session::State::Fault);expect(a.take(out,32,true)==PcmBlocks::Read::Fault);for(auto v:out)expect(v==1234);expect(!a.open(2,true,true));}
    std::printf("F12 AUDIO SESSION PASS checks=%u state=%zu; physical DMA not tested\n",checks,sizeof(Session));
}

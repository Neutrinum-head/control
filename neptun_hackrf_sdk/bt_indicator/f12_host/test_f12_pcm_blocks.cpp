// SPDX-License-Identifier: GPL-2.0-or-later
#include "f12_pcm_blocks.hpp"
#include <cassert>
#include <cstdio>
using P=neptun::f12::audio::PcmBlocks;
int main(){
    unsigned checks=0;
    auto expect=[&](bool b){assert(b);++checks;};
    int16_t in[64],out[32];
    for(unsigned i=0;i<64;++i)in[i]=int16_t(i*137-4000);
    // Exhaustive partitions of a two-block batch, including ring wrap.
    for(unsigned a=1;a<64;++a){
        P p;expect(p.open(1,true));
        expect(p.append(1,100,in,a,true));expect(p.append(1,100+a,in+a,64-a,true));
        for(unsigned block=0;block<2;++block){expect(p.read(1,out,32,true)==P::Read::Audio);for(unsigned i=0;i<32;++i)expect(out[i]==in[block*32+i]);}
        expect(p.pending()==0);expect(p.append(1,164,in,40,true));
        expect(p.read(1,out,32,true)==P::Read::Audio);for(unsigned i=0;i<32;++i)expect(out[i]==in[i]);
        expect(p.append(1,204,in+40,24,true));expect(p.read(1,out,32,true)==P::Read::Audio);for(unsigned i=0;i<32;++i)expect(out[i]==in[32+i]);
        expect(p.read(1,out,32,true)==P::Read::Silence);for(auto v:out)expect(v==0);
        expect(p.close(1,true,true));expect(p.open(2,true));expect(p.pending()==0);expect(p.close(2,true,true));
    }
    for(unsigned n=1;n<32;++n){P p;expect(p.open(3,true));expect(p.append(3,0,in,n,true));expect(p.read(3,out,32,true)==P::Read::Silence);for(auto v:out)expect(v==0);expect(p.pending()==0);expect(p.close(3,true,true));}
    {P p;expect(p.open(1,true));expect(p.append(1,0,in,64,true));expect(!p.append(1,64,in,1,true));expect(p.pending()==0);expect(p.read(1,out,32,true)==P::Read::Silence);}
    {P p;expect(p.open(1,true));expect(p.append(1,0,in,16,true));expect(!p.append(1,17,in,32,true));expect(p.pending()==0);expect(p.read(1,out,32,true)==P::Read::Silence);}
    {P p;expect(p.open(1,true));expect(p.append(1,0,in,32,true));expect(p.gap(1));expect(p.read(1,out,32,true)==P::Read::Silence);for(auto v:out)expect(v==0);}
    // A discarded incoming range also advances the replay boundary.
    {P p;expect(p.open(1,true));expect(p.append(1,0,in,64,true));expect(!p.append(1,64,in,16,true));expect(!p.append(1,64,in,16,true));expect(p.state()==P::State::Fault);}
    {P p;expect(p.open(1,true));expect(p.append(1,0,in,16,true));expect(!p.append(1,32,in,16,true));expect(!p.append(1,32,in,16,true));expect(p.state()==P::State::Fault);}
    // Neither explicit gaps nor underflows permit replay within a generation.
    for(unsigned k=0;k<3;++k){P p;expect(p.open(1,true));expect(p.append(1,100,in,16,true));
        if(k==0)expect(p.gap(1));else if(k==1)expect(p.read(1,out,32,true)==P::Read::Silence);else expect(!p.append(1,200,in,16,true));
        expect(!p.append(1,100,in,16,true));expect(p.state()==P::State::Fault);}
    {P p;expect(p.open(1,true));expect(p.append(1,100,in,16,true));expect(p.gap(1));expect(p.append(1,200,in,32,true));expect(p.read(1,out,32,true)==P::Read::Audio);for(unsigned i=0;i<32;++i)expect(out[i]==in[i]);}
    for(unsigned k=0;k<8;++k){P p;expect(p.open(1,true));expect(p.append(1,0,in,32,true));for(auto&v:out)v=1234;
      switch(k){case 0:expect(!p.append(2,32,in,32,true));break;case 1:expect(!p.append(1,32,in,32,false));break;case 2:expect(!p.append(1,UINT64_MAX,in,1,true));break;case 3:expect(!p.append(1,32,nullptr,1,true));break;case 4:expect(p.read(1,out,31,true)==P::Read::Fault);break;case 5:expect(p.read(1,out,32,false)==P::Read::Fault);break;case 6:expect(!p.close(1,false,true));break;case 7:expect(!p.close(1,true,false));break;}
      expect(p.state()==P::State::Fault);expect(p.pending()==0);expect(p.read(1,out,32,true)==P::Read::Fault);for(auto v:out)expect(v==1234);expect(!p.open(2,true));}
    std::printf("F12 PCM BLOCKS PASS checks=%u state=%zu; hardware not tested\n",checks,sizeof(P));
}

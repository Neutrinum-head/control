// SPDX-License-Identifier: GPL-2.0-or-later
#include "meter_render.hpp"
#include "private_codec.hpp"
#include "rx_cycle.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
namespace met=neptun_indicator::meter_render;
namespace rc=neptun_indicator::rx_cycle;
namespace codec=neptun_indicator::private_codec;
static uint32_t rnd(){static uint32_t x=20261224u;x^=x<<13;x^=x>>17;return x^=x<<5;}
static unsigned pixel_reference(const met::Frame& f,unsigned j,unsigned k){
    const unsigned peak=(f.peaks>>(j*8))&255u;
    if(f.guard>=1&&f.guard<=60&&f.guard==k+1)return 4;
    if(peak&&peak<=60&&(peak==k+1||peak==k+2))return 3;
    if(!f.available)return 0;
    return k<f.count[j]?2:1;
}
static bool equal_reference(const met::Frame& a,const met::Frame& b){
    return a.db[0]==b.db[0]&&a.db[1]==b.db[1]&&a.rails==b.rails&&a.peaks==b.peaks&&
        a.count[0]==b.count[0]&&a.count[1]==b.count[1]&&a.available==b.available&&a.guard==b.guard;
}
static uint64_t pixels;
static unsigned frame(const met::Frame& base,const met::Frame& next,bool full){
    assert(met::equal(base,next)==equal_reference(base,next));
    unsigned visits=0;
    for(unsigned j=0;j<2;++j){
        const auto span=met::changed_span(next,base,j,full);
        assert(span.first<=span.last&&span.last<=60);
        visits+=span.last-span.first;
        for(unsigned k=0;k<60;++k){
            const unsigned old=pixel_reference(base,j,k),expected=pixel_reference(next,j,k);
            const bool redraw=(k>=span.first&&k<span.last)&&(full||met::pixel(base,j,k)!=met::pixel(next,j,k));
            assert(redraw==(full||old!=expected));
            if(redraw)assert(met::pixel(next,j,k)==expected);
            ++pixels;
        }
    }
    return visits;
}
static void render(){
    met::Frame a{{-410,-720},0,0x1831,{42,18},true,35},b=a;
    b.db[1]=-709;
    assert(frame(a,b,false)==0);
    b=a;++b.count[0];assert(frame(a,b,false)==1);
    b=a;b.peaks^=0x0100;assert(frame(a,b,false)==60);
    b=a;b.guard=60;assert(frame(a,b,false)==120);
    assert(frame(a,a,true)==120);
    for(unsigned repeat=0;repeat<100000;++repeat){
        b=a;const uint32_t r=rnd();
        if(r&1)b.db[0]=int16_t(rnd());
        if(r&2)b.db[1]=int16_t(rnd());
        if(r&4)b.rails=uint16_t(rnd()&2047);
        if(r&8)b.peaks^=uint16_t(rnd()&255u);
        if(r&16)b.peaks^=uint16_t(rnd()<<8);
        if(r&32)b.count[0]=uint8_t(rnd()%61);
        if(r&64)b.count[1]=uint8_t(rnd()%61);
        if(r&128)b.available=!b.available;
        if(r&256)b.guard=uint8_t(rnd()); // include absent and rejected positions
        frame(a,b,(r&2047)==0);
        a=b;
    }
    std::printf("METER_EQUIVALENCE_PASS cell_decisions=%llu; visits of 120: text=0 one_count=1 one_peak=60 guard=120 invalidate=120\n",static_cast<unsigned long long>(pixels));
}
static unsigned expected_leader(const rc::GroupOffer* o,unsigned n,unsigned eligible,unsigned anchor){
    if(anchor>=n||!(eligible&(1u<<anchor)))return anchor;
    const uint8_t anchor_hits=rc::group_coverage(o,n,uint8_t(eligible),anchor);
    unsigned best=anchor,score=rc::group_popcount(anchor_hits);
    for(unsigned j=0;j<n;++j){
        if(!(eligible&(1u<<j))||j==anchor)continue;
        const uint8_t hits=rc::group_coverage(o,n,uint8_t(eligible),j);
        const unsigned s=rc::group_popcount(hits);
        if((hits&anchor_hits)==anchor_hits&&s>score){score=s;best=j;}
    }
    return best;
}
static void group(){
    uint32_t decisions=0;
    for(unsigned v=0;v<96;++v)for(unsigned n=1;n<=6;++n){
        rc::GroupOffer full[6]{};
        for(unsigned j=0;j<n;++j){
            const unsigned r=rnd(), rate=20000000u>>(v%3?0:r%3);
            full[j]={100000000u+(v%4?(r%6)*200000u:0u),rate/4,rate,v%3?(r%3):0u,uint16_t(v%5?20:(r%8)*5)};
        }
        for(unsigned pending=0;pending<(1u<<n);++pending)
          for(unsigned eligible=pending;;eligible=(eligible-1)&pending){
            rc::GroupOffer sparse[6];  // ineligible slots deliberately uninitialized, as in target
            for(unsigned j=0;j<n;++j)if(eligible&(1u<<j))sparse[j]=full[j];
            for(unsigned anchor=0;anchor<=n;++anchor){
                const auto old=expected_leader(full,n,eligible,anchor);
                const auto now=rc::multiple_pending(uint8_t(pending))?rc::group_leader(sparse,n,uint8_t(eligible),anchor):anchor;
                assert(now==old);++decisions;
            }
            if(!eligible)break;
          }
    }
    std::printf("GROUP_NOMINATION_EQUIVALENCE_PASS decisions=%u; eligible subset/pending masks/counts 1..6 and anchor sentinel\n",decisions);
}
static void bytes(){
    unsigned checks=0;
    for(unsigned i=0;i<100000;++i){
        uint8_t v[16]{};unsigned offset=i%8;uint8_t* p=v+offset;
        const uint64_t word=(uint64_t(rnd())<<32)|rnd();
        codec::put64(p,word);
        for(unsigned k=0;k<8;++k)assert(p[k]==uint8_t(word>>(8*k)));
        for(unsigned k=0;k<16;++k)if(k<offset||k>=offset+8)assert(v[k]==0);
        assert(codec::get64(p)==word);
        codec::put32(p,uint32_t(word>>32));assert(codec::get32(p)==uint32_t(word>>32));
        const unsigned len=i%17;uint32_t h=2166136261u;
        for(unsigned k=0;k<len;++k)h=(h^v[k])*16777619u;
        assert(codec::checksum(v,len)==h);
        ++checks;
    }
    std::printf("CODEC_WORD_ALIGNMENT_AND_CHECKSUM_PASS vectors=%u\n",checks);
}
int main(){render();group();bytes();}

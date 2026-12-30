// SPDX-License-Identifier: GPL-2.0-or-later
// Synthetic NIP1 wire equivalence fixture. Writes no device data.
#include "profile_storage.hpp"
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>
namespace p=neptun_indicator::profiles;
namespace st=neptun_indicator::profile_storage;
static bool write_vec(void* ctx,const uint8_t* b,size_t n){
    auto& v=*static_cast<std::vector<uint8_t>*>(ctx);v.insert(v.end(),b,b+n);return true;
}
int main(){
    // Reusing the prepared slice must preserve the old whole-band
    // admission exactly, including the preferred rate cap boundaries.
    namespace bp=neptun_indicator::band_plan;
    for(uint8_t r=0;r<3;++r)for(uint8_t dc=0;dc<3;++dc){
        const bp::Config c{r,dc,0};const uint32_t cap=bp::max_width(c);
        for(uint64_t start:{0ULL,99999999ULL,6990000000ULL})
          for(uint32_t width:{1u,cap-1u,cap,cap+1u,2u*cap}){
            if(start+width>bp::max_hz)continue;
            const auto s=bp::slice(start,start+width,0,c);
            const bool whole=bp::fast_visit(true,start,start+width,s.start,s.stop);
            assert(whole==(width<=cap));
            if(whole){
                const auto old=bp::plan_visit({start,start+width},c,true);
                const auto now=bp::plan_visit(s,c,whole);
                assert(old.center==now.center&&old.width==now.width&&old.rate==now.rate&&old.bins==now.bins);
            }
          }
    }
    for(uint32_t k=0;k<120;++k){
        p::Entry es[6];p::Profile a{};
        assert(a.name.assign("SYNTHETIC"));a.generation=k+1;a.revision=k+10;a.entries=es;a.count=a.capacity=6;
        for(unsigned i=0;i<6;++i){
            auto& e=es[i];assert(e.name.assign(std::string("CH ")+char('1'+i)));
            e.settings.profile_generation=a.generation;e.settings.id=i+1;
            e.settings.range={int64_t(100000000+k*100000+i*1000),int64_t(100050000+k*100000+i*1000)};
            e.settings.max_age_us=1000000;e.settings.avg_scale.low=-60.0-i;
            e.settings.act_scale.low=-50.0-i;e.enabled=(k+i)&1u;e.amp=(k>>1)&1u;
            e.lna=uint8_t(8*((k+i)%6));e.vga=uint8_t(2*((k+3*i)%32));
            e.settle_ms=uint16_t(5+5*((k+i)%40));e.rf.rate=uint8_t((k+i)%3);
            e.rf.dc=uint8_t((k/3+i)%3);e.rf.average=uint8_t((k+i)%4);e.settings.audio=(k+i)%2;
        }
        std::vector<uint8_t> data;uint32_t digest{};
        assert(st::encode(a,&data,write_vec,digest));
        assert(data.size()==st::header_bytes+6*st::entry_bytes);
        assert(std::fwrite(data.data(),1,data.size(),stdout)==data.size());
    }
}

// SPDX-License-Identifier: GPL-2.0-or-later
// Host-only configuration persistence and input field; no real I/O or RF.
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <limits>
#include <string_view>
#include <vector>
#include <initializer_list>
using TCHAR=char16_t;
using UINT=unsigned;
enum FRESULT {FR_OK,FR_NO_FILE,FR_DISK_ERR,FR_EXIST,FR_NO_PATH};
constexpr unsigned FA_READ=1,FA_WRITE=2,FA_CREATE_ALWAYS=8;
struct FIL{};
inline FRESULT f_mkdir(const TCHAR*){return FR_DISK_ERR;}
inline FRESULT f_open(FIL*,const TCHAR*,unsigned){return FR_DISK_ERR;}
inline FRESULT f_read(FIL*,void*,UINT,UINT*){return FR_DISK_ERR;}
inline FRESULT f_write(FIL*,const void*,UINT,UINT*){return FR_DISK_ERR;}
inline FRESULT f_sync(FIL*){return FR_DISK_ERR;}
inline FRESULT f_close(FIL*){return FR_DISK_ERR;}
inline size_t f_size(FIL*){return 0;}
#include "native_storage.hpp"
#include "menu_routes.hpp"
namespace pe=neptun_indicator::profiles;
namespace ns=neptun_indicator::native_storage;
namespace ps=neptun_indicator::profile_storage;
namespace mr=neptun_indicator::menu_routes;
namespace codec=neptun_indicator::private_codec;
#if defined(G05_LEGACY) || defined(NEPTUN_RF_CAL_ROLE)
constexpr unsigned minimum=5;
#else
constexpr unsigned minimum=pe::settle_min;
static_assert(minimum==0);
struct MenuMock {
    bool settings_{};
    ns::General general_{};
    pe::Entry channel{};
    pe::Entry& item(){return channel;}
    unsigned value(unsigned n,int delta){
#include "g05_settle.inc"
        return UINT32_MAX;
    }
};
static void menu(){
    uint64_t checks=0;
    for(unsigned n=0;n<=200;++n)for(bool settings:{false,true}){
        MenuMock m;m.settings_=settings;
        for(int delta:{INT32_MIN,-201,-199,-20,-1,0,1,20,199,201,INT32_MAX}){
            m.general_.settle_ms=uint16_t(settings?n:20);
            m.channel.settle_ms=uint16_t(settings?20:n);
            const auto expect=unsigned(std::max<int64_t>(0,std::min<int64_t>(200,int64_t(n)+delta)));
            assert(m.value(5,delta)==expect&&m.value(5,0)==expect);
            assert(m.general_.settle_ms==(settings?expect:20)&&m.channel.settle_ms==(settings?20:expect));++checks;
        }
    }
    std::printf("G07_EXACT_CONFIG_MENU_PASS %llu field edits, global/channel isolation\n",(unsigned long long)checks);
}
#endif
struct Wire{
    std::vector<uint8_t> v;size_t pos{};
    static bool write(void* c,const uint8_t* s,size_t n){auto& w=*static_cast<Wire*>(c);w.v.insert(w.v.end(),s,s+n);return true;}
    static bool read(void* c,uint8_t* d,size_t n){auto& w=*static_cast<Wire*>(c);if(n>w.v.size()-w.pos)return false;std::memcpy(d,w.v.data()+w.pos,n);w.pos+=n;return true;}
};
static pe::Profile profile(pe::Entry (&e)[6],const ns::General& g){
    pe::Profile p{};p.entries=e;p.capacity=6;p.generation=7;p.revision=9;assert(p.name.assign("LAB"));
    assert(ns::fill_slots(p,g));assert(pe::valid(p,ps::lo,ps::hi));return p;
}
static void cassette(bool emit){
    assert(pe::Entry{}.settle_ms==20&&ns::General{}.settle_ms==20);
    unsigned checks=0;
    for(unsigned n=minimum;n<=200;++n){
        ns::General g{};g.settle_ms=uint16_t(n);assert(ns::valid_general(g));
        uint8_t raw[ns::general_bytes],again[ns::general_bytes];ns::encode_general(raw,g,3);
        assert(raw[14]==n&&raw[15]==0&&codec::get32(raw+24)==codec::checksum(raw,24));
        ns::General out{};uint32_t rev=0;assert(ns::decode_general(raw,out,rev)&&rev==3&&out.settle_ms==n);
        ns::encode_general(again,out,rev);assert(std::memcmp(raw,again,sizeof raw)==0);
        pe::Entry entries[6],scratch[6];auto p=profile(entries,g);
        for(auto& e:entries)assert(e.settle_ms==n&&pe::valid_gain(e));
        Wire wire;uint32_t digest=0,re=0;assert(ps::encode(p,&wire,Wire::write,digest));
        for(unsigned i=0;i<6;++i){
            auto e=wire.v.data()+ps::header_bytes+i*ps::entry_bytes;
            assert(e[293]==n&&e[294]==0&&codec::get32(e+296)==codec::checksum(e,296));
        }
        pe::Profile q{};q.entries=scratch;q.capacity=6;assert(ps::decode(q,wire.v.size(),&wire,Wire::read,re)&&re==digest);
        for(auto& e:scratch)assert(e.settle_ms==n);
        Wire copy;assert(ps::encode(q,&copy,Wire::write,re)&&re==digest&&wire.v==copy.v);
        if(emit&&n>=1){assert(std::fwrite(raw,1,sizeof raw,stdout)==sizeof raw);assert(std::fwrite(wire.v.data(),1,wire.v.size(),stdout)==wire.v.size());}
        else ++checks;
    }
    if(emit)return;
    for(unsigned bad:{201u,202u,65535u}){
        ns::General g{};g.settle_ms=uint16_t(bad);assert(!ns::valid_general(g));
        uint8_t raw[ns::general_bytes];ns::encode_general(raw,g,1);uint32_t rev;ns::General out{};
        assert(!ns::decode_general(raw,out,rev));
        pe::Entry e[6],scratch[6];auto p=profile(e,ns::General{});e[0].settle_ms=uint16_t(bad);
        uint32_t digest;Wire w;assert(!pe::valid_gain(e[0])&&!ps::encode(p,&w,Wire::write,digest));
        e[0].settle_ms=20;assert(ps::encode(p,&w,Wire::write,digest));
        auto* entry=w.v.data()+ps::header_bytes;entry[293]=uint8_t(bad);entry[294]=uint8_t(bad>>8);codec::put32(entry+296,codec::checksum(entry,296));
        pe::Profile q{};q.entries=scratch;q.capacity=6;assert(!ps::decode(q,w.v.size(),&w,Wire::read,digest));
    }
#if defined(G05_LEGACY) || defined(NEPTUN_RF_CAL_ROLE)
    for(unsigned bad=1;bad<5;++bad){
        ns::General g{};g.settle_ms=uint16_t(bad);assert(!ns::valid_general(g));
        uint8_t raw[ns::general_bytes];ns::encode_general(raw,g,1);uint32_t rev;ns::General out{};
        assert(!ns::decode_general(raw,out,rev));pe::Entry e{};e.settle_ms=uint16_t(bad);assert(!pe::valid_gain(e));
        pe::Entry entries[6],scratch[6];auto p=profile(entries,ns::General{});
        uint32_t digest;Wire w;assert(ps::encode(p,&w,Wire::write,digest));
        auto* entry=w.v.data()+ps::header_bytes;entry[293]=uint8_t(bad);entry[294]=0;codec::put32(entry+296,codec::checksum(entry,296));
        pe::Profile q{};q.entries=scratch;q.capacity=6;assert(!ps::decode(q,w.v.size(),&w,Wire::read,digest));
    }
#endif
    std::printf("G07_CONFIG_WIRE_PASS %u permitted settings; default20 and legacy bytes, invalid bounds rejected\n",checks);
}
int main(int argc,char**){
    cassette(argc>1);
#if !defined(G05_LEGACY) && !defined(NEPTUN_RF_CAL_ROLE)
    if(argc==1)menu();
#endif
}

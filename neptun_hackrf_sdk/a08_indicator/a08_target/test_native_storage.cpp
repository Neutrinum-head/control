// SPDX-License-Identifier: GPL-2.0-or-later
// Test the production Store with deterministic FatFs I/O failures.
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <limits>
#include <string_view>
#include <vector>
using TCHAR=char16_t;
using UINT=unsigned;
enum FRESULT {FR_OK,FR_NO_FILE,FR_DISK_ERR};
constexpr unsigned FA_READ=1,FA_WRITE=2,FA_CREATE_ALWAYS=8;
struct FIL {unsigned slot{};size_t pos{};bool writing{},open{};};
static std::vector<uint8_t> files[8];
static bool exists[8]{},sync_fail{},close_fail{};
static size_t budget=std::numeric_limits<size_t>::max();
static FRESULT f_open(FIL* f,const TCHAR* path,unsigned mode){
    const std::u16string_view name(path);
    unsigned s=0;
    if(name==u"/NEPTUN_INDICATOR_B.NIP")s=1;
    else if(name!=u"/NEPTUN_INDICATOR_A.NIP"){
        if(name.size()!=24||name.substr(0,18)!=u"/NEPTUN_INDICATOR_"||
           name[18]<u'2'||name[18]>u'4'||name[19]<u'A'||name[19]>u'B'||name.substr(20)!=u".NIP")return FR_NO_FILE;
        s=2*(name[18]-u'1')+(name[19]-u'A');
    }
    if(f->open)return FR_DISK_ERR;
    if(mode&FA_CREATE_ALWAYS){exists[s]=true;files[s].clear();}
    if(!exists[s])return FR_NO_FILE;
    *f={s,0,bool(mode&FA_WRITE),true};return FR_OK;
}
static FRESULT f_read(FIL* f,void* data,UINT n,UINT* done){
    if(!f->open||f->writing||f->pos>files[f->slot].size())return FR_DISK_ERR;
    const auto count=std::min<size_t>(n,files[f->slot].size()-f->pos);
    if(count)std::memcpy(data,files[f->slot].data()+f->pos,count);
    f->pos+=count;*done=UINT(count);return FR_OK;
}
static FRESULT f_write(FIL* f,const void* data,UINT n,UINT* done){
    if(!f->open||!f->writing)return FR_DISK_ERR;
    const size_t count=std::min<size_t>(n,budget);
    auto& v=files[f->slot];const auto* p=static_cast<const uint8_t*>(data);
    v.insert(v.end(),p,p+count);f->pos+=count;budget-=count;*done=UINT(count);return FR_OK;
}
static FRESULT f_sync(FIL* f){return f->open&&!sync_fail?FR_OK:FR_DISK_ERR;}
static FRESULT f_close(FIL* f){if(close_fail||!f->open)return FR_DISK_ERR;f->open=false;return FR_OK;}
static size_t f_size(FIL* f){return files[f->slot].size();}
#include "native_storage.hpp"
namespace pe=neptun_indicator::profiles;
namespace ns=neptun_indicator::native_storage;
static pe::Profile profile(pe::Entry* entries,uint64_t rev){
    pe::Profile p{};p.entries=entries;p.capacity=1;p.generation=1;p.revision=rev;
    assert(p.name.assign("Lab"));return p;
}
static void reset(){for(unsigned i=0;i<8;++i){files[i].clear();exists[i]=false;}sync_fail=close_fail=false;budget=std::numeric_limits<size_t>::max();}
int main(){
    pe::Entry e[1]{},scratch[1]{},loaded[1]{};
    auto p=profile(e,1);p.count=1;assert(e[0].name.assign("CW"));
    e[0].settings.profile_generation=1;e[0].settings.id=1;
    e[0].settings.range={100000000,110000000};e[0].settings.max_age_us=1000000;e[0].enabled=true;
    assert(pe::valid(p,0,7000000000LL));
    reset();ns::Store initial;assert(initial.save(p,scratch));const auto old=files[0];assert(old.size()==364);
    unsigned cases=0;
    for(size_t cut=0;cut<old.size();++cut){
        reset();exists[0]=true;files[0]=old;
        ns::Store s;auto active=profile(loaded,1);assert(s.load(active,scratch)&&active.revision==1);
        active.revision=2;active.entries[0].lna=24;
        budget=cut;assert(!s.save(active,scratch));assert(files[0]==old);
        ns::Store reboot;active=profile(loaded,1);assert(reboot.load(active,scratch));
        assert(active.revision==1&&active.entries[0].lna==16);++cases;
    }
    reset();exists[0]=true;files[0]=old;
    ns::Store s;auto active=profile(loaded,1);assert(s.load(active,scratch));
    active.revision=2;active.entries[0].lna=24;assert(s.save(active,scratch));assert(files[0]==old);
    ns::Store reboot;active=profile(loaded,1);assert(reboot.load(active,scratch)&&active.revision==2&&active.entries[0].lna==24);
    files[1][120]^=1;ns::Store corrupt;active=profile(loaded,1);assert(corrupt.load(active,scratch)&&active.revision==1);
    reset();exists[0]=true;files[0]=old;ns::Store sync;active=profile(loaded,1);assert(sync.load(active,scratch));active.revision=2;
    sync_fail=true;assert(!sync.save(active,scratch));assert(files[0]==old);
    reset();exists[0]=true;files[0]=old;ns::Store close;active=profile(loaded,1);assert(close.load(active,scratch));active.revision=2;
    close_fail=true;assert(!close.save(active,scratch));assert(files[0]==old);close_fail=false;assert(!close.save(active,scratch));
    reset();ns::Store bank;assert(bank.save(p,scratch));const auto legacy=files[0];
    active=profile(loaded,1);assert(bank.load(active,scratch));
    assert(bank.select(1,active,scratch)&&bank.bank()==1&&active.count==0&&active.name.text()=="PROFILE 2");
    assert(!exists[2]&&!exists[3]); // no implicit writes
    active.count=1;active.entries[0]=e[0];active.entries[0].settings.profile_generation=active.generation;
    active.entries[0].lna=32;++active.revision;assert(bank.save(active,scratch));
    const auto second=files[2];assert(files[0]==legacy);
    assert(bank.select(0,active,scratch)&&active.count==1&&active.entries[0].lna==16);
    assert(bank.select(1,active,scratch)&&active.entries[0].lna==32);
    assert(bank.select(2,active,scratch)&&active.count==0&&active.name.text()=="PROFILE 3");
    assert(bank.select(1,active,scratch)&&active.entries[0].lna==32);
    exists[6]=true;files[6]={1,2,3};
    assert(!bank.select(3,active,scratch)&&bank.bank()==1&&active.entries[0].lna==32);
    budget=100;++active.revision;active.entries[0].lna=40;assert(!bank.save(active,scratch));
    assert(files[2]==second&&files[0]==legacy);budget=std::numeric_limits<size_t>::max();
    assert(bank.select(0,active,scratch)&&bank.select(1,active,scratch)&&active.entries[0].lna==32);
    reset();exists[0]=true;files[0]={1,2,3};ns::Store invalid;
    assert(!invalid.load(active,scratch)&&!invalid.save(p,scratch)&&files[0].size()==3);
    std::puts("A08_PROFILE_BANKS_HOST_PASS");
    std::printf("A08_NATIVE_STORAGE_RECOVERY_PASS cuts=%u\n",cases);
}

// SPDX-License-Identifier: GPL-2.0-or-later
#define HP03_M0_NAMESPACE_TEST
#include "storage.hpp"
#include "archive_owner.hpp"
#include <cassert>
namespace hp=ui::external_app::neptun_ui_lab::hunter_pro;
using namespace hp::p03;
using namespace ui::external_app::neptun_ui_lab;
struct Queue {
    unsigned n;
    bool observation(hp::p02::Observation& o){
        if(!n)return false;
        o.khz=97000;o.frame=n--;return true;
    }
};
struct Limit {
    bool can_stage()const{return false;}
    bool exhausted()const{return true;}
    bool pending()const{return false;}
    bool flush_quiescent(){assert(false);return false;}
    bool stage(const hp::p02::Observation&,uint32_t){assert(false);return false;}
};
struct Cache {
    uint32_t omitted=0;
    bool ingest_cache(const hp::p02::Observation&,uint32_t){assert(false);return false;}
};
static bool test_limit(){
    bool dirty=false;
    Limit end;Cache cache;Queue queue{0};
    if(drain_archive(queue,end,cache,0,true,dirty,NoObservationListener{})!=DrainResult::drained)return false;
    queue.n=3;
    assert(drain_archive(queue,end,cache,0,false,dirty,NoObservationListener{})==DrainResult::needs_quiet&&queue.n==3);
    assert(drain_archive(queue,end,cache,0,true,dirty,NoObservationListener{})==DrainResult::drained);
    return !queue.n&&cache.omitted==3;
}
static bool marker(unsigned fault){
    files.clear();
    SharedArchiveStorage st;Settings s;IgnoreList ig;ManualFilters mf;ArchivePrefix prefix;
    assert(st.begin_session(s,prefix,ig,0,mf,neptun_notification::Mode::off,4));
    const auto mark=u"/NEPTUN/HUNTER/PICKS/0HUNTER_20261211_000000_00.nhj";
    const auto output=u"/NEPTUN/HUNTER/LOG/HUNTER_20261211_000000_00.nhj";
    auto finish=[&](){return st.finish_quiescent(0,0,0,0,16);};
    if(fault==1||fault==4)short_write_at=writes_seen+2;
    if(fault==2)sync_fail_at=syncs_seen+3;
    if(fault==3)fail_rename=true;
    if(fault==5)files[mark]="foreign";
    assert(!finish()&&!files.count(output));
    assert(files.count(mark));
    fail_rename=false;short_write_at=sync_fail_at=0;
    if(fault==4)files.at(mark)[1]^=1;
    if(fault>=4){
        const auto before=files;
        return !finish()&&files==before;
    }
    if(!finish())return false;
    assert(files.at(output).size()==192&&files.at(mark).size()==12);
    uint32_t words[3]{};
    std::memcpy(words,files.at(mark).data(),12);
    return words[0]==4&&words[1]==fac::fingerprint(fac::seed,reinterpret_cast<const uint8_t*>(files.at(output).data()),192)&&
        words[2]==ArchiveEntry::crc(reinterpret_cast<const uint8_t*>(words),8);
}
int main(){
    bool ok=test_limit();
    printf("S4 drain: %s\n",ok?"PASS":"FAIL");
    for(unsigned i=1;i<=5;++i){
        const bool result=marker(i);
        printf("Marker %u: %s\n",i,result?"PASS":"FAIL");ok&=result;
    }
    return !ok;
}

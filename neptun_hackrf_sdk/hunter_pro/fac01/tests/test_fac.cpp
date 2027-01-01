// SPDX-License-Identifier: GPL-2.0-or-later
#define HP03_M0_NAMESPACE_TEST
#include "storage.hpp"
#include "hlog_browser.hpp"
#include "hlog_search_core.hpp"
#include <cassert>
#include <cstring>
using namespace ui::external_app::neptun_ui_lab;
namespace hp=ui::external_app::neptun_ui_lab::hunter_pro;
namespace sr=ui::external_app::neptun_ui_lab::neptun::search;
struct Source {
    std::string raw;
    unsigned frames()const{return unsigned(raw.size()/48);}
    bool read_at(unsigned n,hm::ArchiveFrame& f){
        if(n>=frames())return false;
        std::memcpy(f.bytes,raw.data()+48*n,48);return true;
    }
};
static Source generate(bool early){
    files.clear();
    hm::SharedArchiveStorage st;hp::Settings s;hm::IgnoreList list;hm::ManualFilters mf;hm::ArchivePrefix prefix;
    assert(st.begin_session(s,prefix,list,0,mf,neptun_notification::Mode::off,4));
    if(!early){
        assert(st.stage_origin({20270101,10000},{20270101,10000}));
        fac::Edit edit;
        hp::p02::Observation e{};e.khz=97000;e.db10=-200;e.bg10=-900;e.bin=2047;
        assert(edit.request(e.khz,500,false)&&!edit.request(87000,0,false));
        for(unsigned i=0;i<4;++i){
            e.frame=i+1;e.session_ms=10*i;
            e.reserved=fac::classify(list,e.khz,i!=3);
            assert(st.stage(e,500));
            if(!i){assert(edit.apply(list));assert(edit.request(e.khz,500,true));}
            if(i==1)assert(edit.apply(list));
        }
    }
    assert(st.finish_quiescent(100,early?0:3,0,0,early?16:0));
    assert(files.size()==1);return {files.begin()->second};
}
int main(){
    auto stop=generate(true);hm::HlogCursor<Source> cursor;HlogPreview preview;
    assert(stop.frames()==4&&preview.read(stop)&&cursor.open(stop)&&!cursor.info().observations);
    stop.raw[110]^=1;assert(!preview.read(stop)&&!cursor.open(stop));
    auto src=generate(false);assert(cursor.open(src)&&cursor.info().observations==4);
    fac::Quality q;q.commit(cursor.info().footer,1);assert(q.affected==1&&q.fifo==3);
    unsigned hits[3]={};
    for(unsigned i=0;i<4;++i){
        const auto& f=cursor.row().frame;
        sr::Sample sample{};sample.ignored=f.word(7)>>16;
        assert(sample.ignored==(i==3?0:i==1?2:1));
        for(unsigned k=0;k<3;++k){sr::Query query;query.ignore=fac::Filter(k);hits[k]+=sr::matches(query,sample);}
        if(i!=3)assert(cursor.move(src,true));
    }
    assert(hits[0]==4&&hits[1]==2&&hits[2]==1);
    hm::AnalysisCache stats;
    assert(cursor.open(src,0,&stats,fac::Filter::exclude)&&cursor.info().observations==2);
    assert(cursor.row().physical==4&&cursor.move(src,true)&&cursor.row().physical==6);
    assert(cursor.move(src,false)&&cursor.row().physical==4);
    assert(cursor.open(src,0,&stats,fac::Filter::only)&&cursor.info().observations==1);
    assert(cursor.row().physical==5&&stats.find(97000)->count==1);
    hp::p02::Observation o{};o.khz=10000;o.bin=2047;hm::ArchiveFrame f{};
    for(unsigned v:{0u,1u,2u,3u,4u,65535u}){
        o.reserved=v;assert(f.make_observation(1,o,0)==(v<3));
    }
    fac::Order order;assert(order.add(51,30)&&!order.add(42,40)&&!order.add(52,21));
    puts("PASS NHJ4 early STOP, invalid CRC, historical IGNORE 4/2/1, loss and order");
}

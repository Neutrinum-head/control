// SPDX-License-Identifier: GPL-2.0-or-later
#include "presentation_adapter.hpp"
#include "layout.hpp"
#include <cstdlib>
#include <iostream>
#include <string>
namespace ni=neptun_indicator;
namespace c=ni::channel;
namespace s=ni::screen;
namespace p=ni::presentation;
namespace l=ni::layout;
static unsigned checks=0;
static void check(bool ok,const char* name){++checks;if(!ok){std::cerr<<"FAIL "<<name<<" "<<checks<<"\n";std::exit(1);}}
static void geometry(){
    check(l::fits(l::profile)&&l::fits(l::footer),"header footer");
    for(unsigned i=0;i<l::visible_rows;++i){
        const auto r=l::row(i);
        check(l::fits(r)&&l::disjoint(r,l::profile)&&l::disjoint(r,l::footer),"row bounds");
        for(unsigned k=0;k<i;++k)check(l::disjoint(r,l::row(k)),"rows disjoint");
        const l::Region children[]={l::name(i),l::frequency(i),l::audio(i),l::enable(i),l::bar(i,0),l::value(i,0),l::bar(i,1),l::value(i,1)};
        for(unsigned j=0;j<8;++j){
            check(l::fits(children[j])&&children[j].y>=r.y&&unsigned(children[j].y)+children[j].h<=unsigned(r.y)+r.h,"child bounds");
            for(unsigned k=0;k<j;++k)check(l::disjoint(children[j],children[k]),"child disjoint");
        }
        for(unsigned j=0;j<2;++j)for(unsigned k=0;k<60;++k){
            const auto a=l::cell(i,j,k),b=l::bar(i,j);
            check(l::fits(a)&&a.x>=b.x&&unsigned(a.x)+a.w<=unsigned(b.x)+b.w&&a.y==b.y,"cell bounds");
            if(k)check(l::disjoint(a,l::cell(i,j,k-1)),"cell gap");
        }
    }
    for(unsigned i=0;i<4;++i){check(l::fits(l::button(i)),"button bounds");for(unsigned j=0;j<i;++j)check(l::disjoint(l::button(i),l::button(j)),"button gaps");}
    check(!l::fits(l::row(6))&&!l::fits(l::cell(0,0,60))&&!l::fits(l::button(4)),"bounds reject");
}
static void integration(){
    c::State ch;
    c::Settings cfg{};cfg.profile_generation=9;cfg.id=7;cfg.range={1000000,2000000};cfg.max_age_us=100;cfg.audio=true;
    check(ch.configure(cfg,0,7000000000LL)&&ch.set_running(true),"configure");
    const auto ticket=ch.ticket();
    c::Measurement m{};m.ticket=ticket;m.sequence=1;m.end_us=200;m.observed_seconds=0.01;
    const ni::IQ8 samples[2]={{64,0},{0,64}};
    check(ni::bounded::collect<ni::bounded::Path::FloatCorrected>(samples,2,m.moments),"collect");
    check(ch.accept(m)==c::Publish::Accepted,"accept");
    p::Identity id{ticket.profile_generation,ticket.id,ticket.epoch,m.sequence,m.end_us};
    auto snap=ch.snapshot(200);auto v=s::adapt(snap,id,c::Mode::Manual);
    auto r=s::readout(v);
    check(v.quality==c::Quality::Fresh&&v.primary_unit==s::Unit::Dbfs,"fresh manual");
    check(v.record.identity.epoch==ticket.epoch&&v.record.identity.channel==7,"identity");
    check(r.primary_count==snap.avg_bar.lit&&r.secondary_count==snap.act_bar.lit,"exact bars");
    check(std::string(r.primary.data)=="-6.0"&&std::string(r.secondary.data)=="ZERO","display");
    check(v.extra&s::ToneValid,"tone value only");
    v=s::adapt(ch.snapshot(301),id,c::Mode::Manual);r=s::readout(v);
    check(v.quality==c::Quality::Stale&&!v.tone_hz&&!r.primary_count&&std::string(r.primary.data)=="----","stale");
    id.sequence=2;v=s::adapt(snap,id,c::Mode::Manual);
    check(v.quality==c::Quality::Invalid&&!v.record.row.flags,"identity mismatch");
    id.sequence=1;
    snap.display_avg={true,6.02};
    v=s::adapt(snap,id,c::Mode::Auto);
    check(v.primary_unit==s::Unit::RelativeDb&&v.record.row.primary==60&&v.record.row.absolute==-60,"units");
    for(auto q:{c::Quality::Unconfigured,c::Quality::Stopped,c::Quality::Disabled,c::Quality::Waiting,c::Quality::Invalid,c::Quality::Rail,c::Quality::ClockFault}){
        snap.quality=q;v=s::adapt(snap,id,c::Mode::Manual);r=s::readout(v);
        check(v.quality==q&&!v.tone_hz&&!r.primary_count&&std::string(r.primary.data)=="----","unavailable");
    }
    std::cout<<"A08_5A HOST ViewRecord="<<sizeof(s::ViewRecord)<<" Readout="<<sizeof(s::Readout)<<"\n";
}
int main(){geometry();integration();std::cout<<"NEPTUN_A08_5A_HOST_PASS checks="<<checks<<" SYNTHETIC_ONLY\n";}

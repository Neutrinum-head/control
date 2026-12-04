// SPDX-License-Identifier: GPL-2.0-or-later
#include "compact_view.hpp"
#include "../a08_4/channel_state.hpp"
#include <array>
#include <cstdlib>
#include <iostream>
namespace p=neptun_indicator::presentation;
namespace c=neptun_indicator::channel;
static unsigned checks=0;
static void check(bool ok,const char* name){++checks;if(!ok){std::cerr<<"FAIL "<<name<<" "<<checks<<"\n";std::exit(1);}}
int main(){
    check(p::decimal_db(false,12)==p::unavailable,"invalid");
    check(p::decimal_db(true,std::numeric_limits<double>::quiet_NaN())==p::unavailable,"nan");
    check(p::decimal_db(true,std::numeric_limits<double>::infinity())==p::unavailable,"positive infinity");
    check(p::decimal_db(true,-std::numeric_limits<double>::infinity())==p::zero_power,"zero power");
    check(p::decimal_db(true,0)==0&&p::finite(0),"numeric zero");
    check(p::decimal_db(true,-1.25)==-13&&p::decimal_db(true,1.25)==13,"half steps");
    check(p::decimal_db(true,-3276.5)==p::finite_min&&p::decimal_db(true,3276.6)==p::finite_max,"finite ends");
    check(p::decimal_db(true,-1e300)==p::below_range&&p::decimal_db(true,1e300)==p::above_range,"overflow");
    for(int i=-2000;i<=2000;++i){
        const double v=double(i)/17;
        const auto q=p::decimal_db(true,v);
        check(p::finite(q)&&std::abs(double(q)/10-v)<=0.050000001,"decimal quantization");
    }
    p::Values v{true,{true,-12.34},{true,-45.67},{true,-12.34},{true,49},{true,12}};
    auto r=p::project(v);
    check(r.flags==(p::Fresh|p::PrimaryBar|p::SecondaryBar)&&r.primary==-123&&r.secondary==-457,"values");
    check(r.primary_count==49&&r.secondary_count==12,"exact counts");
    v.primary_bar.count=UINT32_MAX;check(p::project(v).primary_count==UINT32_MAX,"no implicit cap");
    v.primary.valid=false;r=p::project(v);
    check(r.primary==p::unavailable&&!(r.flags&p::PrimaryBar)&&r.primary_count==0,"invalid primary");
    v.fresh=false;r=p::project(v);
    check(!r.flags&&r.primary==p::unavailable&&r.secondary==p::unavailable&&r.absolute==p::unavailable&&!r.primary_count&&!r.secondary_count,"unavailable clears");
    p::Identity id{UINT64_MAX,UINT64_MAX-1,UINT64_MAX-2,UINT64_MAX-3,UINT64_MAX-4};
    const auto a=p::project(id,v);
    check(a.identity.profile==id.profile&&a.identity.channel==id.channel&&a.identity.epoch==id.epoch&&a.identity.sequence==id.sequence&&a.identity.end_us==id.end_us,"identity exact");
    std::array<p::Record,6> rows{};
    v.fresh=true;v.primary.valid=true;v.primary_bar.count=49;
    for(size_t i=0;i<rows.size();++i){id.channel=i+1;rows[i]=p::project(id,v);}
    for(size_t i=0;i<rows.size();++i)check(rows[i].identity.channel==i+1&&rows[i].row.primary==-123,"six rows");
    std::cout<<"A08_4C HOST row="<<sizeof(p::Row)<<" record="<<sizeof(p::Record)<<" reference_snapshot="<<sizeof(c::Snapshot)<<" reference_state="<<sizeof(c::State)<<"\n";
    std::cout<<"NEPTUN_A08_4C_PRESENTATION_HOST_PASS checks="<<checks<<" SYNTHETIC_ONLY\n";
}

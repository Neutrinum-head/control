// SPDX-License-Identifier: GPL-2.0-or-later
#include "channel_state.hpp"
#include <array>
#include <cstdlib>
#include <iostream>
namespace ni=neptun_indicator;
namespace c=ni::channel;
namespace bm=ni::bounded;
static unsigned checks=0;
static void check(bool b,const char* name){++checks;if(!b){std::cerr<<"FAIL "<<name<<" "<<checks<<"\n";std::exit(1);}}
static c::Settings settings(uint64_t id,c::Mode mode=c::Mode::Manual){
    c::Settings s{};s.profile_generation=1;s.id=id;s.range={1000000,2000000};
    s.max_age_us=1000;s.mode=mode;s.audio=true;return s;
}
static c::Measurement measurement(c::State& s,uint64_t seq,uint64_t time,int8_t i,bool bg=false){
    const ni::IQ8 a[2]={{i,0},{0,i}};
    c::Measurement m{};m.ticket=s.ticket();m.sequence=seq;m.end_us=time;
    m.observed_seconds=0.01;m.contiguous=true;m.qualified_background=bg;
    check(bm::collect<bm::Path::FloatCorrected>(a,2,m.moments),"synthetic block");return m;
}
static void channels(){
    std::array<c::State,6> a{};
    check(!c::set_profile_running(a.data(),a.size(),true),"unconfigured profile");
    for(size_t i=0;i<a.size();++i)check(a[i].configure(settings(i+1),0,7000000000LL),"config");
    check(c::set_profile_running(a.data(),a.size(),true),"start six");
    check(a[0].snapshot(0).quality==c::Quality::Waiting,"waiting");
    auto m=measurement(a[0],1,100,64);
    check(a[0].accept(m)==c::Publish::Accepted,"accept");
    const auto s=a[0].snapshot(100);
    check(s.quality==c::Quality::Fresh&&s.avg.valid&&std::abs(s.avg.db+6.020599913279624)<1e-8,"avg");
    check(s.act.valid&&std::isinf(s.act.db)&&s.act_bar.valid&&s.act_bar.lit==0,"zero act");
    check(s.level_tone.audible&&s.avg_bar.valid,"display and tone");
    check(a[1].snapshot(100).quality==c::Quality::Waiting,"independent");
    check(a[1].accept(m)==c::Publish::Rejected,"wrong channel");
    check(a[0].accept(m)==c::Publish::Rejected,"duplicate");
    m.sequence=2;m.end_us=99;check(a[0].accept(m)==c::Publish::Rejected,"backwards");
    m.end_us=200;check(a[0].accept(m)==c::Publish::Accepted&&a[0].snapshot(200).continuous,"continuous");
    m.sequence=4;m.end_us=300;check(a[0].accept(m)==c::Publish::Accepted&&!a[0].snapshot(300).continuous,"sequence gap");
    check(a[0].snapshot(299).quality==c::Quality::ClockFault,"clock fault");
    check(a[0].snapshot(1300).quality==c::Quality::Fresh,"age boundary");
    auto stale=a[0].snapshot(1301);
    check(stale.quality==c::Quality::Stale&&!stale.avg.valid&&!stale.avg_bar.valid&&!stale.level_tone.audible,"stale mute");
    m.sequence=5;m.end_us=1401;check(a[0].accept(m)==c::Publish::Accepted&&!a[0].snapshot(1401).continuous,"time gap");
    check(a[0].set_enabled(false)&&a[0].snapshot(1401).quality==c::Quality::Disabled,"disable");
    check(a[1].ticket().epoch!=0&&a[0].ticket().epoch==0,"other channel live");
    check(a[0].set_enabled(true)&&a[0].accept(m)==c::Publish::Rejected,"old ticket");
    auto z=measurement(a[0],1,1500,0);
    check(a[0].accept(z)==c::Publish::Accepted,"zero accepted");
    auto zs=a[0].snapshot(1500);
    check(zs.avg.valid&&std::isinf(zs.avg.db)&&zs.avg_bar.valid&&zs.avg_bar.lit==0&&!zs.level_tone.audible,"zero not stale");
    auto rail=measurement(a[0],2,1600,-128);
    check(a[0].accept(rail)==c::Publish::InvalidMeasurement&&a[0].snapshot(1600).quality==c::Quality::Rail&&!a[0].snapshot(1600).avg.valid,"rail");
    auto bad=measurement(a[0],3,1700,32);bad.moments.count=0;
    check(a[0].accept(bad)==c::Publish::InvalidMeasurement&&a[0].snapshot(1700).quality==c::Quality::Invalid,"bad moments");
    auto good=measurement(a[0],4,1800,32);
    check(a[0].accept(good)==c::Publish::Accepted&&!a[0].snapshot(1800).continuous,"resume after invalid");
    const auto old=a[0].ticket();auto conf=settings(1);conf.range.stop=0;
    check(!a[0].configure(conf,0,7000000000LL)&&a[0].ticket().epoch==old.epoch,"invalid config atomic");
    check(c::set_profile_running(a.data(),a.size(),false),"stop all");
    for(auto& x:a)check(x.snapshot(1800).quality==c::Quality::Stopped&&x.ticket().epoch==0,"stopped");
    check(c::set_profile_running(a.data(),a.size(),true)&&a[0].accept(good)==c::Publish::Rejected,"restart rejects old");
    check(a[5].configure(settings(1),0,7000000000LL),"duplicate config local");
    check(c::set_profile_running(a.data(),a.size(),false),"stop despite duplicate");
    for(auto& x:a)check(!x.running()&&x.ticket().epoch==0,"all stopped despite duplicate");
    check(!c::set_profile_running(a.data(),a.size(),true)&&!a[0].running(),"duplicate start atomic");
    c::State unconfigured;
    check(unconfigured.set_running(false)&&unconfigured.set_enabled(false),"unconfigured stop disable");
}
static void modes(){
    c::State a;
    auto s=settings(1,c::Mode::Auto);s.avg_scale={-10,1,0.5,60};
    check(a.configure(s,0,7000000000LL)&&a.set_running(true),"auto start");
    check(a.accept(measurement(a,1,100,16))==c::Publish::Accepted&&!a.snapshot(100).display_avg.valid,"no baseline");
    check(a.accept(measurement(a,3,200,16,true))==c::Publish::Accepted&&a.snapshot(200).background_ready&&std::abs(a.snapshot(200).display_avg.db)<1e-8,"auto learn");
    check(a.accept(measurement(a,5,300,32))==c::Publish::Accepted&&std::abs(a.snapshot(300).display_avg.db-6.020599913279624)<1e-8,"no hidden learn");
    check(a.accept(measurement(a,7,400,0))==c::Publish::Accepted&&a.snapshot(400).display_avg.valid&&std::isinf(a.snapshot(400).display_avg.db),"auto zero");
    check(a.configure(settings(1,c::Mode::Guard),0,7000000000LL)&&a.begin_reference(),"guard learn");
    check(a.accept(measurement(a,1,500,16,true))==c::Publish::Accepted&&a.freeze_reference()&&a.snapshot(500).guard_frozen,"freeze immediate");
    check(a.accept(measurement(a,2,600,32,true))==c::Publish::Accepted&&a.snapshot(600).comparison.outside,"frozen compare");
    check(a.set_running(false)&&a.snapshot(600).guard_frozen,"stop preserves baseline");
    check(a.set_running(true)&&a.accept(measurement(a,1,700,32))==c::Publish::Accepted&&a.snapshot(700).comparison.outside,"restart same baseline");
    check(a.begin_reference()&&!a.snapshot(700).guard_frozen&&!a.snapshot(700).comparison.valid,"relearn invalidates old comparison immediately");
    check(a.configure(settings(1,c::Mode::Guard),0,7000000000LL)&&!a.snapshot(700).guard_frozen,"configure resets baseline");
}
int main(){channels();modes();std::cout<<"NEPTUN_A08_4_CHANNEL_HOST_PASS checks="<<checks<<" SYNTHETIC_ONLY\n";}

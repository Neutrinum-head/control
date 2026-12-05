// SPDX-License-Identifier: GPL-2.0-or-later
#include "profile_editor.hpp"
#include <cstdlib>
#include <iostream>
namespace p=neptun_indicator::profiles;
constexpr int64_t lo=0,hi=7000000000LL;
static unsigned checks=0;
static void check(bool ok,const char* name){++checks;if(!ok){std::cerr<<"FAIL "<<name<<" "<<checks<<"\n";std::exit(1);}}
static p::Entry entry(uint64_t id){
    p::Entry e{};e.name.assign("LAB");e.settings.profile_generation=5;e.settings.id=id;
    e.settings.range={6000000001LL,6000001002LL};e.settings.max_age_us=10000;e.enabled=true;return e;
}
int main(){
    p::Entry a[10]{},b[10]{};
    p::Profile active{};active.name.assign("PROFILE");active.generation=5;active.revision=9;
    active.entries=a;active.count=7;active.capacity=10;
    for(size_t i=0;i<7;++i)a[i]=entry(i+1);
    check(p::valid(active,lo,hi),"seven entries independent of visible rows");
    p::Editor e;
    check(e.begin(active,a,10,lo,hi)==p::Result::Invalid,"alias");
    check(e.begin(active,a+1,9,lo,hi)==p::Result::Invalid,"overlap");
    check(e.begin(active,b,6,lo,hi)==p::Result::Capacity,"capacity");
    check(e.begin(active,b,10,lo,hi)==p::Result::Ok,"begin");
    check(e.begin(active,b,10,lo,hi)==p::Result::Busy,"open");
    check(e.rename("NEW")==p::Result::Ok,"rename");
    check(e.rename("")==p::Result::Invalid,"empty name");
    check(e.rename("01234567890123456789012345678901")==p::Result::Invalid,"no name truncation");
    auto x=entry(1);x.settings.range={6000000003LL,6000002001LL};x.enabled=false;
    x.settings.audio=true;x.settings.mode=p::c::Mode::Auto;x.lna=40;x.vga=22;
    auto bad_gain=x;bad_gain.lna=3;check(e.replace(0,bad_gain)==p::Result::Invalid,"invalid LNA");
    bad_gain=x;bad_gain.vga=63;check(e.replace(0,bad_gain)==p::Result::Invalid,"invalid VGA");
    check(e.replace(0,x)==p::Result::Ok,"edit");
    check(e.replace(1,x)==p::Result::Invalid,"duplicate");
    auto y=entry(8);y.settings.range.stop=hi+1;
    check(e.append(y)==p::Result::Invalid,"outside range");
    y.settings.range.stop=6000001002LL;
    check(e.append(y)==p::Result::Ok,"append");
    check(e.remove(4)==p::Result::Ok,"remove");
    check(active.count==7&&active.name.text()=="PROFILE"&&a[0].enabled&&a[0].settings.range.start==6000000001LL,"draft isolated");
    check(e.commit(active,false)==p::Result::Running,"no commit running");
    ++active.revision;
    check(e.commit(active,true)==p::Result::Conflict&&active.name.text()=="PROFILE","stale revision");
    e.cancel();check(!e.draft()&&e.commit(active,true)==p::Result::NoDraft,"cancel");
    check(e.begin(active,b,10,lo,hi)==p::Result::Ok,"restart");
    check(e.rename("NEW")==p::Result::Ok&&e.replace(0,x)==p::Result::Ok&&e.append(y)==p::Result::Ok,"edit again");
    check(e.remove(4)==p::Result::Ok,"remove again");
    check(e.commit(active,true)==p::Result::Ok,"commit");
    check(active.revision==11&&active.name.text()=="NEW"&&active.count==7&&!e.draft(),"committed metadata");
    check(a[0].settings.range.start==6000000003LL&&a[0].settings.range.stop==6000002001LL&&
      a[0].settings.audio&&a[0].settings.mode==p::c::Mode::Auto&&!a[0].enabled,"exact settings retained");
    check(a[0].lna==40&&a[0].vga==22,"independent gain retained");
    check(a[4].settings.id==6&&a[6].settings.id==8,"ordering");
    active.revision=UINT64_MAX;
    check(e.begin(active,b,10,lo,hi)==p::Result::Ok&&e.commit(active,true)==p::Result::Exhausted,"revision exhaustion");
    e.cancel();
    std::cout<<"NEPTUN_A08_PROFILE_EDITOR_HOST_PASS checks="<<checks<<" ENTRY="<<sizeof(p::Entry)<<" EDITOR="<<sizeof(p::Editor)<<" NO_STORAGE_OR_HARDWARE\n";
}

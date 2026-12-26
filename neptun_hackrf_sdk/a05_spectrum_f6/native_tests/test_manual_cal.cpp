// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <cstring>
#include <cstdio>
#include "manual_cal.hpp"
#include "native_setup_cursor.hpp"
int main(){
    using neptun_a05::ManualCal;using C=neptun_a05::SetupCursor;
    assert(C::field_at(C::hit(150,112))==11);
    ManualCal c;char label[]=" -50dBFS";
    assert(!c.enabled()&&!c.peak_label(label,30)&&!c.edit(20,false));
    assert(c.edit(0,true)&&c.enabled()&&c.offset==0);
    assert(c.edit(32,false)&&c.offset==32);assert(c.edit(18,false)&&c.offset==50);
    assert(c.peak_label(label,30)&&!strcmp(label,"+000dBm~"));
    for(int off=-120;off<=120;++off){
        c.offset=int8_t(off);
        for(unsigned level=0;level<=81;++level){
            char buf[]=" -50dBFS"; bool ok=c.peak_label(buf,level);
            assert(ok==(level>0&&level<80));
            if(ok){char expected[16];std::snprintf(expected,sizeof expected,"%+04ddBm~",int(level)-80+off);assert(!strcmp(expected,buf));}
            else assert(!strcmp(buf," -50dBFS"));
        }
    }
    c.offset=119;assert(c.edit(32,false)&&c.offset==120&&!c.edit(32,false));
    for(unsigned i=0;i<8;++i)c.edit(-32,false);
    assert(c.offset==-120&&!c.edit(-32,false));
    assert(c.edit(0,true)&&!c.enabled()&&!c.edit(-32,false));
    assert(c.corrected(-30)==-30);
    std::puts("MANUAL CAL SESSION PASS: setup hit, bounds, 19762 raw/display cases, clipped values untouched");
}

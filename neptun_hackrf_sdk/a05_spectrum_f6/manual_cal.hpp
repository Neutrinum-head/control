// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
namespace neptun_a05 {
// Session display correction only. Neither the radio nor any recorded bin
// changes. Unknown/censored raw levels must never become numerical dBm.
struct ManualCal {
    static constexpr int off=127,limit=120;
    int8_t offset=off;
    constexpr bool enabled()const{return offset!=off;}
    bool edit(int delta,bool select){
        const int old=offset;
        if(select)offset=enabled()?off:0;
        else if(enabled()&&delta){
            if(delta>32)delta=32;else if(delta< -32)delta=-32;
            const int v=int(offset)+delta;
            offset=int8_t(v>limit?limit:v< -limit?-limit:v);
        }
        return old!=offset;
    }
    constexpr int corrected(int raw_dbfs)const{return raw_dbfs+(enabled()?offset:0);}
    // Existing peak label has 8 bytes (12..19) for level including units.
    // '+' / '-' and three digits are unambiguous, including positive dBm.
    bool peak_label(char* out,unsigned level)const{
        if(!enabled()||!level||level>=80)return false;
        const int dbm=corrected(int(level)-80);
        const unsigned mag=unsigned(dbm<0?-dbm:dbm);
        out[0]=dbm<0?'-':'+';
        out[1]=char('0'+mag/100);
        out[2]=char('0'+mag/10%10);
        out[3]=char('0'+mag%10);
        out[4]='d';out[5]='B';out[6]='m';out[7]='~';
        return true;
    }
};
}

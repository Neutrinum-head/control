// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
namespace neptun_indicator::pcm_schedule {
// One real audio window per active-channel round, fair among PCM requests.
// The RX scheduler still visits every enabled logical channel normally.
class Schedule {
    uint8_t cursor_{},cooldown_{};
public:
    void reset(unsigned next=0){cursor_=uint8_t(next);cooldown_=0;}
    template<class Eligible> bool select(unsigned current,unsigned count,Eligible eligible)const{
        if(cooldown_||!count||count>8||current>=count)return false;
        unsigned i=cursor_<count?cursor_:0;
        for(unsigned k=0;k<count;++k){
            if(eligible(i))return i==current;
            if(++i==count)i=0;
        }
        return false;
    }
    void retire(unsigned current,unsigned count,unsigned enabled,bool selected){
        if(selected&&count&&count<=8&&current<count){
            cursor_=uint8_t(current+1==count?0:current+1);
            cooldown_=uint8_t(enabled&&enabled<=count?enabled-1:0);
        }else if(cooldown_)--cooldown_;
    }
};
}

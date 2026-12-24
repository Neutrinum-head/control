// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "gain_step.hpp"
namespace neptun_indicator::auto_range {
// Raw complex ADC peak power; upper/lower are relative to 32768 (C8).
// This is an autorange policy, not calibrated input power or RF protection.
struct State {
    uint8_t step{},weak{};
    bool automatic{};
    void mode(bool on){automatic=on;step=weak=0;}
    void reset_run(){weak=0;}
#if defined(__ARM_ARCH_6M__)
    __attribute__((noipa))
#endif
    bool observe(unsigned lna,unsigned vga,bool valid,bool fresh,unsigned rails,uint32_t peak){
        if(!automatic)return false;
        const auto old=step;
        if(rails||(valid&&peak>=8192)){
            weak=0;step=gain_step::adjust(lna,vga,step,true);
        }else if(valid&&fresh&&peak<=128){
            if(++weak>=4){weak=0;step=gain_step::adjust(lna,vga,step,false);}
        }else weak=0;
        return old!=step;
    }
};
}

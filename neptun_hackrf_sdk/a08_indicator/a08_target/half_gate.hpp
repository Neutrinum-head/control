// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Included in the native INDICATOR namespace only. Unsigned subtraction handles
// both timers wrapping. At 1 kHz, >=2 OS ticks prove >=1 real ms regardless
// of the tick phase and avoid any spurious fine-counter rollover on idle.
template<class F,class T,class L>
inline bool half_gate(uint32_t now,uint32_t tuned,uint32_t fine,bool full,F counter,T ticks,L rit_reload){
    if(uint32_t(now-tuned)>=2u)return true;
    // Mayhem's clock_config sets RIT reload = PCLK/1000 - 1; the HAL uses
    // TIMER3 (same source, prescaler 0). ceil((reload+1)/2), no new ABI import.
    const uint32_t reload=rit_reload();
    if(!reload)return false;
    if(reload==UINT32_MAX)return false;
    const uint32_t need=full?reload+1u:(reload>>1)+1u;
    while(uint32_t(counter()-fine)<need){
        // A nonrunning fine counter is a fault, not an acceptable zero delay.
        // If preempted during the condition, resample before declaring failure.
        if(uint32_t(ticks()-now)>=2u)return uint32_t(counter()-fine)>=need;
    }
    return true;
}

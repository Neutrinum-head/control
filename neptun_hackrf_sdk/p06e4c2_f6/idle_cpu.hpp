#pragma once
#include <cstdint>
namespace neptun_idle {
// Call only under the scheduler lock. The expected static TCB is trusted;
// candidate scheduler pointers are compared, never dereferenced directly.
template<class T> bool sample(const T* expected,const T* current,const T* tail,
                             uint32_t prio,uint32_t running,uint32_t ready,uint32_t& ticks){
    if(!expected||!current||!tail)return false;
    const bool c=current==expected, q=tail==expected;
    if(c==q)return false;
    if(expected->p_prio!=prio||expected->p_state!=(c?running:ready))return false;
    ticks=expected->p_time;
    return true;
}
struct CpuMeter {
    uint32_t last_time{0},last_idle{0};
    bool initialized{false};
    bool sample(uint32_t now,uint32_t idle,uint32_t& cpu){
        if(!initialized){initialized=true;last_time=now;last_idle=idle;cpu=0;return true;}
        const uint32_t elapsed=now-last_time, idle_elapsed=idle-last_idle;
        // Reject zero duration, inconsistent deltas, and intervals too long
        // for the bounded 32-bit calculation. Rebase after a bad interval.
        if(elapsed==0)return false;
        last_time=now;last_idle=idle;
        if(elapsed>UINT32_MAX/100u||idle_elapsed>elapsed)return false;
        cpu=((elapsed-idle_elapsed)*100u)/elapsed;
        return true;
    }
};
}

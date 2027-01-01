// SPDX-License-Identifier: GPL-2.0-or-later
// Bounded exact-frequency statistics; no approximate rank and no on-card writes.
#pragma once
#include <cstdint>
#include <cstring>
#if defined(LPC43XX_M0) || defined(HP03_M0_NAMESPACE_TEST)
namespace ui::external_app::neptun_ui_lab::neptun::analysis {
#else
namespace neptun::analysis {
#endif
static constexpr int32_t saturated_delta(int32_t level,int32_t bg){
    if(bg>0&&level<INT32_MIN+bg)return INT32_MIN;
    if(bg<0&&level>INT32_MAX+bg)return INT32_MAX;
    return level-bg;
}
struct Stats {uint32_t khz, count, frame, first, last; int32_t peak, delta;};
class Cache {
public:
    static constexpr unsigned capacity=96;
    void reset(){used_=0;overflow_=false;order_ok_=true;}
    Stats* find(uint32_t k){return const_cast<Stats*>(static_cast<const Cache&>(*this).find(k));}
    __attribute__((noinline)) const Stats* find(uint32_t k)const{for(unsigned i=0;i<used_;++i)if(rows_[i].khz==k)return &rows_[i];return nullptr;}
    Stats* seed(uint32_t k){if(auto* s=find(k))return s;if(used_==capacity){overflow_=true;return nullptr;}auto& s=rows_[used_++];s.khz=k;s.count=0;s.frame=0;s.first=s.last=0;s.peak=s.delta=INT32_MIN;return &s;}
    void add(uint32_t k,uint32_t frame,uint32_t ms,int32_t level,int32_t bg){auto* s=seed(k);if(!s)return;
        if(!s->count){s->first=s->last=ms;s->count=1;}
        else{if(frame<s->frame)order_ok_=false;if(frame!=s->frame&&s->count!=UINT32_MAX)++s->count;if(ms<s->first)s->first=ms;if(ms>s->last)s->last=ms;}
        s->frame=frame;if(level>s->peak)s->peak=level;const int32_t delta=saturated_delta(level,bg);if(delta>s->delta)s->delta=delta;
    }
    unsigned rank(const Stats& s)const{if(overflow_||!order_ok_||!s.count)return 0;unsigned r=1;for(unsigned i=0;i<used_;++i)if(rows_[i].count>s.count)++r;return r;}
    bool counts_valid()const{return order_ok_;}
private:
    unsigned used_=0;bool overflow_=false,order_ok_=true;
    Stats rows_[capacity];
};
}

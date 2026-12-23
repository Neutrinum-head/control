// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
namespace neptun_indicator::visit_average {
// Exact rolling mean of valid, equal-geometry finite observations.
// No interpolation across gaps. The caller resets on context/gain change.
struct Result {uint64_t power{};uint32_t count{};};
class Average {
    uint64_t powers_[8]{},times_[8]{},total_{};
    uint32_t count_{};
    uint8_t head_{},used_{},depth_{};
public:
    void reset(){total_=0;count_=0;head_=used_=depth_=0;}
    bool push(uint64_t power,uint32_t count,unsigned depth,uint64_t now,uint64_t max_age,Result& out){
        if(!count||count>2048||power>uint64_t(count)*(1u<<31)||
           (depth!=1&&depth!=2&&depth!=4&&depth!=8)||!max_age){reset();return false;}
        if(used_&&(count_!=count||depth_!=depth||
           now<times_[(head_+7u)&7u]))reset();
        // Evict expired observations before adding the current one.
        while(used_){
            const unsigned oldest=(head_+8u-used_)&7u;
            if(now-times_[oldest]<=max_age)break;
            total_-=powers_[oldest];--used_;
        }
        if(used_==depth){
            total_-=powers_[(head_+8u-used_)&7u];--used_;
        }
        powers_[head_]=power;times_[head_]=now;
        head_=uint8_t((head_+1u)&7u);++used_;total_+=power;
        count_=count;depth_=uint8_t(depth);
        out={total_,count*used_};return true;
    }
};
static_assert(sizeof(Average)<=152,"bounded channel AVG history");
}

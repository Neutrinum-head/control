#pragma once
#include "iq_energy.hpp"
#include <cstdint>
#include <cstddef>

namespace neptun { namespace bt {
// Experimental aggregate detector. Input: channel-filtered, centered LE 1M
// baseband, 4 MS/s, signed IQ8. Public advertising sync only, not a decoder.
// No device identifiers, payloads or individual-device history.
struct SyncLevel {
    uint32_t sum;
    uint16_t count;
};
class BleSync {
    static constexpr unsigned window=160;
    static constexpr uint64_t mask=(UINT64_C(1)<<40)-1;
    static constexpr uint64_t pattern=(UINT64_C(0x8E89BED6)<<8)|0xAA;
    uint64_t bits_[4]{},good_[4]{};
    uint16_t energy_[window]{};
    uint32_t sum_=0, floor_=0, prev_power_=0;
    unsigned pos_=0, fill_=0, rails_=0, phase_=0, hold_=0;
    IQ8 prev_{0,0};
    bool prev_ok_=false,prev_rail_=false;
public:
    bool configure(uint32_t sample_rate,uint32_t power_floor) noexcept {
        floor_=(sample_rate==4000000u && power_floor>0 && power_floor<=32768u)
            ?power_floor:0;
        gap();
        return floor_!=0;
    }
    void gap() noexcept {
        for(unsigned k=0;k<4;++k){bits_[k]=0;good_[k]=0;}
        sum_=0;pos_=0;fill_=0;rails_=0;phase_=0;hold_=0;
        prev_ok_=false;prev_rail_=false;prev_power_=0;
    }
    bool push(IQ8 x,SyncLevel& out) noexcept {
        const int32_t i=x.i,q=x.q;
        return push_power(x,static_cast<uint32_t>(i*i+q*q),out);
    }
    // Caller supplies the power of this exact IQ sample, computed once upstream.
    bool push_power(IQ8 x,uint32_t p,SyncLevel& out) noexcept {
        out={0,0};
        if(!floor_)return false;
        const int32_t i=x.i,q=x.q;
        const bool rail=i==-128||i==127||q==-128||q==127;
        if(fill_==window){
            const uint16_t old=energy_[pos_];
            if(old&0x8000u)--rails_;
            else sum_-=old;
        }else ++fill_;
        energy_[pos_]=rail?0x8000u:static_cast<uint16_t>(p);
        if(rail)++rails_;else sum_+=p;
        if(++pos_==window)pos_=0;
        const int32_t cross=int32_t(prev_.i)*q-int32_t(prev_.q)*i;
        const bool good=prev_ok_&&!prev_rail_&&!rail&&
            p>=floor_&&prev_power_>=floor_&&cross!=0;
        const unsigned ph=phase_;
        phase_=(phase_+1u)&3u;
        bits_[ph]=(bits_[ph]>>1)|(uint64_t(cross>0)<<39);
        good_[ph]=(good_[ph]>>1)|(uint64_t(good)<<39);
        prev_=x;prev_ok_=true;prev_power_=p;prev_rail_=rail;
        if(hold_){--hold_;return false;}
        if(fill_!=window||rails_||good_[ph]!=mask||bits_[ph]!=pattern)return false;
        out={sum_,window};
        // Coalesce adjacent timing-phase detections of this same sync.
        hold_=window-1u;
        return true;
    }
};
struct LevelSummary {
    uint64_t sum;
    uint32_t observations;
    uint32_t peak_sync_sum;
    bool valid;
};
class SelectiveLevel {
    uint64_t sum_=0;
    uint32_t count_=0,peak_=0;
    bool valid_=true;
public:
    void reset() noexcept {sum_=0;count_=0;peak_=0;valid_=true;}
    void invalidate() noexcept {valid_=false;}
    bool add(const SyncLevel& e) noexcept {
        if(!valid_||e.count!=160||e.sum>160u*32768u||count_==UINT32_MAX){
            valid_=false;return false;
        }
        sum_+=e.sum;++count_;
        if(e.sum>peak_)peak_=e.sum;
        return true;
    }
    LevelSummary take() noexcept {
        const LevelSummary out{sum_,count_,peak_,valid_&&count_!=0};
        reset();
        return out;
    }
};
}} // namespace neptun::bt

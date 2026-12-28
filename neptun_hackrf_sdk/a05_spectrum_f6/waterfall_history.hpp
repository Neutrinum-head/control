// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
namespace neptun_a05 {
// Display-only bounded queue of completed frames. LCD GRAM is the circular
// visual history; 4 bits per cell. Zero is missing, 1..15 span -80..0 dBFS.
// Overflow retains the newest 32 pending frames (same old storage bound).
// No interpolation, acquisition, FFT, timing, or file-format changes.
class WaterfallHistory {
public:
    static constexpr unsigned rows=32,width=neptun_khz::columns, stride=(width+1)/2;
    static constexpr unsigned row_height=2;
    WaterfallHistory(){} // Only valid rows are read; no need to initialize pixels.
    unsigned mode()const{return mode_;}
    bool classic()const{return classic_;}
    void toggle_palette(){classic_=!classic_;}
    void painted(){if(count_)--count_;}
    void discard(){count_=0;}
    void next_view(){mode_=mode_==2?0:mode_+1;}
    void new_epoch(){generation_=0;head_=count_=0;}
    void clear(){new_epoch();}
    __attribute__((noipa)) bool push(const neptun_khz::Column* c,uint32_t generation,uint32_t ticks=0,uint32_t* timestamps=nullptr){
        // Callers provide a completed graph. Never fabricate a row from file,
        // incomplete/stale generations, or a mere repaint.
        if(!generation||generation_==generation)return false;
        uint8_t* dst=pending_[head_];
        for(unsigned x=0;x<width;++x){
            const auto& p=c[x];
            const unsigned v=p.valid&&p.generation==generation&&p.level<=80?1u+unsigned(p.level)*14u/80u:0u;
            if(x&1u)dst[x/2]|=uint8_t(v<<4);else dst[x/2]=uint8_t(v);
        }
        if(timestamps)timestamps[head_]=ticks;generation_=generation;head_=(head_+1u)&(rows-1u);if(count_<rows)++count_;return true;
    }
    uint32_t ticks(const uint32_t* timestamps)const{return timestamps[(head_-count_)&(rows-1u)];}
    const uint8_t* line()const{return count_?pending_[(head_-count_)&(rows-1u)]:nullptr;}
    static unsigned sample(const uint8_t* p,unsigned x){return p?(p[x/2]>>((x&1u)*4u))&15u:0u;}
private:
    uint32_t generation_{0};
    uint8_t mode_{0},head_{0},count_{0};bool classic_{true};
    uint8_t pending_[rows][stride];
};
}

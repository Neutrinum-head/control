// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
namespace neptun_a05 {
// Display-only history: 16 completed pre-projected plot frames; 4 bits per
// cell. Code zero is missing data; codes 1..15 span existing -80..0 dBFS.
// No interpolation, acquisition, FFT, timing, or file-format changes.
class WaterfallHistory {
public:
    static constexpr unsigned rows=16, width=neptun_khz::columns, stride=(width+1)/2;
    static constexpr unsigned row_height=2, legend_height=16, panel_height=rows*row_height+legend_height+1;
    bool enabled()const{return enabled_;}
    bool dirty()const{return dirty_;}
    void painted(){dirty_=false;}
    void toggle(){enabled_=!enabled_;clear();}
    void clear(){head_=count_=0;generation_=0;dirty_=true;}
    __attribute__((noipa)) bool push(const neptun_khz::Column* c,uint32_t generation){
        // Callers provide a completed graph. Never fabricate a row from file,
        // incomplete/stale generations, or a mere repaint.
        if(!enabled_||!generation||generation_==generation)return false;
        uint8_t* dst=history_[head_];
        for(unsigned x=0;x<width;++x){
            const auto& p=c[x];
            const unsigned v=p.valid&&p.generation==generation&&p.level<=80?1u+unsigned(p.level)*14u/80u:0u;
            if(x&1u)dst[x/2]|=uint8_t(v<<4);else dst[x/2]=uint8_t(v);
        }
        generation_=generation;head_=(head_+1u)&(rows-1u);if(count_<rows)++count_;
        dirty_=true;return true;
    }
    const uint8_t* line(unsigned age)const{return age<count_?history_[(head_-1u-age)&(rows-1u)]:nullptr;}
    static unsigned sample(const uint8_t* p,unsigned x){return p?(p[x/2]>>((x&1u)*4u))&15u:0u;}
private:
    uint8_t history_[rows][stride];
    uint32_t generation_{0};
    uint8_t head_{0},count_{0};
    bool enabled_{false},dirty_{false};
};
}

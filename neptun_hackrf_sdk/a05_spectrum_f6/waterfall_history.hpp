// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
namespace neptun_a05 {
// Display-only history: 32 completed pre-projected plot frames; 4 bits per
// cell. Code zero is missing data; codes 1..15 span existing -80..0 dBFS.
// No interpolation, acquisition, FFT, timing, or file-format changes.
class WaterfallHistory {
public:
    static constexpr unsigned rows=32,combined_rows=16, width=neptun_khz::columns, stride=(width+1)/2;
    static constexpr unsigned row_height=2, legend_height=16, panel_height=combined_rows*row_height+legend_height+1;
    WaterfallHistory(){} // Only valid rows are read; no need to initialize pixels.
    unsigned mode()const{return mode_;}
    bool dirty()const{return dirty_;}
    bool classic()const{return classic_;}
    void repaint(){dirty_=true;}
    void toggle_palette(){classic_=!classic_;repaint();}
    void painted(){dirty_=false;}
    void next_view(){mode_=mode_==2?0:mode_+1;dirty_=true;}
    void new_epoch(){generation_=0;}
    void clear(){head_=count_=0;generation_=0;dirty_=true;}
    __attribute__((noipa)) bool push(const neptun_khz::Column* c,uint32_t generation){
        // Callers provide a completed graph. Never fabricate a row from file,
        // incomplete/stale generations, or a mere repaint.
        if(!generation||generation_==generation)return false;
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
    uint32_t generation_{0};
    uint8_t head_{0},count_{0};
    uint8_t mode_{0};bool dirty_{false},classic_{true};
    uint8_t history_[rows][stride];
};
}

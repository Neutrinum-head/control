// SPDX-License-Identifier: GPL-2.0-or-later
// Exact bounded-memory ranking. Each pass retains the smallest K keys above a
// monotone watermark. Eviction only removes keys above the final watermark.
#pragma once
#include <cstdint>
#if defined(LPC43XX_M0) || defined(HP03_M0_NAMESPACE_TEST)
namespace ui::external_app::neptun_ui_lab::neptun::ranking {
#else
namespace neptun::ranking {
#endif
struct Result {uint64_t hits,observations;uint32_t khz,sessions;int32_t peak;};
class Ranker {
public:
    static constexpr unsigned capacity=48, top=10;
    void reset(){used_=largest_=0;more_=false;started_=false;watermark_=0;distinct_=0;pass_=1;for(unsigned m=0;m<4;++m)length_[m]=0;}
    unsigned pass()const{return pass_;}uint32_t distinct()const{return distinct_;}
    unsigned size(unsigned m)const{return length_[m];}
    const Result& row(unsigned m,unsigned i)const{return best_[m][i];}
    void add(uint32_t khz,uint32_t frame,int32_t level){
        if(started_&&khz<=watermark_)return;
        unsigned i=0;for(;i<used_;++i)if(rows_[i].r.khz==khz)break;
        if(i==used_){
            if(used_<capacity){++used_;if(i==0||khz>rows_[largest_].r.khz)largest_=i;}
            else{more_=true;i=largest_;if(khz>rows_[i].r.khz)return;}
            auto& v=rows_[i];v.r.hits=v.r.observations=0;v.r.khz=khz;v.r.sessions=0;v.r.peak=INT32_MIN;v.pending=v.events=0;v.order_bad=false;
            if(used_==capacity&&i==largest_)largest_=largest();
        }
        auto& v=rows_[i];
        ++v.events;
        if(!v.pending){v.pending=1;v.pending_peak=level;}
        else{if(frame<v.frame)v.order_bad=true;if(frame!=v.frame)++v.pending;if(level>v.pending_peak)v.pending_peak=level;}
        v.frame=frame;
    }
    // Commit only after full source validation and successful close.
    bool commit(){for(unsigned i=0;i<used_;++i)if(rows_[i].order_bad)return false;
        for(unsigned i=0;i<used_;++i){auto& v=rows_[i];if(v.pending){if(v.r.hits>UINT64_MAX-v.pending||v.r.observations>UINT64_MAX-v.events||v.r.sessions==UINT32_MAX)return false;v.r.hits+=v.pending;v.r.observations+=v.events;v.events=0;++v.r.sessions;if(v.pending_peak>v.r.peak)v.r.peak=v.pending_peak;v.pending=0;}}
        return true;}
    void discard(){for(unsigned i=0;i<used_;++i){rows_[i].pending=rows_[i].events=0;rows_[i].order_bad=false;}}
    // true = another full pass required. Rankings may only be published when
    // the scanner completes all passes, never after STOP or I/O failure.
    bool finish_pass(){
        for(unsigned i=0;i<used_;++i)if(rows_[i].r.sessions){++distinct_;for(unsigned m=0;m<4;++m)insert(m,rows_[i].r);}
        if(!more_||!used_)return false;
        watermark_=rows_[largest_].r.khz;started_=true;used_=largest_=0;more_=false;++pass_;return true;
    }
private:
    struct Slot {Result r;uint32_t pending,frame,events;int32_t pending_peak;bool order_bad;};
    unsigned largest()const{unsigned j=0;for(unsigned i=1;i<used_;++i)if(rows_[i].r.khz>rows_[j].r.khz)j=i;return j;}
    static bool better(unsigned m,const Result& a,const Result& b){
        if(m==0&&a.peak!=b.peak)return a.peak>b.peak;
        if(m==1&&a.hits!=b.hits)return a.hits>b.hits;
        if(m==2&&a.sessions!=b.sessions)return a.sessions>b.sessions;
        if(m==3&&a.observations!=b.observations)return a.observations>b.observations;
        return a.khz<b.khz;
    }
    void insert(unsigned m,const Result& r){auto& n=length_[m];auto* b=best_[m];unsigned i=0;while(i<n&&!better(m,r,b[i]))++i;if(i==top)return;if(n<top)++n;for(unsigned j=n-1;j>i;--j)b[j]=b[j-1];b[i]=r;}
    unsigned length_[4];unsigned used_=0,largest_=0,pass_=1;uint32_t watermark_=0,distinct_=0;bool more_=false,started_=false;
    Slot rows_[capacity];Result best_[4][top];
};
}

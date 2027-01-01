// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "hlog_cursor.hpp"
#include "neptun_ui_common.hpp"
#include "hlog_time_key.hpp"
#include <cstring>
namespace ui::external_app::neptun_ui_lab {
namespace hm=hunter_pro::p03;
// Compact date arithmetic; NHJ v3 stores civil RTC, not UTC, and not STOP RTC.
struct HlogStamp {uint32_t date=0,time=0;};
inline bool stamp_valid(HlogStamp s){return hm::ArchivePrefix::clock_valid(s.date,s.time);}
#if defined(LPC43XX_M0) || defined(HP03_M0_NAMESPACE_TEST)
namespace ck=neptun::civil_clock;
#else
namespace ck=::neptun::civil_clock;
#endif
inline uint32_t rtc_key(HlogStamp s){return stamp_valid(s)?ck::encode_valid(s.date,s.time):0;}
inline uint32_t validated_origin_key(const hm::ArchiveFrame& f){
    if(!f.word(0)||!f.word(2))return 0;
    const auto before=ck::encode_valid(f.word(0),f.word(1));
    const auto after=ck::encode_valid(f.word(2),f.word(3));
    return after>=before&&after-before<=1?before:0;
}
inline HlogStamp key_stamp(uint32_t k){const auto s=ck::decode(k);return {s.date,s.time};}
inline HlogStamp stamp_add(HlogStamp s,uint32_t seconds){return key_stamp(ck::add(rtc_key(s),seconds));}
struct HlogPreview {
    HlogStamp start{},end{};uint32_t observations=0,duration=0;
    bool valid=false; // endpoint records only: full CRC/sequence checked by open().
    template<class Source> bool read(Source& s){
        *this={};hm::ArchiveFrame h{},c{},f{};const uint32_t n=s.frames();
        if(n<4||!s.read_at(0,h)||!h.valid(hm::ArchiveFrame::header,0)||h.word(0)!=fac::version||
           !s.read_at(1,c)||!c.valid(hm::ArchiveFrame::context,1)||
           !s.read_at(n-1,f)||!f.valid(hm::ArchiveFrame::footer,n-1)||(n==4?(f.word(0)||!f.word(5)):f.word(0)>n-5)||f.word(6)||f.word(7)||f.word(8)||c.word(2)>1)return false;
        if(n==4){
            hm::ArchiveReader check;
            hm::ArchiveFrame ranges{};
            hunter_pro::p02::Observation obs{};uint32_t merge=0;bool is_obs=false;
            if(!s.read_at(2,ranges)||!check.consume(h,obs,merge,is_obs)||
               !check.consume(c,obs,merge,is_obs)||!check.consume(ranges,obs,merge,is_obs)||
               !check.consume(f,obs,merge,is_obs)||!check.complete())return false;
        }
        start={c.word(0),c.word(1)};if(c.word(2)?!stamp_valid(start):(start.date||start.time))return false;
        observations=f.word(0);duration=f.word(1);end=key_stamp(ck::add(start.date?ck::encode_valid(start.date,start.time):0,duration/1000));valid=true;return true;
    }
};
// Render-only helpers. All output buffers have explicit width and a terminator.
inline __attribute__((always_inline)) void hlog_digits(char* p,unsigned n,uint32_t v){
#if defined(LPC43XX_M0) || defined(HP03_M0_NAMESPACE_TEST)
    neptun::ui_common::fixed_digits(p,n,v);
#else
    ::neptun::ui_common::fixed_digits(p,n,v);
#endif
}
inline void hlog_unsigned(char* p,unsigned n,uint32_t v){for(unsigned i=0;i<n;++i)p[i]=' ';unsigned i=n;do{if(!i){std::memset(p,'#',n);return;}p[--i]=char('0'+v%10);v/=10;}while(v);}
inline void hlog_time(char (&p)[10],uint32_t ms){
    // 9 columns: seconds.milliseconds; for >99999s show hours/minutes explicitly.
    if(ms/1000<=99999){hlog_unsigned(p,5,ms/1000);p[5]='.';hlog_digits(p+6,3,ms%1000);}
    else{hlog_digits(p,4,ms/3600000);p[4]='h';hlog_digits(p+5,2,ms/60000%60);p[7]='m';p[8]=' ';}p[9]=0;
}
inline void hlog_freq(char (&p)[9],uint32_t khz){hlog_unsigned(p,4,khz/1000);p[4]='.';hlog_digits(p+5,3,khz%1000);p[8]=0;}
inline void hlog_db(char (&p)[7],int32_t db10){
    const uint32_t a=db10<0?0u-uint32_t(db10):uint32_t(db10);hlog_unsigned(p,4,a/10);
    unsigned i=0;while(i<3&&p[i]==' ')++i;if(i)p[i-1]=db10<0?'-':'+';else p[0]='#';p[4]='.';p[5]=char('0'+a%10);p[6]=0;
}
inline void hlog_stamp(char (&p)[18],HlogStamp s){
    std::memcpy(p,"--.--.-- --:--:--",18);if(!stamp_valid(s))return;
    hlog_digits(p,2,s.date%100);hlog_digits(p+3,2,s.date/100%100);hlog_digits(p+6,2,s.date/10000%100);
    hlog_digits(p+9,2,s.time/10000);hlog_digits(p+12,2,s.time/100%100);hlog_digits(p+15,2,s.time%100);
}
// Cursor and a bounded observation-only viewport. No disk I/O in paint.
template<class Source> class HlogViewport {
public:
    static constexpr unsigned capacity=11;
    bool open(Source& s,uint32_t target=0,hm::AnalysisCache* cache=nullptr,fac::Filter filter=fac::Filter::all){count_=0;first_=1;if(!cursor_.open(s,target,cache,filter))return false;
        if(target){const uint32_t total=cursor_.info().observations,max_first=total>capacity?total-capacity+1:1;first_=target>max_first?max_first:target;}return fill(s);}
    bool move(Source& s,int32_t delta){
        if(!cursor_.valid())return false;
        // A coalesced encoder event may contain many detents. Bound one event.
        if(delta>32)delta=32;
        if(delta< -32)delta=-32;
        while(delta){
            const bool forward=delta>0;const uint32_t n=cursor_.row().ordinal;
            if(!n||(forward?n==cursor_.info().observations:n==1))break;
            const uint32_t next=forward?n+1:n-1;
            if(next>=first_&&next-first_<count_){
                if(!cursor_.select_cached(s,rows_[next-first_])){count_=0;return false;}
            }else{
                if(!cursor_.move(s,forward)){count_=0;return false;}
                if(forward){for(unsigned i=1;i<count_;++i)rows_[i-1]=rows_[i];++first_;rows_[count_-1]=cursor_.row();}
                else{for(unsigned i=count_-1;i>0;--i)rows_[i]=rows_[i-1];--first_;rows_[0]=cursor_.row();}
            }
            delta+=forward?-1:1;
        }
        return true;
    }
    bool jump_edge(Source& s,bool last){
        if(!cursor_.jump_edge(s,last)){count_=0;return false;}
        const uint32_t total=cursor_.info().observations;
        first_=last&&total>capacity?total-capacity+1:1;
        return fill(s);
    }
    bool valid()const{return cursor_.valid();}unsigned count()const{return count_;}uint32_t first()const{return first_;}
    const hm::HlogCursorRow& row(unsigned i)const{return rows_[i];}
    const hm::HlogCursorRow& selected()const{return cursor_.row();}
    const hm::HlogCursorInfo& info()const{return cursor_.info();}
private:
    bool fill(Source& s){count_=0;if(!cursor_.row().ordinal)return true;
        auto scan=cursor_;while(scan.row().ordinal>first_)if(!scan.move(s,false))return false;
        for(;;){rows_[count_++]=scan.row();if(count_==capacity||scan.row().ordinal==scan.info().observations)return true;if(!scan.move(s,true)){count_=0;return false;}}
    }
    hm::HlogCursor<Source> cursor_{};hm::HlogCursorRow rows_[capacity]{};uint32_t first_=1;unsigned count_=0;
};
}

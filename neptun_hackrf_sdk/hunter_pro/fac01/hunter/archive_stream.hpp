// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "event.hpp"
#include "timeline.hpp"
#include "archive_reducer.hpp"
#include "log_batch.hpp"
#if defined(LPC43XX_M0) || defined(HP03_M0_NAMESPACE_TEST)
namespace ui::external_app::neptun_ui_lab::hunter_pro::p03 {
#else
namespace hunter_pro::p03 {
#endif
// Experimental independent observation journal, not an old CSV replacement
// until its owner and target resource/lifecycle tests qualify it.
// Every frame has explicit type, sequence, 9 payload words and CRC32.
// Only the final, validated footer proves a closed acquisition session.
struct alignas(4) ArchiveFrame {
    static constexpr uint32_t magic=0x39484e00u;
    static constexpr unsigned size=48;
    enum Kind:uint32_t {header=1,observation=2,footer=3,context=4,ranges=5,ignores=6,origin=7,live_settings=8};
    // seal() and read_at() fill all bytes. Explicit {} still zero-initializes a frame.
    uint8_t bytes[size];
    void seal(Kind kind,uint32_t sequence,const uint32_t (&payload)[9]) {
        ArchiveEntry::put(bytes,magic|uint32_t(kind));
        ArchiveEntry::put(bytes+4,sequence);
        for(unsigned i=0;i<9;++i)ArchiveEntry::put(bytes+8+i*4,payload[i]);
        ArchiveEntry::put(bytes+44,ArchiveEntry::crc(bytes,44));
    }
    // The source is an owned frame, never an arbitrary SD buffer.
    uint32_t raw(unsigned index)const{
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
        uint32_t value;
        __builtin_memcpy(&value,__builtin_assume_aligned(bytes+4*index,4),sizeof value);
        return value;
#else
        return ArchiveEntry::get(bytes+4*index);
#endif
    }
    bool valid(Kind kind,uint32_t seq)const {
        return raw(0)==(magic|uint32_t(kind))&&raw(1)==seq&&raw(11)==ArchiveEntry::crc(bytes,44);
    }
    uint32_t word(unsigned i)const{return raw(i+2);}
    bool make_observation(uint32_t seq,const p02::Observation& e,uint32_t merge){
        if(e.reserved>2||!valid_observation(e)||!CompactSessionRecord::fits(e)||merge>10000u)return false;
        const uint32_t words[9]={e.khz,e.session_ms,e.width_khz,e.epoch,e.frame,uint32_t(e.db10),uint32_t(e.bg10),uint32_t(e.bin)|(uint32_t(e.reserved)<<16),merge};
        seal(observation,seq,words);return true;
    }
    bool read_observation(uint32_t seq,p02::Observation& e,uint32_t& merge)const{
        if(!valid(observation,seq))return false;
        p02::Observation t{};t.khz=word(0);t.session_ms=word(1);t.width_khz=word(2);t.epoch=word(3);t.frame=word(4);
        t.db10=ArchiveEntry::signed32(word(5));t.bg10=ArchiveEntry::signed32(word(6));const auto bin=word(7);t.bin=uint16_t(bin);t.reserved=uint16_t(bin>>16);const auto m=word(8);
        if(t.reserved>2||!valid_observation(t)||!CompactSessionRecord::fits(t)||m>10000u)return false;
        e=t;merge=m;return true;
    }
};
static_assert(alignof(ArchiveFrame)==4 && sizeof(ArchiveFrame)==48,"wire frame size");
// V2 prefix is committed before acquisition as one transaction.
// RTC describes file creation, not the absolute time of the first measurement.
struct ArchivePrefix {
    static constexpr unsigned max_frames=3+(IgnoreList::capacity+3)/4;
    ArchiveFrame frames[max_frames]{};
    unsigned count=0;
    static bool clock_valid(uint32_t date,uint32_t time){
        const unsigned y=date/10000u,m=date/100u%100u,d=date%100u;
        if(y<2020||y>2099||m<1||m>12||d<1||time/10000u>=24||time/100u%100u>=60||time%100u>=60)return false;
        const unsigned days=m==2?28u+(y%4u==0):((m==4||m==6||m==9||m==11)?30u:31u);
        return d<=days;
    }
    bool build(const Settings& s,uint32_t date,uint32_t time,const IgnoreList& ig,uint32_t mask,const ManualFilters& mf,neptun_notification::Mode sound,uint32_t version=fac::version){
        count=0;
        if(version!=fac::version)return false;
        if(!s.valid()||!ig.valid()||(mask&~filter_all)||!mf.valid()||!neptun_notification::valid(sound))return false;
        const bool rtc=clock_valid(date,time);if(!rtc)date=time=0;
        const uint32_t h[9]={version,s.start,s.end,s.step,s.merge,s.threshold,s.lna,s.vga,(s.amp&1u)|(s.att<<1)|(s.baseline<<8)};
        frames[0].seal(ArchiveFrame::header,0,h);
        const uint32_t info[9]={date,time,uint32_t(rtc),mask,uint32_t(sound),mf.enabled,ig.count,0,0};
        frames[1].seal(ArchiveFrame::context,1,info);
        const uint32_t ranges[9]={mf.user[0].lo,mf.user[0].hi,mf.user[1].lo,mf.user[1].hi,mf.user[2].lo,mf.user[2].hi,0,0,0};
        frames[2].seal(ArchiveFrame::ranges,2,ranges);count=3;
        for(unsigned base=0;base<ig.count;base+=4){
            uint32_t words[9]{};words[0]=ig.count-base>4?4:ig.count-base;
            for(unsigned i=0;i<words[0];++i){words[1+2*i]=ig.rows[base+i].khz;words[2+2*i]=ig.rows[base+i].tolerance;}
            frames[count].seal(ArchiveFrame::ignores,count,words);++count;
        }
        return true;
    }
};
static_assert(sizeof(ArchivePrefix)<=2840,"stopped-side workspace budget");
// RTC civil time, 1-second resolution. Not a synchronized M4 clock.
struct ArchiveClock {
    uint32_t date=0,time=0;
    bool valid_or_unknown()const{return (!date&&!time)||ArchivePrefix::clock_valid(date,time);}
};
inline bool live_values_valid(uint32_t lna,uint32_t vga,uint32_t thr){
    return lna<=40u&&lna%8u==0&&vga<=62u&&vga%2u==0&&thr>=1u&&thr<=80u;
}

// Single owner, bounded batch, no calls into radio/DSP/UI. Caller may stage
// during reception but flush/finalize only at a proven quiescent boundary.
// A failed batch is immutable until the exact retry succeeds.
class ArchiveStream {
public:
    static constexpr unsigned capacity=10;
    enum class Phase:uint8_t {idle,header_pending,open,footer_pending,closed};
    bool begin(const Settings& s){
        if(phase_!=Phase::idle&&phase_!=Phase::closed)return false;
        if(!s.valid())return false;
        const uint32_t words[9]={1,s.start,s.end,s.step,s.merge,s.threshold,s.lna,s.vga,(s.amp&1u)|(s.att<<1)|(s.baseline<<8)};
        pending_[0].seal(ArchiveFrame::header,0,words);
        phase_=Phase::header_pending;used_=1;committed_=0;observed_=0;blocked_=false;version_=1;anchored_=false;return true;
    }
    template<class Sink> bool begin_prefix(const ArchivePrefix& prefix,Sink& sink){
        if((phase_!=Phase::idle&&phase_!=Phase::closed)||prefix.count<3||prefix.count>ArchivePrefix::max_frames)return false;
        if(!prefix.frames[0].valid(ArchiveFrame::header,0))return false;
        const auto version=prefix.frames[0].word(0);if(version!=fac::version)return false;
        const auto rc=sink.append(reinterpret_cast<const char*>(prefix.frames),prefix.count*sizeof(ArchiveFrame),prefix.count);
        if(rc!=neptun_f89::BatchResult::committed)return false;
        fingerprint_=fac::fingerprint(fac::seed,reinterpret_cast<const uint8_t*>(prefix.frames),prefix.count*48);
        phase_=Phase::open;used_=0;committed_=prefix.count;observed_=0;blocked_=false;version_=uint8_t(version);anchored_=false;return true;
    }
    bool full()const{return used_==capacity;}
    bool pending()const{return used_!=0;}
    bool exhausted()const{return committed_+used_>=UINT32_MAX/ArchiveFrame::size-1u;}
    bool can_stage()const{return phase_==Phase::open&&!blocked_&&!full()&&!exhausted();}
    bool stage_origin(ArchiveClock before,ArchiveClock after){
        if(version_!=fac::version||anchored_||observed_||!can_stage()||!before.valid_or_unknown()||!after.valid_or_unknown())return false;
        const uint32_t words[9]={before.date,before.time,after.date,after.time,0,0,0,0,0};
        pending_[used_].seal(ArchiveFrame::origin,committed_+used_,words);++used_;anchored_=true;return true;
    }
    bool stage_live_settings(uint32_t sequence,uint32_t epoch,const Settings& s){
        if(version_!=fac::version||!anchored_||!can_stage()||!sequence||!live_values_valid(s.lna,s.vga,s.threshold))return false;
        const uint32_t words[9]={sequence,epoch,s.lna,s.vga,s.threshold,0,0,0,0};
        pending_[used_].seal(ArchiveFrame::live_settings,committed_+used_,words);++used_;return true;
    }
    bool stage(const p02::Observation& e,uint32_t merge){
        if(!can_stage()||(version_==fac::version&&!anchored_))return false;
        if(!pending_[used_].make_observation(committed_+used_,e,merge))return false;
        ++used_;++observed_;return true;
    }
    bool end(uint32_t duration,uint32_t fifo_lost,uint32_t store_lost,uint32_t detector_lost,uint32_t stop_code){
        if(phase_!=Phase::open||blocked_||used_||committed_==UINT32_MAX||(version_==fac::version&&!anchored_&&(!stop_code||observed_)))return false;
        const uint32_t words[9]={observed_,duration,fifo_lost,store_lost,detector_lost,stop_code,0,0,0};
        pending_[0].seal(ArchiveFrame::footer,committed_,words);used_=1;phase_=Phase::footer_pending;return true;
    }
    template<class Sink> bool flush(Sink& sink){
        if(!used_)return !blocked_;
        const auto rc=sink.append(reinterpret_cast<const char*>(pending_),used_*sizeof(ArchiveFrame),used_);
        if(rc!=neptun_f89::BatchResult::committed){blocked_=true;return false;}
        fingerprint_=fac::fingerprint(fingerprint_,reinterpret_cast<const uint8_t*>(pending_),used_*48);
        committed_+=used_;used_=0;blocked_=false;
        if(phase_==Phase::header_pending)phase_=Phase::open;
        else if(phase_==Phase::footer_pending)phase_=Phase::closed;
        return true;
    }
    Phase phase()const{return phase_;}
    bool blocked()const{return blocked_;}
    uint32_t observations()const{return observed_;}
    uint32_t fingerprint()const{return fingerprint_;}
    uint32_t committed_frames()const{return committed_;}
private:
    ArchiveFrame pending_[capacity]{};
    uint32_t fingerprint_=fac::seed,committed_=0,observed_=0;
    uint8_t used_=0,version_=0;Phase phase_=Phase::idle;bool blocked_=false,anchored_=false;
};
// Reader-side framing contract. The caller verifies exact EOF after closed.
// Valid partial prefix is not a complete session; losses in footer are explicit.
class ArchiveReader {
public:
    bool consume(const ArchiveFrame& f,p02::Observation& e,uint32_t& merge,bool& observation){
        observation=false;if(closed_||bad_||next_==UINT32_MAX)return fail();
        if(!next_){if(!f.valid(ArchiveFrame::header,0)||(f.word(0)!=fac::version))return fail();
            Settings s;s.start=f.word(1);s.end=f.word(2);s.step=f.word(3);s.merge=f.word(4);s.threshold=f.word(5);s.lna=f.word(6);s.vga=f.word(7);
            const auto flags=f.word(8);s.amp=flags&1;s.att=(flags>>1)&127;s.baseline=(flags>>8)&1;
            if((flags&~511u)||!s.valid())return fail();
        }else if(next_==1){
            if(!f.valid(ArchiveFrame::context,next_)||f.word(2)>1||(f.word(3)&~filter_all)||f.word(4)>2||(f.word(5)&~7u)||f.word(6)>IgnoreList::capacity||f.word(7)||f.word(8))return fail();
            date_=f.word(0);time_=f.word(1);
            if(f.word(2)?!ArchivePrefix::clock_valid(date_,time_):(date_||time_))return fail();
            range_mask_=f.word(5);ignore_remaining_=f.word(6);
        }else if(next_==2){
            if(!f.valid(ArchiveFrame::ranges,next_)||f.word(6)||f.word(7)||f.word(8))return fail();
            ManualFilters mf{};mf.enabled=range_mask_;
            for(unsigned i=0;i<3;++i)mf.user[i]={f.word(2*i),f.word(2*i+1)};
            if(!mf.valid())return fail();
        }else if(ignore_remaining_){
            const unsigned n=ignore_remaining_>4?4:ignore_remaining_;
            if(!f.valid(ArchiveFrame::ignores,next_)||f.word(0)!=n)return fail();
            for(unsigned i=0;i<4;++i){const auto k=f.word(1+2*i),t=f.word(2+2*i);
                if(i<n?(k<10000||k>7100000||t>10000):(k||t))return fail();}
            ignore_remaining_-=n;
        }else if(f.valid(ArchiveFrame::origin,next_)){
            const ArchiveClock before{f.word(0),f.word(1)},after{f.word(2),f.word(3)};
            if(anchored_||observations_||!before.valid_or_unknown()||!after.valid_or_unknown())return fail();
            for(unsigned i=4;i<9;++i)if(f.word(i))return fail();
            before_=before;after_=after;anchored_=true;
        }else if(f.valid(ArchiveFrame::live_settings,next_)){
            if(!anchored_||!f.word(0)||!live_values_valid(f.word(2),f.word(3),f.word(4)))return fail();
            for(unsigned i=5;i<9;++i)if(f.word(i))return fail();
        }else if(f.valid(ArchiveFrame::footer,next_)){
            if(f.word(0)!=observations_||f.word(6)||f.word(7)||f.word(8)||(!anchored_&&(!f.word(5)||observations_)))return fail();
            closed_=true;
        }else{if((!anchored_)||!f.read_observation(next_,e,merge)||!order_.add(e.frame,e.session_ms))return fail();++observations_;observation=true;}
        ++next_;return true;
    }
    bool complete()const{return closed_&&!bad_;}
    uint32_t observations()const{return observations_;}
    uint32_t version()const{return next_?fac::version:0u;}
    uint32_t rtc_date()const{return date_;}
    uint32_t rtc_time()const{return time_;}
    bool has_origin()const{return anchored_;}
    ArchiveClock origin_before()const{return before_;}
    ArchiveClock origin_after()const{return after_;}
private:
    bool fail(){bad_=true;return false;}
    fac::Order order_{};
    uint32_t next_=0,observations_=0,date_=0,time_=0,range_mask_=0,ignore_remaining_=0;ArchiveClock before_{},after_{};bool closed_=false,bad_=false,anchored_=false;
};
}

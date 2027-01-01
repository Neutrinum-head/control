// SPDX-License-Identifier: GPL-2.0-or-later
// Read-only viewer core, reuses the exact F9.1 NHJ parser. No RF or M4 ownership.
#pragma once
#include "archive_stream.hpp"
#if defined(LPC43XX_M0) || defined(HP03_M0_NAMESPACE_TEST)
namespace ui::external_app::neptun_ui_lab::hunter_pro::p03 {
#else
namespace hunter_pro::p03 {
#endif
struct HlogInfo {uint32_t frames=0,observations=0,duration=0,fifo=0,store=0,detector=0,stop=0,lo=0,hi=0,date=0,time=0;};
struct HlogPage {static constexpr unsigned capacity=8;ArchiveFrame rows[capacity]{};unsigned count=0;};
// Source has frames() and read_at(index, ArchiveFrame&). Source may cache aligned SD batches.
template<class Source> class HlogReader {
public:
    bool open(Source& src){valid_=false;info_={};const uint32_t n=src.frames();if(n<4)return false;
        ArchiveReader r;ArchiveFrame f{};p02::Observation e{};uint32_t merge=0;bool obs=false;
        for(uint32_t i=0;i<n;++i){if(!src.read_at(i,f)||!r.consume(f,e,merge,obs))return false;
            if(i==0){if(f.word(0)!=fac::version)return false;info_.lo=f.word(1);info_.hi=f.word(2);}
            if(i==1){info_.date=f.word(0);info_.time=f.word(1);}
            if(i==n-1){if(!f.valid(ArchiveFrame::footer,i))return false;info_.observations=f.word(0);info_.duration=f.word(1);info_.fifo=f.word(2);info_.store=f.word(3);info_.detector=f.word(4);info_.stop=f.word(5);}}
        if(!r.complete()||r.observations()!=info_.observations)return false;
        info_.frames=n;valid_=true;return true;
    }
    bool page(Source& src,uint32_t start,HlogPage& out){out.count=0;if(!valid_||src.frames()!=info_.frames||start>=info_.frames)return false;
        const uint32_t n=info_.frames-start<HlogPage::capacity?info_.frames-start:HlogPage::capacity;
        for(uint32_t i=0;i<n;++i){auto& f=out.rows[i];if(!src.read_at(start+i,f))return false;const auto tag=ArchiveEntry::get(f.bytes);const unsigned kind=tag&255u;if(kind<1||kind>8||!f.valid(static_cast<ArchiveFrame::Kind>(kind),start+i))return false;
            if(kind==ArchiveFrame::observation){p02::Observation e{};uint32_t merge=0;if(!f.read_observation(start+i,e,merge))return false;}}
        out.count=n;return true;
    }
    const HlogInfo& info()const{return info_;}bool valid()const{return valid_;}
private:HlogInfo info_{};bool valid_=false;
};
}

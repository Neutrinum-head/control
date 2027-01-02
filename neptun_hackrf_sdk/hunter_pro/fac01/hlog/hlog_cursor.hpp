// SPDX-License-Identifier: GPL-2.0-or-later
// Local F2 candidate: validated NHJ v4 metadata and observation cursor.
#pragma once
#include "archive_stream.hpp"
#include "hlog_analysis.hpp"
#include "hlog_search_core.hpp"
#if defined(LPC43XX_M0) || defined(HP03_M0_NAMESPACE_TEST)
namespace ui::external_app::neptun_ui_lab::hunter_pro::p03 {
#else
namespace hunter_pro::p03 {
#endif
#if defined(LPC43XX_M0) || defined(HP03_M0_NAMESPACE_TEST)
using AnalysisCache=::ui::external_app::neptun_ui_lab::neptun::analysis::Cache;
#else
using AnalysisCache=::neptun::analysis::Cache;
#endif
inline uint32_t validated_origin_key(const ArchiveFrame& f){
    if(!f.word(0)||!f.word(2))return 0;
    const auto before=neptun::civil_clock::encode_valid(f.word(0),f.word(1));
    const auto after=neptun::civil_clock::encode_valid(f.word(2),f.word(3));
    return after>=before&&after-before<=1?before:0;
}
// The query is owned by the Page and remains immutable while a result is open.
__attribute__((noinline)) inline bool in_window(const neptun::search::Query& q,const p02::Observation& o,uint32_t rtc){
    return neptun::search::matches_parameters(q,{o.khz,o.session_ms,o.width_khz,o.db10,o.bg10,rtc,o.reserved});
}
// Caller supplies an observation/frame already validated by ArchiveReader.
__attribute__((noinline)) inline void collect_analysis(AnalysisCache& cache,const ArchiveFrame&,const p02::Observation& o,bool obs){
    if(obs)cache.add(o.khz,o.frame,o.session_ms,o.db10,o.bg10);
}
struct HlogCursorInfo {
    uint32_t observations,frames,settings_changes;
    bool has_origin;
    ArchiveFrame header,context,ranges,origin,footer;
};
struct HlogCursorRow {
    ArchiveFrame frame;
    uint32_t physical,ordinal; // ordinal is 1-based, physical frame is 0-based
};
template<class Source> class HlogCursor {
public:
    HlogCursor(){reset();}
    bool open(Source& src,uint32_t target=0,AnalysisCache* cache=nullptr,fac::Filter filter=fac::Filter::all,const neptun::search::Query* query=nullptr) {
        reset();query_=query;origin_=0;filter_=query?query->ignore:filter;if(cache)cache->reset();
        ArchiveReader reader; ArchiveFrame f{}; p02::Observation obs{};
        uint32_t merge=0; bool is_obs=false; const auto n=src.frames();
        if(n<4) return false;
        for(uint32_t i=0;i<n;++i){
            if(!src.read_at(i,f)||!reader.consume(f,obs,merge,is_obs)) return reset();
            if(i==0){if(f.word(0)!=fac::version)return reset();info_.header=f;}
            else if(i==1) info_.context=f;
            else if(i==2) info_.ranges=f;
            else if((f.raw(0)&255u)==ArchiveFrame::origin){info_.origin=f;info_.has_origin=true;origin_=validated_origin_key(f);}
            else if((f.raw(0)&255u)==ArchiveFrame::live_settings) ++info_.settings_changes;
            if(is_obs&&!accepts(obs))continue;
            if(is_obs){++info_.observations;last_row_={f,i,info_.observations};if(info_.observations==1)row_=first_row_=last_row_;if(target&&info_.observations==target)row_=last_row_;}
            if(cache)collect_analysis(*cache,f,obs,is_obs);
            if(i==n-1)info_.footer=f;
        }
        if(!reader.complete())return reset();
        if(target&&row_.ordinal!=target)return reset();
        info_.frames=n;valid_=true;return true;
    }
    // false at bounds without changing selection; read/CRC error invalidates view.
    bool move(Source& src,bool forward){
        if(!valid_||!row_.ordinal)return false;
        if(src.frames()!=info_.frames)return reset();
        if(forward?row_.ordinal==info_.observations:row_.ordinal==1)return false;
        uint32_t i=row_.physical;
        while(forward?i<info_.frames-1:i>0){
            i=forward?i+1:i-1; ArchiveFrame f{};
            if(!src.read_at(i,f))return reset();
            const uint32_t k=f.raw(0)&255u;
            if(k!=ArchiveFrame::observation){
                if(k<1||k>8||!f.valid(static_cast<ArchiveFrame::Kind>(k),i))return reset();
            }else{
                p02::Observation e{};uint32_t merge=0;
                if(!f.read_observation(i,e,merge))return reset();
                if(!accepts(e))continue;
                row_={f,i,forward?row_.ordinal+1:row_.ordinal-1};return true;
            }
        }
        return reset();
    }
    // Only the viewport's own previously validated rows are supplied here.
    bool select_cached(Source& src,const HlogCursorRow& cached){
        if(!valid_||src.frames()!=info_.frames||!cached.ordinal||cached.ordinal>info_.observations||cached.physical>=info_.frames-1)return reset();
        p02::Observation e{};uint32_t merge=0;
        if(!cached.frame.read_observation(cached.physical,e,merge)||!accepts(e))return reset();
        row_=cached;return true;
    }
    // Both endpoints were already validated by the full ArchiveReader pass.
    bool jump_edge(Source& src,bool last){
        if(!valid_||src.frames()!=info_.frames)return reset();
        if(!info_.observations)return true;
        return select_cached(src,last?last_row_:first_row_);
    }
    __attribute__((noinline)) bool accepts(const p02::Observation& o)const{
        return fac::accepts(filter_,o.reserved)&&(!query_||in_window(*query_,o,
            query_->rtc.enabled?neptun::civil_clock::add(origin_,o.session_ms/1000u):0));
    }
    bool valid()const{return valid_;}
    const HlogCursorInfo& info()const{return info_;}
    const HlogCursorRow& row()const{return row_;}
private:
    __attribute__((noinline)) bool reset(){valid_=false;info_={};row_={};return false;}
    const neptun::search::Query* query_=nullptr;
    uint32_t origin_=0;
    fac::Filter filter_=fac::Filter::all;
    // Empty cursors expose only row_/info_. Endpoints are assigned together
    // on the first valid row, before any jump or viewport copy is possible.
    bool valid_=false;HlogCursorRow row_; HlogCursorInfo info_; HlogCursorRow first_row_,last_row_;
};
}

// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "session.hpp"
#include "event.hpp"
#if defined(LPC43XX_M0) || defined(HP03_M0_NAMESPACE_TEST)
namespace ui::external_app::neptun_ui_lab::hunter_pro::p03 {
#else
namespace hunter_pro::p03 {
#endif
enum class DrainResult:uint8_t{drained,needs_quiet,io_fault,invalid};
// Source::observation pops exactly one item. Never pop without a free
// journal slot. In RX-active context no filesystem operation is permitted.
// `quiescent` is a caller-owned proof; this helper does not stop hardware.
struct NoObservationListener {void operator()(const p02::Observation&)const{}};
template<class Source,class Sink,class Store,class Listener=NoObservationListener>
DrainResult drain_archive(Source& src,Sink& sink,Store& cache,uint32_t merge,bool quiescent,bool& changed,Listener listen={},const IgnoreList* list=nullptr,bool trusted=false){
    for(;;){
        if(!sink.can_stage()){
            if(!quiescent)return DrainResult::needs_quiet;
            if(sink.pending()&&!sink.flush_quiescent())return DrainResult::io_fault;
            if(sink.exhausted()){
                // Only the reserved footer fits. The producer is stopped.
                // A full terminal file cannot absorb any leftover observations.
                p02::Observation lost{};
                while(src.observation(lost))p02::saturating_inc(cache.omitted);
                return DrainResult::drained;
            }
            if(!sink.can_stage())return DrainResult::io_fault;
        }
        p02::Observation e{};if(!src.observation(e))return DrainResult::drained;
        e.reserved=list?fac::classify(*list,e.khz,trusted):0;
        if(!sink.stage(e,merge)){p02::saturating_inc(cache.omitted);if(!quiescent)return DrainResult::invalid;continue;}
        listen(e);
        changed=cache.ingest_cache(e,merge)||changed;
    }
}
}

// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "../a08_5/presentation_adapter.hpp"
namespace neptun_indicator::channel_readout {
namespace sc=neptun_indicator::screen;
namespace pv=neptun_indicator::presentation;
// Local cache ONLY. Controller has already verified the complete CORE
// transaction and sequence, and owner serializes projection and rendering.
// Preserve the timestamp and every presentation field. Channel index and
// current profile/session lifetime are owned by ControllerView.
struct Record {
    uint64_t end_us{};
    pv::Row row{};
    pv::Db10 comparison{pv::unavailable};
    uint16_t tone_hz{};
    uint8_t quality_code{uint8_t(sc::c::Quality::Unconfigured)};
    sc::Unit primary_unit{sc::Unit::Dbfs};
    uint8_t extra{};
    sc::c::Quality quality()const{return static_cast<sc::c::Quality>(quality_code);}
};
static_assert(unsigned(sc::c::Quality::ClockFault)<=UINT8_MAX,"quality enum fits");
static_assert(sizeof(Record)==32,"local aligned readout size");
static_assert(sizeof(sc::ViewRecord)>=64,"original full readout");
#if defined(__ARM_ARCH_6M__)
__attribute__((section(".rodata.ui.external_app.neptun_indicator.empty_channel_readout"),used))
static const Record empty_value{};
static __attribute__((noipa)) const Record& empty(){return empty_value;}
#else
inline const Record& empty(){static const Record value{};return value;}
#endif
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline void project(Record& dst,const sc::ViewRecord& src){
    dst.end_us=src.record.identity.end_us;
    dst.row=src.record.row;
    dst.comparison=src.comparison;
    dst.tone_hz=src.tone_hz;
    dst.quality_code=uint8_t(src.quality);
    dst.primary_unit=src.primary_unit;
    dst.extra=src.extra;
}
inline bool expired(const Record& r,uint16_t rails,uint64_t now,uint64_t age){
    return (r.quality()==sc::c::Quality::Fresh||rails)&&
           (now<r.end_us||now-r.end_us>age);
}
}

// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// App-local coordinates, excluding the native 16 pixel system status bar.
#include <cstdint>
namespace neptun_indicator::layout {
struct Region {uint16_t x{},y{},w{},h{};};
constexpr unsigned width=240,height=304,visible_rows=6,segments=60;
constexpr Region profile{0,0,240,16};
constexpr Region footer{0,280,240,24};
constexpr bool fits(Region r){return r.w&&r.h&&unsigned(r.x)+r.w<=width&&unsigned(r.y)+r.h<=height;}
constexpr bool disjoint(Region a,Region b){
    return unsigned(a.x)+a.w<=b.x||unsigned(b.x)+b.w<=a.x||
        unsigned(a.y)+a.h<=b.y||unsigned(b.y)+b.h<=a.y;
}
constexpr Region row(unsigned i){return i<visible_rows?Region{0,uint16_t(16+i*44),240,44}:Region{};}
constexpr Region part(unsigned i,unsigned x,unsigned dy,unsigned w,unsigned h){
    return i<visible_rows?Region{uint16_t(x),uint16_t(16+i*44+dy),uint16_t(w),uint16_t(h)}:Region{};
}
constexpr Region name(unsigned i){return part(i,4,0,80,14);}
constexpr Region frequency(unsigned i){return part(i,86,0,100,14);}
constexpr Region audio(unsigned i){return part(i,188,0,24,14);}
constexpr Region enable(unsigned i){return part(i,214,0,24,14);}
constexpr Region bar(unsigned i,unsigned j){return j<2?part(i,4,17+j*13,179,10):Region{};}
constexpr Region value(unsigned i,unsigned j){return j<2?part(i,186,15+j*13,52,13):Region{};}
constexpr Region cell(unsigned i,unsigned j,unsigned k){
    return j<2&&k<segments?part(i,4+k*3,17+j*13,2,10):Region{};
}
constexpr Region button(unsigned i){return i<4?Region{uint16_t(i*60+1),281,58,22}:Region{};}
static_assert(16+visible_rows*44+24==height,"portrait geometry");
} // namespace neptun_indicator::layout

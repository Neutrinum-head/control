// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "../a08_5/layout.hpp"
namespace neptun_indicator::widget_layout {
struct Control {
    uint8_t x,w,h,id;
    uint16_t y;
    constexpr layout::Region region()const{return {x,y,w,h};}
};
#if defined(__ARM_ARCH_6M__)
__attribute__((section(".rodata.ui.external_app.neptun_indicator.footer_controls"),used))
#endif
static constexpr Control footer[]={{1,78,22,18,281},{81,78,22,20,281},{161,78,22,19,281}};
#if defined(__ARM_ARCH_6M__)
__attribute__((section(".rodata.ui.external_app.neptun_indicator.menu_controls"),used))
#endif
static constexpr Control menu[]={{4,48,24,6,234},{56,48,24,7,234},{108,128,24,8,234},{4,112,28,9,270},{124,112,28,10,270}};
constexpr bool valid(const Control* p,unsigned n){
    for(unsigned i=0;i<n;++i){
        if(!layout::fits(p[i].region()))return false;
        for(unsigned j=0;j<i;++j)if(p[i].id==p[j].id||!layout::disjoint(p[i].region(),p[j].region()))return false;
    }
    return true;
}
static_assert(valid(footer,3)&&valid(menu,5),"native control layout");
// Header-only geometry for INDICATOR. Preserve 15 displayed name glyphs,
// allow the exact 22-character range (marker, 2 ten-digit values, delimiter).
constexpr layout::Region channel_name(unsigned i){return layout::part(i,4,0,75,14);}
constexpr layout::Region channel_range(unsigned i){return layout::part(i,80,0,110,14);}
constexpr layout::Region channel_audio(unsigned i){return layout::part(i,191,0,23,14);}
constexpr layout::Region channel_enable(unsigned i){return layout::part(i,215,0,23,14);}
constexpr bool header_fits(){
    for(unsigned i=0;i<layout::visible_rows;++i){
        const layout::Region r[]={channel_name(i),channel_range(i),channel_audio(i),channel_enable(i)};
        for(unsigned a=0;a<4;++a) {
            if(!layout::fits(r[a]))return false;
            for(unsigned b=0;b<a;++b)if(!layout::disjoint(r[a],r[b]))return false;
        }
    }
    return true;
}
static_assert(header_fits(),"channel metadata geometry");
// Both editor modes use one geometry definition; no runtime tables.
constexpr unsigned editor_y(bool preview,unsigned i){return preview?56+26*i:26+34*i;}
constexpr unsigned editor_h(bool preview){return preview?24:30;}
constexpr bool editor_fits(bool preview){
    const layout::Region meter{0,24,240,30};
    for(unsigned i=0;i<6;++i){
        const auto y=uint16_t(editor_y(preview,i)),h=uint16_t(editor_h(preview));
        const layout::Region label{4,y,116,h},value{122,y,114,h};
        if(!layout::fits(label)||!layout::fits(value)||!layout::disjoint(label,value))return false;
        if(preview&&(!layout::disjoint(label,meter)||!layout::disjoint(value,meter)))return false;
        for(const auto& c:menu)if(!layout::disjoint(label,c.region())||!layout::disjoint(value,c.region()))return false;
        if(i&&editor_y(preview,i-1)+h>y)return false;
    }
    return true;
}
static_assert(editor_fits(false)&&editor_fits(true),"editor rows and controls");
}

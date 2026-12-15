// SPDX-License-Identifier: GPL-2.0-or-later
// NEPTUN UI COMMON: no SDK imports, allocation, file I/O or dynamic initialization.
#pragma once
#include <cstdint>
#include <cstddef>
#if defined(LPC43XX_M0) || defined(HP03_M0_NAMESPACE_TEST)
namespace ui::external_app::neptun_ui_lab::neptun::ui_common {
#else
namespace neptun::ui_common {
#endif
constexpr uint16_t rgb565(uint32_t rgb) {
    return uint16_t(((rgb & 0xf80000u) >> 8) | ((rgb & 0x00fc00u) >> 5) | ((rgb & 0x0000f8u) >> 3));
}
namespace dark {
inline constexpr uint16_t background=rgb565(0x000000), panel=rgb565(0x18212b),
    primary=rgb565(0xf0f0f0), muted=rgb565(0xa0a8b0), accent=rgb565(0x55d6ed),
    time=rgb565(0xffd54f), success=rgb565(0x65dc85), selection=rgb565(0x23466a),
    warning=rgb565(0xffab40), danger=rgb565(0xf05252), danger_panel=rgb565(0x782020), danger_focus=rgb565(0xa02b2b),
    divider=rgb565(0x344352);
}
struct Ink {uint16_t fg,bg;};
constexpr Ink row(bool selected,uint16_t normal=dark::primary) {
    return {selected?dark::primary:normal,selected?dark::selection:dark::background};
}
constexpr Ink button(bool focused,bool destructive=false) {
    return {dark::primary,destructive?(focused?dark::danger_focus:dark::danger_panel):(focused?dark::selection:dark::panel)};
}
constexpr unsigned decimal_digits(uint32_t n) {
    unsigned count=1;while(n>=10){n/=10;++count;}return count;
}
inline unsigned write_uint(char* out,uint32_t n) {
    unsigned len=decimal_digits(n),i=len;
    do{out[--i]=char('0'+n%10);n/=10;}while(i);
    return len;
}
inline void fixed_digits(char* out,unsigned width,uint32_t n) {
    while(width){out[--width]=char('0'+n%10);n/=10;}
}
// All uint32_t values fit: 10 digits + slash + 10 digits + NUL.
inline unsigned counter(char (&out)[22],uint32_t current,uint32_t total) {
    unsigned n=write_uint(out,current);out[n++]='/';n+=write_uint(out+n,total);out[n]=0;return n;
}
// uint32 milliseconds <= 1193:02:47.295 (14 chars + NUL).
// Variable-width hours, minimum two digits; exact ms optional.
inline unsigned duration(char (&out)[15],uint32_t ms,bool fractional=true) {
    const uint32_t hours=ms/3600000u;
    unsigned n=decimal_digits(hours);if(n<2)n=2;
    fixed_digits(out,n,hours);out[n++]=':';fixed_digits(out+n,2,ms/60000u%60u);n+=2;
    out[n++]=':';fixed_digits(out+n,2,ms/1000u%60u);n+=2;
    if(fractional){out[n++]='.';fixed_digits(out+n,3,ms%1000u);n+=3;}
    out[n]=0;return n;
}
struct Thumb {unsigned offset,length;};
inline Thumb scroll_thumb(uint32_t first,uint32_t visible,uint32_t total,unsigned track,unsigned minimum=3) {
    if(!track||!total||!visible)return {0,0};
    if(visible>=total)return {0,track};
    const uint32_t max_first=total-visible;if(first>max_first)first=max_first;
    unsigned len=unsigned(uint64_t(visible)*track/total);
    if(len<minimum)len=minimum;
    if(len>track)len=track;
    return {unsigned(uint64_t(first)*(track-len)/max_first),len};
}
}

// SPDX-License-Identifier: GPL-2.0-or-later
// NEPTUN DARK: canonical RGB565 palette from HLOG F4.3 SRR,
// work/neptun-hunter-pro fb5fe2c88076e2a92af145827a671a98fbdd58dc.
// Pure constants: no SDK imports, storage, allocation or dynamic initialization.
#pragma once
#include <cstdint>
namespace neptun::ui_common {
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
}

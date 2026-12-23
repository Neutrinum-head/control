// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "../../ui_common/neptun_dark_palette.hpp"
namespace neptun::ui_common {
// Match HLOG dark panel, blue selection and cyan focus text.
// No text classification, extra paint operation or additional widget state.
constexpr __attribute__((always_inline)) Ink indicator_ink(bool enabled,bool selected,bool profile,uint16_t normal) {
    if(!enabled)return {normal,dark::background};
    if(profile)return {dark::success,selected?dark::selection:dark::background};
    if(selected)return {dark::accent,dark::selection};
    return {normal,dark::panel};
}
}

// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "../../ui_common/neptun_dark_palette.hpp"
namespace neptun::ui_common {
// 24 px is the immutable main-screen MUT/ON control width, not an editor field.
// The first two bytes are sufficient for the controlled labels MUT/SND/ALM/ON/OFF/AR.
// No text classifier for user-editable labels, no additional widget state.
constexpr __attribute__((always_inline)) Ink indicator_ink(bool enabled,bool selected,bool profile,bool status_control,uint16_t normal,char a,char b) {
    uint16_t fg=normal;
    if(enabled){
        if(profile)fg=dark::success;
        else if(status_control){
            if(a=='M'||(a=='O'&&b=='F'))fg=dark::muted;
            else if((a=='O'&&b=='N')||(a=='A'&&b=='R'))fg=dark::success;
        }
    }
    return {fg,selected?dark::selection:enabled&&!profile?dark::panel:dark::background};
}
}

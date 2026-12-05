// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "../a08_4/channel_state.hpp"
namespace neptun_indicator::settings_validation {
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool valid(const channel::Settings& s,neptun_core::Hz lo,neptun_core::Hz hi){
    return channel::valid(s,lo,hi);
}
}

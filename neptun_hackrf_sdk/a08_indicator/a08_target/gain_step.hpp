// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
namespace neptun_indicator::gain_step {
// Inputs are validated profile gain values: LNA in steps of 8, VGA in steps of 2.
// No calibrated attenuation or input-referred power is implied.
inline unsigned attenuation(unsigned lna,unsigned vga,unsigned steps){
    const unsigned total=lna+vga,requested=steps*8u;
    return requested<total?requested:total;
}
inline uint8_t adjust(unsigned lna,unsigned vga,unsigned steps,bool more){
    const unsigned limit=(lna+vga+7)/8;
    if(steps>limit)steps=limit;
    if(more){if(steps<limit)++steps;}else if(steps)--steps;
    return uint8_t(steps);
}
struct Applied {uint8_t lna,vga;};
#if defined(__ARM_ARCH_6M__) && !defined(NEPTUN_RF_CAL_ROLE)
__attribute__((always_inline))
#endif
inline Applied applied(unsigned lna,unsigned vga,unsigned steps){
#if !defined(NEPTUN_RF_CAL_ROLE)
    // The validated LNA and the requested cut are multiples of eight.
    // Until LNA is exhausted the VGA value passes through unchanged.
    const unsigned cut=steps*8u;
    if(cut<=lna)return {uint8_t(lna-cut),uint8_t(vga)};
    const unsigned rest=cut-lna;
    return {0,uint8_t(rest<vga?vga-rest:0u)};
#else
    const unsigned a=attenuation(lna,vga,steps);
    const unsigned l=(a&~7u)<lna?(a&~7u):lna;
    return {uint8_t(lna-l),uint8_t(vga-(a-l))};
#endif
}
}

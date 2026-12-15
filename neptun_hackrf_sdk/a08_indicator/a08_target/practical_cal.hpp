// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
namespace neptun_indicator::practical_cal {
// Scalar math shared by prospective consumers, after exact context and
// metric matching by their caller. DB10 throughout, no log/FP/ENBW.
// A missing value is independent of the other field.
constexpr int16_t unavailable=INT16_MIN;
struct Cell {
    int16_t correction{unavailable};
    int16_t terminated_floor{unavailable};
};
inline int16_t checked(int32_t v){
    return v<=INT16_MIN||v>INT16_MAX?unavailable:int16_t(v);
}
inline int16_t nominal_dbm(const Cell& c,int16_t dbfs){
    if(c.correction==unavailable||dbfs==unavailable)return unavailable;
    return checked(int32_t(dbfs)+c.correction);
}
inline int16_t receiver_excess(const Cell& c,int16_t dbfs){
    if(c.terminated_floor==unavailable||dbfs==unavailable)return unavailable;
    return checked(int32_t(dbfs)-c.terminated_floor);
}
inline int16_t equivalent_noise_dbm(const Cell& c){
    return nominal_dbm(c,c.terminated_floor);
}
static_assert(sizeof(Cell)==4,"compact independent calibration cell");
}

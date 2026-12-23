// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Generic compact presentation of laboratory scalar display values.
// Not an IPC wire format, acquisition or audio implementation.
#include <cstdint>
#include <cmath>
#include <limits>
namespace neptun_indicator::presentation {
using Db10=int16_t;
constexpr Db10 unavailable=-32768,zero_power=-32767,below_range=-32766,above_range=32767;
constexpr int32_t finite_min=-32765,finite_max=32766;
inline Db10 decimal_db(bool valid,double db) {
    if(!valid||std::isnan(db)||db==std::numeric_limits<double>::infinity())return unavailable;
    if(db==-std::numeric_limits<double>::infinity())return zero_power;
    if(db<(double(finite_min)-0.5)/10)return below_range;
    if(db>(double(finite_max)+0.5)/10)return above_range;
    const double q=std::round(db*10);
    if(q<finite_min)return below_range;
    if(q>finite_max)return above_range;
    return static_cast<Db10>(q);
}
inline bool finite(Db10 db) {return db>=finite_min&&db<=finite_max;}
struct LevelInput {bool valid{};double db{};};
struct BarInput {bool valid{};uint32_t count{};};
struct Values {
    bool fresh{};
    LevelInput primary{},secondary{},absolute{};
    BarInput primary_bar{},secondary_bar{};
};
enum Flag : uint8_t { PrimaryBar=1, SecondaryBar=2, Fresh=4 };
struct Row {
    uint32_t primary_count{},secondary_count{};
    Db10 primary{unavailable},secondary{unavailable},absolute{unavailable};
    uint8_t flags{};
};
inline Row project(const Values& v) {
    if(!v.fresh)return {};
    Row r{};
    r.flags=Fresh;
    r.primary=decimal_db(v.primary.valid,v.primary.db);
    r.secondary=decimal_db(v.secondary.valid,v.secondary.db);
    r.absolute=decimal_db(v.absolute.valid,v.absolute.db);
    if(v.primary_bar.valid&&r.primary!=unavailable){
        r.flags|=PrimaryBar;r.primary_count=v.primary_bar.count;
    }
    if(v.secondary_bar.valid&&r.secondary!=unavailable){
        r.flags|=SecondaryBar;r.secondary_count=v.secondary_bar.count;
    }
    return r;
}
// Exact identity and timestamps travel independently of the presentation.
// No serialization or cross-core ownership contract is defined here.
struct Identity {
    uint64_t profile{},channel{},epoch{},sequence{},end_us{};
};
struct Record {Identity identity{};Row row{};};
inline Record project(Identity id,const Values& v) {
    return {id,project(v)};
}
} // namespace neptun_indicator::presentation

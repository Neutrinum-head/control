// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "../a08_4/channel_state.hpp"
#include <cstring>
#include <cstddef>
#include <type_traits>
namespace neptun_indicator::settings_validation {
// Factor repeated double operations on M0. Same conditions as channel::valid;
// host differential regression checks every field on both target cores.
#if defined(__ARM_ARCH_6M__) && defined(NEPTUN_A09_SELECTIVE_IPA)
// Only pure local validation helpers: permit IPA analysis and ICF,
// retain function boundaries and prohibit cloning. M4 and IPC fences
// remain unchanged; every candidate must pass the same ELF gates.
#define NEPTUN_VALIDATE_SHARED __attribute__((noinline,noclone))
#elif defined(__ARM_ARCH_6M__) || defined(__ARM_ARCH_7EM__)
#define NEPTUN_VALIDATE_SHARED __attribute__((noipa))
#else
#define NEPTUN_VALIDATE_SHARED
#endif
static_assert(sizeof(double)==8&&std::numeric_limits<double>::is_iec559,"binary64 classification");
static_assert(std::is_standard_layout<channel::Settings>::value,"Settings byte offsets");
// Fully initialized staging value, explicitly bypassing nonzero DMIs.
// This is not a valid channel configuration and cannot be published
// until all wire fields have been transferred and validated.
constexpr channel::Settings zero_settings(){
    return {0,0,{0,0},0,channel::Mode::Manual,
        {{0,0},{0,0}},{0,0},{0,0},{0,0},
        {0,0,0,0},{0,0,0,0},false,{0,0,0,0,0}};
}
template<size_t N,typename T> constexpr uint8_t field_offset(){
    static_assert(N<=UINT8_MAX&&std::is_same<T,double>::value,"binary64 offset");return uint8_t(N);
}
#define NEPTUN_OFFSET(field) field_offset<offsetof(channel::Settings,field),decltype(channel::Settings{}.field)>()
#if defined(__ARM_ARCH_6M__)
__attribute__((section(".rodata.ui.external_app.neptun_indicator.field_offsets"),used))
#endif
static constexpr uint8_t field_offsets[]={NEPTUN_OFFSET(response.avg.attack),NEPTUN_OFFSET(response.avg.release),NEPTUN_OFFSET(response.act.attack),NEPTUN_OFFSET(response.act.release),NEPTUN_OFFSET(background.rise),NEPTUN_OFFSET(background.fall),NEPTUN_OFFSET(comparison.threshold_db),NEPTUN_OFFSET(comparison.hysteresis_db),NEPTUN_OFFSET(peak.hold),NEPTUN_OFFSET(peak.release),NEPTUN_OFFSET(avg_scale.low),NEPTUN_OFFSET(avg_scale.step),NEPTUN_OFFSET(avg_scale.hysteresis),NEPTUN_OFFSET(act_scale.low),NEPTUN_OFFSET(act_scale.step),NEPTUN_OFFSET(act_scale.hysteresis),NEPTUN_OFFSET(tone_scale.low),NEPTUN_OFFSET(tone_scale.high),NEPTUN_OFFSET(tone_scale.min_hz),NEPTUN_OFFSET(tone_scale.max_hz),NEPTUN_OFFSET(tone_scale.squelch)};
#undef NEPTUN_OFFSET
static_assert(sizeof field_offsets==21,"exact wire field count");
// All binary64 fields classified by their existing wire ordinal.
// Bits 0..20 correspond exactly to field_offsets.
constexpr uint32_t positive_fields=0x7fu|(1u<<9)|(1u<<11)|(1u<<14)|(1u<<18);
constexpr uint32_t nonnegative_fields=(1u<<7)|(1u<<8)|(1u<<12)|(1u<<15);
static_assert(!(positive_fields&nonnegative_fields)&&
              ((positive_fields|nonnegative_fields)>>21)==0,"field policy");
inline uint64_t bits(double x){uint64_t u;std::memcpy(&u,&x,sizeof u);return u;}
// Callers have excluded NaNs. Ordering includes infinities and both zeros.
// Replace several imported binary64 predicates with one integer body.
NEPTUN_VALIDATE_SHARED inline bool ordered_less(double a,double b){
    const uint64_t x=bits(a),y=bits(b);
    if(x==y||((x|y)<<1)==0)return false;
    if((x^y)>>63)return (x>>63)!=0;
    return x>>63?x>y:x<y;
}
NEPTUN_VALIDATE_SHARED inline bool finite(double x){
    return (bits(x)&0x7ff0000000000000ULL)!=0x7ff0000000000000ULL;
}
NEPTUN_VALIDATE_SHARED inline bool positive(double x){
    const uint64_t u=bits(x);
    return u!=0&&u<0x7ff0000000000000ULL;
}
NEPTUN_VALIDATE_SHARED inline bool nonnegative(double x){
    const uint64_t u=bits(x);
    return u<0x7ff0000000000000ULL||u==0x8000000000000000ULL;
}
NEPTUN_VALIDATE_SHARED inline bool pair(double a,double b){return positive(a)&&positive(b);}
NEPTUN_VALIDATE_SHARED inline bool scale(const Scale& s){
    return s.segments&&finite(s.low)&&positive(s.step)&&nonnegative(s.hysteresis)&&
        s.hysteresis<=1&&finite(s.low+s.step*double(s.segments));
}
// The M0 field walk classifies the binary64 bytes once. No FP conversion,
// per-field dispatch to three helpers, or change to the relational checks.
// sign=1 with zero magnitude is valid for nonnegative, not positive.
constexpr bool field_bits_valid(uint64_t u,bool require_positive,bool require_nonnegative){
    const uint32_t h=uint32_t(u>>32),l=uint32_t(u);
    const uint32_t magnitude=h&0x7fffffffu;
    if(magnitude>=0x7ff00000u)return false;
    const bool zero=(magnitude|l)==0;
    if(require_positive)return !(h>>31)&&!zero;
    return !require_nonnegative||!(h>>31)||zero;
}
NEPTUN_VALIDATE_SHARED inline bool fields_valid(const channel::Settings& s){
    const auto* p=reinterpret_cast<const uint8_t*>(&s);
#if defined(__ARM_ARCH_7EM__) && !defined(NEPTUN_A09_M4_COMPACT_SETUP)
    // Keep the measured M4 reference branch for attribution.
    for(unsigned i=0;i<sizeof field_offsets;++i){
        double v;std::memcpy(&v,p+field_offsets[i],sizeof v);
        const uint32_t bit=1u<<i;
        if(!(positive_fields&bit?positive(v):nonnegative_fields&bit?nonnegative(v):finite(v)))return false;
    }
#else
    uint32_t pos=positive_fields,nonneg=nonnegative_fields;
    for(uint8_t offset:field_offsets){
        uint64_t u;std::memcpy(&u,p+offset,sizeof u);
        if(!field_bits_valid(u,pos&1u,nonneg&1u))return false;
        pos>>=1;nonneg>>=1;
    }
#endif
    return true;
}
// Cross-field constraints remain exact binary64 and are evaluated only
// after the independent scalar predicates have succeeded.
NEPTUN_VALIDATE_SHARED inline bool scale_relation(const Scale& s){
#if defined(NEPTUN_A09_M0_NUMERIC)
    return s.segments&&!ordered_less(1,s.hysteresis)&&finite(s.low+s.step*double(s.segments));
#else
    return s.segments&&s.hysteresis<=1&&finite(s.low+s.step*double(s.segments));
#endif
}
// Exact finite test for high-low with finite, ordered endpoints under
// round-to-nearest-even. Same-sign subtraction cannot overflow. For
// opposite signs, compare the smaller magnitude to the exact gap from
// the larger to the overflow midpoint (2^1024 - 2^970).
inline bool finite_tone_span(double low,double high){
    uint64_t a=bits(low),b=bits(high);
    if(!(a>>63)||(b>>63))return true;
    a&=0x7fffffffffffffffULL;
    if(a<b){const uint64_t t=a;a=b;b=t;}
    if(a<0x7fe0000000000000ULL||b<0x7c90000000000000ULL)return true;
    if(b>=0x7fe0000000000000ULL)return false;
    const uint64_t gap=0x003fffffffffffffULL-2*(0x0010000000000000ULL|(a&0x000fffffffffffffULL));
    const unsigned shift=2045u-unsigned(b>>52);
    return ((0x0010000000000000ULL|(b&0x000fffffffffffffULL))>>shift)<gap;
}
// Config32::Scale32 already rejects low/step that narrow to infinity.
// Thus |low|,step < 2^128 for EVERY accepted native scale; even UINT32_MAX
// segments cannot produce binary64 overflow (magnitude < 2^161).
// Independent scalar fields are checked before this function.
NEPTUN_VALIDATE_SHARED inline bool native_scale_relation(const Scale& s){
    return s.segments&&!ordered_less(1,s.hysteresis)&&
        (bits(s.low)&0x7fffffffffffffffULL)<0x47f0000000000000ULL&&
        bits(s.step)<0x47f0000000000000ULL;
}
NEPTUN_VALIDATE_SHARED inline bool native_compact(const channel::Settings& s,neptun_core::Hz lo,neptun_core::Hz hi){
    const auto& t=s.tone_scale;
    return s.profile_generation&&s.id&&s.max_age_us&&neptun_core::valid_range(s.range,lo,hi)&&
        (s.mode==channel::Mode::Manual||s.mode==channel::Mode::Auto||s.mode==channel::Mode::Guard)&&
        fields_valid(s)&&ordered_less(s.comparison.hysteresis_db,s.comparison.threshold_db)&&
        native_scale_relation(s.avg_scale)&&native_scale_relation(s.act_scale)&&
        ordered_less(t.low,t.high)&&finite_tone_span(t.low,t.high)&&!ordered_less(t.max_hz,t.min_hz);
}
NEPTUN_VALIDATE_SHARED inline bool compact(const channel::Settings& s,neptun_core::Hz lo,neptun_core::Hz hi){
#if defined(NEPTUN_A09_NATIVE_FP32_SETUP)
    return native_compact(s,lo,hi);
#else
    const auto& t=s.tone_scale;
    return s.profile_generation&&s.id&&s.max_age_us&&neptun_core::valid_range(s.range,lo,hi)&&
        (s.mode==channel::Mode::Manual||s.mode==channel::Mode::Auto||s.mode==channel::Mode::Guard)&&
        fields_valid(s)&&
#if defined(NEPTUN_A09_M0_NUMERIC)
        ordered_less(s.comparison.hysteresis_db,s.comparison.threshold_db)&&
        scale_relation(s.avg_scale)&&scale_relation(s.act_scale)&&
        ordered_less(t.low,t.high)&&finite(t.high-t.low)&&!ordered_less(t.max_hz,t.min_hz);
#else
        s.comparison.hysteresis_db<s.comparison.threshold_db&&
        scale_relation(s.avg_scale)&&scale_relation(s.act_scale)&&
        t.high>t.low&&finite(t.high-t.low)&&t.max_hz>=t.min_hz;
#endif
#endif
}
NEPTUN_VALIDATE_SHARED inline bool valid(const channel::Settings& s,neptun_core::Hz lo,neptun_core::Hz hi){
    return compact(s,lo,hi);
}
// Own the exact validated value and its validation domain; never borrow
// mutable IPC bytes. No unchecked constructor or writable accessor.
class CheckedSettings {
public:
    bool assign(const channel::Settings& s,neptun_core::Hz lo,neptun_core::Hz hi){
        ready_=compact(s,lo,hi);
        if(ready_){value_=s;lo_=lo;hi_=hi;}
        return ready_;
    }
    const channel::Settings* get(neptun_core::Hz lo,neptun_core::Hz hi)const{
        return ready_&&lo==lo_&&hi==hi_?&value_:nullptr;
    }
    void clear(){ready_=false;}
private:
#if defined(NEPTUN_A09_M4_COMPACT_SETUP)
    // Inaccessible until assign has validated every field and copied it.
    channel::Settings value_=zero_settings();
#else
    channel::Settings value_{};
#endif
    neptun_core::Hz lo_{},hi_{};
    bool ready_{};
};
#undef NEPTUN_VALIDATE_SHARED
}

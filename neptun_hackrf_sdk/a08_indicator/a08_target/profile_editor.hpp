// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Transactional configuration model. No RF, IPC, audio output, filesystem,
// runtime state or allocation. Caller owns separate arrays and serializes edits.
#include "settings_validation.hpp"
#include "band_plan.hpp"
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <limits>
#include <cstring>
namespace neptun_indicator::profiles {
namespace c=neptun_indicator::channel;
// One implementation on M0; portable tests remain ordinary inline code.
#if defined(__ARM_ARCH_6M__)
#define NEPTUN_EDIT_SHARED __attribute__((noipa))
#else
#define NEPTUN_EDIT_SHARED
#endif
struct Name {
    // Representation bound, not a UI or product channel limit.
    char bytes[32]{};
    uint8_t length{};
    NEPTUN_EDIT_SHARED bool assign(std::string_view value){
        if(value.empty()||value.size()>=sizeof bytes)return false;
        for(char x:value)if(static_cast<unsigned char>(x)<32u)return false;
        const size_t n=value.size();
        std::memmove(bytes,value.data(),n);
        std::memset(bytes+n,0,sizeof bytes-n);
        length=static_cast<uint8_t>(n);return true;
    }
    NEPTUN_EDIT_SHARED bool valid() const{
        if(!length||length>=sizeof bytes)return false;
        for(size_t i=0;i<length;++i)if(static_cast<unsigned char>(bytes[i])<32u)return false;
        for(size_t i=length;i<sizeof bytes;++i)if(bytes[i])return false;
        return true;
    }
    std::string_view text() const{return valid()?std::string_view(bytes,length):std::string_view{};}
};
#if defined(NEPTUN_RF_CAL_ROLE)
struct Entry {Name name{};c::Settings settings{};bool enabled{};uint8_t lna{16},vga{16};bool amp{};uint16_t settle_ms{20};band_plan::Config rf{};
#else
// Hot RF fields are adjacent; NIP1 remains an explicitly encoded wire format.
struct Entry {bool enabled{};uint8_t lna{16},vga{16};bool amp{};uint16_t settle_ms{20};band_plan::Config rf{};Name name{};c::Settings settings{};
#endif
#if defined(__ARM_ARCH_6M__) || defined(NEPTUN_A09_SPARSE_ENTRY) || defined(NEPTUN_A09_DIRECT_ENTRY)
    struct DefaultTag {};
    constexpr explicit Entry(DefaultTag) {}
    NEPTUN_EDIT_SHARED Entry();
#endif
};
#if defined(NEPTUN_A09_SPARSE_ENTRY)
// Exact dictionary of the pinned ARM default-entry object representation.
// The native preflight reconstructs every byte from these actual ELF
// sections and compares them with the independently compiled baseline.
// If defaults/layout change, the candidate is rejected, not guessed.
#if defined(NEPTUN_RF_CAL_ROLE)
static_assert(std::is_trivially_copyable<Entry>::value&&std::is_standard_layout<Entry>::value&&
    sizeof(Entry)==296&&sizeof(double)==8&&std::numeric_limits<double>::is_iec559&&
    sizeof(bool)==1&&uint32_t(c::Mode::Manual)==0,"pinned sparse entry representation");
static_assert(offsetof(Entry,name)==0&&offsetof(Entry,settings)==40&&
    offsetof(Entry,enabled)==280&&offsetof(Entry,lna)==281&&offsetof(Entry,vga)==282&&
    offsetof(Entry,amp)==283&&offsetof(Entry,settle_ms)==284&&offsetof(Entry,rf)==286,
    "sparse entry member offsets");
static_assert(__BYTE_ORDER__==__ORDER_LITTLE_ENDIAN__,"sparse little-endian target");
#if defined(__ARM_ARCH_6M__)
__attribute__((section(".rodata.ui.external_app.neptun_indicator.sparse_entry_words"),used))
#endif
static constexpr uint32_t entry_words[]={
    0x33333333u,0x3fc33333u,0x9999999au,0x3fd99999u,0x47ae147bu,0x3f847ae1u,
    0x3fb99999u,0x40000000u,0x3fe00000u,0x40180000u,0x3ff00000u,0x3fa99999u,
    0xc04e0000u,0x0000003cu,0x4072c000u,0x40a38800u,0x00101000u,0x00000014u
};
#if defined(__ARM_ARCH_6M__)
__attribute__((section(".rodata.ui.external_app.neptun_indicator.sparse_entry_pairs"),used))
#endif
static constexpr uint8_t entry_pairs[]={
    22,0,23,1,24,2,25,3,26,4,27,5,28,2,29,6,31,7,33,8,35,9,37,10,
    38,2,39,11,40,2,41,6,43,12,45,10,47,8,48,13,51,12,53,10,55,8,
    56,13,61,12,65,14,67,15,69,12,70,16,71,17
};
constexpr bool sparse_indices_valid(){
    unsigned prior=0;
    for(unsigned i=0;i<sizeof entry_pairs;i+=2){
        if(entry_pairs[i]<=prior||entry_pairs[i]>=sizeof(Entry)/4||
           entry_pairs[i+1]>=sizeof entry_words/sizeof *entry_words)return false;
        prior=entry_pairs[i];
    }
    return true;
}
static_assert(sizeof entry_words+sizeof entry_pairs==132&&sparse_indices_valid(),"sparse table extent");
#else
static_assert(std::is_trivially_copyable<Entry>::value&&std::is_standard_layout<Entry>::value&&
    sizeof(Entry)==288&&sizeof(double)==8&&std::numeric_limits<double>::is_iec559&&
    sizeof(bool)==1&&uint32_t(c::Mode::Manual)==0,"pinned sparse entry representation");
static_assert(offsetof(Entry,name)==9&&offsetof(Entry,settings)==48&&
    offsetof(Entry,enabled)==0&&offsetof(Entry,lna)==1&&offsetof(Entry,vga)==2&&
    offsetof(Entry,amp)==3&&offsetof(Entry,settle_ms)==4&&offsetof(Entry,rf)==6,
    "sparse entry member offsets");
static_assert(__BYTE_ORDER__==__ORDER_LITTLE_ENDIAN__,"sparse little-endian target");
#if defined(__ARM_ARCH_6M__)
__attribute__((section(".rodata.ui.external_app.neptun_indicator.sparse_entry_words"),used))
#endif
static constexpr uint32_t entry_words[]={
    0x00101000u,0x00000014u,0x33333333u,0x3fc33333u,0x9999999au,0x3fd99999u,
    0x47ae147bu,0x3f847ae1u,0x3fb99999u,0x40000000u,0x3fe00000u,0x40180000u,
    0x3ff00000u,0x3fa99999u,0xc04e0000u,0x0000003cu,0x4072c000u,0x40a38800u
};
#if defined(__ARM_ARCH_6M__)
__attribute__((section(".rodata.ui.external_app.neptun_indicator.sparse_entry_pairs"),used))
#endif
static constexpr uint8_t entry_pairs[]={
    0,0,1,1,24,2,25,3,26,4,27,5,28,6,29,7,30,4,31,8,33,9,35,10,
    37,11,39,12,40,4,41,13,42,4,43,8,45,14,47,12,49,10,50,15,53,14,
    55,12,57,10,58,15,63,14,67,16,69,17,71,14
};
constexpr bool sparse_indices_valid(){
    int prior=-1;
    for(unsigned i=0;i<sizeof entry_pairs;i+=2){
        if(int(entry_pairs[i])<=prior||entry_pairs[i]>=sizeof(Entry)/4||
           entry_pairs[i+1]>=sizeof entry_words/sizeof *entry_words)return false;
        prior=entry_pairs[i];
    }
    return true;
}
static_assert(sizeof entry_words+sizeof entry_pairs==132&&sparse_indices_valid(),"sparse table extent");
#endif
NEPTUN_EDIT_SHARED inline Entry::Entry():settings(settings_validation::zero_settings()){
    // Members are alive before byte writes. All member representations
    // equal the original default object on the checked target.
    auto* bytes=reinterpret_cast<unsigned char*>(this);
    std::memset(bytes,0,sizeof *this);
    for(unsigned i=0;i<sizeof entry_pairs;i+=2)
        std::memcpy(bytes+4u*entry_pairs[i],entry_words+entry_pairs[i+1],4);
}
#elif defined(NEPTUN_A09_DIRECT_ENTRY)
// Typed reference remains the single source of defaults. Volatile
// scalar stores prevent GCC from synthesizing a second aggregate pool.
// Optional initialization-time variant; no change to runtime DSP/UI.
NEPTUN_EDIT_SHARED inline Entry::Entry():settings(settings_validation::zero_settings()){
    constexpr c::Settings d{};
    volatile c::Settings& v=settings;
    v.response.avg.attack=d.response.avg.attack;
    v.response.avg.release=d.response.avg.release;
    v.response.act.attack=d.response.act.attack;
    v.response.act.release=d.response.act.release;
    v.background.rise=d.background.rise;
    v.background.fall=d.background.fall;
    v.comparison.threshold_db=d.comparison.threshold_db;
    v.comparison.hysteresis_db=d.comparison.hysteresis_db;
    v.peak.hold=d.peak.hold;
    v.peak.release=d.peak.release;
    v.avg_scale.low=d.avg_scale.low;
    v.avg_scale.step=d.avg_scale.step;
    v.avg_scale.hysteresis=d.avg_scale.hysteresis;
    v.avg_scale.segments=d.avg_scale.segments;
    v.act_scale.low=d.act_scale.low;
    v.act_scale.step=d.act_scale.step;
    v.act_scale.hysteresis=d.act_scale.hysteresis;
    v.act_scale.segments=d.act_scale.segments;
    v.tone_scale.low=d.tone_scale.low;
    v.tone_scale.high=d.tone_scale.high;
    v.tone_scale.min_hz=d.tone_scale.min_hz;
    v.tone_scale.max_hz=d.tone_scale.max_hz;
    v.tone_scale.squelch=d.tone_scale.squelch;
}
#elif defined(__ARM_ARCH_6M__)
// Constant initialization only. Keep the single source template within PPMA.
__attribute__((section(".rodata.ui.external_app.neptun_indicator.default_entry"),used))
static constexpr Entry entry_template{Entry::DefaultTag{}};
static __attribute__((noipa)) const Entry& entry_defaults(){return entry_template;}
inline __attribute__((noipa)) Entry::Entry():Entry(entry_defaults()) {}
#endif
// Preserve full object lifetimes and two nonoverlapping slices.
template<size_t N> class EntryBanks {
    static_assert(N>0&&N<=std::numeric_limits<size_t>::max()/2/sizeof(Entry),"entry banks extent");
public:
    // User-provided constructor prevents a redundant outer zero pass.
    // Each Entry still executes its complete default initialization.
    EntryBanks(){}
    Entry* active(){return values_;}
    Entry* draft(){return values_+N;}
    const Entry* active()const{return values_;}
    const Entry* draft()const{return values_+N;}
private:
    Entry values_[2*N];
};
// One forward assignment loop; the caller retains all validation.
NEPTUN_EDIT_SHARED inline void copy_entries(Entry* dst,const Entry* src,size_t count){
#if defined(NEPTUN_RF_CAL_ROLE)
    for(size_t i=0;i<count;++i)dst[i]=src[i];
#else
    static_assert(std::is_trivially_copyable<Entry>::value,"exact entry representation copy");
    // All production call sites use validated bounded, disjoint or same entry banks.
    if(count)std::memmove(dst,src,count*sizeof(Entry));
#endif
}
#if defined(NEPTUN_RF_CAL_ROLE)
inline constexpr uint16_t settle_min=5;
#else
// Wire slot 0 is the explicit 0.5-ms bench setting. Existing integer
// encodings 1..200 and factory 20 retain the stable G05 interpretation.
inline constexpr uint16_t settle_min=0;
#endif
constexpr bool valid_settle(uint16_t v){
#if defined(NEPTUN_RF_CAL_ROLE)
    return v>=settle_min&&v<=200;
#else
    return v<=200;
#endif
}
NEPTUN_EDIT_SHARED inline bool valid_gain(const Entry& e){return e.lna<=40&&e.lna%8==0&&e.vga<=62&&e.vga%2==0&&valid_settle(e.settle_ms)&&band_plan::valid(e.rf);}
struct Profile {
    Name name{};
    uint64_t generation{},revision{};
    Entry* entries{};
    size_t count{},capacity{};
};
NEPTUN_EDIT_SHARED inline bool buffer_ok(const Entry* p,size_t cap){
    if(!cap)return p==nullptr;
    if(!p||cap>std::numeric_limits<size_t>::max()/sizeof(Entry))return false;
    const auto start=reinterpret_cast<uintptr_t>(p);
    return cap*sizeof(Entry)<=std::numeric_limits<uintptr_t>::max()-start;
}
NEPTUN_EDIT_SHARED inline bool separate(const Entry* a,size_t an,const Entry* b,size_t bn){
    if(!buffer_ok(a,an)||!buffer_ok(b,bn))return false;
    if(!an||!bn)return true;
    const auto x=reinterpret_cast<uintptr_t>(a),y=reinterpret_cast<uintptr_t>(b);
    return x+an*sizeof(Entry)<=y||y+bn*sizeof(Entry)<=x;
}
NEPTUN_EDIT_SHARED inline bool metadata_valid(const Profile& p,neptun_core::Hz lo,neptun_core::Hz hi){
    return p.name.valid()&&p.generation&&p.revision&&neptun_core::valid_domain(lo,hi)&&
        p.count<=p.capacity&&buffer_ok(p.entries,p.capacity);
}
NEPTUN_EDIT_SHARED inline bool unique_ids(const Profile& p){
    // Caller has proved metadata_valid and all entries are initialized.
    for(size_t i=0;i<p.count;++i)
        for(size_t j=0;j<i;++j)if(p.entries[j].settings.id==p.entries[i].settings.id)return false;
    return true;
}
NEPTUN_EDIT_SHARED inline bool valid(const Profile& p,neptun_core::Hz lo,neptun_core::Hz hi){
    if(!metadata_valid(p,lo,hi))return false;
    for(size_t i=0;i<p.count;++i){
        const auto& e=p.entries[i];
        if(!valid_gain(e)||!e.name.valid()||e.settings.profile_generation!=p.generation||!settings_validation::valid(e.settings,lo,hi))return false;
    }
    return unique_ids(p);
}
enum class Result:uint8_t { Ok, Invalid, Busy, Conflict, Capacity, NoDraft, Running, Exhausted };
class Editor {
public:
    // All members below have explicit default initializers; do not
    // value-zero the entire object a second time before constructing them.
    Editor(){}
    Editor(const Editor&)=delete;
    Editor& operator=(const Editor&)=delete;
    NEPTUN_EDIT_SHARED Result begin(const Profile& active,Entry* storage,size_t capacity,neptun_core::Hz lo,neptun_core::Hz hi){
        if(open_)return Result::Busy;
        if(!valid(active,lo,hi)||!separate(active.entries,active.capacity,storage,capacity))return Result::Invalid;
        if(active.count>capacity)return Result::Capacity;
        copy_entries(storage,active.entries,active.count);
        draft_={active.name,active.generation,active.revision,storage,active.count,capacity};
        original_=active.entries;original_capacity_=active.capacity;lo_=lo;hi_=hi;open_=true;
        return Result::Ok;
    }
#if defined(__ARM_ARCH_6M__) && !defined(NEPTUN_RF_CAL_ROLE)
    __attribute__((noipa))
#endif
    const Profile* draft() const{return open_?&draft_:nullptr;}
    NEPTUN_EDIT_SHARED Result rename(std::string_view name){
        if(!open_)return Result::NoDraft;
        return draft_.name.assign(name)?Result::Ok:Result::Invalid;
    }
    NEPTUN_EDIT_SHARED Result replace(size_t index,const Entry& entry){
        if(!open_)return Result::NoDraft;
        if(index>=draft_.count||!acceptable(entry))return Result::Invalid;
        for(size_t j=0;j<draft_.count;++j)
            if(j!=index&&draft_.entries[j].settings.id==entry.settings.id)return Result::Invalid;
        draft_.entries[index]=entry;return Result::Ok;
    }
    NEPTUN_EDIT_SHARED Result append(const Entry& entry){
        if(!open_)return Result::NoDraft;
        if(draft_.count==draft_.capacity)return Result::Capacity;
        if(!acceptable(entry))return Result::Invalid;
        for(size_t i=0;i<draft_.count;++i)if(draft_.entries[i].settings.id==entry.settings.id)return Result::Invalid;
        draft_.entries[draft_.count++]=entry;return Result::Ok;
    }
    NEPTUN_EDIT_SHARED Result remove(size_t index){
        if(!open_)return Result::NoDraft;
        if(index>=draft_.count)return Result::Invalid;
        for(size_t i=index+1;i<draft_.count;++i)draft_.entries[i-1]=draft_.entries[i];
        draft_.entries[--draft_.count]={};return Result::Ok;
    }
    NEPTUN_EDIT_SHARED Result defaults(){
        if(!open_)return Result::NoDraft;
        for(size_t i=0;i<draft_.count;++i){
            auto& old=draft_.entries[i];
            Entry item{};
            item.name=old.name;
            item.settings.profile_generation=old.settings.profile_generation;
            item.settings.id=old.settings.id;
            item.settings.range=old.settings.range;
            item.settings.max_age_us=1000000;
            old=item;
        }
        return Result::Ok;
    }
    NEPTUN_EDIT_SHARED Result commit(Profile& active,bool stopped){
        if(!open_)return Result::NoDraft;
        if(!stopped)return Result::Running;
        if(active.generation!=draft_.generation||active.revision!=draft_.revision||
           active.entries!=original_||active.capacity!=original_capacity_)return Result::Conflict;
        if(active.revision==UINT64_MAX)return Result::Exhausted;
        if(draft_.count>active.capacity)return Result::Capacity;
        if(!valid(active,lo_,hi_)||!valid(draft_,lo_,hi_)||
           !separate(active.entries,active.capacity,draft_.entries,draft_.capacity))return Result::Invalid;
        copy_entries(active.entries,draft_.entries,draft_.count);
        for(size_t i=draft_.count;i<active.count;++i)active.entries[i]={};
        active.name=draft_.name;active.count=draft_.count;++active.revision;
        cancel();return Result::Ok;
    }
    void cancel(){open_=false;draft_={};original_=nullptr;original_capacity_=0;}
private:
    NEPTUN_EDIT_SHARED bool acceptable(const Entry& e)const{
        return valid_gain(e)&&e.name.valid()&&e.settings.profile_generation==draft_.generation&&settings_validation::valid(e.settings,lo_,hi_);
    }
    Profile draft_{};
    Entry* original_{};
    size_t original_capacity_{};
    neptun_core::Hz lo_{},hi_{};
    bool open_{};
};
// Borrow the selected entry only from the current isolated draft.
// Caller must retire the RX lease before changing/cancelling the draft or
// reusing its storage. This function does not grant a hardware lease.
NEPTUN_EDIT_SHARED inline const Entry* preview_entry(const Profile& active,const Editor& editor,
            size_t index,neptun_core::Hz lo,neptun_core::Hz hi){
    const auto* draft=editor.draft();
    if(!draft||index>=draft->count||draft->count!=active.count||
       draft->generation!=active.generation||draft->revision!=active.revision||
       !separate(active.entries,active.capacity,draft->entries,draft->capacity)||
       !valid(*draft,lo,hi))return nullptr;
    return draft->entries+index;
}
#undef NEPTUN_EDIT_SHARED
} // namespace neptun_indicator::profiles

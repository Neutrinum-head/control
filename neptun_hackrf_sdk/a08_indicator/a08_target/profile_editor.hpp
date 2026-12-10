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
struct Entry {Name name{};c::Settings settings{};bool enabled{};uint8_t lna{16},vga{16};bool amp{};uint16_t settle_ms{20};band_plan::Config rf{};
#if defined(__ARM_ARCH_6M__)
    struct DefaultTag {};
    constexpr explicit Entry(DefaultTag) {}
    __attribute__((noipa)) Entry();
#endif
};
#if defined(__ARM_ARCH_6M__)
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
    for(size_t i=0;i<count;++i)dst[i]=src[i];
}
NEPTUN_EDIT_SHARED inline bool valid_gain(const Entry& e){return e.lna<=40&&e.lna%8==0&&e.vga<=62&&e.vga%2==0&&e.settle_ms>=5&&e.settle_ms<=200&&band_plan::valid(e.rf);}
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
NEPTUN_EDIT_SHARED inline bool valid(const Profile& p,neptun_core::Hz lo,neptun_core::Hz hi){
    if(!p.name.valid()||!p.generation||!p.revision||!neptun_core::valid_domain(lo,hi)||
       p.count>p.capacity||!buffer_ok(p.entries,p.capacity))return false;
    for(size_t i=0;i<p.count;++i){
        const auto& e=p.entries[i];
        if(!valid_gain(e)||!e.name.valid()||e.settings.profile_generation!=p.generation||!settings_validation::valid(e.settings,lo,hi))return false;
        for(size_t j=0;j<i;++j)if(p.entries[j].settings.id==e.settings.id)return false;
    }
    return true;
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

// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#if defined(LPC43XX_M0) || defined(HP03_M0_NAMESPACE_TEST)
namespace ui::external_app::neptun_ui_lab::fac {
#else
namespace fac {
#endif
constexpr unsigned version=4;
constexpr uint32_t seed=2166136261u;
inline uint32_t fingerprint(uint32_t v,const uint8_t* p,unsigned n){
    while(n--)v=(v^*p++)*16777619u;
    return v;
}
template<class Char,class Name> void marker_path(Char (&out)[80],unsigned state,const Name* leaf){
    const auto base=u"/NEPTUN/HUNTER/PICKS/";
    unsigned i=0;
    while(base[i]){out[i]=Char(base[i]);++i;}
    out[i++]=Char(state<10?'0'+state:'A'+state-10);
    while(*leaf&&i<79)out[i++]=Char(*leaf++);
    out[i]=0;
}
enum class Ignore:uint8_t {unknown=0,no=1,yes=2};
enum class Filter:uint8_t {all=0,exclude=1,only=2};
constexpr bool accepts(Filter f,unsigned v){
    return v<=2 && (f==Filter::all||unsigned(f)==v);
}
template<class List> inline uint16_t classify(const List& list,uint32_t khz,bool trusted){
    return uint16_t(!trusted?Ignore::unknown:list.find(khz)<0?Ignore::no:Ignore::yes);
}
// Queued edits apply only at a producer barrier, never on a UI keypress.
struct Edit {
    uint32_t key=0,tolerance=0;
    bool remove=false;
    bool pending()const{return key!=0;}
    bool request(uint32_t k,uint32_t t,bool erase){
        if(!k||pending())return false;
        key=k;tolerance=t;remove=erase;return true;
    }
    template<class List> bool apply(List& list){
        if(!pending())return false;
        const auto k=key;key=0;
        if(!remove)return list.toggle(k,tolerance);
        // For exact removal, do not substitute another overlapping entry.
        for(unsigned i=0;i<list.count;++i)
            if(list.rows[i].khz==k&&list.rows[i].tolerance==tolerance)return list.erase(i);
        return false;
    }
};
}

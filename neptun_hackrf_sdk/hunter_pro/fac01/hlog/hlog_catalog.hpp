// SPDX-License-Identifier: GPL-2.0-or-later
// Bounded sorted directory windows. The caller supplies verified session RTC or unknown.
#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
#if defined(LPC43XX_M0) || defined(HP03_M0_NAMESPACE_TEST)
namespace ui::external_app::neptun_ui_lab::neptun::hlog {
#else
namespace neptun::hlog {
#endif
enum class Sort : uint8_t { newest, oldest };
enum class Side : uint8_t { all, after, before, at_or_after };
struct CatalogKey {
    char name[48]{}; // full scoped NHJ basename, not a display stem
    uint32_t date=0,time=0;
    bool rtc=false;
};
inline int compare(const CatalogKey& a,const CatalogKey& b,Sort sort) {
    // Unknown dates always last. Stable name tie-break in both directions.
    if(a.rtc!=b.rtc)return a.rtc?-1:1;
    if(a.rtc){
        int d=0;
        if(a.date!=b.date)d=a.date<b.date?-1:1;
        else if(a.time!=b.time)d=a.time<b.time?-1:1;
        if(d)return sort==Sort::newest?-d:d;
    }
    return std::strcmp(a.name,b.name);
}
// Row must contain a CatalogKey named key; summary and other metadata are opaque.
// One pass per page, O(N * Capacity), O(Capacity) RAM, no limit on archive size.
// For a backward page, retain the last Capacity predecessors in ascending display order.
// Caller must enumerate every matching directory entry exactly once per scan.
template<class Row,unsigned Capacity> class CatalogPage {
public:
    static_assert(Capacity>0,"non-empty catalog viewport");
    void begin(Sort sort,Side side=Side::all,const CatalogKey* anchor=nullptr) {
        sort_=sort;side_=side;anchor_=anchor?*anchor:CatalogKey{};
        count_=total_=rank_=0;anchor_seen_=false;ok_=side==Side::all||anchor!=nullptr;
    }
    bool feed(const Row& row) {
        if(!ok_||total_==UINT32_MAX)return ok_=false;
        ++total_;
        const int rel=side_==Side::all?0:compare(row.key,anchor_,sort_);
        if(rel<0)++rank_;
        if(side_!=Side::all&&rel==0)anchor_seen_=true;
        if((side_==Side::after&&rel<=0)||(side_==Side::before&&rel>=0)||(side_==Side::at_or_after&&rel<0))return true;
        unsigned pos=0;while(pos<count_&&compare(rows_[pos].key,row.key,sort_)<0)++pos;
        if(pos<count_&&compare(rows_[pos].key,row.key,sort_)==0)return ok_=false; // duplicate full key in page
        if(count_<Capacity){for(unsigned i=count_;i>pos;--i)rows_[i]=rows_[i-1];rows_[pos]=row;++count_;}
        else if(side_==Side::before){
            if(pos){for(unsigned i=1;i<pos;++i)rows_[i-1]=rows_[i];rows_[pos-1]=row;}
        }else if(pos<Capacity){for(unsigned i=Capacity-1;i>pos;--i)rows_[i]=rows_[i-1];rows_[pos]=row;}
        return true;
    }
    bool finish(bool enumeration_ok) {
        ok_=ok_&&enumeration_ok&&((side_!=Side::after&&side_!=Side::before)||anchor_seen_);if(!ok_){count_=total_=rank_=0;}
        return ok_;
    }
    unsigned count()const{return count_;}
    uint32_t total()const{return total_;}
    uint32_t first()const{
        if(side_==Side::before)return rank_-count_;
        if(side_==Side::after)return rank_+1; // caller anchor must exist in unchanged directory
        if(side_==Side::at_or_after)return rank_;
        return 0;
    }
    Row& mutable_row(unsigned n){return rows_[n];}
    const Row& row(unsigned n)const{return rows_[n];}
    bool ok()const{return ok_;}
private:
    CatalogKey anchor_{};Sort sort_=Sort::newest;Side side_=Side::all;
    unsigned count_=0;uint32_t total_=0,rank_=0;bool ok_=false,anchor_seen_=false;
    Row rows_[Capacity]{};
};
}

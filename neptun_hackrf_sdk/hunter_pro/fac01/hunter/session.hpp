// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "history.hpp"
#include "notification_sequence.hpp"
#if defined(LPC43XX_M0) || defined(HP03_M0_NAMESPACE_TEST)
namespace ui::external_app::neptun_ui_lab::hunter_pro::p03 {
#else
namespace hunter_pro::p03 {
#endif
struct IgnoreEntry{uint32_t khz=0,tolerance=0;};
struct IgnoreList{
    static constexpr unsigned capacity=128;
    IgnoreEntry rows[capacity]{};
    uint32_t count=0;
    int find(uint32_t khz)const{
        unsigned best=count;uint32_t delta_best=UINT32_MAX;
        for(unsigned i=0;i<count;++i){const auto& r=rows[i];uint32_t d=khz>r.khz?khz-r.khz:r.khz-khz;
            if(d<=r.tolerance&&d<delta_best){best=i;delta_best=d;}}
        return best==count?-1:int(best);
    }
    bool valid()const{if(count>capacity)return false;for(unsigned i=0;i<count;++i)if(rows[i].khz<10000||rows[i].khz>7100000||rows[i].tolerance>10000)return false;return true;}
    bool erase(unsigned i){if(i>=count)return false;for(unsigned k=i+1;k<count;++k)rows[k-1]=rows[k];rows[--count]={};return true;}
    bool toggle(uint32_t khz,uint32_t tolerance){int i=find(khz);if(i>=0)return erase(unsigned(i));if(count>=capacity)return false;rows[count++]={khz,tolerance};return true;}
};
// USER scan exclusions. Fixed boundaries in kHz; half-open intervals.
struct ManualFilters {
    struct Range {uint32_t lo=0,hi=0;};
    Range user[3]{};
    uint32_t enabled=0;
    static bool bounds(const Range& r){return r.lo>=10000u&&r.lo<r.hi&&r.hi<=7100000u;}
    bool valid()const{
        if(enabled&~7u)return false;
        for(unsigned i=0;i<3;++i){const auto& r=user[i];
            if(!bounds(r)&&((enabled&(1u<<i))||r.lo||r.hi))return false;}
        return true;
    }
    bool hidden(uint32_t k)const{
        for(unsigned i=0;i<3;++i)if((enabled&(1u<<i))&&k>=user[i].lo&&k<user[i].hi)return true;
        return false;
    }
};
static_assert(sizeof(ManualFilters)==28,"manual settings layout");
inline uint8_t stop_causes(uint32_t count,uint32_t fifo,uint32_t omitted){
    return uint8_t((count>=256u?1u:0u)|(fifo?2u:0u)|(omitted?4u:0u));
}
enum class Presence : uint16_t {unknown=0,present=0x4000,absent=0x8000};
// Shared state arithmetic: keep exact F8.8 behavior for both layouts.
inline bool update_presence(uint16_t& bits,const p02::Observation& e,bool same_frame){
    const int64_t x=int64_t(e.db10)-e.bg10;
    unsigned excess=x<0?0u:x>0x3fff?0x3fffu:unsigned(x);
    if(same_frame&&(bits&0xc000u)==uint16_t(Presence::present)&&excess<(bits&0x3fffu))excess=bits&0x3fffu;
    const uint16_t v=uint16_t(Presence::present)|uint16_t(excess);
    if(bits==v)return false;
    bits=v;return true;
}
struct SessionRecord{
    p02::Record record{};
    int32_t bg10=0;uint32_t epoch=0,last_frame=0;
    unsigned excess10()const{return record.reserved&0x3fffu;}
    Presence presence()const{return static_cast<Presence>(record.reserved&0xc000u);}
    bool mark(Presence p){const uint16_t v=uint16_t(p)|uint16_t(excess10());if(record.reserved==v)return false;record.reserved=v;return true;}
    bool observe(const p02::Observation& e,bool same_frame){return update_presence(record.reserved,e,same_frame);}
    static bool fits(const p02::Observation&){return true;}
    uint32_t frequency()const{return record.khz;}
    uint16_t bin_index()const{return record.bin;}
    int32_t background()const{return bg10;}
    p02::Record snapshot()const{return record;}
    int32_t peak()const{return record.db10;}
    uint32_t first_time()const{return record.tick_ms;}
    uint32_t last_time()const{return record.last_tick_ms;}
    void set_last(uint32_t t){record.last_tick_ms=t;p02::saturating_inc(record.hits);}
    void set_peak(const p02::Observation& e){record.db10=e.db10;record.width_khz=e.width_khz;bg10=e.bg10;}
    void init(const p02::Observation& e){*this={};record.khz=e.khz;record.bin=e.bin;record.tick_ms=record.last_tick_ms=e.session_ms;record.hits=1;epoch=e.epoch;last_frame=e.frame;set_peak(e);}
    bool visible(unsigned threshold,uint32_t gain_epoch,uint32_t filters=0)const{
        // Display quantized to 0.1 dB; a value equal after quantization is retained.
        return epoch==gain_epoch&&excess10()>=threshold*10u&&!band_hidden(record.khz,filters);
    }
};
// RAM-only compact row. Explicit aligned fields, no packed or wire ABI.
// Frequency key keeps 1 kHz resolution. All counters/timestamps remain exact.
// Width domain is the qualified single-window geometry; background has an
// explicit checked representation. Unsupported values are counted, never wrapped.
struct CompactSessionRecord{
    uint32_t key=0,tick_ms=0,last_tick_ms=0,hits=0,epoch=0,last_frame=0;
    uint16_t width_bin=0,reserved=0;
    int16_t db10=0,bg10=0;
    static bool fits(const p02::Observation& e){return e.width_khz<=10000u&&e.bg10>=INT16_MIN&&e.bg10<=INT16_MAX;}
    uint32_t frequency()const{return key&0x7fffffu;}
    uint16_t bin_index()const{return uint16_t((key>>23)|((uint32_t(width_bin)>>14)<<9));}
    uint32_t width()const{return width_bin&0x3fffu;}
    int32_t background()const{return bg10;}
    int32_t peak()const{return db10;}
    uint32_t first_time()const{return tick_ms;}
    uint32_t last_time()const{return last_tick_ms;}
    unsigned excess10()const{return reserved&0x3fffu;}
    Presence presence()const{return static_cast<Presence>(reserved&0xc000u);}
    bool mark(Presence p){const uint16_t v=uint16_t(p)|uint16_t(excess10());if(reserved==v)return false;reserved=v;return true;}
    bool observe(const p02::Observation& e,bool same_frame){return update_presence(reserved,e,same_frame);}
    bool visible(unsigned threshold,uint32_t gain_epoch,uint32_t filters=0)const{return epoch==gain_epoch&&excess10()>=threshold*10u&&!band_hidden(frequency(),filters);}
    void set_last(uint32_t t){last_tick_ms=t;p02::saturating_inc(hits);}
    void set_peak(const p02::Observation& e){db10=int16_t(e.db10);bg10=int16_t(e.bg10);width_bin=uint16_t((width_bin&0xc000u)|e.width_khz);}
    void init(const p02::Observation& e){*this={};key=e.khz|(uint32_t(e.bin&511u)<<23);width_bin=uint16_t(uint32_t(e.bin>>9)<<14);tick_ms=last_tick_ms=e.session_ms;hits=1;epoch=e.epoch;last_frame=e.frame;set_peak(e);}
    p02::Record snapshot()const{p02::Record r{};r.khz=frequency();r.bin=bin_index();r.tick_ms=tick_ms;r.last_tick_ms=last_tick_ms;r.hits=hits;r.db10=db10;r.width_khz=width();r.reserved=reserved;return r;}
};
static_assert(sizeof(CompactSessionRecord)==32&&alignof(CompactSessionRecord)==4,"compact RAM row layout");
// Shared aggregate semantics for the RAM store and a bounded archive reducer.
inline bool valid_observation(const p02::Observation& e){
    return e.khz>=10000&&e.khz<=7100000&&e.db10>=-4000&&e.db10<=200&&e.bin<p02::fft_n;
}
template<class Row> inline bool match_distance(const Row& r,const p02::Observation& e,uint32_t merge,uint32_t& best){
    if(r.epoch!=e.epoch)return false;
    const uint32_t f=r.frequency(),d=e.khz>f?e.khz-f:f-e.khz;
    if(d>=best||(!merge&&r.bin_index()!=e.bin))return false;
    best=d;return true;
}
template<class Row> inline bool update_aggregate(Row& row,const p02::Observation& e){
    bool changed=row.observe(e,row.last_frame==e.frame);
    if(row.last_frame!=e.frame){row.last_frame=e.frame;
        changed=changed||((row.last_time()-row.first_time())/1000!=(e.session_ms-row.first_time())/1000);row.set_last(e.session_ms);}
    if(e.db10>row.peak()){row.set_peak(e);changed=true;}
    return changed;
}
// A fixed-capacity segmented row arena: four resident pages and four
// reversible heap pages. No changes to record fields or store semantics.
// Only the UI owner acquires/releases pages, never an ISR or DSP thread.
struct PagedRows {
    struct Page { CompactSessionRecord rows[32]{}; };
    static constexpr unsigned resident_count=4,page_count=8;
    Page resident[resident_count]{};
    Page* pages[page_count]{};
    PagedRows()=default;
    PagedRows(const PagedRows&)=delete;
    PagedRows& operator=(const PagedRows&)=delete;
    CompactSessionRecord& operator[](unsigned i){return pages[i>>5]->rows[i&31u];}
    const CompactSessionRecord& operator[](unsigned i)const{return pages[i>>5]->rows[i&31u];}
    template<class Free> void release(Free free_page){
        for(unsigned i=resident_count;i<page_count;++i){if(pages[i]){free_page(pages[i]);pages[i]=nullptr;}}
        for(unsigned i=0;i<resident_count;++i)pages[i]=nullptr;
    }
    template<class Alloc,class Free,class Reserve> bool acquire(Alloc alloc_page,Free free_page,Reserve reserve_ok){
        for(auto* p:pages)if(p)return false;
        for(unsigned i=0;i<resident_count;++i)pages[i]=&resident[i];
        for(unsigned i=resident_count;i<page_count;++i){
            pages[i]=alloc_page();
            if(!pages[i]||!reserve_ok()){release(free_page);return false;}
        }
        return true;
    }
};
static_assert(sizeof(PagedRows::Page)==1024,"page size");
template<class Row,class Rows=Row[256],unsigned Capacity=256> struct BasicSessionStore{

    static constexpr unsigned capacity=Capacity;
    Rows rows{};
    uint32_t count=0,omitted=0,revision=0;
    void reset(){count=0;omitted=0;revision=0;}
    bool ingest(const p02::Observation& e,uint32_t merge){
        if(!valid_observation(e))return false;
        if(!Row::fits(e)){p02::saturating_inc(omitted);return false;}
        // Fixed anchor and gain epoch, nearest eligible entry; separate
        // epochs avoid comparing peak powers measured with different gains.
        unsigned j=count;uint32_t best=merge+1;
        for(unsigned k=0;k<count;++k)if(match_distance(rows[k],e,merge,best))j=k;
        if(j==count){
            if(count>=capacity){p02::saturating_inc(omitted);return false;}
            auto& r=rows[count++];r.init(e);(void)r.observe(e,false);++revision;return true;
        }
        const bool changed=update_aggregate(rows[j],e);
        if(changed)++revision;
        return changed;
    }
    // Bounded LIVE cache only. Caller must first stage the complete input
    // in the independent observation journal. Eviction does not change that
    // journal or its exact offline aggregate. Counts here are cache-local.
    bool ingest_cache(const p02::Observation& e,uint32_t merge){
        if(!valid_observation(e)||!Row::fits(e)){p02::saturating_inc(omitted);return false;}
        unsigned j=count;uint32_t best=merge+1;
        for(unsigned k=0;k<count;++k)if(match_distance(rows[k],e,merge,best))j=k;
        if(j<count){const bool changed=update_aggregate(rows[j],e);if(changed)++revision;return changed;}
        if(count==capacity){for(unsigned k=1;k<count;++k)rows[k-1]=rows[k];--count;}
        auto& r=rows[count++];r.init(e);(void)r.observe(e,false);++revision;return true;
    }
    // Records remain append-only; display newest first without moving them.
    // UINT32_MAX requests the count; share the same visibility predicate and traversal.
    __attribute__((noinline,noipa)) unsigned display_index(unsigned ordinal,bool all,unsigned threshold,uint32_t epoch,uint32_t filters=0,const ManualFilters* manual=nullptr)const{
        if(all)return ordinal==UINT32_MAX?count:ordinal<count?count-1-ordinal:count;
        unsigned n=0;
        for(unsigned j=count;j;){--j;if(rows[j].visible(threshold,epoch,filters)&&(!manual||!manual->hidden(rows[j].frequency()))){if(n==ordinal)return j;++n;}}
        return ordinal==UINT32_MAX?n:count;
    }
    bool unknown(){
        bool changed=false;for(unsigned i=0;i<count;++i)changed=rows[i].mark(Presence::unknown)||changed;
        if(changed)++revision;
        return changed;
    }
    // Positive observations survive incomplete frames. Absence is only inferred
    // when a complete valid result covers the entire match tolerance, not from age.
    bool coverage(uint32_t lo,uint32_t hi,uint32_t epoch,uint32_t frame,uint32_t merge,bool complete){
        if(!frame||hi<=lo)return false;
        bool changed=false;
        for(unsigned i=0;i<count;++i){
            auto& r=rows[i];const uint32_t k=r.frequency();
            if(r.epoch!=epoch||k<lo||k>=hi||r.last_frame>=frame)continue;
            const bool covered=k-lo>=merge&&hi-k>merge;
            changed=r.mark(complete&&covered?Presence::absent:Presence::unknown)||changed;
        }
        if(changed)++revision;
        return changed;
    }
};
// Bounded display-only cache. The archive owner must stage every observation
// before calling ingest_cache(). No global TOP-N or complete-history claim.
// Rank by latest observed level, not the all-time maximum. A new gain epoch
// starts a new display context; the independent archive retains all epochs.
struct TopLiveRow:CompactSessionRecord {
    int16_t latest_db10=0;
    uint16_t latest_width_khz=0;
    void init(const p02::Observation& e){CompactSessionRecord::init(e);latest_db10=int16_t(e.db10);latest_width_khz=uint16_t(e.width_khz);}
    p02::Record snapshot()const{auto r=CompactSessionRecord::snapshot();r.db10=latest_db10;r.width_khz=latest_width_khz;return r;}
};
static_assert(sizeof(TopLiveRow)==36,"display row size");
struct TopSessionStore:BasicSessionStore<TopLiveRow,TopLiveRow[20],20> {
    // Weakest first, strongest last. Existing display_index traverses backwards.
    static bool weaker(const TopLiveRow& a,const TopLiveRow& b){
        if(a.latest_db10!=b.latest_db10)return a.latest_db10<b.latest_db10;
        return a.last_frame<b.last_frame;
    }
    bool ingest_cache(const p02::Observation& e,uint32_t merge){
        if(!valid_observation(e)||!TopLiveRow::fits(e)){p02::saturating_inc(omitted);return false;}
        // Epoch changes invalidate comparisons of levels at different gains.
        // The caller owns the current ordered stream; archive staging precedes this.
        if(count&&rows[0].epoch!=e.epoch){count=0;++revision;}
        unsigned j=count;uint32_t best=merge+1;
        for(unsigned k=0;k<count;++k)if(match_distance(rows[k],e,merge,best))j=k;
        if(j<count){
            auto& r=rows[j];const auto old=r.latest_db10;
            const bool same=r.last_frame==e.frame;
            (void)update_aggregate(r,e);
            if(!same||e.db10>old){r.latest_db10=int16_t(e.db10);r.latest_width_khz=uint16_t(e.width_khz);}
        }else{
            TopLiveRow r{};r.init(e);(void)r.observe(e,false);
            if(count<capacity)rows[j=count++]=r;
            else {
                // A new observation is eligible to replace an absent/unknown
                // row even if its measured level is lower. Never discard archive data.
                j=capacity;
                for(unsigned k=0;k<count;++k)if(rows[k].presence()!=Presence::present){j=k;break;}
                if(j==capacity){if(!weaker(rows[0],r))return false;j=0;}
                rows[j]=r;
            }
        }
        // Bounded insertion of the single modified row; no global full sort.
        const auto r=rows[j];
        while(j&&weaker(r,rows[j-1])){rows[j]=rows[j-1];--j;}
        while(j+1<count&&weaker(rows[j+1],r)){rows[j]=rows[j+1];++j;}
        rows[j]=r;++revision;return true;
    }
};
static_assert(sizeof(TopSessionStore)==732,"20-row fixed display cache");
using SessionStore=BasicSessionStore<SessionRecord>;
using CompactSessionStore=BasicSessionStore<CompactSessionRecord>;
using PagedSessionStore=BasicSessionStore<CompactSessionRecord,PagedRows>;
static_assert(sizeof(void*)!=4||sizeof(PagedSessionStore)==4140,"M0 paged arena size");
static_assert(sizeof(SessionStore)==10252,"legacy reference size");
static_assert(sizeof(CompactSessionStore)==8204,"compact arena size");
// Current, valid completed learning only: stale mailbox snapshots cannot advance RX.
inline bool learned(const p02::Status& r,uint32_t seq){
    return r.settings_id==seq&&r.raw_valid&&r.state!=p02::State::invalid&&r.reference_count>=16&&r.baseline_floor>0;
}
struct SavedState{
    uint32_t magic=0x384e544eu,version=2,generation=0;
    Settings settings{};IgnoreList ignores{};
    uint32_t filters=0,crc=0;
    uint32_t checksum_prefix(unsigned length)const{
        const auto* b=reinterpret_cast<const uint8_t*>(this);uint32_t c=0xffffffffu;
        for(unsigned i=0;i<length;++i){c^=b[i];for(unsigned k=0;k<8;++k)c=(c>>1)^((c&1u)?0xedb88320u:0);}
        return ~c;
    }
    uint32_t checksum()const{return checksum_prefix(offsetof(SavedState,crc));}
    void prepare(uint32_t next,const Settings& s,const IgnoreList& i,uint32_t mask=0){
        magic=0x384e544eu;version=2;generation=next;settings=s;ignores=i;filters=mask;crc=checksum();
    }
    bool valid()const{return magic==0x384e544eu&&version==2&&!(filters&~filter_all)&&settings.valid()&&ignores.valid()&&crc==checksum();}
    // V1 has its CRC where V2 stores the filter mask. The exact V1 prefix is unchanged.
    bool upgrade_legacy(){
        if(magic!=0x384e544eu||version!=1||!settings.valid()||!ignores.valid()||
           filters!=checksum_prefix(offsetof(SavedState,filters)))return false;
        version=2;filters=0;crc=checksum();return true;
    }
};
// Preserve exact V1/V2 bytes and rollback files. V3 owns a V2 prefix and
// validates both the old CRC and all newly added range settings.
struct SavedStateV3 {
    SavedState base{};
    ManualFilters manual{};
    uint32_t version=3,crc=0;
    uint32_t checksum()const{
        const auto* b=reinterpret_cast<const uint8_t*>(this);uint32_t c=0xffffffffu;
        for(unsigned i=0;i<offsetof(SavedStateV3,crc);++i){c^=b[i];for(unsigned k=0;k<8;++k)c=(c>>1)^((c&1u)?0xedb88320u:0);}
        return ~c;
    }
    bool valid()const{return version==3&&base.valid()&&manual.valid()&&crc==checksum();}
    void upgrade(){manual={};version=3;crc=checksum();}
    void prepare(uint32_t next,const Settings& s,const IgnoreList& i,uint32_t mask,const ManualFilters& ranges){
        base.prepare(next,s,i,mask);manual=ranges;version=3;crc=checksum();
    }
};
static_assert(offsetof(SavedStateV3,manual)==sizeof(SavedState),"V2 prefix");
static_assert(sizeof(SavedStateV3)==sizeof(SavedState)+36,"V3 envelope layout");
static_assert(sizeof(SavedStateV3)==offsetof(SavedStateV3,crc)+4,"V3 tail");
// V4 retains the validated V3 prefix and adds a sound preference.
struct SavedStateV4 {
    SavedStateV3 prior{};
    uint32_t version=4, sound=0, crc=0;
    uint32_t checksum()const{
        const auto* b=reinterpret_cast<const uint8_t*>(this);uint32_t c=0xffffffffu;
        for(unsigned i=0;i<offsetof(SavedStateV4,crc);++i){c^=b[i];for(unsigned k=0;k<8;++k)c=(c>>1)^((c&1u)?0xedb88320u:0);}
        return ~c;
    }
    bool valid()const{return version==4&&prior.valid()&&sound<=2u&&crc==checksum();}
    void upgrade(){version=4;sound=0;crc=checksum();}
    void prepare(uint32_t next,const Settings& s,const IgnoreList& i,uint32_t mask,const ManualFilters& ranges,neptun_notification::Mode mode){
        prior.prepare(next,s,i,mask,ranges);version=4;sound=uint8_t(mode);crc=checksum();
    }
};
static_assert(sizeof(SavedStateV4)==sizeof(SavedStateV3)+12,"V4 layout");
static_assert(sizeof(SavedStateV4)==offsetof(SavedStateV4,crc)+4,"V4 tail");
static_assert(sizeof(SessionRecord)==40,"RAM budget");
static_assert(sizeof(SavedState)==offsetof(SavedState,crc)+4,"persistent layout");
static_assert(offsetof(SavedState,filters)==12+sizeof(Settings)+sizeof(IgnoreList),"legacy layout");
}

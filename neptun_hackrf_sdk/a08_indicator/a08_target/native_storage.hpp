// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Native FatFs I/O, same SDK interface as qualified SPECTRUM recording.
#include "profile_storage.hpp"
#include "rf_observation.hpp"
#include "spectral_selection.hpp"
#include "practical_matrix.hpp"
#include <memory>
#include <new>
namespace neptun_indicator::native_storage {
namespace store=profile_storage;
namespace pe=profiles;

// Use the pinned ChibiOS heap directly on M0: ordinary SDK new panics
// on allocation failure and the nothrow C++ overloads are absent from
// the stock firmware. Keep allocation/deallocation families paired.
// The admission bound follows the existing P06D memory lab.
namespace cal_heap {
constexpr size_t reserve=16384,header=8;
constexpr bool permit(size_t core,size_t heap,size_t fragments,size_t bytes){
    if(!bytes||bytes>SIZE_MAX-(reserve+header)||core>SIZE_MAX-heap)return false;
    const size_t c=core>=header?core-header:0;
    const size_t h=fragments?heap/fragments:0;
    return core+heap>=reserve+header+bytes&&(c>=bytes||h>=bytes);
}
#if defined(__ARM_ARCH_6M__)
static_assert(CH_USE_HEAP&&CH_USE_MEMCORE&&!CH_USE_MALLOC_HEAP,"pinned heap");
static_assert(sizeof(union heap_header)==header&&MEM_ALIGN_SIZE==8,"pinned heap alignment");
__attribute__((noipa)) inline void* allocate(size_t bytes){
    size_t heap=0;
    const auto core=chCoreStatus();
    const auto fragments=chHeapStatus(nullptr,&heap);
    if(!permit(core,heap,fragments,bytes))return nullptr;
    void* p=chHeapAlloc(nullptr,bytes);
    if(!p)return nullptr;
    size_t after=0;
    chHeapStatus(nullptr,&after);
    if(chCoreStatus()+after<reserve){chHeapFree(p);return nullptr;}
    return p;
}
struct ArrayFree {
    void operator()(void* p)const{if(p)chHeapFree(p);}
};
template<class T> struct ObjectFree {
    void operator()(T* p)const{if(p){p->~T();chHeapFree(p);}}
};
template<class T> using Array=std::unique_ptr<T[],ArrayFree>;
template<class T> using Object=std::unique_ptr<T,ObjectFree<T>>;
template<class T> Array<T> array(size_t count){
    static_assert(std::is_trivially_destructible<T>::value&&alignof(T)<=MEM_ALIGN_SIZE,"CAL array lifetime");
    if(!count||count>SIZE_MAX/sizeof(T))return {};
    void* raw=allocate(count*sizeof(T));
    // Non-allocating placement array new, trivial destructor, no cookie.
    return Array<T>(raw?::new(raw) T[count]():nullptr);
}
template<class T> Object<T> object(){
    static_assert(alignof(T)<=MEM_ALIGN_SIZE,"CAL object alignment");
    void* raw=allocate(sizeof(T));
    return Object<T>(raw?::new(raw) T():nullptr);
}
#else
template<class T> using Array=std::unique_ptr<T[]>;
template<class T> using Object=std::unique_ptr<T>;
template<class T> Array<T> array(size_t count){
    if(!count||count>SIZE_MAX/sizeof(T))return {};
    return Array<T>(new(std::nothrow) T[count]());
}
template<class T> Object<T> object(){return Object<T>(new(std::nothrow) T());}
#endif
}
struct General {
    uint8_t lna{16},vga{16},amp{},rate{},dc{},average{};
    uint16_t settle_ms{20},external_att_tenths{};
    uint8_t reference{},bank{},volume{50};
#if defined(__ARM_ARCH_6M__)
    struct DefaultTag {};
    constexpr explicit General(DefaultTag) {}
    __attribute__((noipa)) General();
#endif
};
#if defined(__ARM_ARCH_6M__)
__attribute__((section(".rodata.ui.external_app.neptun_indicator.general_defaults"),used))
static constexpr General general_template{General::DefaultTag{}};
static __attribute__((noipa)) const General& general_defaults(){return general_template;}
inline __attribute__((noipa)) General::General():General(general_defaults()){}
#endif
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool valid_general(const General& g){
    return g.lna<=40&&g.lna%8==0&&g.vga<=62&&g.vga%2==0&&g.amp<=1&&
        g.rate<=2&&g.dc<=2&&g.average<=3&&g.settle_ms>=5&&g.settle_ms<=200&&
        g.external_att_tenths<=1000&&g.reference<=1&&g.bank<10&&g.volume<=99;
}
constexpr unsigned channel_slots=6;
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline void set_default_range(pe::Entry& e,int64_t start,int64_t stop){
    e.settings.range.start=start;e.settings.range.stop=stop;
}
// Keep legacy profiles with >6 channels intact; caller must not overwrite them.
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool fill_slots(pe::Profile& p,const General& g){
    if(p.count>channel_slots||p.capacity<channel_slots||!valid_general(g))return false;
    while(p.count<channel_slots){
        const size_t j=p.count;uint32_t id=1;
        for(;;++id){
            bool used=false;
            for(size_t i=0;i<j;++i)if(p.entries[i].settings.id==id){used=true;break;}
            if(!used)break;
        }
        auto& e=p.entries[j];e=pe::Entry{};
        char name[]="CH 1";name[3]=char('1'+j);e.name.assign(name);
        e.settings.profile_generation=p.generation;e.settings.id=id;e.settings.max_age_us=1000000;
        set_default_range(e,99900000,100100000);
        e.lna=g.lna;e.vga=g.vga;e.amp=g.amp!=0;e.rf.rate=g.rate;
        e.rf.dc=g.dc;e.rf.average=g.average;e.settle_ms=g.settle_ms;
        ++p.count;
    }
    return true;
}
// NIG1 wire bytes unchanged: 24-byte payload + 4-byte checksum.
constexpr size_t general_bytes=28;
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
static_assert(std::is_standard_layout<General>::value&&offsetof(General,lna)==0&&
    offsetof(General,vga)==1&&offsetof(General,amp)==2&&offsetof(General,rate)==3&&
    offsetof(General,dc)==4&&offsetof(General,average)==5&&offsetof(General,settle_ms)==6&&
    offsetof(General,external_att_tenths)==8&&offsetof(General,reference)==10&&
    offsetof(General,bank)==11&&offsetof(General,volume)==12,"NIG1 contiguous field bytes");
#endif
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline void encode_general(uint8_t (&b)[general_bytes],const General& g,uint32_t rev){
    b[0]='N';b[1]='I';b[2]='G';b[3]=1;private_codec::put32(b+4,rev);
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    std::memcpy(b+8,&g,13);
#else
    b[8]=g.lna;b[9]=g.vga;b[10]=g.amp;b[11]=g.rate;b[12]=g.dc;b[13]=g.average;
    b[14]=uint8_t(g.settle_ms);b[15]=uint8_t(g.settle_ms>>8);
    b[16]=uint8_t(g.external_att_tenths);b[17]=uint8_t(g.external_att_tenths>>8);
    b[18]=g.reference;b[19]=g.bank;b[20]=g.volume;
#endif
    b[21]=b[22]=b[23]=0;
    private_codec::put32(b+24,private_codec::checksum(b,24));
}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool decode_general(const uint8_t (&b)[general_bytes],General& g,uint32_t& rev){
    if(b[0]!='N'||b[1]!='I'||b[2]!='G'||b[3]!=1||b[21]||b[22]||b[23]||
       private_codec::get32(b+24)!=private_codec::checksum(b,24))return false;
    rev=private_codec::get32(b+4);if(!rev)return false;
    General t{};
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    // Copy only fields, not the tail padding or any object header.
    std::memcpy(reinterpret_cast<uint8_t*>(&t),b+8,13);
#else
    t.lna=b[8];t.vga=b[9];t.amp=b[10];t.rate=b[11];t.dc=b[12];t.average=b[13];
    t.settle_ms=uint16_t(b[14]|uint16_t(b[15])<<8);
    t.external_att_tenths=uint16_t(b[16]|uint16_t(b[17])<<8);
    t.reference=b[18];t.bank=b[19];t.volume=b[20];
#endif
    if(!valid_general(t))return false;
    g=t;return true;
}
// RF calibration is a separate, versioned global table, not a profile.
// Only complete terminated references are serializable. Explicit LE fields,
// no struct padding or raw pointer serialization. Header binds the complete
// ordered table digest and revision. Capacity belongs to the caller.
namespace rfcal {
namespace ro=rf_observation;
constexpr size_t header_bytes=24,entry_bytes=28;
struct Table {
    ro::Calibration* entries{};
    unsigned count{},capacity{};
    uint32_t revision{};
};
inline bool entry_valid(const ro::Calibration& c){
    return c.complete&&c.terminated&&ro::valid(c.context)&&adaptive_noise::density_valid(c.density_db10);
}
inline bool table_valid(const Table& t){
    if(!t.entries||!t.count||t.count>t.capacity||!t.revision)return false;
    for(unsigned i=0;i<t.count;++i){
        if(!entry_valid(t.entries[i]))return false;
        for(unsigned j=0;j<i;++j)if(ro::same(t.entries[i].context,t.entries[j].context))return false;
    }
    return true;
}
inline void put16(uint8_t* p,int16_t v){const auto u=uint16_t(v);p[0]=uint8_t(u);p[1]=uint8_t(u>>8);}
inline int16_t get16(const uint8_t* p){
    const unsigned u=unsigned(p[0])|(unsigned(p[1])<<8);
    return int16_t(u<=32767?int(u):int(u)-65536);
}
inline void encode_entry(uint8_t (&b)[entry_bytes],const ro::Calibration& c){
    const auto& k=c.context;
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    // Context layout verified in rf_observation.hpp. The wire inserts
    // density at offset 22; both copies omit all padding.
    std::memcpy(b,&k,22);
    std::memcpy(b+24,&k.lna,4);
    put16(b+22,c.density_db10);
#else
    private_codec::put64(b,k.center);private_codec::put32(b+8,k.rate);
    private_codec::put32(b+12,k.width);private_codec::put32(b+16,k.response_id);
    put16(b+20,k.enbw_db10);put16(b+22,c.density_db10);
    b[24]=k.lna;b[25]=k.vga;b[26]=k.amp;b[27]=k.dc;
#endif
}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline ro::Context decode_context(const uint8_t* b){
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    ro::Context c{};
    std::memcpy(reinterpret_cast<uint8_t*>(&c),b,22);
    std::memcpy(&c.lna,b+24,4);
    return c;
#else
    return {private_codec::get64(b),private_codec::get32(b+8),private_codec::get32(b+12),
        private_codec::get32(b+16),get16(b+20),b[24],b[25],b[26],b[27]};
#endif
}
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool read_header(uint8_t (&h)[header_bytes],uint64_t size,void* ctx,store::Read read,uint8_t kind){
    return size>=header_bytes&&read(ctx,h,sizeof h)&&h[0]=='N'&&h[1]=='R'&&h[2]==kind&&h[3]==1&&
        !private_codec::get32(h+16)&&
        (kind!='P'||!private_codec::get32(h+12))&&
        private_codec::get32(h+20)==private_codec::checksum(h,20);
}
inline bool decode_entry(const uint8_t (&b)[entry_bytes],ro::Calibration& c){
    c={decode_context(b),get16(b+22),true,true};
    return entry_valid(c);
}
inline uint32_t digest(const Table& t){
    uint32_t sum=2166136261u;
    uint8_t b[entry_bytes];
    for(unsigned i=0;i<t.count;++i){
        encode_entry(b,t.entries[i]);sum=store::combine(sum,private_codec::checksum(b,sizeof b));
    }
    return sum;
}
namespace detail {
// Internal writer for an immutable table already checked by the caller.
// Public encode and Store::save_calibration each validate before entry.
inline bool encode_validated(const Table& t,void* ctx,store::Write write){
    uint8_t h[header_bytes]{},b[entry_bytes];
    h[0]='N';h[1]='R';h[2]='C';h[3]=1;
    private_codec::put32(h+4,t.revision);private_codec::put32(h+8,t.count);
    private_codec::put32(h+12,digest(t));private_codec::put32(h+20,private_codec::checksum(h,20));
    if(!write(ctx,h,sizeof h))return false;
    for(unsigned i=0;i<t.count;++i){encode_entry(b,t.entries[i]);if(!write(ctx,b,sizeof b))return false;}
    return true;
}
}
inline bool encode(const Table& t,void* ctx,store::Write write){
    return table_valid(t)&&detail::encode_validated(t,ctx,write);
}
// Decode only into caller-owned scratch. A partial decode never becomes active.
inline bool decode(Table& t,uint64_t size,void* ctx,store::Read read,bool& capacity_error){
    uint8_t h[header_bytes],b[entry_bytes];
    if(!read_header(h,size,ctx,read,'C'))return false;
    const uint32_t n=private_codec::get32(h+8),rev=private_codec::get32(h+4);
    if(!rev||!n||size!=header_bytes+uint64_t(n)*entry_bytes)return false;
    if(!t.entries||n>t.capacity){capacity_error=true;return false;}
    uint32_t sum=2166136261u;
    for(unsigned i=0;i<n;++i){
        if(!read(ctx,b,sizeof b)||!decode_entry(b,t.entries[i]))return false;
        for(unsigned j=0;j<i;++j)if(ro::same(t.entries[i].context,t.entries[j].context))return false;
        sum=store::combine(sum,private_codec::checksum(b,sizeof b));
    }
    if(sum!=private_codec::get32(h+12))return false;
    t.count=n;t.revision=rev;return true;
}
inline bool equal(const Table& a,const Table& b){
    if(a.count!=b.count||a.revision!=b.revision)return false;
    for(unsigned i=0;i<a.count;++i)if(!ro::same(a.entries[i].context,b.entries[i].context)||
        a.entries[i].density_db10!=b.entries[i].density_db10)return false;
    return true;
}
inline bool separate(const Table& a,const Table& b){
    if(!a.entries||!b.entries||!a.capacity||!b.capacity||
       a.capacity>SIZE_MAX/sizeof(ro::Calibration)||b.capacity>SIZE_MAX/sizeof(ro::Calibration))return false;
    return ro::disjoint_bytes(a.entries,size_t(a.capacity)*sizeof(ro::Calibration),
                              b.entries,size_t(b.capacity)*sizeof(ro::Calibration));
}
inline void adopt(Table& a,const Table& b){
    for(unsigned i=0;i<b.count;++i)a.entries[i]=b.entries[i];
    a.count=b.count;a.revision=b.revision;
}
// NRP1 is a separate, read-only operator-supplied measured response plan.
// It is not an NRC1 calibration and its CRC proves integrity, not RF
// metrology. Only the explicitly confirmed measured contexts may run.
struct PlanPoint {
    ro::Context context{};
    uint64_t start{};
    uint32_t usable{},rf_bandwidth{};
    band_plan::Config rf()const{
        return {uint8_t(context.rate==20000000?0:context.rate==10000000?1:2),context.dc,0};
    }
};
inline bool point_valid(const PlanPoint& p){
    const auto& c=p.context;
    if(!ro::valid(c)||p.start>band_plan::max_hz||
       c.width>band_plan::max_hz-p.start||!p.usable||p.usable>c.rate||
       p.usable<c.width||p.rf_bandwidth!=12000000u)return false;
    const auto rf=p.rf();
    if(!band_plan::supported(c.width,rf)||
       band_plan::tune(p.start,p.start+c.width,rf)!=c.center)return false;
    return spectral_reference::enough_band(c.rate,p.usable,c.width,
        band_plan::shift(p.start,p.start+c.width,rf));
}
constexpr size_t plan_entry_bytes=48;
struct Plan {
    cal_heap::Array<PlanPoint> points{};
    unsigned count{};
};
struct PlanHeader {uint32_t count{},digest{};};
inline bool read_plan_header(PlanHeader& out,uint64_t size,void* ctx,store::Read read){
    uint8_t h[header_bytes];
    if(!read_header(h,size,ctx,read,'P'))return false;
    const uint32_t n=private_codec::get32(h+4);
    // Same physical admission bound as the full guided CAL owner.
    if(!n||n>270336u/(sizeof(PlanPoint)+3*sizeof(ro::Calibration))||
       size!=header_bytes+uint64_t(n)*plan_entry_bytes)return false;
    out={n,private_codec::get32(h+8)};return true;
}
inline bool read_plan_point(PlanPoint& out,void* ctx,store::Read read,uint32_t& sum){
    uint8_t b[plan_entry_bytes];
    if(!read(ctx,b,sizeof b)||get16(b+22)||
       private_codec::get32(b+44)!=private_codec::checksum(b,44))return false;
    out={decode_context(b),private_codec::get64(b+28),
        private_codec::get32(b+36),private_codec::get32(b+40)};
    if(!point_valid(out))return false;
    sum=store::combine(sum,private_codec::get32(b+44));return true;
}
inline bool decode_plan(Plan& out,uint64_t size,void* ctx,store::Read read){
    PlanHeader h{};
    if(!read_plan_header(h,size,ctx,read))return false;
    const uint32_t n=h.count;
    auto points=cal_heap::array<PlanPoint>(n);
    if(!points)return false;
    uint32_t sum=2166136261u;
    for(unsigned i=0;i<n;++i){
        if(!read_plan_point(points[i],ctx,read,sum))return false;
        for(unsigned j=0;j<i;++j)if(ro::same(points[i].context,points[j].context))return false;
    }
    if(sum!=h.digest)return false;
    out.points=std::move(points);out.count=n;return true;
}
// Internal consumer of an independently decoded, duplicate-free NRC1
// table. Exact ordered context equality proves plan uniqueness too.
// Only logical starts are retained; they cannot be inferred from LO
// frequency in offset mode. The validated analog bandwidth is fixed
// by point_valid(). No full Plan array or second spectral selection.
inline bool match_plan(const PlanHeader& expected,const Table& table,uint64_t* starts,
                       uint64_t size,void* ctx,store::Read read){
    PlanHeader h{};
    if(!starts||!table.entries||!table.revision||!read_plan_header(h,size,ctx,read)||
       h.count!=expected.count||h.digest!=expected.digest||h.count!=table.count)return false;
    uint32_t sum=2166136261u;
    for(unsigned i=0;i<h.count;++i){
        PlanPoint point{};
        if(!read_plan_point(point,ctx,read,sum)||!ro::same(point.context,table.entries[i].context))return false;
        starts[i]=point.start;
    }
    return sum==h.digest;
}
}
class Store {
public:
    static constexpr unsigned banks=10;
    explicit Store(bool shared_only=false){
        fault_=!directory(u"/NEPTUN")||(shared_only?!directory(u"/NEPTUN/RF_CAL"):
            (!directory(u"/NEPTUN/INDICATOR")||!directory(u"/NEPTUN/INDICATOR/PROFILES")));
    }
    unsigned bank()const{return bank_;}
    bool recovery_pending()const{return recovery_||fault_;}
    bool load_general(General& g){
        unsigned missing=0;
        if(load_general_pair(g,false,missing)){general_writable_=true;return true;}
        const unsigned vacant=missing;
        if(!fault_&&load_general_pair(g,true,missing)){
            general_writable_=vacant!=0;general_slot_=(vacant&1)?1:0;
            if(!general_writable_||!save_general(g))recovery_=true;
            return true;
        }
        general_slot_=1;general_writable_=vacant==3&&missing==3&&!fault_;
        return false;
    }
    __attribute__((noipa)) bool load_general_pair(General& g,bool legacy,unsigned& missing){
        bool found=false;missing=0;
        for(unsigned slot=0;slot<2;++slot){
            General t{};uint32_t rev=0;uint8_t b[general_bytes];
            if(read_general(slot,b,missing,legacy)&&decode_general(b,t,rev)&&(!found||rev>general_revision_)){
                g=t;general_revision_=rev;general_slot_=slot;found=true;
            }
        }
        return found;
    }
    bool save_general(const General& g){
        if(fault_||!general_writable_||!valid_general(g)||general_revision_==UINT32_MAX)return false;
        const unsigned slot=general_slot_^1u;const uint32_t rev=general_revision_+1;
        uint8_t b[general_bytes],verify[general_bytes];encode_general(b,g,rev);
        if(!open_write(general_path(slot)))return false;
        if(!finish_write(write(&file_,b,sizeof b)))return false;
        unsigned missing=0;
        if(!read_general(slot,verify,missing,false)||std::memcmp(b,verify,sizeof b))return false;
        general_revision_=rev;general_slot_=slot;return true;
    }
    // Read-only measured plan. Do not publish a partial plan on read or
    // close failure, and never create/overwrite its input file.
    bool load_response_plan(rfcal::Plan& plan){
        if(!open_plan())return false;
        rfcal::Plan next{};
        const bool ok=rfcal::decode_plan(next,f_size(&file_),&file_,read);
        if(!close()||!ok)return false;
        plan=std::move(next);return true;
    }
    bool probe_response_plan(rfcal::PlanHeader& header){
        if(!open_plan())return false;
        const bool ok=rfcal::read_plan_header(header,f_size(&file_),&file_,read);
        return close()&&ok;
    }
    bool match_response_plan(const rfcal::PlanHeader& header,const rfcal::Table& table,uint64_t* starts){
        if(!open_plan())return false;
        const bool ok=rfcal::match_plan(header,table,starts,f_size(&file_),&file_,read);
        return close()&&ok;
    }
    // Read only while RX is retired. Existing Store owns the FatFs file.
    // Dedicated scratch profile, never an active A/B slot. A zero header
    // deliberately makes a cancelled/incomplete capture unreadable.
    bool noise_begin(){
        if(noise_open_||fault_||!open_write(noise_path()))return false;
        noise_open_=true;noise_rows_=0;noise_digest_=2166136261u;
        uint8_t header[practical_cal::header_bytes]{};
        if(write(&file_,header,sizeof header))return true;
        noise_cancel();return false;
    }
    bool noise_append(int16_t floor){
        namespace pc=practical_cal;
        if(!noise_open_||noise_rows_>=pc::noise_count||
           !pc::valid_cell({pc::unavailable,floor}))return false;
        const auto k=pc::noise_key(noise_rows_);
        uint8_t row[pc::row_bytes];
        row[0]=uint8_t(k.frequency);row[1]=uint8_t(k.frequency>>8);
        row[2]=k.gain;row[3]=uint8_t(k.amp|((k.frequency>>16)<<1));
        row[4]=0;row[5]=0x80;
        row[6]=uint8_t(uint16_t(floor));row[7]=uint8_t(uint16_t(floor)>>8);
        if(!write(&file_,row,sizeof row))return false;
        noise_digest_=pc::digest(noise_digest_,row,sizeof row);
        ++noise_rows_;return true;
    }
    void noise_cancel(){
        if(noise_open_){noise_open_=false;close();}
    }
    bool noise_finish(){
        namespace pc=practical_cal;
        if(!noise_open_||noise_rows_!=pc::noise_count){noise_cancel();return false;}
        uint8_t header[pc::header_bytes];
        private_codec::put32(header,pc::extended_magic);
        private_codec::put32(header+4,noise_rows_);
        private_codec::put32(header+8,noise_digest_);
        private_codec::put32(header+12,pc::rate);
        private_codec::put32(header+16,pc::sdk_tag);
        private_codec::put32(header+20,private_codec::checksum(header,20));
        const bool ok=f_lseek(&file_,0)==FR_OK&&write(&file_,header,sizeof header);
        noise_open_=false;
        if(!finish_write(ok))return false;
        unsigned missing=0;
        if(!open_read(noise_path(),missing,0))return false;
        const bool valid=pc::validate_matrix(f_size(&file_),this,read_owned);
        return close()&&valid;
    }
    bool practical_lookup(practical_cal::Key key,practical_cal::Match& result){
        unsigned missing=0;
        if(!open_read(reinterpret_cast<const TCHAR*>(u"/NEPTUN/RF_CAL/CAL_MATRIX.BIN"),missing,0)){
            result={};return false;
        }
        const bool ok=practical_cal::lookup(f_size(&file_),&file_,read,key,result);
        if(close()&&ok)return true;
        result={};return false;
    }
    // Operator-paired import. IMPORT.OK is a staging receipt, not a
    // hardware serial or an authorization to activate without local consent.
    // Keep it on the paired card for later CAL CLIENT selection.
    bool read_import(practical_cal::Active& a){
        a={};unsigned missing=0;
        if(noise_open_||!open_read(import_path(true),missing,0))return false;
        if(read_active_marker(a)&&a.binding.revision==1)return true;
        a={};return false;
    }
    // Only a stopped, locally confirmed owner may invoke this. Compare
    // the receipt again so a replaced staging file cannot change consent.
    bool activate_import(const practical_cal::Active& confirmed){
        namespace pc=practical_cal;
        pc::Active admitted{},prior{};unsigned slot=0;
        if(!read_import(admitted)||!admitted.binding.same(confirmed.binding)||
           admitted.bytes!=confirmed.bytes||
           !select_active(admitted.binding.device_token,prior,slot)||
           prior.binding.revision==UINT32_MAX)return false;
        auto source=cal_heap::object<FIL>();
        if(!source||f_open(source.get(),import_path(false),FA_READ)!=FR_OK)return false;
        if(f_size(source.get())!=admitted.bytes){f_close(source.get());return false;}
        admitted.binding.revision=prior.binding.revision+1;
        return write_practical(admitted,source.get(),read,close_import,prior.binding.revision?slot^1u:slot);
    }
    template<unsigned Capacity>
    bool prepare_import_owner(practical_cal::VerifiedClient<Capacity>& client,
                         const practical_cal::Context* contexts,unsigned n,
                         practical_cal::Binding& binding){
        practical_cal::Active owner{};
        client.reset();binding={};
        return read_import(owner)&&prepare_active(client,owner.binding.device_token,contexts,n,binding);
    }
    // Explicit rollback re-publishes only the older verified payload's marker
    // with a new revision. The current payload and marker remain untouched.
    // Local consent binds both generations; a stale confirmation cannot switch
    // profiles after an intervening import.
    bool read_rollback(practical_cal::Active& current,practical_cal::Active& previous){
        practical_cal::Active owner{};unsigned slot=0;
        current={};previous={};
        return read_import(owner)&&select_active(owner.binding.device_token,current,slot,&previous)&&
            current.binding.revision!=UINT32_MAX&&previous.binding.revision!=0;
    }
    bool rollback_import_owner(const practical_cal::Active& expected_current,
                               const practical_cal::Active& expected_previous){
        namespace pc=practical_cal;
        pc::Active owner{},current{},previous{};unsigned slot=0;
        if(!read_import(owner)||!select_active(owner.binding.device_token,current,slot,&previous)||
           !current.binding.same(expected_current.binding)||current.bytes!=expected_current.bytes||
           !previous.binding.same(expected_previous.binding)||previous.bytes!=expected_previous.bytes||
           current.binding.revision==UINT32_MAX)return false;
        previous.binding.revision=current.binding.revision+1;
        slot^=1u;
        return publish_active(previous,slot);
    }
    // Device-side active matrix API. Call only while RX is retired and SD
    // ownership is exclusive. The caller is responsible for independently
    // admitting the source evidence and verifying the actual device token.
    // No staging package or legacy CAL_MATRIX.BIN is automatically activated.
    template<unsigned Capacity>
    bool prepare_active(practical_cal::VerifiedClient<Capacity>& client,uint64_t device,
                        const practical_cal::Context* contexts,unsigned n,
                        practical_cal::Binding& binding){
        namespace pc=practical_cal;
        client.reset();binding={};
        // Validate each bank exactly once. Only a newer candidate needs
        // a cache; a failed candidate must not discard the older cache.
        if(!contexts||!n||n>Capacity)return false;
        for(unsigned i=0;i<n;++i){pc::Key key{};if(!pc::context_key(contexts[i],key))return false;}
        struct Query {
            pc::VerifiedClient<Capacity>* output;
            const pc::Context* contexts;
            unsigned count;
        } query{&client,contexts,n};
        auto scan=[](Store& store,const pc::Active& a,unsigned slot,void* opaque)->bool{
            auto& q=*static_cast<Query*>(opaque);
            pc::VerifiedClient<Capacity> candidate;
            unsigned missing=0;
            if(!store.open_read(active_path(slot,false),missing,slot))return false;
            if(f_size(&store.file_)!=a.bytes){store.close();return false;}
            if(!candidate.prepare(a.bytes,&store,read_owned,close_owned,a.binding,q.contexts,q.count))
                return false;
            *q.output=candidate;return true;
        };
        pc::Active chosen{};unsigned slot=0;
        if(!select_active(device,chosen,slot,nullptr,&query,scan)||!chosen.binding.revision){
            client.reset();return false;
        }
        binding=chosen.binding;return true;
    }
    bool activate_practical(const practical_cal::Active& admitted,void* source,
                            practical_cal::Read input,practical_cal::Close finish){
        namespace pc=practical_cal;
        if(!finish)return false;
        pc::Active prior{};unsigned slot=0;
        bool ok=!fault_&&input&&pc::active_valid(admitted)&&
            select_active(admitted.binding.device_token,prior,slot)&&
            prior.binding.revision!=UINT32_MAX&&
            admitted.binding.revision==prior.binding.revision+1;
        if(!ok){finish(source);return false;}
        return write_practical(admitted,source,input,finish,prior.binding.revision?slot^1u:slot);
    }
private:
    // Selected by the stopped exclusive owner; both public activation paths
    // have validated the revision and prior slot before this shared write.
    __attribute__((noipa)) bool write_practical(const practical_cal::Active& admitted,void* source,
                              practical_cal::Read input,practical_cal::Close finish,unsigned slot){
        namespace pc=practical_cal;
        if(!pc::active_valid(admitted)||!open_write(active_path(slot,false))){finish(source);return false;}
        // Stream through the same strict NPM1 scanner while writing the
        // inactive payload. No full profile allocation and no new SD driver.
        ActiveCopy copy{this,source,input};
        pc::BoundInput bound{&copy,copy_active,admitted.binding.payload_digest};
        const bool ok=pc::validate_matrix(admitted.bytes,&bound,pc::BoundInput::next);
        const bool source_closed=finish(source);
        const bool payload_closed=finish_write(ok&&source_closed);
        if(!ok||!source_closed||!payload_closed||
           !verify_active_payload(admitted,slot))return false;
        // Only now publish the small commit marker. A torn marker cannot
        // displace a valid previous generation; an old marker may at most
        // refer to the unchanged old payload digest and revision.
        return publish_active(admitted,slot);
    }
    __attribute__((noipa)) bool publish_active(const practical_cal::Active& admitted,unsigned slot){
        namespace pc=practical_cal;
        uint8_t marker[pc::active_bytes];pc::encode_active(marker,admitted);
        if(!open_write(active_path(slot,true)))return false;
        if(!finish_write(write(&file_,marker,sizeof marker)))return false;
        pc::Active check{};unsigned selected=0;
        return select_active(admitted.binding.device_token,check,selected)&&
            selected==slot&&check.bytes==admitted.bytes&&check.binding.same(admitted.binding);
    }
public:
    // Same FatFs owner, same read/write/sync/close helpers as profiles.
    // Load before saving. A missing file is distinguishable from a damaged
    // file; never overwrite two damaged records or an ambiguous same revision.
    bool load_calibration(rfcal::Table& active,rfcal::Table& scratch){
        if(!begin_calibration_read()||!rfcal::separate(active,scratch)||scratch.capacity<active.capacity)return false;
        if(!select_calibration(scratch,active.capacity))return false;
        rfcal::adopt(active,scratch);return true;
    }
    // Disposable private destination, never an active published table.
    // Same A/B selection and readback, but no second array or copy.
    bool load_calibration_snapshot(rfcal::Table& scratch){
        return begin_calibration_read()&&scratch.entries&&scratch.capacity&&
            select_calibration(scratch,scratch.capacity);
    }
    // Query only after load_calibration established the A/B state.
    // Empty is admissible only for two missing files. Existing valid
    // records and the exact active revision must be retained on failure.
    bool calibration_ready(const rfcal::Table& active)const{
        return !fault_&&cal_writable_&&cal_revision_!=UINT32_MAX&&
            active.revision==cal_revision_&&active.entries&&active.capacity&&
            (active.revision?rfcal::table_valid(active):active.count==0);
    }
    bool save_calibration(const rfcal::Table& candidate,rfcal::Table& scratch){
        if(fault_||!cal_writable_||cal_revision_==UINT32_MAX||
           candidate.revision!=cal_revision_+1||!rfcal::table_valid(candidate)||
           !rfcal::separate(candidate,scratch)||scratch.capacity<candidate.count)return false;
        const unsigned next=cal_slot_^1u;
        if(!open_write(calibration_path(next)))return false;
        if(!finish_write(rfcal::detail::encode_validated(candidate,&file_,write)))return false;
        unsigned missing=0;bool capacity_error=false;
        if(!read_calibration(next,scratch,missing,capacity_error)||!rfcal::equal(candidate,scratch))return false;
        cal_slot_=next;cal_revision_=candidate.revision;return true;
    }
    bool load(pe::Profile& active,pe::Entry* scratch_entries){
        if(load_pair(active,scratch_entries,false)){writable_=true;return true;}
        const unsigned vacant=missing_;
        if(!fault_&&load_pair(active,scratch_entries,true)){
            writable_=vacant!=0;slot_=(vacant&1)?1:0;
            if(!writable_||!save(active,scratch_entries))recovery_=true;
            return true;
        }
        slot_=1;writable_=vacant==3&&missing_==3&&!fault_;
        missing_=writable_?3:0;return false;
    }
    __attribute__((noipa)) bool load_pair(pe::Profile& active,pe::Entry* scratch_entries,bool legacy){
        pe::Profile scratch{};scratch.entries=scratch_entries;scratch.capacity=active.capacity;
        bool found=false;missing_=0;
        for(unsigned i=0;i<2;++i){
            uint32_t digest=0;
            if(read_slot(i,scratch,digest,legacy)&&(!found||scratch.revision>active.revision)){
                store::adopt(active,scratch);slot_=i;found=true;
            }
        }
        return found;
    }
    bool select(unsigned bank,pe::Profile& active,pe::Entry* scratch_entries){
        if(fault_||bank>=banks)return false;
        if(bank==bank_)return true;
        const auto old_bank=bank_,old_slot=slot_;const bool old_writable=writable_;
        bank_=bank;slot_=1;
        if(load(active,scratch_entries))return true;
        if(missing_==3&&!fault_){
            char name[]="PROFILE 10";if(bank<9){name[8]=char('1'+bank);name[9]=0;}
            active.name.assign(name);active.generation=bank+1;active.revision=1;active.count=0;
            return true;
        }
        bank_=old_bank;slot_=old_slot;writable_=old_writable;return false;
    }
    bool save(const pe::Profile& active,pe::Entry* scratch_entries){
        if(fault_||!writable_)return false;
        const unsigned next=slot_^1u;
        uint32_t expected=0,actual=0;
        if(!open_write(path(next)))return false;
        if(!finish_write(store::encode(active,&file_,write,expected)))return false;
        pe::Profile scratch{};scratch.entries=scratch_entries;scratch.capacity=active.capacity;
        if(!read_slot(next,scratch,actual,false)||expected!=actual||scratch.revision!=active.revision)return false;
        slot_=next;return true;
    }
private:
    FIL file_{};
    bool noise_open_{};
    unsigned noise_rows_{};uint32_t noise_digest_{};
    static const TCHAR* noise_path(){return reinterpret_cast<const TCHAR*>(u"/NEPTUN/RF_CAL/NOISE_NEW.BIN");}
    unsigned slot_{1},bank_{},missing_{};
    bool fault_{},writable_{true},recovery_{};
    TCHAR filename_[40]{};
    unsigned general_slot_{1};uint32_t general_revision_{};
    bool general_writable_{};
    unsigned cal_slot_{1};uint32_t cal_revision_{};
    bool cal_writable_{};
    bool begin_calibration_read(){
        cal_writable_=false;cal_revision_=0;
        return !fault_&&directory(u"/NEPTUN/RF_CAL");
    }
    __attribute__((noipa)) bool select_calibration(rfcal::Table& scratch,unsigned capacity){
        unsigned missing=0,chosen=0;uint32_t revision=0;
        bool capacity_error=false;
        for(unsigned i=0;i<2;++i){
            if(!read_calibration(i,scratch,missing,capacity_error))continue;
            if(scratch.count>capacity||scratch.revision==revision){
                recovery_=true;return false;
            }
            if(scratch.revision>revision){chosen=i;revision=scratch.revision;}
        }
        if(fault_||capacity_error){recovery_=true;return false;}
        if(revision){
            if(!read_calibration(chosen,scratch,missing,capacity_error)||
               scratch.revision!=revision||scratch.count>capacity){recovery_=true;return false;}
            cal_slot_=chosen;cal_revision_=revision;cal_writable_=true;return true;
        }
        cal_writable_=missing==3;cal_slot_=1;
        if(!cal_writable_)recovery_=true;
        return false;
    }
    __attribute__((noipa)) bool open_plan(){
        if(fault_||!directory(u"/NEPTUN/RF_CAL"))return false;
        unsigned missing=0;
        return open_read(reinterpret_cast<const TCHAR*>(u"/NEPTUN/RF_CAL/PLAN.BIN"),missing,0);
    }
    const TCHAR* calibration_path(unsigned slot){
        return reinterpret_cast<const TCHAR*>(slot?u"/NEPTUN/RF_CAL/CAL_B.BIN":u"/NEPTUN/RF_CAL/CAL_A.BIN");
    }
    bool read_calibration(unsigned slot,rfcal::Table& t,unsigned& missing,bool& capacity_error){
        if(!open_read(calibration_path(slot),missing,slot))return false;
        const bool ok=rfcal::decode(t,f_size(&file_),&file_,read,capacity_error);
        return close()&&ok;
    }
    static bool directory(const char16_t* path){
        const auto result=f_mkdir(reinterpret_cast<const TCHAR*>(path));
        return result==FR_OK||result==FR_EXIST;
    }
    // FatFs consumes the name synchronously in f_open. Reuse the existing
    // filename buffer and one copy routine; only the A/B character differs.
    __attribute__((noipa)) void copy_path(const char16_t* suffix,bool legacy){
        static_assert(sizeof(u"/NEPTUN/INDICATOR/")==19*sizeof(char16_t)&&
                      sizeof(u"/NEPTUN_INDICATOR_")==19*sizeof(char16_t),"path prefix extent");
        const char16_t* prefix=legacy?u"/NEPTUN_INDICATOR_":u"/NEPTUN/INDICATOR/";
        for(unsigned i=0;i<18;++i)filename_[i]=TCHAR(prefix[i]);
        unsigned i=18;
        do {filename_[i++]=TCHAR(*suffix);} while(*suffix++!=0);
    }
    const TCHAR* general_path(unsigned slot,bool legacy=false){
        return record_path(slot,legacy,true);
    }
    __attribute__((noipa)) bool read_general(unsigned slot,uint8_t (&b)[general_bytes],unsigned& missing,bool legacy){
        if(!open_read(general_path(slot,legacy),missing,slot))return false;
        const bool ok=f_size(&file_)==sizeof b&&read(&file_,b,sizeof b);
        return close()&&ok;
    }
    static const TCHAR* import_path(bool marker){
        return reinterpret_cast<const TCHAR*>(marker?u"/NEPTUN/RF_CAL/IMPORT.OK":u"/NEPTUN/RF_CAL/IMPORT.BIN");
    }
    static bool close_import(void* ctx){return f_close(static_cast<FIL*>(ctx))==FR_OK;}
    static const TCHAR* active_path(unsigned slot,bool marker){
        return reinterpret_cast<const TCHAR*>(marker?(slot?u"/NEPTUN/RF_CAL/MATRIX_B.OK":u"/NEPTUN/RF_CAL/MATRIX_A.OK"):
            (slot?u"/NEPTUN/RF_CAL/MATRIX_B.BIN":u"/NEPTUN/RF_CAL/MATRIX_A.BIN"));
    }
    static bool read_owned(void* ctx,uint8_t* b,size_t n){
        auto& self=*static_cast<Store*>(ctx);
        UINT got=0;
        if(f_read(&self.file_,b,UINT(n),&got)!=FR_OK){self.fault_=true;return false;}
        return got==n;
    }
    static bool close_owned(void* ctx){return static_cast<Store*>(ctx)->close();}
    struct ActiveCopy{Store* store;void* source;practical_cal::Read input;};
    static bool copy_active(void* ctx,uint8_t* b,size_t n){
        auto& c=*static_cast<ActiveCopy*>(ctx);
        return c.input(c.source,b,n)&&write(&c.store->file_,b,n);
    }
    bool verify_active_payload(const practical_cal::Active& a,unsigned slot){
        namespace pc=practical_cal;
        unsigned missing=0;
        if(!open_read(active_path(slot,false),missing,slot))return false;
        pc::BoundInput input{this,read_owned,a.binding.payload_digest};
        const bool ok=f_size(&file_)==a.bytes&&
            pc::validate_matrix(a.bytes,&input,pc::BoundInput::next);
        const bool closed=close();
        return ok&&closed;
    }
    __attribute__((noipa)) bool read_active_marker(practical_cal::Active& a){
        namespace pc=practical_cal;
        uint8_t marker[pc::active_bytes];
        const bool valid=f_size(&file_)==sizeof marker&&read_owned(this,marker,sizeof marker)&&
            pc::decode_active(marker,a);
        return close()&&valid;
    }
    using CacheScan=bool(*)(Store&,const practical_cal::Active&,unsigned,void*);
    __attribute__((noipa)) bool select_active(uint64_t device,practical_cal::Active& out,unsigned& selected,
                       practical_cal::Active* older=nullptr,void* query=nullptr,CacheScan scan=nullptr){
        namespace pc=practical_cal;
        out={};selected=0;if(older)*older={};
        if(!device||fault_)return false;
        unsigned present=0;
        for(unsigned slot=0;slot<2;++slot){
            unsigned missing=0;
            if(!open_read(active_path(slot,true),missing,slot)){
                if(fault_)return false;
                // An orphan payload is uncommitted. Never silently overwrite
                // it on a first activation: preserve for explicit recovery.
                if(open_read(active_path(slot,false),missing,slot)){
                    ++present;if(!close())return false;
                }else if(fault_)return false;
                continue;
            }
            ++present;
            pc::Active a{};
            const bool valid=read_active_marker(a);
            if(fault_)return false;
            if(!valid)continue;
            const bool preferred=a.binding.revision>out.binding.revision;
            const bool payload_ok=scan&&preferred?scan(*this,a,slot,query):verify_active_payload(a,slot);
            if(!payload_ok){if(fault_)return false;continue;}
            if(a.binding.device_token!=device)return false;
            // Strict conflict policy: equal revisions are ambiguous even if
            // their non-cryptographic payload digest happens to match.
            if(a.binding.revision==out.binding.revision)return false;
            if(preferred){
                if(older)*older=out;
                out=a;selected=slot;
            }else if(older)*older=a;
        }
        return out.binding.revision||!present;
    }
    __attribute__((noipa)) bool close(){if(f_close(&file_)==FR_OK)return true;fault_=true;return false;}
    __attribute__((noipa)) bool open_read(const TCHAR* filename,unsigned& missing,unsigned slot){
        if(fault_)return false;
        const auto result=f_open(&file_,filename,FA_READ);
        if(result==FR_NO_FILE)missing|=1u<<slot;
        else if(result!=FR_OK)fault_=true;
        return result==FR_OK;
    }
    __attribute__((noipa)) bool open_write(const TCHAR* filename){
        return !fault_&&f_open(&file_,filename,FA_WRITE|FA_CREATE_ALWAYS)==FR_OK;
    }
    __attribute__((noipa)) bool finish_write(bool written){
        const bool synced=written&&f_sync(&file_)==FR_OK;
        return close()&&synced;
    }
    const TCHAR* path(unsigned slot,bool legacy=false){
        return record_path(slot,legacy,false);
    }
    // One stopped-owner pathname builder for both record families.
    // Same exact on-disk paths and A/B placement, including legacy bank A.
    __attribute__((noipa)) const TCHAR* record_path(unsigned slot,bool legacy,bool general){
        unsigned position;
        if(general){
            copy_path(legacy?u"CFG_A.BIN":u"GENERAL_A.BIN",legacy);
            position=legacy?22:26;
        }else if(!legacy){
            copy_path(u"PROFILES/P01_A.NIP",false);
            filename_[28]=TCHAR(bank_==9?'1':'0');
            filename_[29]=TCHAR(bank_==9?'0':'1'+bank_);
            position=31;
        }else if(!bank_){
            copy_path(u"A.NIP",true);
            position=18;
        }else{
            copy_path(u"2A.NIP",true);
            filename_[18]=TCHAR(bank_==9?'A':'1'+bank_);
            position=19;
        }
        filename_[position]=TCHAR('A'+slot);
        return filename_;
    }
    static bool read(void* ctx,uint8_t* data,size_t n){
        UINT done=0;return f_read(static_cast<FIL*>(ctx),data,UINT(n),&done)==FR_OK&&done==n;
    }
    static bool write(void* ctx,const uint8_t* data,size_t n){
        UINT done=0;return f_write(static_cast<FIL*>(ctx),data,UINT(n),&done)==FR_OK&&done==n;
    }
    bool read_slot(unsigned slot,pe::Profile& p,uint32_t& digest,bool legacy){
        if(!open_read(path(slot,legacy),missing_,slot))return false;
        const bool valid=store::decode(p,f_size(&file_),&file_,read,digest);
        return close()&&valid;
    }
};

// Read-only consumer facade: no calibration write method, no profile
// directory creation. A caller supplies distinct bounded table buffers
// and must match the exact context and physical response identity.
class SharedCalibrationReader {
public:
    bool load_plan(rfcal::Plan& plan){return storage_.load_response_plan(plan);}
    bool probe(rfcal::PlanHeader& header){return storage_.probe_response_plan(header);}
    bool snapshot(rfcal::Table& scratch){return storage_.load_calibration_snapshot(scratch);}
    bool match(const rfcal::PlanHeader& header,const rfcal::Table& table,uint64_t* starts){
        return storage_.match_response_plan(header,table,starts);
    }
    bool load(rfcal::Table& active,rfcal::Table& scratch){
        return storage_.load_calibration(active,scratch);
    }
private:
    Store storage_{true};
};

// Read-only measured reference consumer. A snapshot is loaded with the
// RX owner idle, retained unchanged for that session and discarded on
// retirement. No SD access or allocation in project(). The plan is
// externally measured evidence, not generated from nominal bandwidth.
class ReceiverCalibration {
public:
    struct Actual {
        uint64_t start{},stop{},center{};
        uint32_t rate{},rf_bandwidth{};
        uint8_t lna{},vga{},amp{},dc{};
    };
    void reset(){starts_.reset();entries_.reset();count_=0;revision_=0;}
    bool load(){
        reset();
        auto reader=cal_heap::object<SharedCalibrationReader>();
        rfcal::PlanHeader header{};
        if(!reader||!reader->probe(header))return false;
        const auto count=header.count;
        entries_=cal_heap::array<rf_observation::Calibration>(count);
        rfcal::Table active{entries_.get(),0,count,0};
        if(!entries_||!reader->snapshot(active)||active.count!=count){
            reset();return false;
        }
        starts_=cal_heap::array<uint64_t>(count);
        // Reopen the measured plan only while stopped. Match both
        // header identity and every fully validated ordered record.
        // No active publication until both inputs close successfully.
        if(!starts_||!reader->match(header,active,starts_.get())){
            reset();return false;
        }
        count_=count;revision_=active.revision;return true;
    }
    bool ready()const{return revision_!=0;}
    int16_t project(const Actual& a,uint64_t epoch,uint64_t sequence,
                    uint16_t rails,bool fresh,int16_t total)const{
        namespace an=adaptive_noise;
        if(!ready()||!fresh||!epoch||!sequence||rails||a.rf_bandwidth!=12000000u)return an::unavailable;
        unsigned found=count_;
        for(unsigned i=0;i<count_;++i){
            const auto& k=entries_[i].context;const auto start=starts_[i];
            if(a.start!=start||a.stop!=start+k.width||a.center!=k.center||
               a.rate!=k.rate||a.lna!=k.lna||a.vga!=k.vga||a.amp!=k.amp||a.dc!=k.dc)continue;
            // More than one measured response for the same applied
            // geometry is ambiguous (e.g. different ENBW/response IDs).
            if(found!=count_)return an::unavailable;
            found=i;
        }
        if(found==count_)return an::unavailable;
        const auto& ref=entries_[found];
        // load() admits only complete, terminated, density-valid records
        // through Store::load_calibration and exact ordered context match.
        // Neither array can change until reset/load; the actual geometry
        // and observation identity were checked above. Reuse this proof
        // instead of constructing and validating the same Context again.
        // excess() still independently validates the level and operands.
        int16_t excess=an::unavailable;
        // Receiver-noise excess only. Never assert environmental noise
        // eligibility, SNR, calibrated gain transfer or absolute dBm.
        return an::excess({an::Status::Ready,ref.density_db10},total,ref.context.enbw_db10,excess)?
            excess:an::unavailable;
    }
private:
    cal_heap::Array<rf_observation::Calibration> entries_{};
    cal_heap::Array<uint64_t> starts_{};
    unsigned count_{};
    uint32_t revision_{};
};

// Shared calibration transaction coordinator. Only the serialized
// controller may call it. The caller supplies physically qualified
// contexts/frames and explicit termination confirmation; this class
// does not infer RF response or environmental background from raw data.
// All buffers and Store/active lifetime belong to that controller.
class CalibrationRun {
public:
    using Context=rf_observation::Context;
    using Result=rf_observation::GlobalSession::Result;
    CalibrationRun()=default;
    CalibrationRun(const CalibrationRun&)=delete;
    CalibrationRun& operator=(const CalibrationRun&)=delete;
    bool begin(Store& store,rfcal::Table& active,rfcal::Table staged,rfcal::Table readback,
               const Context* plan,unsigned count,uint64_t epoch,bool confirmed,
               unsigned spread,bool owner_idle){
        return begin_from(store,active,staged,readback,plan,count,epoch,confirmed,spread,owner_idle);
    }
    template<class T>
    bool begin_from(Store& store,rfcal::Table& active,rfcal::Table staged,rfcal::Table readback,
                    const T* plan,unsigned count,uint64_t epoch,bool confirmed,
                    unsigned spread,bool owner_idle){
        cancel();
        if(!owner_idle||!store.calibration_ready(active)||!count||
           count>active.capacity||count>staged.capacity||count>readback.capacity||
           !rfcal::separate(active,staged)||!rfcal::separate(active,readback)||
           !rfcal::separate(staged,readback))return false;
        // Reject a plan that aliases active or readback as well as staging:
        // the input plan must remain a valid immutable snapshot source.
        if(!plan||count>SIZE_MAX/sizeof(T))return false;
        const auto bytes=size_t(count)*sizeof(T);
        for(const auto* t:{&active,&readback})
            if(!rf_observation::disjoint_bytes(plan,bytes,t->entries,
               size_t(t->capacity)*sizeof(rf_observation::Calibration)))return false;
        if(!session_.begin_from(plan,staged.entries,count,epoch,confirmed,spread))return false;
        store_=&store;active_=&active;baseline_=active;
        staged_=staged;readback_=readback;
        return true;
    }
    bool active()const{return session_.active();}
    bool ready()const{return session_.ready();}
    unsigned completed()const{return session_.completed();}
    unsigned samples()const{return session_.samples();}
    const Context* next()const{return session_.next();}
    Result observe(const rf_observation::NoiseFrame& frame){return session_.observe(frame);}
    bool rebind(uint64_t epoch,bool owner_idle){return session_.rebind(epoch,owner_idle);}
    void cancel(){session_.cancel();store_=nullptr;active_=nullptr;}
    bool commit(bool owner_idle){
        if(!owner_idle||!store_||!active_||!session_.ready()||
           active_->entries!=baseline_.entries||active_->capacity!=baseline_.capacity||
           active_->revision!=baseline_.revision||active_->count!=baseline_.count||
           !store_->calibration_ready(*active_))return false;
        unsigned n=0;
        const auto* complete=session_.complete_table(n);
        if(complete!=staged_.entries||!n||n>active_->capacity||n>staged_.capacity||
           n>readback_.capacity)return false;
        rfcal::Table candidate{staged_.entries,n,staged_.capacity,baseline_.revision+1};
        // save_calibration performs complete validation, sync, close and
        // readback before advancing the writable revision. Keep the old
        // active bytes and old SD slot on failure; do not publish a
        // partially acquired or incompletely verified new table.
        if(!store_->save_calibration(candidate,readback_))return false;
        rfcal::adopt(*active_,candidate);
        cancel();
        return true;
    }
private:
    rf_observation::GlobalSession session_{};
    Store* store_{};
    rfcal::Table* active_{};
    rfcal::Table baseline_{},staged_{},readback_{};
};
}

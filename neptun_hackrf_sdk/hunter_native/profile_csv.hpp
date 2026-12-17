// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "lab_features.hpp"
namespace hunter_bench {
enum class ProfileKind:uint8_t { Custom, Home, Lab, Auto, Garage };
struct Profile {
    uint32_t start_khz,stop_khz;
    uint8_t lna,vga,delta_db;
    ProfileKind kind=ProfileKind::Custom;
    uint32_t step_khz=0;
};
inline const char* profile_name(ProfileKind k){
    if(k==ProfileKind::Home)return "HOME";
    if(k==ProfileKind::Lab)return "LAB";
    if(k==ProfileKind::Auto)return "AUTO";
    if(k==ProfileKind::Garage)return "GARAGE";
    return "CUSTOM";
}
inline bool valid_step(uint32_t n){
    return n==1||n==10||n==100||n==1000||n==10000||n==100000||n==1000000;
}
constexpr unsigned profile_bytes=24;
inline bool valid(Profile p){
    return p.start_khz<p.stop_khz&&p.stop_khz<=7100000u&&
           p.lna<=40&&p.lna%8==0&&p.vga<=62&&p.vga%2==0&&
           valid_delta(p.delta_db)&&uint8_t(p.kind)<=4&&valid_step(p.step_khz);
}
inline void put32(uint8_t* p,uint32_t v){for(unsigned i=0;i<4;++i)p[i]=uint8_t(v>>(i*8));}
inline uint32_t get32(const uint8_t* p){
    uint32_t v=0;for(unsigned i=0;i<4;++i)v|=uint32_t(p[i])<<(8*i);return v;
}
inline uint32_t hash(const uint8_t* p,unsigned n){
    uint32_t v=2166136261u;for(unsigned i=0;i<n;++i)v=(v^p[i])*16777619u;return v;
}
inline bool encode(Profile p,uint8_t* out,size_t n){
    if(!out||n!=profile_bytes||!valid(p))return false;
    for(unsigned i=0;i<n;++i)out[i]=0;
    out[0]='N';out[1]='H';out[2]='P';out[3]=3;
    put32(out+4,p.start_khz);put32(out+8,p.stop_khz);
    out[12]=p.lna;out[13]=p.vga;out[14]=p.delta_db;
    out[15]=uint8_t(p.kind);put32(out+16,p.step_khz);
    put32(out+20,hash(out,20));return true;
}
inline bool decode(const uint8_t* in,size_t n,Profile& out){
    if(!in||n!=profile_bytes||in[0]!='N'||in[1]!='H'||in[2]!='P'||
       in[3]!=3||get32(in+20)!=hash(in,20))return false;
    const Profile p{get32(in+4),get32(in+8),in[12],in[13],in[14],ProfileKind(in[15]),get32(in+16)};
    if(!valid(p))return false;
    out=p;return true;
}
// Local, finite-RX measurement lifecycle checks. Derived from INDICATOR
// rx_cycle's retirement/settle checks; no shared IPC layout or scheduler changes.
constexpr bool settled(uint32_t now,uint32_t tuned,uint32_t interval){
    return uint32_t(now-tuned)>=interval;
}
constexpr bool capture_page_current(uint32_t request,uint32_t received,
                                    unsigned page,uint32_t first_tick,uint32_t first_fft,
                                    uint32_t tick,uint32_t fft){
    return request&&received==request&&page<2&&
           (page==0||(tick==first_tick&&fft==first_fft));
}
// Accumulate service intervals using unsigned tick arithmetic, including one wrap.
// The result measures software transaction wall time, not ADC acquisition time.
inline bool add_service_ticks(uint32_t& total,uint32_t started,uint32_t ended){
    const uint32_t delta=ended-started;
    if(delta>UINT32_MAX-total)return false;
    total+=delta;return true;
}
inline bool valid_service_ticks(uint32_t total,uint32_t elapsed,bool valid){
    return valid&&elapsed!=0&&total<=elapsed;
}
// Rate from a completed nominal sweep. At the pinned 1kHz clock, kHz/ms equals MHz/s.
inline bool nominal_rate(uint32_t lo,uint32_t hi,uint32_t ticks,bool complete,uint32_t& rate){
    rate=0;
    if(!complete||hi<=lo||hi>7100000u||!ticks)return false;
    rate=(hi-lo)/ticks;return true;
}
// Manual display annotations, scoped to the selected profile slot.
// An entry is a displayed nominal frequency, not emitter identity.
constexpr unsigned ignore_capacity=32;
struct IgnoreEntry { uint32_t slot,khz; };
struct IgnoreList { unsigned count{}; IgnoreEntry entries[ignore_capacity]{}; };
inline unsigned find_ignore(const IgnoreList& list,unsigned slot,uint32_t khz){
    for(unsigned i=0;i<list.count&&i<ignore_capacity;++i)
        if(list.entries[i].slot==slot&&list.entries[i].khz==khz)return i;
    return ignore_capacity;
}
inline bool add_ignore(IgnoreList& list,unsigned slot,uint32_t khz){
    if(slot>9999||khz>7100000||list.count>=ignore_capacity||
       find_ignore(list,slot,khz)!=ignore_capacity)return false;
    list.entries[list.count++]={slot,khz};return true;
}
inline bool remove_ignore(IgnoreList& list,unsigned index){
    if(list.count>ignore_capacity||index>=list.count)return false;
    for(unsigned i=index+1;i<list.count;++i)list.entries[i-1]=list.entries[i];
    --list.count;list.entries[list.count]={0,0};return true;
}
inline bool equal_ignore(const IgnoreList& a,const IgnoreList& b){
    if(a.count!=b.count||a.count>ignore_capacity)return false;
    for(unsigned i=0;i<a.count;++i)
        if(a.entries[i].slot!=b.entries[i].slot||a.entries[i].khz!=b.entries[i].khz)return false;
    return true;
}
inline unsigned ignore_projection(const IgnoreList& list,unsigned slot,uint8_t* out){
    unsigned n=0;
    for(unsigned i=0;i<list.count&&i<ignore_capacity;++i)
        if(list.entries[i].slot==slot)out[n++]=uint8_t(i);
    return n;
}
// V2 state journal: V1 input is migrated read-only from legacy ACTIVE files.
constexpr unsigned legacy_active_bytes=40,active_bytes=44+8*ignore_capacity;
struct ActiveSettings { Profile profile; uint32_t slot,revision; IgnoreList ignore{}; };
inline bool encode_active(const ActiveSettings& a,uint8_t* out,size_t n){
    if(!out||n!=active_bytes||!a.revision||a.slot>9999u||a.ignore.count>ignore_capacity)return false;
    for(unsigned i=0;i<n;++i)out[i]=0;
    out[0]='N';out[1]='H';out[2]='A';out[3]=2;
    put32(out+4,a.revision);put32(out+8,a.slot);
    if(!encode(a.profile,out+12,profile_bytes))return false;
    put32(out+36,a.ignore.count);
    for(unsigned i=0;i<a.ignore.count;++i){
        const auto& e=a.ignore.entries[i];
        if(e.slot>9999||e.khz>7100000||find_ignore(a.ignore,e.slot,e.khz)!=i)return false;
        put32(out+40+8*i,e.slot);put32(out+44+8*i,e.khz);
    }
    put32(out+active_bytes-4,hash(out,active_bytes-4));return true;
}
inline bool decode_active(const uint8_t* in,size_t n,ActiveSettings& out){
    if(!in||n<legacy_active_bytes||in[0]!='N'||in[1]!='H'||in[2]!='A')return false;
    const bool legacy=n==legacy_active_bytes&&in[3]==1;
    if(!legacy&&(n!=active_bytes||in[3]!=2))return false;
    if(get32(in+n-4)!=hash(in,n-4))return false;
    const uint32_t revision=get32(in+4),slot=get32(in+8);
    Profile profile{};
    if(!revision||slot>9999||!decode(in+12,profile_bytes,profile))return false;
    IgnoreList list{};
    if(!legacy){
        const unsigned count=get32(in+36);
        if(count>ignore_capacity)return false;
        for(unsigned i=0;i<count;++i)
            if(!add_ignore(list,get32(in+40+8*i),get32(in+44+8*i)))return false;
        for(unsigned i=40+8*count;i<n-4;++i)if(in[i])return false;
    }
    out.profile=profile;out.slot=slot;out.revision=revision;out.ignore=list;return true;
}
inline bool equal_profile(const Profile& a,const Profile& b){
    return a.start_khz==b.start_khz&&a.stop_khz==b.stop_khz&&a.step_khz==b.step_khz&&
           a.lna==b.lna&&a.vga==b.vga&&a.delta_db==b.delta_db&&a.kind==b.kind;
}
enum class SlotState:uint8_t { Missing,Valid,Invalid,IoError };
// Exact file transport, distinct from record codec validation.
constexpr SlotState record_read_state(bool size_ok,bool read_ok,bool closed,unsigned got,unsigned expected){
    if(!closed||!read_ok||(size_ok&&got!=expected))return SlotState::IoError;
    return size_ok?SlotState::Valid:SlotState::Invalid;
}
// A first interrupted migration must not hide the intact V1 settings.
enum class LegacyRestore:uint8_t { None, Initial, InterruptedA, InterruptedB };
constexpr LegacyRestore legacy_restore(SlotState a,SlotState b){
    if(a==SlotState::Missing&&b==SlotState::Missing)return LegacyRestore::Initial;
    if(a==SlotState::Invalid&&b==SlotState::Missing)return LegacyRestore::InterruptedA;
    if(a==SlotState::Missing&&b==SlotState::Invalid)return LegacyRestore::InterruptedB;
    return LegacyRestore::None;
}
struct ActiveChoice { unsigned bank; bool found,writable; };
inline ActiveChoice choose_active(SlotState a,SlotState b,const ActiveSettings& x,const ActiveSettings& y){
    const bool av=a==SlotState::Valid,bv=b==SlotState::Valid;
    const bool safe=a!=SlotState::IoError&&b!=SlotState::IoError;
    if(av&&bv&&x.revision==y.revision&&
       (x.slot!=y.slot||!equal_profile(x.profile,y.profile)||!equal_ignore(x.ignore,y.ignore)))return {0,false,false};
    if(av&&(!bv||x.revision>=y.revision))return {0,true,safe};
    if(bv)return {1,true,safe};
    return {1,false,a==SlotState::Missing&&b==SlotState::Missing};
}
// Bounded decimal writer, no printf or heap.
class Line {
public:
    Line(char* data,size_t capacity):data_(data),capacity_(capacity){}
    bool add(char c){
        if(!data_||size_>=capacity_)return false;
        data_[size_++]=c;return true;
    }
    bool literal(const char* s){while(*s)if(!add(*s++))return false;return true;}
    bool decimal(uint64_t v){
        if(v<=UINT32_MAX){
            uint32_t n=uint32_t(v);
            char digits[10];unsigned count=0;
            do{digits[count++]=char('0'+n%10u);n/=10u;}while(n);
            while(count)if(!add(digits[--count]))return false;
            return true;
        }
        char d[20];for(auto& x:d)x='0';
        for(int bit=63;bit>=0;--bit){
            unsigned carry=unsigned((v>>bit)&1u);
            for(int j=19;j>=0;--j){
                const unsigned n=unsigned(d[j]-'0')*2u+carry;
                carry=n>=10u;d[j]=char('0'+n-carry*10u);
            }
        }
        unsigned j=0;while(j<19&&d[j]=='0')++j;
        for(;j<20;++j)if(!add(d[j]))return false;
        return true;
    }
    size_t size() const{return size_;}
private:
    char* data_;size_t capacity_,size_{};
};
// Calendar value read from the device RTC on receipt; not synchronized UTC.
struct WallStamp { uint16_t year{}; uint8_t month{},day{},hour{},minute{},second{}; };
static_assert(sizeof(WallStamp)==8,"bounded timestamp storage");
inline bool valid_wall(const WallStamp& s){
    if(!s.year||s.year>9999||!s.month||s.month>12||!s.day||s.hour>23||s.minute>59||s.second>59)return false;
    const unsigned days=s.month==2?28u+unsigned(s.year%4==0&&(s.year%100!=0||s.year%400==0)):
        (s.month==4||s.month==6||s.month==9||s.month==11)?30u:31u;
    return s.day<=days;
}
inline bool two_digits(Line& l,unsigned n){return n<100&&l.add(char('0'+n/10u))&&l.add(char('0'+n%10u));}
inline bool wall_date(Line& l,const WallStamp& s){
    if(!valid_wall(s))return l.literal("UNKNOWN");
    return two_digits(l,s.year/100u)&&two_digits(l,s.year%100u)&&l.add('-')&&two_digits(l,s.month)&&l.add('-')&&two_digits(l,s.day);
}
inline bool wall_time(Line& l,const WallStamp& s){
    return valid_wall(s)?two_digits(l,s.hour)&&l.add(':')&&two_digits(l,s.minute)&&l.add(':')&&two_digits(l,s.second):l.literal("UNKNOWN");
}
struct Event {
    uint64_t hz;
    uint32_t tick;
    uint8_t level;
    unsigned width;
    Shape shape;
    uint32_t session;
    Profile profile;
    uint8_t background;
    WallStamp received{};
};
inline unsigned event_projection(const Event* events,unsigned total,unsigned begin,
                                 const IgnoreList& ignore,unsigned slot,uint8_t* indices){
    unsigned n=0;
    if(!events||!indices||total>32||begin>total)return 0;
    for(unsigned i=begin;i<total;++i)
        if(find_ignore(ignore,slot,uint32_t(events[i].hz/1000u))==ignore_capacity)indices[n++]=uint8_t(i);
    return n;
}
inline bool valid_event(const Event& e){
    return e.hz<=7100000000ULL&&e.session&&e.width&&e.level<=80&&
           e.background<=80&&valid(e.profile)&&unsigned(e.level)>=unsigned(e.background)+e.profile.delta_db;
}
inline const char* shape_name(Shape s){
    if(s==Shape::Narrow)return "NARROW";
    if(s==Shape::Broad)return "BROAD";
    return "UNKNOWN";
}
// Native SET/LOG input geometry. All coordinates local to their panels.
// One immutable mapping for rendering and touch, no overlapping row targets.
constexpr unsigned setup_rows=8,setup_row_height=23,log_rows=7,log_row_height=22;
inline unsigned panel_row(int x,int y,unsigned rows,unsigned height){
    return x>=0&&x<232&&y>=0&&height&&unsigned(y)/height<rows
        ?unsigned(y)/height:rows;
}
inline unsigned bounded_position(unsigned current,unsigned count,int delta){
    if(!count)return 0;
    if(current>=count)current=count-1;
    if(delta>0){unsigned d=unsigned(delta);return d>=count-current?count-1:current+d;}
    if(delta<0){unsigned d=unsigned(-(delta+1))+1u;return d>current?0:current-d;}
    return current;
}
inline unsigned list_count(unsigned total,unsigned begin){return begin<=total?total-begin:0;}
inline unsigned list_top(unsigned selected,unsigned rows,unsigned count){
    if(!rows||!count)return 0;
    if(selected>=count)selected=count-1;
    return selected>=rows?selected-rows+1u:0u;
}
inline unsigned digit_step(unsigned digits,unsigned index){
    if(!digits||digits>7||index>=digits)return 0;
    unsigned step=1;
    for(unsigned i=index+1;i<digits;++i)step*=10u;
    return step;
}
// All numbered HUNTER filenames use four decimal digits, with unchanged suffix.
inline bool slot_digits(char16_t* out,unsigned slot){
    if(!out||slot>9999)return false;
    for(int i=3;i>=0;--i){out[i]=char16_t(u'0'+slot%10u);slot/=10u;}
    return true;
}
inline bool frequency_text(uint32_t khz,char (&out)[9]){
    if(khz>7100000u)return false;
    out[8]=0;out[4]='.';
    for(int i=7;i>=0;--i){if(i==4)continue;out[i]=char('0'+khz%10u);khz/=10u;}
    return true;
}
// Fixed-width display cells and incremental bar update geometry.
// All lengths count pixels upward from the plot's bottom row.
inline bool padded_cell(const char* input,size_t length,char* output,size_t width){
    if(!output||(!input&&length)||length>width)return false;
    for(size_t i=0;i<width;++i)output[i]=i<length?input[i]:' ';
    return true;
}
struct BarDelta { unsigned erase_from,erase_count,draw_from,draw_count; };
inline BarDelta bar_delta(unsigned before,unsigned after){
    return {after,before>after?before-after:0,before,after>before?after-before:0};
}
// Presentation geometry only; a marker is a historical observation, not evidence of current RF presence.
constexpr unsigned marker_columns=120;
inline bool marker_index(uint64_t hz,uint32_t lo_khz,uint32_t hi_khz,unsigned& out){
    if(hi_khz<=lo_khz||hi_khz>7100000u||
       hz<uint64_t(lo_khz)*1000u||hz>uint64_t(hi_khz)*1000u)return false;
    const uint32_t k=uint32_t(hz/1000u);
    out=unsigned((k-lo_khz)*(marker_columns-1u)/(hi_khz-lo_khz));
    return true;
}
inline bool same_observation(const Event& a,const Event& b){
    return a.session==b.session&&a.hz==b.hz;
}
inline void event_markers(const Event* history,unsigned count,uint32_t session,
                          uint32_t lo,uint32_t hi,uint8_t (&marks)[marker_columns]){
    for(unsigned i=0;i<marker_columns;++i)marks[i]=0;
    if(!history||!session)return;
    for(unsigned i=0;i<count;++i){
        const auto& e=history[i];unsigned column=0;
        if(e.session!=session||e.level>80||!marker_index(e.hz,lo,hi,column))continue;
        const uint8_t height=uint8_t(1u+unsigned(e.level)*60u/80u);
        if(height>marks[column])marks[column]=height;
    }
}
// DETAIL shows only immutable recorded measurements. No current-presence claim.
constexpr unsigned detail_rows=10;
inline const char* detail_label(unsigned i){
    if(i==0)return "FREQ Hz";
    if(i==1)return "LEVEL dBFS";
    if(i==2)return "BG dBFS";
    if(i==3)return "EXCESS dB";
    if(i==4)return "WIDTH bins";
    if(i==5)return "SHAPE";
    if(i==6)return "M4 tick";
    if(i==7)return "SESSION";
    if(i==8)return "RTC DATE";
    if(i==9)return "RTC TIME";
    return "";
}
inline bool detail_value(const Event& e,unsigned i,char* data,size_t capacity){
    if(!valid_event(e)||i>=detail_rows||!data)return false;
    Line l(data,capacity);bool ok=false;
    if(i==0)ok=l.decimal(e.hz);
    else if(i==1)ok=(e.level==80||l.add('-'))&&l.decimal(80u-e.level);
    else if(i==2)ok=(e.background==80||l.add('-'))&&l.decimal(80u-e.background);
    else if(i==3)ok=l.add('+')&&l.decimal(unsigned(e.level)-e.background);
    else if(i==4)ok=l.decimal(e.width);
    else if(i==5)ok=l.literal(shape_name(e.shape));
    else if(i==6)ok=l.decimal(e.tick);
    else if(i==7)ok=l.decimal(e.session);
    else if(i==8)ok=wall_date(l,e.received);
    else ok=wall_time(l,e.received);
    return ok&&l.add(0);
}
enum class JournalState:uint8_t { Available, Full, Loss };
constexpr JournalState journal_state(unsigned count,bool dropped){
    return dropped?JournalState::Loss:count>=32?JournalState::Full:JournalState::Available;
}
constexpr bool archive_reusable(unsigned count,unsigned archived,bool verified){
    return count!=0&&count==archived&&verified;
}
inline bool can_clear_archive(unsigned count,unsigned archived,bool verified){return count==0||archive_reusable(count,archived,verified);}
// Old CSV archives carry no durable journal-loss metadata. Never infer zero loss.
enum class ArchiveLoss:uint8_t { Unknown, NoLoss, Loss };
inline const char* archive_header(){return "frequency_hz,m4_tick,level_dbfs_nominal,background_dbfs_nominal,excess_db_nominal,width_bins,shape,class,quality,session,start_khz,stop_khz,lna_db,vga_db,delta_db,profile_kind,step_khz,rtc_local_date,rtc_local_time\n";}
inline const char* archive_loss_suffix(){return ",journal_loss\n";}
// UI rows are bounded; no inferred modulation or coverage claim.
inline bool row(const Event& e,char* out,size_t n){
    if(!valid_event(e)||!out)return false;
    char f[9];if(!frequency_text(uint32_t(e.hz/1000u),f))return false;
    Line l(out,n);
    if(!l.literal(f)||!l.add(' '))return false;
    const char* shape=shape_name(e.shape);
    unsigned length=0;while(shape[length])++length;
    if(!l.literal(shape))return false;
    for(unsigned i=length;i<7;++i)if(!l.add(' '))return false;
    const unsigned magnitude=80u-e.level;
    if(!l.add(' ')||!l.add(' '))return false;
    if(magnitude){
        if(magnitude<10&&!l.add(' '))return false;
        if(!l.add('-')||!l.decimal(magnitude))return false;
    }else if(!l.literal("  0"))return false;
    const unsigned excess=unsigned(e.level)-e.background;
    return l.literal(" +")&&(excess>=10||l.add('0'))&&l.decimal(excess)&&
           (e.background!=0||l.add('*'))&&(e.level!=80||l.add('!'))&&l.add(0);
}
// One out-of-line canonical encoder shared by export and readback.
// Prevent per-sink instantiation and compiler cloning of the serialization body.
__attribute__((noipa)) inline unsigned encode_csv_row(const Event& e,char* bytes,unsigned capacity,ArchiveLoss loss){
    if(!valid_event(e)||!bytes)return 0;
    Line l(bytes,capacity);
    const bool ok=l.decimal(e.hz)&&l.add(',')&&l.decimal(e.tick)&&l.add(',')&&
           (e.level==80||l.add('-'))&&l.decimal(80u-e.level)&&l.add(',')&&
           (e.background==80||l.add('-'))&&l.decimal(80u-e.background)&&l.add(',')&&
           l.decimal(unsigned(e.level)-e.background)&&l.add(',')&&
           l.decimal(e.width)&&l.add(',')&&l.literal(shape_name(e.shape))&&
           l.literal(",UNKNOWN,")&&l.literal(!e.background?(e.level==80?"FLOOR_LIMIT":"FLOOR"):(e.level==80?"LIMIT":"NOMINAL"))&&l.add(',')&&
           l.decimal(e.session)&&l.add(',')&&l.decimal(e.profile.start_khz)&&l.add(',')&&
           l.decimal(e.profile.stop_khz)&&l.add(',')&&l.decimal(e.profile.lna)&&l.add(',')&&
           l.decimal(e.profile.vga)&&l.add(',')&&l.decimal(e.profile.delta_db)&&
           l.add(',')&&l.literal(profile_name(e.profile.kind))&&l.add(',')&&
           l.decimal(e.profile.step_khz)&&l.add(',')&&wall_date(l,e.received)&&l.add(',')&&wall_time(l,e.received)&&(loss==ArchiveLoss::Unknown||(l.add(',')&&l.add(loss==ArchiveLoss::Loss?'1':'0')))&&l.add('\n');
    return ok?unsigned(l.size()):0;
}
template<class Sink>
bool csv_row(const Event& e,Sink sink,ArchiveLoss loss=ArchiveLoss::Unknown){
    char bytes[192];const unsigned size=encode_csv_row(e,bytes,sizeof bytes,loss);
    return size&&sink(bytes,size);
}

// Strict reader for the application's own canonical CSV, never a general CSV importer.
class CsvCursor {
public:
    CsvCursor(const char* data,unsigned size):p_(data),end_(data+size){}
    __attribute__((noipa)) bool next(){
        if(p_==end_)return false;
        first_=p_;
        while(p_!=end_&&*p_!=','&&*p_!='\n')++p_;
        if(p_==end_||p_==first_)return false;
        last_=p_;++p_;return true;
    }
    bool equals(const char* s)const{
        const char* p=first_;while(p!=last_&&*s&&*p==*s){++p;++s;}
        return p==last_&&!*s;
    }
    __attribute__((noipa)) bool number(uint64_t limit,uint64_t& value,bool signed_code=false)const{
        const char* p=first_;const bool negative=signed_code&&p!=last_&&*p=='-';
        if(negative)++p;
        if(p==last_)return false;
        uint64_t n=0;
        for(;p!=last_;++p){
            if(*p<'0'||*p>'9')return false;
            // Largest allowed input is 7.1 GHz, hence multiplication cannot overflow uint64_t.
            n=n*10u+unsigned(*p-'0');if(n>limit)return false;
        }
        if(signed_code&&!negative&&n)return false;
        value=n;return true;
    }
    __attribute__((noipa)) bool read(uint64_t limit,uint64_t& value){return next()&&number(limit,value);}
    bool date(WallStamp& s)const{
        if(equals("UNKNOWN"))return true;
        unsigned y=0,m=0,d=0;
        if(last_-first_!=10||first_[4]!='-'||first_[7]!='-'||
           !digits(0,4,y)||!digits(5,2,m)||!digits(8,2,d))return false;
        s.year=uint16_t(y);s.month=uint8_t(m);s.day=uint8_t(d);return true;
    }
    bool time(WallStamp& s)const{
        if(equals("UNKNOWN"))return !s.year;
        unsigned h=0,m=0,v=0;
        if(!s.year||last_-first_!=8||first_[2]!=':'||first_[5]!=':'||
           !digits(0,2,h)||!digits(3,2,m)||!digits(6,2,v))return false;
        s.hour=uint8_t(h);s.minute=uint8_t(m);s.second=uint8_t(v);return valid_wall(s);
    }
    bool done()const{return p_==end_;}
private:
    bool digits(unsigned off,unsigned count,unsigned& value)const{
        value=0;
        for(unsigned i=0;i<count;++i){const char c=first_[off+i];if(c<'0'||c>'9')return false;
    value=value*10u+unsigned(c-'0');}
        return true;
    }
    const char* p_;const char* end_;const char* first_{nullptr};const char* last_{nullptr};
};
inline bool decode_csv_row(const char* data,unsigned size,Event& result,ArchiveLoss* journal=nullptr){
    if(!data||!size||size>192||data[size-1]!='\n')return false;
    CsvCursor c(data,size);Event e{};uint64_t n=0;
    if(!c.read(7100000000ULL,e.hz)||!c.read(UINT32_MAX,n))return false;
    e.tick=uint32_t(n);
    if(!c.next()||!c.number(80,n,true))return false;
    e.level=uint8_t(80u-n);
    if(!c.next()||!c.number(80,n,true))return false;
    e.background=uint8_t(80u-n);
    if(!c.read(80,n)||e.level<e.background||n!=unsigned(e.level-e.background))return false;
    if(!c.read(UINT32_MAX,n)||!n)return false;
    e.width=unsigned(n);
    if(!c.next())return false;
    if(c.equals("NARROW"))e.shape=Shape::Narrow;
    else if(c.equals("BROAD"))e.shape=Shape::Broad;
    else if(c.equals("UNKNOWN"))e.shape=Shape::Unknown;else return false;
    if(!c.next()||!c.equals("UNKNOWN")||!c.next())return false;
    if(!c.read(UINT32_MAX,n))return false;
    e.session=uint32_t(n);
    if(!c.read(7100000,n))return false;
    e.profile.start_khz=uint32_t(n);
    if(!c.read(7100000,n))return false;
    e.profile.stop_khz=uint32_t(n);
    if(!c.read(40,n))return false;
    e.profile.lna=uint8_t(n);
    if(!c.read(62,n))return false;
    e.profile.vga=uint8_t(n);
    if(!c.read(80,n))return false;
    e.profile.delta_db=uint8_t(n);
    if(!c.next())return false;
    unsigned k=0;while(k<5&&!c.equals(profile_name(ProfileKind(k))))++k;
    if(k==5)return false;
    e.profile.kind=ProfileKind(k);
    if(!c.read(1000000,n))return false;
    e.profile.step_khz=uint32_t(n);
    if(!c.next()||!c.date(e.received)||!c.next()||!c.time(e.received))return false;
    ArchiveLoss loss=ArchiveLoss::Unknown;
    if(journal){
        if(!c.next())return false;
        if(c.equals("0"))loss=ArchiveLoss::NoLoss;
        else if(c.equals("1"))loss=ArchiveLoss::Loss;
        else return false;
    }
    if(!c.done())return false;
    // Canonical re-encoding checks every field, quality label and delimiter exactly.
    if(!csv_row(e,[&](const char* expected,size_t len){
        if(len!=size)return false;
        for(unsigned i=0;i<size;++i)if(data[i]!=expected[i])return false;
        return true;
    },loss))return false;
    result=e;if(journal)*journal=loss;return true;
}
constexpr unsigned archive_row_limit=256;
class ArchiveScan {
public:
    explicit ArchiveScan(unsigned selected):selected_(selected){}
    bool feed(const char* data,unsigned size){
        if(failed_||(!data&&size)){failed_=true;return false;}
        const char* header=archive_header();
        for(unsigned i=0;i<size;++i){
            const char ch=data[i];
            if(!header_done_){
                if(!extended_&&header[header_pos_]=='\n'&&ch==',')extended_=true;
                if(extended_){
                    const char* suffix=archive_loss_suffix();
                    if(ch!=suffix[suffix_pos_]){failed_=true;return false;}
                    ++suffix_pos_;header_done_=suffix[suffix_pos_]==0;
                }else{
                    if(ch!=header[header_pos_]){failed_=true;return false;}
                    ++header_pos_;header_done_=header[header_pos_]==0;
                }
                continue;
            }
            if(used_>=sizeof line_){failed_=true;return false;}
            line_[used_++]=ch;
            if(ch=='\n'){
                Event value{};ArchiveLoss flag=ArchiveLoss::Unknown;
                if(rows_>=archive_row_limit||!decode_csv_row(line_,used_,value,extended_?&flag:nullptr)||
                   (rows_&&flag!=loss_)){failed_=true;return false;}
                loss_=flag;
                if(rows_==selected_)event_=value;
                ++rows_;used_=0;
            }
        }
        return true;
    }
    bool finish(Event& out,unsigned& rows,ArchiveLoss* loss=nullptr)const{
        if(failed_||!header_done_||used_||selected_>=rows_)return false;
        out=event_;rows=rows_;if(loss)*loss=loss_;return true;
    }
private:
    unsigned selected_,header_pos_{0},suffix_pos_{0},used_{0},rows_{0};
    bool extended_{false},header_done_{false},failed_{false};
    ArchiveLoss loss_{ArchiveLoss::Unknown};
    Event event_{};
    char line_[192];
};
}

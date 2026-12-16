// SPDX-License-Identifier: GPL-2.0-or-later
// HLOG F4: read-only archive search criteria and transactional bounded result pages.
#pragma once
#include <cstdint>
#include <cstring>
#if defined(LPC43XX_M0) || defined(HP03_M0_NAMESPACE_TEST)
namespace ui::external_app::neptun_ui_lab::neptun::search {
#else
namespace neptun::search {
#endif
// All ranges inclusive; empty input disables a range. Units are stored integers.
template<class T> struct Range {T lo=0,hi=0;bool enabled=false;bool contains(T v)const{return !enabled||(lo<=v&&v<=hi);}};
enum class Scope:uint8_t {all,file,period};
struct Query {
    Scope scope=Scope::all;
    Range<uint32_t> freq{},width{},elapsed{};
    Range<int32_t> level{},delta{};
    Range<uint64_t> rtc{}; // YYYYMMDDhhmmss, civil estimated seconds, not UTC
    char name[36]{};
    bool observation_filter()const{return freq.enabled||width.enabled||elapsed.enabled||level.enabled||delta.enabled||rtc.enabled;}
    bool valid()const{return scope!=Scope::period||rtc.enabled;}
};
inline char fold(char c){return c>='A'&&c<='Z'?char(c+('a'-'A')):c;}
inline bool name_matches(const char* name,const char* needle){
    if(!*needle)return true;
    for(;*name;++name){const char* a=name,*b=needle;while(*a&&*b&&fold(*a)==fold(*b)){++a;++b;}if(!*b)return true;}return false;
}
inline bool name_valid(const char* s){unsigned n=0;for(;*s;++s){const char c=*s;if(++n>=36||!((c>='0'&&c<='9')||(c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_'||c=='-'||c=='.'))return false;}return true;}
// Bounded integer/decimal parser: no libc floating point, whitespace, overflow or partial input.
inline bool fixed(const char*& s,unsigned decimals,int64_t& v){
    bool neg=false;if(*s=='-'||*s=='+'){neg=*s=='-';++s;}
    if(*s<'0'||*s>'9')return false;
    uint64_t n=0;while(*s>='0'&&*s<='9'){const unsigned d=unsigned(*s++-'0');if(n>(uint64_t(INT64_MAX)-d)/10u)return false;n=n*10u+d;}
    unsigned used=0;if(*s=='.'){if(!decimals)return false;++s;if(*s<'0'||*s>'9')return false;while(*s>='0'&&*s<='9'){if(used==decimals)return false;const unsigned d=unsigned(*s++-'0');if(n>(uint64_t(INT64_MAX)-d)/10u)return false;n=n*10u+d;++used;}}
    while(used<decimals){if(n>uint64_t(INT64_MAX)/10u)return false;n*=10u;++used;}
    v=neg?-int64_t(n):int64_t(n);return true;
}
template<class T> bool pair(const char* s,unsigned decimals,int64_t low,int64_t high,Range<T>& out){
    if(!*s){out={};return true;}int64_t a=0,b=0;
    if(!fixed(s,decimals,a)||*s++!=','||!fixed(s,decimals,b)||*s||a<low||b>high||a>b)return false;
    out={T(a),T(b),true};return true;
}
// Exactly fourteen decimal digits, Gregorian dates in the NHJ RTC range.
inline bool civil(uint64_t v){const uint32_t date=uint32_t(v/1000000u),time=uint32_t(v%1000000u);const unsigned y=date/10000u,m=date/100%100,d=date%100;
    if(y<2020||y>2099||m<1||m>12||d<1||time/10000>=24||time/100%100>=60||time%100>=60)return false;
    const unsigned days=m==2?28u+(y%4==0):((m==4||m==6||m==9||m==11)?30u:31u);return d<=days;
}
inline bool rtc_pair(const char* s,Range<uint64_t>& out){
    if(!*s){out={};return true;}uint64_t a=0,b=0;
    for(unsigned i=0;i<14;++i){if(*s<'0'||*s>'9')return false;a=a*10u+unsigned(*s++-'0');}if(*s++!=',')return false;
    for(unsigned i=0;i<14;++i){if(*s<'0'||*s>'9')return false;b=b*10u+unsigned(*s++-'0');}
    if(*s||!civil(a)||!civil(b)||a>b)return false;
    out={a,b,true};return true;
}
// Transactional, independently editable inclusive endpoints. Missing endpoints
// use the physical/parser domain, not a fabricated active bound.
enum class EditError:uint8_t {none,format,range,order};
template<class T> __attribute__((noinline)) EditError put_bound(Range<T>& r,bool upper,bool other,bool present,T v,T low,T high){
    if(present&&(v<low||v>high))return EditError::range;
    const T lo=upper?(other?r.lo:low):(present?v:low);
    const T hi=upper?(present?v:high):(other?r.hi:high);
    if(lo>hi)return EditError::order;
    r={lo,hi,other||present};return EditError::none;
}
inline EditError edit_bound(Query& q,unsigned field,const char* s,bool other){
    if(field<1||field>12)return EditError::format;
    const bool upper=(field&1u)==0,present=*s!=0;
    if(field>=11){
        uint64_t v=0;unsigned n=0;
        for(;*s;++s){if(*s<'0'||*s>'9'||n==14)return EditError::format;v=v*10u+unsigned(*s-'0');++n;}
        if(present){if(n==8)v=v*1000000u+(upper?235959u:0u);else if(n!=14)return EditError::format;if(!civil(v))return EditError::format;}
        return put_bound(q.rtc,upper,other,present,v,uint64_t(20200101000000ULL),uint64_t(20991231235959ULL));
    }
    const unsigned k=(field-1)/2;
    int64_t v=0;
    if(present&&(!fixed(s,k==0||k==4?3:k==2?0:1,v)||*s))return EditError::format;
    if(k==1||k==3){
        if(v<INT32_MIN||v>INT32_MAX)return EditError::range;
        return put_bound(k==1?q.level:q.delta,upper,other,present,int32_t(v),int32_t(INT32_MIN),int32_t(INT32_MAX));
    }
    const uint32_t low=k==2?1u:0u,high=k==0?7100000u:UINT32_MAX;
    if(present&&(v<low||v>high))return EditError::range;
    return put_bound(k==0?q.freq:k==2?q.width:q.elapsed,upper,other,present,uint32_t(v),low,high);
}
struct Sample {uint32_t khz=0,ms=0,bw=0;int32_t db10=0,bg10=0;uint64_t rtc=0;};
inline bool matches(const Query& q,const Sample& s){
    const int64_t delta=int64_t(s.db10)-s.bg10;
    return q.freq.contains(s.khz)&&q.level.contains(s.db10)&&q.elapsed.contains(s.ms)&&
        (!q.width.enabled||(s.bw&&q.width.contains(s.bw)))&&
        (!q.delta.enabled||(delta>=q.delta.lo&&delta<=q.delta.hi))&&
        (!q.rtc.enabled||(s.rtc&&q.rtc.contains(s.rtc)));
}
// Full source frame bytes plus physical and observation ordinal permit exact checked reopening.
struct Hit {char name[48]{};uint8_t frame[48]{};uint32_t physical=0,ordinal=0;uint64_t rtc=0;};
struct FileHit {Hit first{};uint32_t matches=0;uint64_t start=0;};
// Writes tentative slots after the committed page. A late CRC error/STOP discards
// the entire current file without publishing any of its records or counts.
class Pages {
public:
    static constexpr unsigned capacity=9;
    void reset(uint64_t records_first=0,uint64_t files_first=0){record_first_=records_first;file_first_=files_first;records_=files_=0;record_used_=file_used_=0;begin_file();}
    void begin_file(){pending_=0;pending_used_=0;first_={};}
    bool add(const Hit& h){return add(h.name,h.frame,h.physical,h.ordinal,h.rtc);}
    // Materialize only the first match and the requested page, never a per-match temporary.
    bool add(const char* name,const uint8_t* frame,uint32_t physical,uint32_t ordinal,uint64_t rtc){
        if(pending_==UINT32_MAX||records_>UINT64_MAX-pending_-1)return false;
        const uint64_t rank=records_+pending_;
        const bool in_page=rank>=record_first_&&rank-record_first_<capacity;
        if(in_page&&record_used_+pending_used_>=capacity)return false;
        if((!pending_||in_page)&&std::strlen(name)>=sizeof first_.name)return false;
        if(!pending_)store(first_,name,frame,physical,ordinal,rtc);
        if(in_page){auto& dst=record_rows_[record_used_+pending_used_++];if(!pending_)dst=first_;else store(dst,name,frame,physical,ordinal,rtc);}
        ++pending_;return true;
    }
    bool commit(const char* name,uint64_t start,bool empty_match){
        if(!pending_&&!empty_match){begin_file();return true;}
        if(files_==UINT64_MAX||records_>UINT64_MAX-pending_)return false;
        if(files_>=file_first_&&files_-file_first_<capacity){if(file_used_>=capacity)return false;auto& f=file_rows_[file_used_++];f={};f.first=first_;if(!pending_)std::strcpy(f.first.name,name);f.matches=pending_;f.start=start;}
        records_+=pending_;record_used_+=pending_used_;++files_;begin_file();return true;
    }
    void discard(){begin_file();}
    uint64_t records()const{return records_;}uint64_t files()const{return files_;}
    uint64_t record_first()const{return record_first_;}uint64_t file_first()const{return file_first_;}
    unsigned record_used()const{return record_used_;}unsigned file_used()const{return file_used_;}
    const Hit& record(unsigned i)const{return record_rows_[i];}const FileHit& file(unsigned i)const{return file_rows_[i];}
private:
    static void store(Hit& dst,const char* name,const uint8_t* frame,uint32_t physical,uint32_t ordinal,uint64_t rtc){
        const auto len=std::strlen(name)+1; // add() verifies length before store()
        std::memcpy(dst.name,name,len);std::memset(dst.name+len,0,sizeof dst.name-len);
        std::memcpy(dst.frame,frame,sizeof dst.frame);dst.physical=physical;dst.ordinal=ordinal;dst.rtc=rtc;
    }
    Hit record_rows_[capacity]{},first_{};FileHit file_rows_[capacity]{};
    uint64_t record_first_=0,file_first_=0,records_=0,files_=0;uint32_t pending_=0;unsigned record_used_=0,file_used_=0,pending_used_=0;
};
}

// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "practical_cal.hpp"
#include "private_codec.hpp"
#include <cstddef>
namespace neptun_indicator::practical_cal {
// NPM1: exact selected-band integrated-power geometry, pinned SDK.
// 24-byte header followed by sorted eight-byte cells. Entire file digest
// checked before returning a value. No allocation, no writes.
constexpr uint32_t magic=0x314d504eu, extended_magic=0x324d504eu, sdk_tag=0x5a2d755eu, rate=20000000u;
constexpr unsigned header_bytes=24, row_bytes=8, max_rows=60000;
using Read=bool(*)(void*,uint8_t*,size_t);
using Close=bool(*)(void*);
struct Key{uint32_t frequency;uint8_t gain,amp;}; // units 100 kHz; NPM2 17-bit frequency
struct Match{Cell value{};bool interpolated{},found{};};
inline bool key_valid(Key k){return k.frequency&&k.frequency<=70000&&k.gain<192&&k.amp<=1;}
// Lexicographic key: valid gain fits 8 bits and AMP fits one bit.
// Holes in the rank are intentional; NPM1 wire order is unchanged.
inline uint32_t order(Key k){return (uint32_t(k.frequency)<<9)|(uint32_t(k.amp)<<8)|k.gain;}
// Ordered v2 standalone noise sweep; exactly the PC compiler inventory.
constexpr uint32_t noise_nodes[]={1,2,5,10,20,50,100,200,500,1000,2000,4000,8000,12000,16000,20000,
    23100,23200,23300,25700,25800,25900,30000,35000,40000,45000,50000,55000,60000,65000,70000};
constexpr unsigned noise_count=sizeof(noise_nodes)/sizeof(noise_nodes[0])*384u;
inline Key noise_key(unsigned i){
    if(i>=noise_count)return {};
    return {noise_nodes[i/384u],uint8_t(i%192u),uint8_t((i/192u)&1u)};
}
struct NoiseSamples{
    int16_t levels[32]{};
    unsigned count{};
    bool add(int16_t v){
        if(count==32||v< -1200||v> -150)return false;
        unsigned i=count++;
        while(i&&levels[i-1]>v){levels[i]=levels[i-1];--i;}
        levels[i]=v;return true;
    }
    int16_t result()const{
        return count==32&&int(levels[31])-levels[0]<=30?
            int16_t((int(levels[15])+levels[16])/2):unavailable;
    }
    void reset(){count=0;}
};
inline uint16_t u16(const uint8_t* p){return uint16_t(unsigned(p[0])|(unsigned(p[1])<<8));}
inline int16_t i16(const uint8_t* p){const auto v=u16(p);return int16_t(v<=32767?int(v):int(v)-65536);}
inline bool valid_cell(Cell c){
    return (c.correction==unavailable||(c.correction>=-3000&&c.correction<=3000))&&
           (c.terminated_floor==unavailable||(c.terminated_floor>=-1600&&c.terminated_floor<=31));
}
inline uint32_t digest(uint32_t h,const uint8_t* p,unsigned n){
    for(unsigned i=0;i<n;++i)h=(h^p[i])*16777619u;
    return h;
}
// The width changes below 1MHz. Do not interpolate across known
// receiver route boundaries; missing exact points stay unavailable.
inline unsigned segment(unsigned f){return f<10?0:f<23200?1:f<25800?2:f<=60000?3:4;}
inline int16_t interpolate(int16_t a,int16_t b,unsigned x,unsigned n){
    if(a==unavailable||b==unavailable||!n||x>n)return unavailable;
    const int32_t d=(int32_t(b)-a)*int32_t(x);
    return int16_t(a+(d+(d>=0?int32_t(n/2):-int32_t(n/2)))/int32_t(n));
}
// One verified sequential pass. Visitor state is private scratch: never
// publish any result until this function has accepted the complete file.
using Visit=void(*)(void*,Key,Cell);
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool scan_rows(uint64_t size,void* ctx,Read read,void* visitor,Visit visit){
    if(!read||size<header_bytes)return false;
    uint8_t p[header_bytes];
    if(!read(ctx,p,sizeof p)||
       private_codec::get32(p+12)!=rate||private_codec::get32(p+16)!=sdk_tag||
       private_codec::get32(p+20)!=private_codec::checksum(p,20))return false;
    const auto version=private_codec::get32(p);
    if(version!=magic&&version!=extended_magic)return false;
    const auto count=private_codec::get32(p+4);
    const auto expected=private_codec::get32(p+8);
    if(!count||count>max_rows||size!=header_bytes+count*row_bytes)return false;
    uint32_t sum=2166136261u,previous=0;
    for(unsigned i=0;i<count;++i){
        if(!read(ctx,p,row_bytes))return false;
        // NPM2 byte 3: AMP bit 0, frequency bit 16 in bit 1.
        // Legacy files must not contain the extension or out-of-range keys.
        if(p[3]>(version==magic?1u:3u))return false;
        const Key k{uint32_t(u16(p))|(uint32_t(p[3]&2u)<<15),p[2],uint8_t(p[3]&1u)};
        if(version==magic&&k.frequency>60000)return false;
        const Cell c{i16(p+4),i16(p+6)};
        const uint32_t rank=order(k);
        if(!key_valid(k)||!valid_cell(c)||rank<=previous)return false;
        previous=rank;sum=digest(sum,p,row_bytes);
        if(visit)visit(visitor,k,c);
    }
    return sum==expected;
}
template<class Visitor>
inline bool scan(uint64_t size,void* ctx,Read read,Visitor visit){
    return scan_rows(size,ctx,read,&visit,[](void* v,Key k,Cell c){
        (*static_cast<Visitor*>(v))(k,c);
    });
}
inline bool validate_matrix(uint64_t size,void* ctx,Read read){
    return scan_rows(size,ctx,read,nullptr,nullptr);
}
// Exact point is the inclusive left endpoint. An explicitly unavailable
// field remains unavailable; never search past an invalid field.
struct Bracket {
    // Empty endpoints are represented by frequency zero, not Cell values.
    // Zero-fill scratch instead of copying a nonzero aggregate constant
    // from an anonymous .rodata pool in the external ARM image.
    Cell left{0,0},right{0,0};
    uint32_t lo{},hi{};
    void observe(Key wanted,Key k,Cell c){
        if(k.gain!=wanted.gain||k.amp!=wanted.amp)return;
        if(k.frequency<=wanted.frequency){lo=k.frequency;left=c;}
        else if(!hi){hi=k.frequency;right=c;}
    }
    Match result(Key wanted)const{
        Match out{};
        if(lo==wanted.frequency){out.value=left;out.found=true;}
        else if(lo&&hi&&hi-lo<=5000&&segment(lo)==segment(hi)){
            // By construction lo < wanted.frequency < hi.
            // Do not interpolate nominal gain across the source waveform boundary.
            // Terminated floor is independent of the generator.
            out.value.correction=lo<=9000&&hi>9000?unavailable:
                interpolate(left.correction,right.correction,wanted.frequency-lo,hi-lo);
            out.value.terminated_floor=interpolate(left.terminated_floor,right.terminated_floor,wanted.frequency-lo,hi-lo);
            out.interpolated=out.found=true;
        }
        return out;
    }
};
inline bool lookup(uint64_t size,void* ctx,Read read,Key wanted,Match& out){
    out={};if(!key_valid(wanted))return false;
    Bracket scratch{};
    if(!scan(size,ctx,read,[&](Key k,Cell c){scratch.observe(wanted,k,c);}))return false;
    out=scratch.result(wanted);return true;
}
// A caller-owned snapshot of the exact requested contexts. Prepare only
// while RX is retired. No allocation or SD operation in get(). Rebuild
// on profile/geometry/gain or matrix revision change; never reuse across
// unverified device identities. The caller still owns file close checks.
template<unsigned Capacity>
class Client {
    static_assert(Capacity>0&&Capacity<=32,"bounded practical calibration cache");
    Key keys_[Capacity]{};
    Match values_[Capacity]{};
    unsigned count_{};
public:
    void reset(){count_=0;}
    bool prepare(uint64_t size,void* ctx,Read read,const Key* keys,unsigned n){
        reset();
        if(!keys||!n||n>Capacity)return false;
        Bracket scratch[Capacity]{};
        for(unsigned i=0;i<n;++i)if(!key_valid(keys[i]))return false;
        if(!scan(size,ctx,read,[&](Key k,Cell c){
            for(unsigned i=0;i<n;++i)scratch[i].observe(keys[i],k,c);
        }))return false;
        for(unsigned i=0;i<n;++i){
            keys_[i]=keys[i];values_[i]=scratch[i].result(keys[i]);
        }
        count_=n;return true;
    }
    bool get(Key key,Match& out)const{
        out={};if(!key_valid(key))return false;
        const auto rank=order(key);
        for(unsigned i=0;i<count_;++i)if(order(keys_[i])==rank){
            out=values_[i];return true;
        }
        return false;
    }
};

// Consumer boundary: the binding comes from an externally verified profile
// owner; this type does not claim to discover device identity or activate SD.
// A zero token/revision means the binding has not been admitted.
struct Binding {
    uint64_t device_token{};
    uint32_t revision{};
    uint32_t payload_digest{};
    bool same(const Binding& b)const{
        return device_token&&revision&&device_token==b.device_token&&
            revision==b.revision&&payload_digest==b.payload_digest;
    }
};
// Device-side commit record. A separate marker is written only after the
// inactive NPM1 payload has been closed and independently read back.
// Integrity checks detect accidental corruption, not hostile modification.
// Binding.device_token must originate from a verified profile owner.
constexpr uint32_t active_magic=0x3141504eu; // NPA1
constexpr unsigned active_bytes=32;
struct Active {
    Binding binding{};
    uint32_t bytes{};
};
inline bool active_valid(const Active& a){
    return a.binding.same(a.binding)&&a.bytes>=header_bytes+row_bytes&&
        a.bytes<=header_bytes+max_rows*row_bytes&&
        (a.bytes-header_bytes)%row_bytes==0;
}
inline void encode_active(uint8_t (&b)[active_bytes],const Active& a){
    private_codec::put32(b,active_magic);
    private_codec::put32(b+4,a.binding.revision);
    private_codec::put64(b+8,a.binding.device_token);
    private_codec::put32(b+16,a.bytes);
    private_codec::put32(b+20,a.binding.payload_digest);
    private_codec::put32(b+24,sdk_tag);
    private_codec::put32(b+28,private_codec::checksum(b,28));
}
inline bool decode_active(const uint8_t (&b)[active_bytes],Active& out){
    out={};
    if(private_codec::get32(b)!=active_magic||private_codec::get32(b+24)!=sdk_tag||
       private_codec::get32(b+28)!=private_codec::checksum(b,28))return false;
    Active a{{private_codec::get64(b+8),private_codec::get32(b+4),
              private_codec::get32(b+20)},private_codec::get32(b+16)};
    if(!active_valid(a))return false;
    out=a;return true;
}
// Shared bound stream adapter; scan still validates all cells and checksums.
struct BoundInput {
    void* owner;
    Read read;
    uint32_t digest;
    bool header{true};
    static bool next(void* opaque,uint8_t* dst,size_t n){
        auto& in=*static_cast<BoundInput*>(opaque);
        if(!in.read||!in.read(in.owner,dst,n))return false;
        if(in.header){
            in.header=false;
            if(n!=header_bytes||private_codec::get32(dst+8)!=in.digest)return false;
        }
        return true;
    }
};
struct Context {
    uint64_t frequency_hz{};
    uint32_t sample_rate{},width_hz{},rf_bandwidth{};
    uint8_t lna{},vga{},amp{},dc{};
    // Explicitly name the measured quantity; zero is never a valid metric.
    enum class Metric:uint8_t { Unknown, SelectedBandIntegrated };
    Metric metric{Metric::Unknown};
};
inline bool context_key(const Context& c,Key& out){
    out={};
    if(c.frequency_hz<100000ull||c.frequency_hz>7000000000ull||
       c.frequency_hz%100000ull||c.sample_rate!=rate||c.rf_bandwidth!=12000000u||
       c.dc!=2||c.metric!=Context::Metric::SelectedBandIntegrated||
       c.width_hz!=(c.frequency_hz<1000000ull?100000u:1000000u)||
       c.lna>40||c.lna%8||c.vga>62||c.vga%2||c.amp>1)return false;
    out={uint32_t(c.frequency_hz/100000ull),uint8_t((c.lna/8u)*32u+c.vga/2u),c.amp};
    return true;
}
// Same existing scan and cache. The owner must serialize prepare/get/reset,
// hand off an already opened read stream, and supply its close callback.
// Cache publication occurs only after successful close and digest binding.
// No read, close, heap allocation or profile parsing in get().
template<unsigned Capacity>
class VerifiedClient {
    Client<Capacity> client_;
    Binding binding_{};
public:
    void reset(){client_.reset();binding_={};}
    bool prepare(uint64_t size,void* owner,Read read,Close close,
                 const Binding& binding,const Context* contexts,unsigned n){
        reset();
        if(!close)return false; // invalid owner contract; no acquisition performed here
        bool ok=read&&binding.same(binding)&&contexts&&n&&n<=Capacity;
        Key keys[Capacity]{};
        if(ok)for(unsigned i=0;i<n;++i)if(!context_key(contexts[i],keys[i])){ok=false;break;}
        if(ok){
            BoundInput input{owner,read,binding.payload_digest};
            ok=client_.prepare(size,&input,BoundInput::next,keys,n);
        }
        const bool closed=close(owner);
        if(!ok||!closed){reset();return false;}
        binding_=binding;
        return true;
    }
    bool get(const Binding& current,const Context& context,Match& out)const{
        out={};
        if(!binding_.same(current))return false;
        Key key{};
        return context_key(context,key)&&client_.get(key,out);
    }
};
}

// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <cstddef>
namespace neptun_ipc {
constexpr size_t window_offset=256, window_bytes=256;
constexpr size_t request_offset=0, request_bytes=64;
constexpr size_t result_offset=64, result_bytes=160;
constexpr size_t completion_offset=224, completion_bytes=32;
static_assert(request_offset+request_bytes==result_offset &&
 result_offset+result_bytes==completion_offset &&
 completion_offset+completion_bytes==window_bytes,"IPC extent");
constexpr size_t header_bytes=24, checksum_bytes=4;
constexpr uint8_t version=1, committed=0xa5;
enum class Kind:uint8_t { Request=1, Indicator=2, Spectrum=3, Completion=4 };
enum class Status:uint8_t { Complete=1, NoData=2, DmaError=3, Fault=4 };
struct Identity { uint64_t epoch; uint32_t transaction; };
inline bool equal(Identity a,Identity b){return a.epoch==b.epoch&&a.transaction==b.transaction;}
inline bool valid(Identity a){return a.epoch!=0&&a.transaction!=0;}
inline void put32(uint8_t* p,uint32_t v){for(unsigned i=0;i<4;++i)p[i]=uint8_t(v>>(8*i));}
inline uint32_t get32(const uint8_t* p){uint32_t v=0;for(unsigned i=0;i<4;++i)v|=uint32_t(p[i])<<(8*i);return v;}
inline void put64(uint8_t* p,uint64_t v){put32(p,uint32_t(v));put32(p+4,uint32_t(v>>32));}
inline uint64_t get64(const uint8_t* p){return uint64_t(get32(p))|(uint64_t(get32(p+4))<<32);}
inline uint32_t checksum(const uint8_t* p,size_t n){
 uint32_t h=2166136261u;for(size_t i=0;i<n;++i)h=(h^p[i])*16777619u;return h;
}
inline size_t slot_size(Kind k){
 if(k==Kind::Request)return request_bytes;
 if(k==Kind::Indicator||k==Kind::Spectrum)return result_bytes;
 if(k==Kind::Completion)return completion_bytes;
 return 0;
}
inline size_t payload_size(Kind k){
 if(k==Kind::Request)return 36;
 if(k==Kind::Indicator)return 68;
 if(k==Kind::Spectrum)return 132;
 if(k==Kind::Completion)return 4;
 return 0;
}
inline bool status_valid(uint8_t v){return v>=1&&v<=4;}
// Codec for LOCAL snapshots only. Shared-memory barriers/ownership belong to target adapter.
// Source and destination spans must not overlap. No dynamic allocation.
inline bool encode(uint8_t* out,size_t extent,Kind k,Identity id,const uint8_t* payload,size_t count){
 const size_t n=slot_size(k);
 if(!out||!payload||!n||extent!=n||count!=payload_size(k)||!valid(id))return false;
 if(k==Kind::Completion&&(!status_valid(payload[0])||payload[1]||payload[2]||payload[3]))return false;
 for(size_t i=0;i<n;++i)out[i]=0;
 out[1]='N';out[2]='I';out[3]=version;out[4]=uint8_t(k);out[5]=uint8_t(count);
 put32(out+8,id.transaction);put32(out+12,~id.transaction);put64(out+16,id.epoch);
 for(size_t i=0;i<count;++i)out[header_bytes+i]=payload[i];
 put32(out+n-4,checksum(out+1,n-5));out[0]=committed;return true;
}
inline bool validate(const uint8_t* in,size_t extent,Kind k,Identity id){
 const size_t n=slot_size(k),count=payload_size(k);
 if(!in||!n||extent!=n||!valid(id))return false;
 if(in[0]!=committed||in[1]!='N'||in[2]!='I'||in[3]!=version||
 in[4]!=uint8_t(k)||in[5]!=count||in[6]||in[7]||
 get32(in+8)!=id.transaction||get32(in+12)!=~id.transaction||get64(in+16)!=id.epoch)return false;
 for(size_t i=header_bytes+count;i<n-4;++i)if(in[i])return false;
 if(k==Kind::Completion&&(!status_valid(in[24])||in[25]||in[26]||in[27]))return false;
 return get32(in+n-4)==checksum(in+1,n-5);
}
inline bool decode(const uint8_t* in,size_t extent,Kind k,Identity id,uint8_t* out,size_t count){
 if(!out||count!=payload_size(k)||!validate(in,extent,k,id))return false;
 for(size_t i=0;i<count;++i)out[i]=in[header_bytes+i];
 return true;
}
}

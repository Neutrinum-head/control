// SPDX-License-Identifier: GPL-2.0-or-later
#include "ipc_payload.hpp"
#include "ipc_shared.hpp"
#include <cassert>
#include <cstdio>
using namespace neptun_ipc;
int main(){
 uint8_t mem[512],req[36],payload[68],slot[160],snap[160],request_slot[64];
 for(auto& b:mem)b=0x7b;
 SharedWindow w(mem,sizeof mem);
 SharedWindow short_window(mem,511);
 const Identity id{12,1};
 IndicatorRequest r{1,2,4294967296ULL,4294967297ULL},r2{};
 assert(pack_request(req,r)&&unpack_request(req,r2)&&r2.start_hz==r.start_hz);
 req[35]=1;assert(!unpack_request(req,r2));req[35]=0;
 assert(!pack_request(req,{1,2,100,100}));
 assert(encode(request_slot,64,Kind::Request,id,req,36));
 assert(!short_window.publish(Kind::Request,id,request_slot,64));
 assert(w.publish(Kind::Request,id,request_slot,64));
 assert(w.snapshot(Kind::Request,id,snap,64));
 for(size_t i=0;i<256;++i)assert(mem[i]==0x7b);
 IndicatorResult a{1,2,3,4,1000,127,5,6,-32768,32767,-123,0,440,1,1},b{};
 assert(pack_result(payload,a)&&unpack_result(payload,r,b));
 assert(b.primary_db10==-32768&&b.secondary_db10==32767&&b.absolute_db10==-123);
 assert(!unpack_result(payload,{1,3,100,101},b));
 payload[67]=1;assert(!unpack_result(payload,r,b));payload[67]=0;
 assert(encode(slot,160,Kind::Indicator,id,payload,68));
 assert(w.publish(Kind::Indicator,id,slot,160));
 assert(w.snapshot(Kind::Indicator,id,snap,160));
 assert(!w.snapshot(Kind::Indicator,{12,2},snap,160));
 assert(!w.snapshot(Kind::Spectrum,id,snap,160));
 for(size_t i=0;i<160;++i){
  mem[320+i]^=1;assert(!w.snapshot(Kind::Indicator,id,snap,160));mem[320+i]^=1;
 }
 assert(!w.clear_after_release(false));assert(w.clear_after_release(true));
 for(size_t i=0;i<256;++i){assert(mem[i]==0x7b);assert(mem[256+i]==0);}
 std::puts("CORE02B3_SHARED_HOST_PASS");
}

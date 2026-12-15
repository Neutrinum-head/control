// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdint>
#include <cassert>
#include <iostream>
#include "channel_config.hpp"
#include "../neptun_core/frequency_range.hpp"
#include "calibration.hpp"
#include "spectrum_controls.hpp"
#include "settings_codec.hpp"
#include "setup_controls.hpp"
#include "calibration_record.hpp"
int main(){
 using namespace neptun_a05;
 neptun_config::Channel c; Markers m;neptun_cal::Reference r;
 c.start_khz=200000;c.stop_khz=300000;c.step_khz=1000;
 assert(adjust_quick(c,m,15,1)&&c.start_khz==199500&&c.stop_khz==300500);
 assert(adjust_quick(c,m,15,-1)&&c.start_khz==200000&&c.stop_khz==300000);
 c.step_khz=1; auto w=c.stop_khz-c.start_khz;
 assert(adjust_quick(c,m,15,1)&&c.stop_khz-c.start_khz==w+1);
 assert(adjust_quick(c,m,15,-1)&&c.stop_khz-c.start_khz==w&&c.start_khz==200000&&c.stop_khz==300000);
 c.fft_shift=3;c.average=8;assert(neptun_config::valid_request(c));
 for(unsigned id:{16u,20u,21u,22u,23u}){auto old=m.mode;assert(edit_setup_value(c,r,m,id,0,true,-1)&&m.mode==(old^marker_bit(id)));}
 assert(apply_quick_number(c,m,19,22000000)==NumberResult::Ok);
 assert(apply_quick_number(c,m,24,53000000)==NumberResult::Ok);
 assert(m.level==-22&&m.level2==-53);
 SettingsRecord a;assert(encode_settings(a,1,c,r,m));
 Markers n;neptun_config::Channel next;neptun_cal::Reference q;
 assert(decode_settings(a,next,q,n)&&n.level==m.level&&n.level2==m.level2&&n.mode==m.mode);
 a.bytes[3]='1';a.bytes[27]=2;a.bytes[31]=0;put32(a.bytes+52,settings_checksum(a));
 assert(decode_settings(a,next,q,n)&&n.mode==6&&n.level2==-60);
 c.start_khz=100;c.stop_khz=400;c.hann=0;c.average=1;
 assert(neptun_config::sample_rate(c)==1250000);
 assert(neptun_config::bin_millihz(c)==610351);
 assert(neptun_config::bin_hz(c,1024)==250000);
 assert(neptun_config::bin_hz(c,1025)==250610);
 c.start_khz=100000;c.stop_khz=101000;
 assert(neptun_config::sample_rate(c)==2500000);
 neptun_cal::Calibration cal;
 neptun_cal::Diagnostic d;d.ref.enabled=true;d.ref.khz=100500;d.ref.input_dbm=-40;
 d.rate=neptun_config::sample_rate(c);d.seq=1;d.peak_hz=100500000;d.dbfs=-30;d.model_ok=d.peak_valid=true;
 assert(cal.add(c,d));d.seq=2;d.ref.input_dbm=-50;d.dbfs=-40;assert(cal.add(c,d));
 CalibrationRecord cr;assert(encode_calibration(cr,4,cal));neptun_cal::Calibration restored;
 assert(decode_calibration(cr,restored)&&restored.count==2);
 int estimate=0;assert(restored.estimate10(c,d,estimate)&&estimate==-500);
 for(unsigned i=0;i<cr.size;++i){cr.bytes[i]^=1;assert(!decode_calibration(cr,restored));cr.bytes[i]^=1;}
 cal.clear();assert(encode_calibration(cr,5,cal)&&decode_calibration(cr,restored)&&!restored.count);
 // Encoder overshoot clamps exactly to the drawable half-open interval.
 c.start_khz=100000;c.stop_khz=101000;c.step_khz=1000;
 m.a_hz=100500000;m.b_hz=100500000;
 assert(adjust_quick(c,m,17,1)&&m.a_hz==100999999);
 assert(adjust_quick(c,m,17,-1)&&m.a_hz==100000000);
 assert(adjust_quick(c,m,18,-1)&&m.b_hz==100000000);
 assert(adjust_quick(c,m,18,1)&&m.b_hz==100999999);
 c.start_khz=200000;c.stop_khz=201000;keep_markers_visible(c,m);
 assert(m.a_hz==200333333&&m.b_hz==200666666);
 // Exact integer conversion across the full RF range, especially 4 GHz.
 for(uint32_t k=0;k<=neptun_config::max_khz;k+=97){
     uint32_t got=0;const int64_t hz=int64_t(k)*1000;
     assert(exact_khz(hz,got)&&got==k);
     if(k<neptun_config::max_khz)assert(!exact_khz(hz+999,got));
 }
 for(int64_t hz=3999998000LL;hz<=4000002000LL;++hz){
     uint32_t got=0;assert(exact_khz(hz,got)==(hz%1000==0));
     if(hz%1000==0)assert(got==hz/1000);
 }
 for(uint32_t lo:{0u,1u,100000u,6000000u,7099000u})for(uint32_t width:{1u,3u,100u,999u})for(uint32_t step:{1u,10u,1000u,1000000u})for(int sign:{-1,1}){
     neptun_config::Channel p;p.start_khz=lo;p.stop_khz=lo+width;p.step_khz=step;
     const int64_t wanted=int64_t(width)+int64_t(sign)*step,mid=int64_t(lo)*2+width;
     int64_t start=(mid-wanted+(mid&1))/2;
     if(start<0)start=0;
     if(start+wanted>neptun_config::max_khz)start=neptun_config::max_khz-wanted;
     const bool valid=wanted>=1&&wanted<=neptun_config::max_khz;
     assert(span_step(p,sign)==valid);
     if(valid)assert(p.start_khz==start&&p.stop_khz==start+wanted);
 }
 // F10a bounded decimal/range/marker equivalence.
 for(unsigned i=0;i<10000;++i){
     unsigned got=UINT32_MAX;const int64_t v=int64_t(i)*1000000;
     assert(neptun_mk::exact_million(v,got)&&got==i);
     assert(!neptun_mk::exact_million(v+1,got));
     char digits[4];neptun_mk::fixed_decimal(digits,4,i);
     unsigned decoded=0;for(char d:digits)decoded=10u*decoded+unsigned(d-'0');
     assert(decoded==i);
 }
 uint32_t seed=91;
 auto random=[&](){seed=seed*1664525u+1013904223u;return seed;};
 for(unsigned i=0;i<50000;++i){
     neptun_config::Channel p;p.start_khz=random()%7100000u;
     p.stop_khz=p.start_khz+1+random()%(7100000u-p.start_khz);
     const int64_t lo=int64_t(p.start_khz)*1000,hi=int64_t(p.stop_khz)*1000;
     Markers mm;mm.a_hz=mm.b_hz=-1;keep_markers_visible(p,mm);
     assert(mm.a_hz==lo+(hi-lo)/3&&mm.b_hz==lo+2*(hi-lo)/3);
     const unsigned field=i&1?8u:15u;
     const int64_t hz=i%4==0?int64_t(random()%14200001u)*500:
         i%4==1?int64_t(random()%7100001u)*1000:
         i%4==2?int64_t(random())*2-1000000000LL:int64_t(random())*2+1;
     auto expected=NumberResult::Invalid;
     neptun_core::FrequencyRange range{lo,hi};uint32_t a0=0,b0=0;
     if(hz>=0&&hz<=7100000000LL){
         const auto res=neptun_core::edit_range(range,field==8?neptun_core::FrequencyField::CenterTwice:
             neptun_core::FrequencyField::Span,field==8?2*hz:hz,0,7100000000LL);
         if(res==neptun_core::EditResult::HalfHzConflict)expected=NumberResult::Grid;
         else if(res==neptun_core::EditResult::Ok)expected=exact_khz(range.start,a0)&&exact_khz(range.stop,b0)?
             NumberResult::Ok:NumberResult::Grid;
     }
     uint32_t unused=0;
     assert(apply_number(p,unused,mm,field,hz)==expected);
     if(expected==NumberResult::Ok)assert(p.start_khz==a0&&p.stop_khz==b0);
     else assert(int64_t(p.start_khz)*1000==lo&&int64_t(p.stop_khz)*1000==hi);
 }
 std::cout<<"F10A DECIMAL RANGE MARKER EQUIVALENCE PASS\n";
 // Same explicit SD byte representation on every alignment.
 uint64_t wire_seed=0x123456789abcdef0ULL;
 for(unsigned i=0;i<65536;++i){
    wire_seed=wire_seed*6364136223846793005ULL+1;
    uint8_t bytes[16];for(auto& x:bytes)x=0xa5;
    const unsigned off=i&3u;
    neptun_a05::put64(bytes+off,wire_seed);
    assert(neptun_a05::get64(bytes+off)==wire_seed);
    for(unsigned j=0;j<8;++j)assert(bytes[off+j]==uint8_t(wire_seed>>(8*j)));
    for(unsigned j=0;j<16;++j)if(j<off||j>=off+8)assert(bytes[j]==0xa5);
    neptun_a05::put32(bytes+off,uint32_t(wire_seed));
    assert(neptun_a05::get32(bytes+off)==uint32_t(wire_seed));
 }
 std::cout<<"F10E SD CODEC EXACT UNALIGNED PASS\n";
 const unsigned expected_ids[]={0,1,8,15,9,2,3,7,17,18,19,24};
 const char expected_labels[][7]={"Start:","End:","Move:","Span:","Step:","LNA:","VGA:","Scale:","M1:","M2:","H1:-","H2:-"};
 for(unsigned i=0;i<64;++i){
    assert(quick_field_at(i)==(i<12?expected_ids[i]:field_count));
    const char* a=quick_label(i);const char* b=expected_labels[i<12?i:11];
    while(*a&&*a==*b){++a;++b;}assert(*a==*b);
 }
 for(unsigned kind=0;kind<3;++kind)for(unsigned slot=0;slot<2;++slot){
    char16_t actual[22];for(auto& c:actual)c=0x1234;
    make_record_path(actual,slot,kind);
    const char16_t* expected=kind==1?(slot?u"/NEPTUN/NSCAL1.CFG":u"/NEPTUN/NSCAL0.CFG"):kind==2?(slot?u"/NEPTUN/NSPECTR1.CFG":u"/NEPTUN/NSPECTR0.CFG"):(slot?u"/NEPTUN/NSP6_1.CFG":u"/NEPTUN/NSP6_0.CFG");
    unsigned i=0;for(;expected[i];++i)assert(actual[i]==expected[i]);
    assert(actual[i]==0&&actual[i+1]==0x1234);
 }
 std::cout<<"F10G PACKED UI AND SIX SD PATHS EXACT PASS\n";
 // F11a: keep the historical codec/geometry oracle; restrict actual RF acquisition.
 for(uint32_t width=1;width<=625;++width){
     for(uint32_t lo:{0u,100000u,7100000u-width}){
         neptun_config::Channel p;p.start_khz=lo;p.stop_khz=lo+width;
         assert(neptun_config::valid_request(p));
         assert(neptun_config::valid_live_request(p)==(width>=10));
         if(width>=10)assert(neptun_config::sample_rate(p)==1250000u);
     }
 }
 for(uint32_t width:{20000u,20001u,50000u,100000u,500000u,1000000u,7000000u,7100000u}){
     neptun_config::Channel p;p.start_khz=0;p.stop_khz=width;
     assert(neptun_config::valid_live_request(p));
     assert(neptun_config::sample_rate(p)==20000000u);
     assert(neptun_config::fast_wide(p,false)==(width>20000));
     if(width>20000){assert(neptun_config::sweep_width(p,false)==15000000u);assert(neptun_config::sweep_width(p,true)==10000000u);}
 }
 {neptun_config::Channel p;p.start_khz=1000;p.stop_khz=1000;assert(!neptun_config::valid_live_request(p));
  p.stop_khz=999;assert(!neptun_config::valid_live_request(p));p.stop_khz=7100001;assert(!neptun_config::valid_live_request(p));
  p.stop_khz=1312;p.average=3;assert(!neptun_config::valid_live_request(p));}
 // F16.1: expand toward an edge without rejecting a valid viewport.
 {neptun_config::Channel p;p.start_khz=180;p.stop_khz=200;p.step_khz=10;Markers mm;
  assert(adjust_quick(p,mm,15,1,100,200,1)&&p.start_khz==170&&p.stop_khz==200);
  assert(adjust_quick(p,mm,15,32,100,200,1)&&p.start_khz==100&&p.stop_khz==200);
  assert(!adjust_quick(p,mm,15,1,100,200,1));
  assert(adjust_quick(p,mm,15,-32,100,200,1)&&p.stop_khz-p.start_khz==1);
  assert(!adjust_quick(p,mm,15,-1,100,200,1));
  assert(adjust_quick(p,mm,8,32,100,200,1)&&p.start_khz==199&&p.stop_khz==200);
  assert(adjust_quick(p,mm,8,-32,100,200,1)&&p.start_khz==100&&p.stop_khz==101);
  assert(adjust_quick(p,mm,1,32,100,200,1)&&p.stop_khz==200);
  assert(adjust_quick(p,mm,0,32,100,200,10)&&p.start_khz==190&&p.stop_khz==200);
  assert(!adjust_quick(p,mm,0,1,100,200,10));
  assert(adjust_quick(p,mm,15,1,100,200,10)&&p.start_khz==180&&p.stop_khz==200);
 }
 // Deterministic boundary stress, checking invariants and saturated no-op.
 for(unsigned i=0;i<50000;++i){
    const uint32_t lo=random()%7099000u,hi=lo+1u+random()%(7100000u-lo);
    const uint32_t minimum=1u+random()%10u;
    neptun_config::Channel p;p.start_khz=lo;p.stop_khz=hi;
    p.step_khz=(i%3==0?1u:i%3==1?1000u:1000000u);
    const unsigned id=i%4==0?0u:i%4==1?1u:i%4==2?8u:15u;
    const int d=int(random()%64u)-32;Markers mm;
    if(d){
        const auto old=p;const bool changed=adjust_quick(p,mm,id,d,lo,hi,minimum);
        assert(p.start_khz>=lo&&p.stop_khz<=hi&&p.stop_khz>p.start_khz);
        assert(p.stop_khz-p.start_khz>=(hi-lo<minimum?hi-lo:minimum));
        assert(changed==(p.start_khz!=old.start_khz||p.stop_khz!=old.stop_khz));
        if(id==8)assert(p.stop_khz-p.start_khz==old.stop_khz-old.start_khz);
    }
 }
 std::cout<<"F16.1 BOUNDED VIEWPORT / SATURATION / 50000 CASES PASS\n";
 std::cout<<"F11C NATIVE FPGA LIVE POLICY AND WIDE RATE PASS\n";
 {neptun_config::Channel p;Markers mm;neptun_cal::Reference rr;
  p.start_khz=100000;p.stop_khz=101000;
  for(unsigned id:{4u,5u,6u,10u,16u,20u,21u,22u,23u}){
    auto a=p,b=p;auto x=mm,y=mm;auto r1=rr,r2=rr;
    const bool old=edit_setup_value(a,r1,x,id,1,false,-1),now=edit_setup_value<false>(b,r2,y,id,1,false,-1);
    assert(old==now&&neptun_config::same_settings(a,b)&&x.mode==y.mode&&neptun_cal::same(r1,r2));
  }
  assert(!edit_setup_value<false>(p,rr,mm,11,1,true,-1)&&!rr.enabled);
 }
 std::cout<<"F17.2 TARGET SET / LEGACY ORACLE EQUIVALENCE PASS\n";
 {neptun_config::Channel p;Markers m;p.start_khz=0;p.stop_khz=7000000;p.step_khz=1000;
  assert(adjust_quick(p,m,15,-3,0,7000000,10,true)&&p.stop_khz-p.start_khz==875000);
  assert(adjust_quick(p,m,15,3,0,7000000,10,true)&&p.start_khz==0&&p.stop_khz==7000000);
  assert(adjust_quick(p,m,15,-32,0,7000000,10,true)&&p.stop_khz-p.start_khz==10);
  assert(!adjust_quick(p,m,15,-1,0,7000000,10,true));
 }
 std::cout<<"F18 ARCHIVE COARSE ZOOM / EXACT LIMITS PASS\n";
 std::cout<<"F6_CONTROLS_RATE_CAL_HOST_PASS\\n";
}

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
 std::cout<<"F6_CONTROLS_RATE_CAL_HOST_PASS\\n";
}

#include <cassert>
#include <cstdio>
#include <random>
#include "native_records.hpp"
#include "f176_host_oracle.hpp"
using namespace neptun_khz;
int main(){
 {Markers m;Reference r;Diagnostic d{};assert(m.a_khz==99000&&m.b_khz==100000&&m.level==-40&&m.level2==-60&&m.mode==1);assert(r.khz==100000&&r.input_dbm==-60&&!r.enabled);assert(d.ref.khz==r.khz&&d.ref.input_dbm==r.input_dbm&&!d.ref.enabled&&!d.seq&&!d.rate&&!d.peak_key&&!d.dbfs&&!d.model_ok&&!d.peak_valid);}
 std::mt19937 rng(0x177b);unsigned long long records=0,bits=0,cal_checks=0;
 for(unsigned i=0;i<1500;++i){Channel c;c.start_khz=rng()%7000000u;c.stop_khz=c.start_khz+10u+rng()%19991u;c.fft_shift=i%4;
   Reference ref{c.start_khz+(c.stop_khz-c.start_khz)/2,-40,true};Markers m{c.start_khz,c.stop_khz-1,-40,-60,uint8_t(i%32)};
   SettingsRecord rec;assert(encode_settings(rec,i,c,ref,m));Channel ch;Reference r;Markers mm;
   assert(decode_settings(rec,ch,r,mm)&&neptun_config::same_settings(c,ch)&&c.step_khz==ch.step_khz&&r.khz==ref.khz&&r.enabled==ref.enabled&&r.input_dbm==ref.input_dbm&&mm.a_khz==m.a_khz&&mm.b_khz==m.b_khz&&mm.mode==m.mode&&mm.level==m.level&&mm.level2==m.level2);++records;
   for(unsigned k=0;k<rec.size*8;++k){auto corrupt=rec;corrupt.bytes[k/8]^=uint8_t(1u<<(k%8));assert(!decode_settings(corrupt,ch,r,mm));++bits;}
   auto wrong=rec;wrong.bytes[2]='P';put32(wrong.bytes+44,checksum(wrong.bytes,44));assert(!decode_settings(wrong,ch,r,mm));
   wrong=rec;put32(wrong.bytes+36,max_khz+1);put32(wrong.bytes+44,checksum(wrong.bytes,44));assert(!decode_settings(wrong,ch,r,mm));
   const uint32_t rate=neptun_config::sample_rate(c);Grid g;assert(g.configure(c.start_khz,c.stop_khz,rate,neptun_config::fft_size(c),rate));Tile tile;assert(g.tile(0,tile));
   for(unsigned k=tile.first;k<tile.end;++k){Diagnostic d{ref,1,rate,Grid::key(0,k),-30,true,true};int32_t err;assert(residual_hz(c,d,err));const int64_t want=neptun_config::bin_hz(c,k)-int64_t(ref.khz)*1000;assert(err==want);const int32_t tol=int32_t(rate>>(9u+c.fft_shift))+501;assert(near_reference(c,d)==(want>=-tol&&want<=tol));++cal_checks;}
   Diagnostic d{ref,1,rate,Grid::key(0,g.fft/2),-30,true,true};Calibration cal;assert(cal.add(c,d));d.seq=2;d.ref.input_dbm=-50;d.dbfs=-40;assert(cal.add(c,d));int dbm;assert(cal.estimate10(c,d,dbm)&&dbm==-500);
   CalibrationRecord cr;assert(encode_calibration(cr,i,cal));Calibration out;assert(decode_calibration(cr,out)&&out.count==2&&out.a.key==cal.a.key&&out.b.seq==cal.b.seq&&out.estimate10(c,d,dbm)&&dbm==-500);++records;
   for(unsigned k=0;k<cr.size*8;++k){auto corrupt=cr;corrupt.bytes[k/8]^=uint8_t(1u<<(k%8));assert(!decode_calibration(corrupt,out));++bits;}
   auto wrongcal=cr;put32(wrongcal.bytes+32,2048u);put32(wrongcal.bytes+48,checksum(wrongcal.bytes,48));assert(!decode_calibration(wrongcal,out));
   d.peak_key++;assert(!out.estimate10(c,d,dbm));
 }
 assert(newer_generation(0,UINT32_MAX)&&!newer_generation(UINT32_MAX,0));Calibration c;CalibrationRecord r;assert(encode_calibration(r,0,c)&&decode_calibration(r,c)&&c.count==0);
 std::printf("NATIVE32 RECORDS PASS: %llu round trips, %llu single-bit faults rejected, %llu exact calibration residual checks; settings %u B calibration %u B\n",records,bits,cal_checks,SettingsRecord::size,CalibrationRecord::size);
}

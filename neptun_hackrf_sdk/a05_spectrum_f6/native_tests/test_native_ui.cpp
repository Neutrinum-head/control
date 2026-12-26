#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <random>
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
namespace neptun_config_wire {constexpr unsigned offset=432;}
#include "csv_wire.hpp"
#include "native_ui.hpp"
#include "native_setup_cursor.hpp"
int main(){
 using namespace neptun_a05;
 neptun_khz::Trace trace;neptun_khz::Peak peak{};assert(!trace.peak(peak));
 neptun_config::Channel c;Markers m;neptun_cal::Reference ref;
 assert(visible_quick_field(0,m)==0&&visible_quick_field(11,m)==24&&visible_quick_field(12,m)==25);
 assert(adjust_quick(c,m,17,32)&&m.a_khz==c.stop_khz-1&&adjust_quick(c,m,17,-32)&&m.a_khz==c.start_khz);
 assert(edit_setup_value(c,ref,m,10,0,false,2048*2000)&&c.fft_shift==3);
 assert(!edit_setup_value(c,ref,m,11,0,true,-1));
 char16_t path[21]{};make_record_path(path,1,0);assert(std::u16string(path)==u"/NEPTUN/NSK1_1.CFG");make_record_path(path,0,1);assert(std::u16string(path)==u"/NEPTUN/NCK1_0.CFG");
 assert(csv_index("K8_0012.csv")==12&&csv_index("F7_0012.csv")==csv_none);
 neptun_export::Line line;grouped_delta(line,-1234567);assert(std::string(line.data,line.len)=="-1G234M567kHz");
 neptun_export::CacheHeader h,w;h.set(c,1);w.set(c,1);assert(h.matches(w));w.words[0]=0x3943534e;assert(!h.matches(w));
 uint8_t bins[2048]{};neptun_export::CacheTile t{0,1,2,neptun_export::CacheTile::hash(0,1,2,bins,2048)};assert(t.valid(0,bins,2048));bins[1023]=1;assert(!t.valid(0,bins,2048));
 std::mt19937 rng(1777);unsigned n=0;
 for(unsigned j=0;j<20000;++j){neptun_config::Channel c;c.start_khz=rng()%7000000;c.stop_khz=c.start_khz+1+rng()%(7100000-c.start_khz);Markers m;keep_markers_visible(c,m);
   unsigned id=visible_quick_field(rng()%12,m);int32_t before=quick_value(c,m,id);char s[12]{};const auto len=format_native_number(before,s);assert(len&&parse_native_number(s,len)==before);
   auto nc=c;auto nm=m;auto result=apply_quick_number(nc,nm,id,before);assert(result==NumberResult::Ok&&nc.start_khz==c.start_khz&&nc.stop_khz==c.stop_khz&&nc.step_khz==c.step_khz);
   const int d=int(rng()%65)-32;(void)adjust_quick(c,m,id,d);assert(neptun_config::valid_request(c)&&neptun_khz::marker_in_range(c,m.a_khz)&&neptun_khz::marker_in_range(c,m.b_khz));++n;
 }
 // Preserve actual palette roles (M2=6, M1=7 in current SPECTRUM).
 unsigned ink[9]={0,1,2,3,4,5,6,7,8},out[16]{};ColumnRun d{0,15},live{4,8};
 paint_column(out,ink,d,live,nullptr,16,false,1,255,255,255);for(auto v:out)assert(v==7);
 paint_column(out,ink,d,live,nullptr,16,false,2,255,255,255);for(auto v:out)assert(v==6);
 std::printf("NATIVE UI PASS: %u round trips/encoder edits; startup, palette, filenames, records, raw hash\n",n);
}

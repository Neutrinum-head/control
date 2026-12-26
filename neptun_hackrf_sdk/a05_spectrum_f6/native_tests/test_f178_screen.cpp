#include <cassert>
#include <cstdio>
#include <random>
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
namespace neptun_config_wire {constexpr unsigned offset=432;}
#include "csv_wire.hpp"
#include "native_ui.hpp"
using namespace neptun_khz;
int main(){
  using namespace neptun_a05;
  neptun_config::Channel c;Markers m;
  for(unsigned i=0;i<screen_width;++i){auto x=data_column(i);assert(x<columns&&screen_begin(x)<=i&&i<screen_begin(x+1));}
  c.start_khz=90000;c.stop_khz=110000;c.step_khz=100000;
  set_screen_marker(c,m,0,20);set_screen_marker(c,m,1,160);
  assert(edit_quick_view(c,m,17,1,0,max_khz,10)&&m.screen[0]==255&&m.a_khz==109999&&screen_marker(c,m,0)==204);
  assert(edit_quick_number(c,m,0,240000,0,max_khz,10)==NumberResult::Ok&&c.start_khz==120000&&c.stop_khz==120010);
  assert(screen_marker(c,m,0)==204&&screen_marker(c,m,1)==160);
  assert(edit_quick_number(c,m,1,220000,0,max_khz,10)==NumberResult::Ok&&c.stop_khz==110000&&c.start_khz==109990);
  assert(edit_quick_number(c,m,8,0,0,max_khz,10)==NumberResult::Ok&&c.start_khz==0&&c.stop_khz==10);
  assert(edit_quick_number(c,m,15,400000,0,max_khz,10)==NumberResult::Ok&&c.stop_khz-c.start_khz==200000);
  auto raw=c;auto m0=m;
  c.start_khz=100000;c.stop_khz=100010;
  set_screen_marker(c,m,0,10);set_screen_marker(c,m,1,200);
  assert(cursor_100hz(c,m,1)-cursor_100hz(c,m,0)==93);
  char cursor_text[12];unsigned nn=format_native_number(int32_t(cursor_100hz(c,m,1)),cursor_text,true);
  assert(nn>0&&nn<=9);c=raw;m=m0;
  assert(edit_quick_number(c,m,17,100000,0,max_khz,10)==NumberResult::Ok&&m.screen[0]==255&&m.a_khz==50000);
  assert(same_view_acquisition(raw,c));
  // STEP below one screen pixel still accumulates exact frequency, not zero movement.
  c.step_khz=1;m.a_khz=90000;m.screen[0]=255;
  for(unsigned i=0;i<200;++i)assert(edit_quick_view(c,m,17,1,0,max_khz,10));
  assert(m.a_khz==90200);
  c.depth=60;assert(same_view_acquisition(raw,c));c.fft_shift=3;assert(!same_view_acquisition(raw,c));
  std::mt19937 rng(178);unsigned checks=0;
  for(unsigned i=0;i<200000;++i){
    uint32_t lo=rng()%7000000u,hi=lo+10u+rng()%(max_khz-lo-9u);
    c.start_khz=lo;c.stop_khz=hi;
    const unsigned x=rng()%columns,y=rng()%columns;set_screen_marker(c,m,0,x);set_screen_marker(c,m,1,y);
    const unsigned id=(i%4==0)?0:(i%4==1)?1:(i%4==2)?8:15;
    assert(edit_quick_number(c,m,id,2*int32_t(rng()%(max_khz+1)),lo,hi,10)==NumberResult::Ok);
    assert(c.start_khz>=lo&&c.stop_khz<=hi&&c.stop_khz-c.start_khz>=10&&screen_marker(c,m,0)==x&&screen_marker(c,m,1)==y);
    assert(marker_in_range(c,m.a_khz)&&marker_in_range(c,m.b_khz));++checks;
  }
  unsigned runtime_checks=0;
  for(unsigned j=0;j<50000;++j){
    Channel a;Markers x;keep_markers_visible(a,x);auto b=a;auto y=x;
    const unsigned ids[]={2,3,7,9,19,24};
    const auto id=ids[j%6];const int d=int(rng()%65)-32;
    assert(adjust_quick(a,x,id,d)==adjust_quick<false>(b,y,id,d));
    assert(same_settings(a,b)&&x.a_khz==y.a_khz&&x.b_khz==y.b_khz&&x.level==y.level&&x.level2==y.level2&&a.step_khz==b.step_khz);
    const unsigned qid=j%2?17:18;const int v=int(a.start_khz+rng()%(a.stop_khz-a.start_khz))*2;
    assert(apply_quick_number(a,x,qid,v)==apply_quick_number<false>(b,y,qid,v)&&x.a_khz==y.a_khz&&x.b_khz==y.b_khz);
    ++runtime_checks;
  }
  // Candidate runtime scalar editor is a specialization of the historical
  // route; compare signed delta, depth/STEP extremes and out-of-depth levels.
  unsigned scalar_checks=0;
  for(unsigned j=0;j<150000;++j){
    Channel a;a.depth=40+20*(rng()%3);a.step_khz=1;
    for(unsigned n=rng()%7;n;--n)a.step_khz*=10;
    a.lna=uint8_t(8*(rng()%6));a.vga=uint8_t(2*(rng()%32));
    Markers x;x.level=-int8_t(rng()%81);x.level2=-int8_t(rng()%81);
    auto b=a;auto y=x;
    const unsigned ids[]={2,3,7,9,19,24};const auto id=ids[j%6];const int d=int(rng()%65)-32;
    assert(adjust_quick(a,x,id,d)==edit_quick_view(b,y,id,d,0,neptun_config::max_khz,neptun_config::min_span));
    assert(same_settings(a,b)&&a.step_khz==b.step_khz&&x.a_khz==y.a_khz&&x.b_khz==y.b_khz&&x.level==y.level&&x.level2==y.level2);
    ++scalar_checks;
  }
  printf("F17.8c actual scalar editor equivalence %u PASS\n",scalar_checks);
  // Same logical column reads either displayed record or live, never another source or hidden adjacent bin.
  Grid g;assert(g.configure(90000,110000,20000000,2048,20000000));
  neptun_a05::SavedTrace saved{};saved.clear_levels();saved.grid=g;saved.set_view(90000,110000);saved.valid=true;
  uint8_t bins[2048]{};bins[1024]=64;assert(saved.project_tile(0,bins,2048));
  Column live[columns]{};live[102]={1024,4,40,true};Peak q{};
  assert(screen_read(live,&saved,102,q)&&q.sample.level==64&&q.sample.key==1024&&q.sample.generation==1);
  assert(screen_read(live,nullptr,102,q)&&q.sample.level==40&&q.sample.generation==4);
  saved.level[102]=255;assert(!screen_read(live,&saved,102,q));assert(!screen_read(live,nullptr,101,q));
  // Verify H2 dirty intervals recreate the same final pixels as full redraw,
  // even when crossing a trace, grid, H1 or a vertical marker.
  unsigned pix[208],refpix[208],ink[9]{0,1,2,3,4,5,6,7,8};ColumnRun live_run{24,42},archive_run{13,88};
  unsigned raster=0;
  for(unsigned j=0;j<40000;++j){
    const unsigned h=128,h1=rng()%(h+1),oldh2=rng()%(h+1),newh2=rng()%(h+1),v=rng()%4,tick=rng()%100;
    ColumnRun full{0,uint8_t(h-1)};paint_column(pix,ink,full,live_run,&archive_run,h,j&1,v,h1,oldh2,tick);
    auto d=dirty_rows(live_run,live_run,h,false,v,v,h1,h1,tick,tick);dirty_h2(d,h,oldh2,newh2);
    paint_column(pix,ink,d,live_run,&archive_run,h,j&1,v,h1,newh2,tick);
    paint_column(refpix,ink,full,live_run,&archive_run,h,j&1,v,h1,newh2,tick);
    for(unsigned k=0;k<h;++k){assert(pix[k]==refpix[k]);++raster;}
  }
  // A reference-only or overlaid change must replace exactly affected runs.
  unsigned refchecks=0;
  for(unsigned j=0;j<20000;++j){
    const unsigned h=128,h1=rng()%(h+1),h2=rng()%(h+1),v=rng()%4;
    ColumnRun before{uint8_t(rng()%64),uint8_t(64+rng()%64)},after{uint8_t(rng()%64),uint8_t(64+rng()%64)};
    if(j%3==0)before.reset();
    if(j%3==1)after.reset();
    ColumnRun full{0,uint8_t(h-1)},empty{};empty.reset();
    paint_column(pix,ink,full,empty,&before,h,j&1,v,h1,h2,255);
    auto d=dirty_rows(empty,empty,h,false,v,v,h1,h1,255,255);dirty_runs(d,before,after);
    paint_column(pix,ink,d,empty,&after,h,j&1,v,h1,h2,255);
    paint_column(refpix,ink,full,empty,&after,h,j&1,v,h1,h2,255);
    for(unsigned k=0;k<h;++k){assert(pix[k]==refpix[k]);++refchecks;}
  }
  printf("F17.8b shared STEP and runtime equivalence %u / reference interval %u pixels PASS\n",runtime_checks,refchecks);
  // The old record remains the same 48 bytes; runtime screen coordinates are not serialized.
  c=raw;m=m0;Reference reference;SettingsRecord file;
  assert(encode_settings(file,1,c,reference,m));Markers restored;neptun_config::Channel decoded;
  assert(decode_settings(file,decoded,reference,restored)&&restored.screen[0]==255&&restored.a_khz==m.a_khz);
  std::printf("F17.8 SCREEN PASS: %u range edits; %u raster pixels; record/live source, x mapping, old settings format\n",checks,raster);
}

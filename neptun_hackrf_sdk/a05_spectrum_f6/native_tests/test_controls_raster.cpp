#include <cassert>
#include <cstdio>
#include <random>
#include "native_controls.hpp"
#include "native_raster.hpp"
#include "f176_host_oracle.hpp"
using namespace neptun_khz;
int main(){std::mt19937 rng(0x177d);unsigned long long keypad=0,raster=0;
 for(unsigned i=0;i<100000;++i){int32_t v=int32_t(rng()%20000000u);char s[16];const unsigned n=format_native_number(v,s);assert(n&&parse_native_number(s,n)==v);++keypad;}
 assert(parse_native_number("7100.0005",9)==14200001);assert(parse_native_number("1.0001",6)==-1);assert(parse_native_number("1.001",5)==2002);
 Channel c;c.start_khz=100000;c.stop_khz=100011;Markers m;uint32_t ref=0;
 assert(quick_value(c,m,8)==200011&&apply_number(c,ref,m,8,200011)==NumberResult::Ok);
 assert(apply_number(c,ref,m,8,200012)==NumberResult::Grid);assert(apply_number(c,ref,m,17,200001)==NumberResult::Grid);
 assert(apply_quick_number(c,m,17,200002)==NumberResult::Ok&&m.a_khz==100001);
 c.step_khz=1000;assert(adjust_marker(c,m,17,32)&&m.a_khz==c.stop_khz-1);assert(adjust_marker(c,m,17,-32)&&m.a_khz==c.start_khz);
 for(unsigned j=0;j<1000;++j){uint32_t lo=rng()%6900000u,hi=lo+1+rng()%20000u;unsigned fs=1250000u<<(j%5),n=256u<<(j%4);
   if(hi-lo>fs/1000u)hi=lo+fs/1000u;
   if(j%100==0){lo=0;hi=7100000;fs=20000000;}
   const unsigned w=hi-lo>20000?15000000:fs;Grid g;neptun_module::Grid refg;assert(g.configure(lo,hi,fs,n,w)&&refg.configure_praline(lo,hi,fs,n,w));
   Column a[205];neptun_module::Column b[205];Trace trace;neptun_module::Trace old;assert(trace.configure(g,a)&&old.configure(refg,b,205)&&trace.begin_pass()&&old.begin_pass());
   for(unsigned i=0;i<g.count;++i){uint8_t bins[2048];for(unsigned k=0;k<n;++k)bins[k]=uint8_t(rng()%81);assert(trace.accept(i,bins,n)&&old.accept(i,bins,n));}
   if(j%2==0)for(unsigned x=0;x<205;++x)if(x%7==0){a[x].valid=b[x].valid=false;}
   ColumnRun r[205],q[205];const unsigned depth=40+20*(j%3),h=16+rng()%193u;
   raster_columns(g,a,r,depth,h,lo,hi);for(auto& x:q)x.reset();const bool dense=refg.high()-refg.low()>=refg.step()*205;
   unsigned px=0,py=0;bool have=false;
   for(unsigned x=0;x<205;++x){if(!b[x].valid||!b[x].generation)continue;const unsigned y=plot_y(b[x].level,depth,h);
     const bool connect=have&&b[px].generation==b[x].generation&&b[x].frequency>b[px].frequency&&((dense&&x-px==1)||b[x].frequency-b[px].frequency==refg.step());
     if(connect)raster_segment(q,px,py,x,y);else q[x].add(y,y);px=x;py=y;have=true;}
   for(unsigned x=0;x<205;++x){assert(r[x].lo==q[x].lo&&r[x].hi==q[x].hi);++raster;}
 }
 std::printf("NATIVE32 CONTROLS/RASTER PASS: %llu keypad round trips, %llu raster columns\n",keypad,raster);
}

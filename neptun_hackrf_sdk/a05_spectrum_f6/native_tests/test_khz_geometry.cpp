#include <cassert>
#include <cstdio>
#include <random>
#include <cstdint>
#include "khz_geometry.hpp"
#include "f176_host_oracle.hpp"
int main(){
 std::mt19937 rng(0xf177a);uint64_t grids=0,tiles=0,bins=0,cols=0;
 const unsigned rates[]={1250000,2500000,5000000,10000000,20000000};
 for(unsigned j=0;j<60000;++j){
  const unsigned n=256u<<(j%4),fs=j%3==0?(1+rng()%20000u)*1000u:rates[rng()%5];
  const unsigned w=j%4==0&&fs%4000==0?fs/4*3:j%4==1&&fs%2000==0?fs/2:fs;
  uint32_t lo=rng()%7100000u,hi=lo+1+rng()%(7100000u-lo);
  if(j%8==0){lo=0;hi=7100000;}if(j%8==1){lo=7099999;hi=7100000;}if(j%8==2){hi=lo+1;}
  neptun_khz::Grid g;neptun_module::Grid ref;
  assert(g.configure(lo,hi,fs,n,w)==ref.configure_praline(lo,hi,fs,n,w));if(!g.count)continue;
  ++grids;assert(g.count==ref.count());
  for(unsigned i:{0u,g.count/2,g.count-1,unsigned(rng()%g.count)}){
   neptun_khz::Tile t;neptun_module::Tile r;assert(g.tile(i,t)&&ref.tile(i,r));
   assert(int64_t(t.center2)*500==r.center_hz&&t.first==r.first&&t.end==r.end);++tiles;
   uint32_t vl=lo,vh=hi;if(j%3==1){vl=rng()%7100000u;vh=vl+1+rng()%(7100000u-vl);}if(j%3==2){vl=0;vh=7100000;}
   for(unsigned k=0;k<n;++k){
    const int64_t f=ref.bin(r,k),unit=2048000;
    const int64_t numerator=(f-int64_t(vl)*unit)*205;
    const int64_t q=numerator>=0?numerator/unit:-((-numerator+unit-1)/unit);
    assert(g.scaled(t.center2,k,vl)==q);++bins;
    const int64_t label=f>=0?(f+unit/2)/unit:-((-f+unit/2-1)/unit);
    assert(g.label_khz(t.center2,k)==label);
    if(f>=int64_t(vl)*unit&&f<int64_t(vh)*unit){assert(unsigned(q)/(vh-vl)==unsigned(numerator/(int64_t(vh-vl)*unit)));++cols;}
   }
  }
 }
 std::printf("NATIVE32 KHZ GEOMETRY PASS: %llu grids, %llu tiles, %llu exact bin/label comparisons, %llu column comparisons\n",(unsigned long long)grids,(unsigned long long)tiles,(unsigned long long)bins,(unsigned long long)cols);
}

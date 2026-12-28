#include <cassert>
#include <cstdio>
#include <random>
#include "khz_geometry.hpp"
#include "f176_host_oracle.hpp"
int main(){std::mt19937 rng(0xf177a);uint64_t frames=0,checks=0,invalid=0;
 for(unsigned j=0;j<1200;++j){unsigned n=256u<<(j%4),fs=1250000u<<(j%5),w=fs;uint32_t lo=rng()%6900000u,hi=lo+1u+rng()%200000u;
  if(j%12==0){lo=0;hi=7100000;fs=20000000;w=15000000;}if(j%12==1){lo=0;hi=7100000;fs=20000000;w=10000000;}if(j%12==2){lo=7099999;hi=7100000;}if(j%12==3){lo=0;hi=1;}
  neptun_khz::Grid g;neptun_module::Grid ref;assert(g.configure(lo,hi,fs,n,w)&&ref.configure_praline(lo,hi,fs,n,w));
  neptun_khz::Column a[205];neptun_module::Column b[205];neptun_khz::Trace x;neptun_module::Trace y;assert(x.configure(g,a)&&y.configure(ref,b,205));
  auto equal=[&](){assert(x.collecting()==y.collecting()&&x.complete()==y.complete()&&x.generation()==y.generation());for(unsigned c=0;c<205;++c){assert(a[c].valid==b[c].valid&&a[c].generation==b[c].generation&&a[c].level==b[c].level);if(a[c].valid){neptun_module::Tile t;assert(ref.tile(a[c].key>>11,t));assert(ref.bin(t,a[c].key&2047u)==b[c].frequency);}++checks;}};
  for(unsigned pass=0;pass<2;++pass){assert(x.begin_pass()&&y.begin_pass());equal();uint8_t v[2048];for(unsigned i=0;i<g.count;++i){for(unsigned k=0;k<n;++k)v[k]=j%7==0?80:uint8_t(rng()%81);
   if(i==0){auto old=v[n-1];v[n-1]=81;assert(!x.accept(i,v,n)&&!y.accept(i,v,n));equal();v[n-1]=old;assert(!x.accept(i+1,v,n)&&!y.accept(i+1,v,n));assert(!x.accept(i,nullptr,n)&&!y.accept(i,nullptr,n));assert(!x.accept(i,v,n-1)&&!y.accept(i,v,n-1));invalid+=4;equal();}
   assert(x.accept(i,v,n)&&y.accept(i,v,n));equal();++frames;if(pass==0&&j%3==0&&i==g.count/2){x.freeze();y.freeze();equal();break;}}
   neptun_khz::Peak p{};neptun_module::Peak q{};assert(x.peak(p)==y.peak(q));if(p.sample.valid){neptun_module::Tile t;assert(ref.tile(p.sample.key>>11,t));assert(p.column==q.column&&p.sample.level==q.sample.level&&ref.bin(t,p.sample.key&2047u)==q.sample.frequency);}
  }
 }
 std::printf("NATIVE32 KEY TRACE PASS: %llu frames, %llu column comparisons, %llu invalid inputs\n",(unsigned long long)frames,(unsigned long long)checks,(unsigned long long)invalid);std::printf("COLUMN SIZE old=%zu new=%zu, 205 columns old=%zu new=%zu\n",sizeof(neptun_module::Column),sizeof(neptun_khz::Column),205*sizeof(neptun_module::Column),205*sizeof(neptun_khz::Column));}

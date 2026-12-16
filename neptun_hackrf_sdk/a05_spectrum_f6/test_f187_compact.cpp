// SPDX-License-Identifier: GPL-2.0-or-later
#define NEPTUN_F187_PRALINE_GEOMETRY
#include <cassert>
#include <cstdio>
#include <random>
#include "spectrum_module_f6.hpp"
#define neptun_module baseline_module
#include "../spectrum_module/spectrum_module.hpp"
#undef neptun_module
using namespace neptun_module;
int main(){
 std::mt19937 rng(187);unsigned long long grids=0,tiles=0,cols=0,bins=0;
 for(unsigned fs:{1250000u,2500000u,5000000u,10000000u,20000000u})
 for(unsigned n:{256u,512u,1024u,2048u})
 for(unsigned width:{fs,fs/2,10000000u,15000000u})
 for(unsigned span:{1u,10u,312u,625u,626u,10000u,20001u,100000u,7100000u})
 for(unsigned lo:{0u,7100000u-span}){
  Grid g;baseline_module::Grid b;
  const bool ok=g.configure_praline(lo,lo+span,fs,n,width);
  const bool old=width%1000u==0&&b.configure(int64_t(lo)*1000,int64_t(lo+span)*1000,7100000000LL,fs,n,width);
  assert(ok==old);if(!ok)continue;++grids;
  StoredColumn x[205]{};baseline_module::Column y[205]{};Trace tx;baseline_module::Trace ty;
  assert(tx.configure(g,x,205)&&ty.configure(b,y,205));
  for(unsigned pass=0;pass<2;++pass){
   assert(tx.begin_pass()&&ty.begin_pass());
   for(uint32_t i=0;i<g.count();++i){
    Tile t;baseline_module::Tile u;assert(g.tile(i,t)&&b.tile(i,u));
    assert(t.low_hz==u.low_hz&&t.high_hz==u.high_hz&&t.center_hz==u.center_hz&&t.first==u.first&&t.end==u.end);
    uint8_t v[2048];for(unsigned k=0;k<n;++k)v[k]=uint8_t(pass?rng()%81:(k/16)%5);
    if(i==0){const auto last=v[n-1];v[n-1]=81;assert(!tx.accept(i,v,n)&&!ty.accept(i,v,n));v[n-1]=last;}
    assert(tx.accept(i,v,n)&&ty.accept(i,v,n));
    for(unsigned k=0;k<205;++k){Column q{};tx.read_column(k,q);assert(q.valid==y[k].valid&&q.level==y[k].level&&q.frequency==y[k].frequency&&q.generation==y[k].generation);++cols;}
    ++tiles;bins+=n;
   }
   assert(tx.complete()&&ty.complete());
  }
 }
 printf("F187 compact exact PASS: %llu grids, %llu tiles, %llu columns, %llu bins\n",grids,tiles,cols,bins);
}

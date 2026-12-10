// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdint>
#include <cassert>
#include <iostream>
#include <string>
#include "channel_config.hpp"
#include "spectrum_wire.hpp"
#include "measurement_export.hpp"
// Host uses the same local Grid as the target overlay. The independent
// original Grid comparison remains in test_footprint_equivalence.cpp.
#define neptun_module f11_legacy_test_module
#include "../spectrum_module/spectrum_module.hpp"
#undef neptun_module
#include "spectrum_module_f6.hpp"
#include "../neptun_core/trace_tools.hpp"
#include "plot_columns.hpp"
#include "stream_export.hpp"
#include "csv_view.hpp"
int main(){
 using namespace neptun_a05;
 neptun_config::Channel c;c.start_khz=100;c.stop_khz=400;c.fft_shift=3;
 neptun_spectrum::Frame f{};f.seq=1;
 uint8_t bins[2048]{};for(unsigned i=0;i<2048;++i)bins[i]=30;bins[1024]=70;
 std::string data;auto sink=[&](const char* p,unsigned n){data.append(p,n);return true;};
 assert(neptun_export::encode(sink,c,f,bins));
 const auto narrow_expected=data;
 for(unsigned chunk:{1u,17u,64u,257u,2048u}){
     data.clear();
     for(unsigned i=0;i<2048;i+=chunk)assert(neptun_export::encode(sink,c,f,bins,nullptr,nullptr,i,chunk));
     assert(data==narrow_expected);
 }
 SavedTrace t;
 {CsvDecoder d(t);for(char ch:data)assert(d.feed(&ch,1));assert(d.finish());}
 assert(t.valid&&t.rate==1250000&&t.compatible(c,1250000)&&t.level[102]==70);
 assert(!t.compatible(c,20000000));
 {CsvDecoder d(t);assert(d.feed(data.data(),data.size()-1));assert(!d.finish());}
 {CsvDecoder d(t);std::string bad=data;auto i=bad.find("END,2048");assert(i!=std::string::npos);bad.replace(i,8,"END,2047");assert(!d.feed(bad.data(),bad.size()));assert(!d.finish());}
 {CsvDecoder d(t);std::string bad=data;auto i=bad.find("sample_rate_hz,1250000");assert(i!=std::string::npos);bad.replace(i,22,"sample_rate_hz,1000000");assert(!d.feed(bad.data(),bad.size()));}
 c.start_khz=200000;c.stop_khz=300000;c.fft_shift=0;
 neptun_module::Grid g;assert(g.configure(200000000,300000000,7100000000LL,20000000,256,10000000));
 data.clear();neptun_export::StreamCapture s;assert(s.begin(sink,g,c));
 for(unsigned i=0;i<g.count();++i)assert(s.append(sink,i,bins,256,2*i+1,2*i+2,1));
 assert(s.finish(sink));
 {CsvDecoder d(t);for(unsigned i=0;i<data.size();i+=17){const unsigned n=unsigned(data.size()-i)<17?unsigned(data.size()-i):17;assert(d.feed(data.data()+i,n));}assert(d.finish());}
 assert(t.compatible(c,20000000));ColumnRun runs[plot_width];saved_runs(t,runs,80,150);
 unsigned present=0;for(const auto& r:runs)present+=r.lo!=no_row;assert(present);
 neptun_module::Column expanded[plot_width]{};
 for(unsigned x=0;x<plot_width;++x)if(t.level[x]!=255){expanded[x].valid=true;expanded[x].generation=1;expanded[x].level=t.level[x];expanded[x].frequency=t.frequency(x);}
 ColumnRun live[plot_width];raster_columns(expanded,live,80,150,t.grid.step(),true);
 for(unsigned x=0;x<plot_width;++x)assert(live[x].same(runs[x]));
 // Wide files above the old 16 tile cap must be readable.
 c.start_khz=200000;c.stop_khz=400000;
 assert(g.configure(200000000,400000000,7100000000LL,20000000,256,10000000));
 data.clear();assert(s.begin(sink,g,c));
 for(unsigned i=0;i<g.count();++i)assert(s.append(sink,i,bins,256,2*i+1,2*i+2,1));
 assert(s.finish(sink));
 {CsvDecoder d(t);assert(d.feed(data.data(),data.size()));assert(d.finish());}
 assert(t.grid.count()==20&&t.compatible(c,20000000));
 // F6-F3: live and recorded geometry remain intentionally distinct.
 // Validate exact ordered coverage, central bins and in-domain tuning.
 const unsigned spans[]={20000,20001,21000,30000,30001,50000,100000,500000,1000000,7000000,7100000};
 for(unsigned shift=0;shift<4;++shift)for(unsigned span:spans){
     c.start_khz=0;c.stop_khz=span;c.fft_shift=shift;
     for(bool recording:{false,true}){
         const auto w=neptun_config::sweep_width(c,recording);
         const bool fast=span>20000&&!recording;
         assert(neptun_config::fast_wide(c,recording)==fast);
         assert(w==(span<=20000?20000000u:(recording?10000000u:15000000u)));
         const unsigned n=neptun_config::fft_size(c);
         assert(g.configure(0,int64_t(span)*1000,7100000000LL,20000000,n,w));
         assert(g.count()==(uint64_t(span)*1000+w-1)/w);
         int64_t edge=0;
         for(uint64_t i=0;i<g.count();++i){
             neptun_module::Tile tile{};
             assert(g.tile(i,tile)&&tile.low_hz==edge&&tile.high_hz>edge);
             assert(tile.center_hz>=0&&tile.center_hz<=7100000000LL);
             assert(tile.first<=tile.end&&tile.end<=n);
             if(fast)assert(tile.first>=n/8&&tile.end<=7*n/8);
             for(unsigned k=tile.first;k<tile.end;++k){
                 auto hz=g.bin(tile,k);
                 assert(hz>=tile.low_hz*neptun_module::units&&hz<tile.high_hz*neptun_module::units);
             }
             edge=tile.high_hz;
         }
         assert(edge==int64_t(span)*1000);
     }
 }
 // v7 records one actual IPC transaction per tile; the v5/v6 tests above remain.
 c.start_khz=200000;c.stop_khz=230000;c.fft_shift=0;
 assert(g.configure(200000000,230000000,7100000000LL,20000000,256,10000000));
 data.clear();assert((s.begin<decltype(sink),true>(sink,g,c)));
 for(unsigned i=0;i<g.count();++i)assert((s.append<decltype(sink),true>(sink,i,bins,256,i+1,i+1,1)));
 assert(s.finish(sink));
 {CsvDecoder d(t);assert(d.feed(data.data(),data.size()));assert(d.finish());}
 assert(t.grid.count()==3&&t.compatible(c,20000000));
 {auto bad=data;bad[bad.find("CSV,7")+4]='6';CsvDecoder d(t);assert(!d.feed(bad.data(),bad.size()));}
 // F9 binary staging roundtrip: exact v7 bytes; metadata/payload corruption.
 const auto expected=data;
 neptun_export::CacheHeader header,other;header.set(c,unsigned(g.count()));other=header;
 assert(header.matches(other));other.words[3]^=1;assert(!header.matches(other));
 std::string replay;auto out=[&](const char* p,unsigned n){replay.append(p,n);return true;};
 assert((s.begin<decltype(out),true>(out,g,c)));
 for(unsigned i=0;i<g.count();++i){
     neptun_export::CacheTile rec{i,i+1,1,0};
     rec.digest=neptun_export::CacheTile::hash(rec.index,rec.seq,rec.tick,bins,256);
     assert(rec.valid(i,bins,256));assert(!rec.valid(i+1,bins,256));
     bins[0]^=1;assert(!rec.valid(i,bins,256));bins[0]^=1;
     auto bad=rec;bad.tick^=1;assert(!bad.valid(i,bins,256));
     assert((s.append<decltype(out),true>(out,i,bins,256,rec.seq,rec.seq,rec.tick)));
 }
 assert(s.finish(out)&&replay==expected);
 for(unsigned chunk:{1u,17u,64u,257u}){
     replay.clear();assert((s.begin<decltype(out),true>(out,g,c)));
     for(unsigned i=0;i<g.count();++i){
         do{assert((s.append<decltype(out),true>(out,i,bins,256,i+1,i+1,1,chunk)));}while(s.partial());
     }
     assert(s.finish(out)&&replay==expected);
 }
 replay.clear();assert((s.begin<decltype(out),true>(out,g,c)));
 assert((s.append<decltype(out),true>(out,0,bins,256,1,1,1,1)));
 assert(s.partial());
 assert(!(s.append<decltype(out),true>(out,0,bins,256,1,1,2,1)));
 assert(!s.finish(out));
 std::cout<<"F10 SLICED CSV BYTE EQUIVALENCE AND CONTINUATION HOST PASS\n";
 std::cout<<"F9 CACHE V7 BYTE ROUNDTRIP AND CORRUPTION HOST PASS\n";
 neptun_config::SweepStats stats;
 assert(!stats.complete(UINT32_MAX-199u));
 assert(!stats.complete(UINT32_MAX-99u));assert(!stats.complete(0));assert(!stats.complete(100));assert(stats.complete(200)==100);
 assert(!stats.complete(300));assert(!stats.complete(400));assert(stats.complete(500)==100);
 stats.reset();assert(!stats.complete(900));assert(!stats.complete(900));
 std::cout<<"F6 CSV V5/V6/V7, SWEEP GEOMETRY AND F4 SWT HOST PASS\n";
}

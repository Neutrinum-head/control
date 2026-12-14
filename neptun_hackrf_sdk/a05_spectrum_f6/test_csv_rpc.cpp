// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdint>
#include <cassert>
#include <iostream>
#include <string>
#include "channel_config.hpp"
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
#include "config_wire.hpp"
#include "measurement_export.hpp"
#include "../neptun_core/trace_tools.hpp"
#include "plot_columns.hpp"
#include "stream_export.hpp"
#include "csv_view.hpp"
#include "csv_wire.hpp"
#include "csv_service.hpp"
int main(){
 using namespace neptun_csv_wire;
 neptun_config::Channel c;c.start_khz=100;c.stop_khz=400;c.fft_shift=3;
 neptun_spectrum::Frame f{};f.seq=1;
 uint8_t bins[2048]{};for(unsigned i=0;i<2048;++i)bins[i]=30;bins[1024]=70;
 std::string data;auto sink=[&](const char* p,unsigned n){data.append(p,n);return true;};
 assert(neptun_export::encode(sink,c,f,bins));
 uint8_t mem[512]{};Service service;uint32_t seq=0;Packet q{},r{},rx{};
 auto rpc=[&](Op op,const uint8_t* bytes=nullptr,unsigned n=0){
    q.seq=++seq;q.op=op;q.n=n;for(unsigned i=0;i<n;++i)q.data[i]=bytes[i];
    assert(write(mem,q,false)&&mem[tag]==discriminator);
    Packet incoming{};assert(read(mem,incoming,false));
    assert(service.execute(incoming,r));assert(!service.execute(incoming,r));
    mem[tag]=0;assert(write(mem,r,true));assert(read(mem,rx,true)&&rx.seq==seq&&rx.op==op);
    return rx.data[0]==1;
 };
 auto check_trace=[&](uint32_t lo=0,uint32_t hi=0){
    uint8_t view[8];neptun_spectrum::put32(view,lo);neptun_spectrum::put32(view+4,hi);
    assert(hi?rpc(Begin,view,8):rpc(Begin));
    for(unsigned i=0;i<data.size();i+=capacity){
        const unsigned n=unsigned(data.size()-i)<capacity?unsigned(data.size()-i):capacity;
        assert(rpc(Feed,reinterpret_cast<const uint8_t*>(data.data()+i),n));
    }
    assert(rpc(Finish)&&rpc(Meta));
    neptun_a05::SavedTrace actual;actual.reset();if(hi)assert(actual.set_view(lo,hi));assert(decode_meta(actual,rx));
    for(uint8_t page=0;page_size(page);++page){assert(rpc(Page,&page,1));assert(decode_page(actual,rx,page));}
    actual.valid=true;
    neptun_a05::SavedTrace expect;neptun_a05::CsvDecoder d(expect);if(hi)assert(expect.set_view(lo,hi));
    assert(d.feed(data.data(),data.size())&&d.finish());
    assert(actual.compatible(expect.config,expect.rate));
    for(unsigned x=0;x<neptun_a05::plot_width;++x){
        assert(actual.level[x]==expect.level[x]);if(actual.level[x]!=255)assert(actual.frequency(x)==expect.frequency(x));
    }
    if(hi){
        assert(actual.view_lo==lo&&actual.view_hi==hi);unsigned present=0;bool peak=false;
        for(unsigned x=0;x<neptun_a05::plot_width;++x)if(actual.level[x]!=255){++present;assert(actual.frequency(x)>=actual.low()&&actual.frequency(x)<actual.high());if(actual.level[x]==70&&actual.frequency(x)==250000LL*neptun_module::units)peak=true;}
        if(c.stop_khz==400&&lo==200&&hi==300)assert(present&&peak);
        if(lo>=c.stop_khz||hi<=c.start_khz)assert(!present);
    }
    assert(rpc(Abort));assert(!rpc(Meta));
 };
 check_trace();check_trace(200,300);check_trace(500,600);
 {neptun_a05::SavedTrace a,b;a.reset();b.reset();a.config=b.config=c;a.rate=b.rate=neptun_config::sample_rate(c);
  assert(neptun_config::configure_grid(a.grid,c.start_khz,c.stop_khz,a.rate,2048,a.rate,0));b.grid=a.grid;
  assert(a.set_view(200,300)&&b.set_view(200,300));neptun_module::Tile tile{};assert(a.grid.tile(0,tile));
  for(unsigned k=tile.first;k<tile.end;++k)b.add(0,k,b.grid.bin(tile,k),bins[k]);
  assert(a.project_tile(0,bins,2048));for(unsigned x=0;x<neptun_a05::plot_width;++x){assert(a.level[x]==b.level[x]);if(a.level[x]!=255)assert(a.key[x]==b.key[x]);}
  bins[0]=81;assert(!a.project_tile(0,bins,2048));bins[0]=30;assert(!a.project_tile(1,bins,2048));
 }
 // Max payload ends immediately before the RF result and is checksummed.
 uint8_t guard[16];for(unsigned i=0;i<16;++i)guard[i]=mem[neptun_rx_result::offset+i]=uint8_t(0xa0+i);
 q.seq=++seq;q.op=Feed;q.n=capacity;
 for(unsigned i=0;i<capacity;++i)q.data[i]=uint8_t(i);
 assert(write(mem,q,false)&&read(mem,rx,false)&&rx.n==capacity);
 for(unsigned i=0;i<capacity;++i)assert(rx.data[i]==q.data[i]);
 for(unsigned i=0;i<16;++i)assert(mem[neptun_rx_result::offset+i]==guard[i]);
 mem[off+12+capacity-1]^=1;assert(!read(mem,rx,false));mem[off+12+capacity-1]^=1;
 mem[off+1]=1;neptun_spectrum::put32(mem+off+check,digest(mem+off,q.n));assert(!read(mem,rx,false));mem[off+1]=version;
 q.n=capacity+1;assert(!write(mem,q,false));q.n=0;
 std::cout<<"F13 MAX CSV PAYLOAD / RF GUARD / VERSION PASS\n";
 c.start_khz=200000;c.stop_khz=600000;c.fft_shift=0;
 neptun_module::Grid g;assert(g.configure(200000000,600000000,7100000000LL,20000000,256,10000000));
 data.clear();neptun_export::StreamCapture s;assert(s.begin(sink,g,c));
 for(unsigned i=0;i<g.count();++i)assert(s.append(sink,i,bins,256,2*i+1,2*i+2,1));
 assert(s.finish(sink));check_trace();check_trace(302000,305000);check_trace(599000,601000);
 uint8_t invalid_view[8]{};assert(!rpc(Begin,invalid_view,8));assert(!rpc(Meta));
 std::cout<<"F16 ORIGINAL BIN VIEWPORT / NARROW / WIDE / EMPTY / CORRUPT TILE PASS\n";
 assert(rpc(Begin));assert(!rpc(Finish));assert(!rpc(Meta));
 q.seq=++seq;q.op=Begin;q.n=0;assert(write(mem,q,false));
 mem[off+4]^=1;assert(!read(mem,rx,false));mem[off+4]^=1;
 mem[off+check]^=1;assert(!read(mem,rx,false));
 // CSV header remains separate from RF status and config.
 neptun_config_wire::Request config{1,3,8,0};assert(neptun_config_wire::publish(mem,1,config));
 neptun_config_wire::Request recovered{};assert(neptun_config_wire::read(mem,1,recovered)&&recovered.blocks==8&&mem[tag]!=discriminator);
 std::cout<<"F6 M4 CSV RPC / LOCAL DECODER EQUIVALENCE HOST PASS\n";
}

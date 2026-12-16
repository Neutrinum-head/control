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
 {std::string a,b;auto sa=[&](const char* p,unsigned n){a.append(p,n);return true;};
  auto sb=[&](const char* p,unsigned n){b.append(p,n);return true;};
  neptun_cal::Diagnostic diag;diag.seq=1;diag.rate=neptun_config::sample_rate(c);diag.model_ok=true;diag.peak_valid=true;diag.peak_hz=250000;diag.dbfs=-10;
  assert(neptun_export::encode(sa,c,f,bins,&diag));
  assert((neptun_export::encode<decltype(sb),false>(sb,c,f,bins,&diag)));
  assert(a==b);diag.ref.enabled=true;
  assert((!neptun_export::encode<decltype(sb),false>(sb,c,f,bins,&diag)));
 }
 uint8_t mem[512]{},archive[512]{};Service service(archive,sizeof archive);uint32_t seq=0;Packet q{},r{},rx{};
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
    std::string packed;
    for(unsigned i=0;i<data.size();i+=capacity){
        const unsigned n=unsigned(data.size()-i)<capacity?unsigned(data.size()-i):capacity;
        assert(rpc(Feed,reinterpret_cast<const uint8_t*>(data.data()+i),n));
        packed.append(reinterpret_cast<const char*>(rx.data+1),rx.n-1u);
    }
    assert(rpc(Finish)&&rx.n==5&&neptun_spectrum::get32(rx.data+1)==packed.size());assert(rpc(Meta));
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
    neptun_a05::ArchiveRows layout;assert(layout.setup(expect.grid)&&packed.size()==layout.total);
    auto verify_view=[&](uint32_t a,uint32_t b){
        neptun_spectrum::put32(view,a);neptun_spectrum::put32(view+4,b);
        assert(rpc(View,view,8));
        if(rx.n==9){
            unsigned first=neptun_spectrum::get32(rx.data+1),end=neptun_spectrum::get32(rx.data+5);
            assert(first<end&&end<=packed.size()&&first%neptun_a05::archive_block_size==0);
            assert(!rpc(Meta));
            while(first<end){
                uint8_t load[132];neptun_spectrum::put32(load,first);
                const unsigned n=end-first<128u?end-first:128u;
                for(unsigned j=0;j<n;++j)load[4+j]=uint8_t(packed[first+j]);
                assert(rpc(Load,load,n+4));first+=n;
            }
        }else assert(rx.n==1);
        assert(rpc(Meta));
        neptun_a05::SavedTrace got,oracle;got.reset();assert(got.set_view(a,b)&&decode_meta(got,rx));
        for(uint8_t page=0;page_size(page);++page){assert(rpc(Page,&page,1)&&decode_page(got,rx,page));}
        neptun_a05::CsvDecoder dec(oracle);assert(oracle.set_view(a,b));
        assert(dec.feed(data.data(),data.size())&&dec.finish());
        for(unsigned x=0;x<neptun_a05::plot_width;++x){
            assert(got.level[x]==oracle.level[x]);if(got.level[x]!=255)assert(got.key[x]==oracle.key[x]);
        }
    };
    verify_view(c.start_khz,c.start_khz+(c.stop_khz-c.start_khz)/2);
    verify_view(c.stop_khz-1,c.stop_khz);
    service.release_cache();verify_view(c.start_khz,c.stop_khz);
    service.release_cache();neptun_spectrum::put32(view,c.start_khz);neptun_spectrum::put32(view+4,c.stop_khz);
    assert(rpc(View,view,8)&&rx.n==9);uint8_t bad[5]{};neptun_spectrum::put32(bad,neptun_spectrum::get32(rx.data+1)+1u);
    assert(!rpc(Load,bad,5)&&!rpc(Meta));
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
 {neptun_a05::ArchiveBlock b{};b.digest=b.hash(3);assert(b.digest==b.hash(3)&&b.digest!=b.hash(4));b.bins[127]^=1;assert(b.digest!=b.hash(3));}
 // Cross-tile geometry and partial edges over all supported FFT sizes.
 for(unsigned n:{256u,512u,1024u,2048u})for(unsigned fs:{10000000u,20000000u})for(unsigned width:{10001u,20001u,37013u,100000u}){
    neptun_a05::SavedTrace a,b;a.reset();b.reset();
    assert(neptun_config::configure_grid(a.grid,123456,123456+width,fs,n,10000000,0));b.grid=a.grid;
    neptun_a05::ArchiveRows ar;assert(ar.setup(a.grid));
    std::string raw;unsigned i=0;
    for(unsigned tile=0;tile<a.grid.count();++tile){neptun_module::Tile q;assert(a.grid.tile(tile,q));
        for(unsigned k=q.first;k<q.end;++k){uint8_t value=uint8_t((i++*31u)%81u);raw.push_back(char(value));a.add(tile,k,a.grid.bin(q,k),value);}
    }
    assert(raw.size()==ar.total);
    for(unsigned off=0;off<raw.size();){unsigned count=unsigned(raw.size()-off);if(count>127)count=127;
        assert(ar.project(b,off,reinterpret_cast<const uint8_t*>(raw.data()+off),count));off+=count;}
    for(unsigned x=0;x<neptun_a05::plot_width;++x){assert(a.level[x]==b.level[x]);if(a.level[x]!=255)assert(a.key[x]==b.key[x]);}
 }
 std::cout<<"F17.2 EXACT ARCHIVE GEOMETRY / UNCAL EXPORT EQUIVALENCE PASS\n";
 std::cout<<"F17 VALIDATED ROW STREAM / RAM / CACHE MISS / RX RELEASE / CHECKSUM PASS\n";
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

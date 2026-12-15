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
 {
  neptun_a05::SavedTrace want,got;want.reset();got.reset();
  want.config=c;want.rate=neptun_config::sample_rate(c);want.grid=g;
  assert(want.set_view(200000,600000));assert(got.set_view(200000,600000));
  neptun_export::CacheHeader header;header.set(c,unsigned(g.count()));
  neptun_config::Channel dc;neptun_module::Grid dg;
  assert(header.decode(dc,dg));assert(dg.count()==g.count()&&dc.fft_shift==c.fft_shift);
  for(unsigned word=0;word<12;++word)for(unsigned bit=0;bit<32;++bit){
    auto bad_header=header;bad_header.words[word]^=uint32_t(1u)<<bit;
    neptun_config::Channel invalid;neptun_module::Grid invalid_grid;assert(!bad_header.decode(invalid,invalid_grid));
  }
  {auto bad_header=header;bad_header.words[7]=256u+c.lna;bad_header.words[11]=bad_header.digest();
   neptun_config::Channel invalid;neptun_module::Grid invalid_grid;assert(!bad_header.decode(invalid,invalid_grid));}
  for(unsigned i=0;i<256;++i)bins[i]=uint8_t((i*31u)%81u);
  Packet meta{};encode_meta(want,meta);assert(meta.n==28&&rpc(Begin,meta.data,meta.n));assert(!rpc(Finish));assert(!rpc(Meta));
  auto native_load=[&](unsigned off,const uint8_t* p,unsigned n){
    uint8_t load[132];assert(n<=128u);neptun_spectrum::put32(load,off);
    for(unsigned i=0;i<n;++i)load[4+i]=p[i];
    return rpc(Load,load,n+4);
  };
  assert(rpc(Begin,meta.data,meta.n));assert(!native_load(1,bins,1)&&!rpc(Meta));
  assert(rpc(Begin,meta.data,meta.n));assert(!rpc(Feed,bins,1)&&!rpc(Meta));
  assert(rpc(Begin,meta.data,meta.n));unsigned total=0;std::string packed;
  for(unsigned index=0;index<g.count();++index){
    neptun_module::Tile t{};assert(g.tile(index,t));
    const uint32_t h=neptun_export::CacheTile::hash(index,index+1,7,bins,256);
    auto split=neptun_export::CacheTile::hash_seed(index,index+1,7,256);
    split=neptun_export::CacheTile::hash_bytes(split,bins,127);
    split=neptun_export::CacheTile::hash_bytes(split,bins+127,129);assert(h==split);
    assert(want.project_tile(index,bins,256));
    for(unsigned k=t.first;k<t.end;){const unsigned n=t.end-k<128u?t.end-k:128u;assert(native_load(total,bins+k,n));packed.append(reinterpret_cast<const char*>(bins+k),n);total+=n;k+=n;}
  }
  assert(!rpc(Meta));assert(rpc(Finish)&&neptun_spectrum::get32(rx.data+1)==total);
  assert(rpc(Meta)&&decode_meta(got,rx));
  for(uint8_t page=0;page_size(page);++page)assert(rpc(Page,&page,1)&&decode_page(got,rx,page));
  got.valid=want.valid=true;
  for(unsigned x=0;x<neptun_a05::plot_width;++x){
    assert(got.level[x]==want.level[x]);if(got.level[x]!=255)assert(got.key[x]==want.key[x]);
  }
  neptun_module::Peak ap{},expected{};assert(neptun_a05::saved_peak(got,ap));
  neptun_module::Column columns[neptun_a05::plot_width]{};
  for(unsigned x=0;x<neptun_a05::plot_width;++x)neptun_a05::read_saved_column(&got,x,columns[x]);
  for(unsigned x=0;x<neptun_a05::plot_width;++x){
    const auto f=got.low()+(got.high()-got.low())*x/neptun_a05::plot_width;
    neptun_module::Peak a{},b{};const auto step=got.grid.step();
    bool aa=false;
    if(columns[x].valid&&columns[x].generation){a.sample=columns[x];a.column=x;aa=true;}
    else if(neptun_core::nearest_marker(columns,neptun_a05::plot_width,f,a)){
        const auto d=a.sample.frequency-f;aa=d>=-step/2&&d<=step/2;
    }
    const bool bb=neptun_a05::marker_sample_read(&got,neptun_a05::read_saved_column,x,f,step,b);
    assert(aa==bb);if(aa)assert(a.column==b.column&&a.sample.frequency==b.sample.frequency&&a.sample.level==b.sample.level);
    if(columns[x].valid&&(!expected.sample.valid||columns[x].level>expected.sample.level)){expected.sample=columns[x];expected.column=x;}
  }
  assert(ap.column==expected.column&&ap.sample.level==expected.sample.level&&ap.sample.frequency==expected.sample.frequency);
  got.clear_levels();assert(!neptun_a05::saved_peak(got,ap));
  service.release_cache();
  uint8_t view[8];neptun_spectrum::put32(view,302000);neptun_spectrum::put32(view+4,305000);
  assert(rpc(View,view,8)&&rx.n==9);
  unsigned first=neptun_spectrum::get32(rx.data+1),end=neptun_spectrum::get32(rx.data+5);
  assert(first<end&&end<=packed.size());
  while(first<end){
    uint8_t load[132];const unsigned n=end-first<128u?end-first:128u;
    neptun_spectrum::put32(load,first);
    for(unsigned j=0;j<n;++j)load[j+4]=uint8_t(packed[first+j]);
    assert(rpc(Load,load,n+4));first+=n;
  }
  got.reset();want.clear_levels();assert(got.set_view(302000,305000)&&want.set_view(302000,305000));
  assert(rpc(Meta)&&decode_meta(got,rx));
  for(uint8_t page=0;page_size(page);++page)assert(rpc(Page,&page,1)&&decode_page(got,rx,page));
  for(unsigned index=0;index<g.count();++index)assert(want.project_tile(index,bins,256));
  for(unsigned x=0;x<neptun_a05::plot_width;++x){assert(got.level[x]==want.level[x]);if(got.level[x]!=255)assert(got.key[x]==want.key[x]);}
  assert(rpc(Begin,meta.data,meta.n));uint8_t bad=81;assert(!native_load(0,&bad,1)&&!rpc(Meta)&&!rpc(Finish));
  assert(rpc(Abort));
 }
 {
  uint32_t words[16];uint8_t bytes[64];uint32_t seed=0x9e3779b9u;
  for(unsigned i=0;i<16;++i){seed=seed*1664525u+1013904223u;words[i]=seed;
   for(unsigned k=0;k<4;++k)bytes[4*i+k]=uint8_t(seed>>(8*k));}
  for(unsigned n=0;n<=64;++n){
   uint32_t expected=2166136261u;for(unsigned i=0;i<n;++i)expected=(expected^bytes[i])*16777619u;
   assert(neptun_mk::fnv_bytes(2166136261u,bytes,n)==expected);
   if(!(n&3u))assert(neptun_mk::fnv_words(words,n/4u)==expected);
   for(unsigned k=0;k<=n;++k)
     assert(neptun_mk::fnv_bytes(neptun_mk::fnv_bytes(2166136261u,bytes,k),bytes+k,n-k)==expected);
  }
 }
 std::cout<<"F18.2 STORAGE FNV WORD / BYTE / ALL SPLITS DIFFERENTIAL PASS\n";
 std::cout<<"F18 NATIVE HEADER / CHUNK HASH / RPC / ARCHIVE MARKER HOST PASS\n";
 std::cout<<"F6 M4 CSV RPC / LOCAL DECODER EQUIVALENCE HOST PASS\n";
}

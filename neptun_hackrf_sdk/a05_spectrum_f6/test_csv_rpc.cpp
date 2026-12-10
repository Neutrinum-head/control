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
 auto check_trace=[&](){
    assert(rpc(Begin));
    for(unsigned i=0;i<data.size();i+=capacity){
        const unsigned n=unsigned(data.size()-i)<capacity?unsigned(data.size()-i):capacity;
        assert(rpc(Feed,reinterpret_cast<const uint8_t*>(data.data()+i),n));
    }
    assert(rpc(Finish)&&rpc(Meta));
    neptun_a05::SavedTrace actual;actual.reset();assert(decode_meta(actual,rx));
    for(uint8_t page=0;page_size(page);++page){assert(rpc(Page,&page,1));assert(decode_page(actual,rx,page));}
    actual.valid=true;
    neptun_a05::SavedTrace expect;neptun_a05::CsvDecoder d(expect);
    assert(d.feed(data.data(),data.size())&&d.finish());
    assert(actual.compatible(expect.config,expect.rate));
    for(unsigned x=0;x<neptun_a05::plot_width;++x){
        assert(actual.level[x]==expect.level[x]);if(actual.level[x]!=255)assert(actual.frequency(x)==expect.frequency(x));
    }
    // Independent original binary-search mapping, including ties and tile boundaries.
    uint8_t levels[neptun_a05::plot_width];uint32_t keys[neptun_a05::plot_width]{};
    for(auto& level:levels)level=255;
    for(unsigned t=0;t<expect.grid.count();++t){
        neptun_module::Tile tile{};assert(expect.grid.tile(t,tile));
        for(unsigned k=tile.first;k<tile.end;++k){
            const auto freq=expect.grid.bin(tile,k);
            const auto x=neptun_a05::marker_column(expect.grid.low(),expect.grid.high(),freq);
            assert(x<neptun_a05::plot_width);
            if(levels[x]==255||bins[k]>levels[x]){levels[x]=bins[k];keys[x]=t*2048u+k;}
        }
    }
    for(unsigned x=0;x<neptun_a05::plot_width;++x){
        assert(actual.level[x]==levels[x]);if(levels[x]!=255)assert(actual.key[x]==keys[x]);
    }
    assert(rpc(Abort));assert(!rpc(Meta));
 };
 check_trace();
 c.start_khz=200000;c.stop_khz=600000;c.fft_shift=0;
 neptun_module::Grid g;assert(g.configure(200000000,600000000,7100000000LL,20000000,256,10000000));
 data.clear();neptun_export::StreamCapture s;assert(s.begin(sink,g,c));
 for(unsigned i=0;i<g.count();++i)assert(s.append(sink,i,bins,256,2*i+1,2*i+2,1));
 assert(s.finish(sink));check_trace();
 assert(rpc(Begin));assert(!rpc(Finish));assert(!rpc(Meta));
 q.seq=++seq;q.op=Begin;q.n=0;assert(write(mem,q,false));
 mem[off+4]^=1;assert(!read(mem,rx,false));mem[off+4]^=1;
 mem[off+check]^=1;assert(!read(mem,rx,false));
 // CSV header remains separate from RF status and config.
 neptun_config_wire::Request config{1,3,8,0};assert(neptun_config_wire::publish(mem,1,config));
 neptun_config_wire::Request recovered{};assert(neptun_config_wire::read(mem,1,recovered)&&recovered.blocks==8&&mem[tag]!=discriminator);
 std::cout<<"F6 M4 CSV RPC / LOCAL DECODER EQUIVALENCE HOST PASS\n";
}

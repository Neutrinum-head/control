#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
#include <string>
#include <random>
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
// config_wire.hpp is not modified by the candidate. This fixture supplies
// its verified offset; no RF lifecycle is simulated by this host test.
namespace neptun_config_wire {constexpr unsigned offset=432;}
#include "csv_wire.hpp"
#include "native_csv_service.hpp"
using namespace neptun_khz;
namespace rpc=neptun_csv_wire;
struct Bus {
    rpc::Service& service;
    uint32_t sequence{};
    uint64_t packets{};
    uint8_t mem[512]{};
    rpc::Packet exchange(unsigned op,const void* data=nullptr,unsigned n=0){
        rpc::Packet q{},rx{},r{},out{};q.seq=++sequence;q.op=uint8_t(op);q.n=uint8_t(n);
        if(n)std::memcpy(q.data,data,n);
        assert(rpc::write(mem,q,false)&&mem[432]==rpc::discriminator&&rpc::read(mem,rx,false));
        assert(service.execute(rx,r)&&rpc::write(mem,r,true)&&rpc::read(mem,out,true));
        assert(out.seq==q.seq&&out.op==q.op);++packets;return out;
    }
    rpc::Packet view(unsigned op,uint32_t lo,uint32_t hi){uint8_t p[8];put32(p,lo);put32(p+4,hi);return exchange(op,p,8);}
    RpcTrace receive(uint32_t lo,uint32_t hi){RpcTrace t;if(hi)assert(t.set_view(lo,hi));const auto meta=exchange(rpc::Meta);assert(rpc::decode_meta(t,meta));
        for(uint8_t page=0;rpc::page_size(page);++page){auto r=exchange(rpc::Page,&page,1);assert(rpc::decode_page(t,r,page));}t.valid=true;return t;}
};
int main(){std::mt19937 rng(177701);uint64_t packets=0,rows=0,columns_checked=0,negative=0,loads=0,cache_hits=0;unsigned fixtures=0;
 for(unsigned j=0;j<28;++j){Channel c;c.start_khz=j==0?0:100000u+rng()%6500000u;c.stop_khz=c.start_khz+(j%2?10+rng()%19991u:20001+rng()%210000u);c.fft_shift=j%4;
    if(j==0){c.stop_khz=7100000;c.fft_shift=3;}
    const auto fs=neptun_config::sample_rate(c);Grid g;assert(csv_grid(g,c,fs,neptun_config::wide(c)));ArchiveRows ar;assert(ar.setup(g));
    CsvWriter w;std::string csv;auto sink=[&](const char* p,unsigned n){csv.append(p,n);return true;};assert(w.begin(sink,c,fs));
    std::vector<uint8_t> source;for(unsigned t=0;t<g.count;++t){Tile tile{};assert(g.tile(t,tile));uint8_t bins[2048];for(unsigned k=0;k<g.fft;++k)bins[k]=rng()%81;assert(w.append(sink,t,bins,g.fft,t+1,t+10));source.insert(source.end(),bins+tile.first,bins+tile.end);}assert(w.finish(sink,true)&&source.size()==ar.total);
    std::vector<uint8_t> cache(j%4==0?0:j%4==1?128:j%4==2?4096:65536);rpc::Service svc(cache.empty()?nullptr:cache.data(),cache.size());Bus bus{svc};
    assert(bus.view(rpc::Begin,c.start_khz,c.stop_khz).data[0]==1);
    std::vector<uint8_t> raw;for(size_t p=0;p<csv.size();){unsigned n=std::min<size_t>(csv.size()-p,1+rng()%144);auto r=bus.exchange(rpc::Feed,csv.data()+p,n);assert(r.data[0]==1);raw.insert(raw.end(),r.data+1,r.data+r.n);p+=n;}
    auto done=bus.exchange(rpc::Finish);assert(done.n==5&&done.data[0]==1&&get32(done.data+1)==source.size()&&raw==source);
    auto verify=[&](uint32_t lo,uint32_t hi){auto actual=bus.receive(lo,hi);SavedTrace expected;assert(expected.configure(g,lo,hi)&&ar.project(expected,0,source.data(),source.size()));assert(actual.compatible(c,fs));for(unsigned x=0;x<205;++x){assert(actual.level[x]==expected.level[x]);if(expected.level[x]!=255)assert(actual.key[x]==expected.key[x]);++columns_checked;}};
    verify(c.start_khz,c.stop_khz);
    for(unsigned v=0;v<16;++v){uint32_t lo=c.start_khz+rng()%(c.stop_khz-c.start_khz),hi=lo+1+rng()%(c.stop_khz-lo);if(v==1){lo=0;hi=1;}if(v==2){lo=c.start_khz;hi=c.stop_khz;}if(v==3){(void)svc.release_cache();}
       auto r=bus.view(rpc::View,lo,hi);assert(r.data[0]==1);if(r.n==9){const auto first=get32(r.data+1),end=get32(r.data+5);assert(first<end&&end<=raw.size()&&!(first%128));for(uint32_t p=first;p<end;){uint8_t d[144];put32(d,p);unsigned n=std::min<uint32_t>(128,end-p);std::memcpy(d+4,raw.data()+p,n);assert(bus.exchange(rpc::Load,d,n+4).data[0]==1);++loads;p+=n;}}else {assert(r.n==1);++cache_hits;}verify(lo,hi);
    }
    // Corrupted page rejected atomically, even if its final entry is bad.
    RpcTrace t;assert(t.set_view(c.start_khz,c.stop_khz));auto v=bus.view(rpc::View,c.start_khz,c.stop_khz);assert(v.data[0]);if(v.n==9){for(uint32_t p=get32(v.data+1),end=get32(v.data+5);p<end;){uint8_t d[144];put32(d,p);unsigned n=std::min<uint32_t>(128,end-p);std::memcpy(d+4,raw.data()+p,n);assert(bus.exchange(rpc::Load,d,n+4).data[0]);p+=n;}}
    assert(rpc::decode_meta(t,bus.exchange(rpc::Meta)));uint8_t page=0;auto r=bus.exchange(rpc::Page,&page,1);auto prev=t;r.data[2+5*(rpc::page_columns-1)]=81;assert(!rpc::decode_page(t,r,page));assert(!std::memcmp(prev.level,t.level,sizeof t.level));++negative;
    rpc::Packet old{},res{};old.seq=bus.sequence;old.op=rpc::Abort;assert(!svc.execute(old,res));++negative;
    assert(bus.exchange(rpc::Abort).data[0]==1&&bus.exchange(rpc::Meta).data[0]==0);++negative;
    assert(bus.view(rpc::Begin,10,10).data[0]==0);++negative;
    assert(bus.exchange(rpc::Begin).data[0]==1);assert(bus.exchange(rpc::Feed,"NEPTUN_SPECTRUM_CSV,7\r\n",sizeof("NEPTUN_SPECTRUM_CSV,7\r\n")-1).data[0]==0);++negative;
    assert(bus.exchange(rpc::Finish).data[0]==0);++negative;
    rows+=raw.size();packets+=bus.packets;++fixtures;
 }
 // Check every single bit in the protected wire header, payload and digest.
 uint8_t mem[512]{};rpc::Packet req{},got{};req.seq=1;req.op=rpc::Feed;req.n=144;for(auto& x:req.data)x=uint8_t(rng());assert(rpc::write(mem,req,false));
 for(unsigned i=0;i<rpc::check+4;++i)for(unsigned b=0;b<8;++b){mem[rpc::off+i]^=1u<<b;assert(!rpc::read(mem,got,false));mem[rpc::off+i]^=1u<<b;++negative;}
 std::printf("NATIVE CSV RPC PASS: %u fixtures, %llu rows, %llu packets, %llu cache hits, %llu loads, %llu columns, %llu negative checks\n",fixtures,(unsigned long long)rows,(unsigned long long)packets,(unsigned long long)cache_hits,(unsigned long long)loads,(unsigned long long)columns_checked,(unsigned long long)negative);
}

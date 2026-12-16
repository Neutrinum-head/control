#include <cassert>
#include <cstdio>
#include <cstdint>
#include <array>
#include "f187_contracts.hpp"
#include "spectrum_module_f6.hpp"
using namespace neptun_export;
int main(){
    unsigned checks=0;
    for(unsigned n:{256u,512u,1024u,2048u}){
        uint8_t data[2048]{},other[2048]{}; ExportLease lease;
        data[n-1]=81;assert(!lease.acquire(data,n,1,7,0));data[n-1]=80;
        assert(!lease.acquire(data,n,0,7,0));assert(lease.acquire(data,n,1,7,0));const auto first=lease.token();
        assert(!lease.acquire(other,n,1,7,0));
        for(unsigned offset=0;offset<n;offset+=64){
            assert(lease.matches(first,data,n,1,7,0));
            assert(!lease.matches(first,other,n,1,7,0));
            assert(!lease.matches(first,data,n-1,1,7,0));
            assert(!lease.matches(first,data,n,2,7,0));
            assert(!lease.matches(first,data,n,1,8,0));
            assert(!lease.matches(first,data,n,1,7,1));++checks;
        }
        lease.release();assert(!lease.matches(first,data,n,1,7,0));
        assert(lease.acquire(data,n,1,7,0));assert(lease.token()!=first);assert(!lease.matches(first,data,n,1,7,0));lease.release();
    }
    uint32_t v[710];uint32_t rng=187;for(auto& x:v){rng=rng*1664525u+1013904223u;x=rng;}
    unsigned verified=0,rejected=0;
    for(unsigned n=1;n<=710;++n){NativeIndex idx;assert(!idx.begin(0));assert(!idx.begin(711));assert(idx.begin(n));assert(!idx.seal());
        for(unsigned i=0;i<n;++i){assert(!idx.append(i+1,v[i]));assert(idx.append(i,v[i]));}
        assert(idx.seal()&&idx.extent()==n*4&&!idx.append(n,0));
        for(unsigned i=0;i<n;++i){const auto g=i/32,k=i%32,c=idx.group_count(g);auto* p=v+g*32;
            assert(idx.verify(i,p,c,v[i]));++verified;
            assert(!idx.verify(i,p,c,v[i]^1));++rejected;
            const auto old=p[k];p[k]^=1;assert(!idx.verify(i,p,c,p[k]));p[k]=old;++rejected;
            assert(!idx.verify(i,p,c-1,v[i]));++rejected;
        }
        idx.reset();assert(!idx.verify(0,v,1,v[0]));
    }
    {NativeIndex idx;assert(idx.begin(710));for(unsigned i=0;i<710;++i)assert(idx.append(i,v[i]));assert(idx.seal());
     unsigned reads=0;auto read=[&](unsigned i,uint32_t& d){++reads;d=v[i];return true;};
     for(unsigned i=0;i<710;++i){assert(idx.check(i,v[i],read));}assert(reads==710);
     idx.reset_cache();v[31]^=1;assert(!idx.check(0,v[0],read));v[31]^=1;
     assert(idx.check(0,v[0],read));assert(!idx.check(1,v[1]^1,read));
     idx.reset_cache();auto fail=[](unsigned,uint32_t&){return false;};assert(!idx.check(0,v[0],fail));assert(idx.check(0,v[0],read));
     printf("DIRECT NSP GROUP CACHE PASS: 710 headers in sequential view; corrupt and short reads rejected; RAM index %zu B\n",sizeof(NativeIndex));}
    neptun_module::Grid g,h;assert(g.configure_praline(0,7100000,20000000,2048,15000000));assert(h.configure_praline(0,7099999,20000000,2048,15000000));
    neptun_module::StoredColumn cols[205]{};neptun_module::Trace trace;uint8_t bins[2048]{};
    assert(trace.configure(g,cols,205)&&trace.geometry_matches(g)&&!trace.geometry_matches(h));
    assert(!trace.prepare(0)&&trace.begin_pass());assert(!trace.prepare(1));auto* a=trace.prepare(0);assert(a&&a==trace.prepare(0));
    bins[2047]=81;assert(!trace.accept(0,bins,2048)&&trace.prepare(0)==a);bins[2047]=80;
    assert(trace.accept(0,bins,2048)&&!trace.prepare(0)&&trace.prepare(1));trace.freeze();assert(!trace.prepare(1));assert(trace.begin_pass()&&trace.prepare(0));
    printf("LEASE PASS: %u slices; INDEX PASS: %u valid / %u negative; RX CACHE lifecycle PASS\n",checks,verified,rejected);
}

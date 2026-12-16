// SPDX-License-Identifier: GPL-2.0-or-later
// Actual target headers, not a replacement implementation. Full SDK host CI.
#define NEPTUN_F187_PRALINE_GEOMETRY
#include <cassert>
#include <cstdint>
#include <string>
#include <iostream>
#include <cstring>
#include <vector>
#include "channel_config.hpp"
#include "spectrum_wire.hpp"
#include "spectrum_module_f6.hpp"
#define neptun_module oracle_module
#include "../spectrum_module/spectrum_module.hpp"
#undef neptun_module
#include "measurement_export.hpp"
#include "../neptun_core/trace_tools.hpp"
#include "plot_columns.hpp"
#include "stream_export.hpp"
#include "csv_view.hpp"
int main(){
    neptun_config::Channel c;c.start_khz=100;c.stop_khz=400;c.fft_shift=3;
    neptun_spectrum::Frame f{};f.seq=17;f.tick=19;
    uint8_t bins[2048];for(unsigned k=0;k<2048;++k)bins[k]=uint8_t(k%81);
    std::string a,b;auto sa=[&](const char* p,unsigned n){a.append(p,n);return true;};auto sb=[&](const char* p,unsigned n){b.append(p,n);return true;};
    assert(neptun_export::encode(sa,c,f,bins));
    neptun_export::ExportLease lease;assert(lease.acquire(bins,2048,f.seq,f.tick,0));const auto token=lease.token();
    assert((!neptun_export::encode<decltype(sb),true,true>(sb,c,f,bins,nullptr,nullptr,0,64,nullptr,token)));assert(b.empty());
    assert((!neptun_export::encode<decltype(sb),true,true>(sb,c,f,bins,nullptr,nullptr,0,64,&lease,token+1)));assert(b.empty());
    for(unsigned k=0;k<2048;k+=64)assert((neptun_export::encode<decltype(sb),true,true>(sb,c,f,bins,nullptr,nullptr,k,64,&lease,token)));
    assert(a==b);lease.release();assert((!neptun_export::encode<decltype(sb),true,true>(sb,c,f,bins,nullptr,nullptr,0,64,&lease,token)));
    // Actual parser and SavedTrace using target specialization. The oracle
    // maps each genuine bin with 64-bit exact arithmetic, independently.
    neptun_a05::SavedTrace saved;neptun_a05::CsvDecoder decoder(saved);assert(decoder.feed(a.data(),unsigned(a.size()))&&decoder.finish());
    neptun_module::Tile t{};assert(saved.grid.tile(0,t));uint8_t max[205];uint32_t keys[205]{};for(auto& v:max)v=255;
    for(unsigned k=t.first;k<t.end;++k){const auto hz=saved.grid.bin(t,k);const auto col=unsigned((hz-saved.grid.low())*205/(saved.grid.high()-saved.grid.low()));if(max[col]==255||bins[k]>max[col]){max[col]=bins[k];keys[col]=k;}}
    for(unsigned x=0;x<205;++x){assert(saved.level[x]==max[x]);if(max[x]!=255)assert(saved.key[x]==keys[x]);}
    c.start_khz=100000;c.stop_khz=130000;c.fft_shift=3;
    neptun_module::Grid g;assert(g.configure_praline(c.start_khz,c.stop_khz,20000000,2048,10000000));
    a.clear();b.clear();neptun_export::StreamCapture full,sliced;
    assert((full.begin<decltype(sa),true>(sa,g,c)));assert((sliced.begin<decltype(sb),true>(sb,g,c)));
    for(unsigned i=0;i<g.count();++i){
        assert((full.append<decltype(sa),true>(sa,i,bins,2048,i+1,i+1,99)));
        assert(lease.acquire(bins,2048,i+1,99,i));const auto tok=lease.token();
        do{assert((sliced.append<decltype(sb),true,true>(sb,i,bins,2048,i+1,i+1,99,64,&lease,tok)));}while(sliced.partial());
        lease.release();
    }
    assert(full.finish(sa)&&sliced.finish(sb)&&a==b);
    // Actual v7 parser output versus native full-tile source. The common
    // snapshot contains every genuine included bin, no synthetic rows.
    neptun_a05::SavedTrace csv_snapshot;neptun_a05::CsvDecoder import(csv_snapshot);
    std::string csv_rows,native_rows;
    for(size_t pos=0;pos<a.size();){
        const unsigned n=unsigned(a.size()-pos<144?a.size()-pos:144);
        uint8_t out[144];assert(import.feed(a.data()+pos,n,out,sizeof(out)));
        csv_rows.append(reinterpret_cast<const char*>(out),import.emitted());pos+=n;
    }
    assert(import.finish());
    neptun_export::CacheHeader header;header.set(c,unsigned(g.count()));
    neptun_config::Channel native_config;neptun_module::Grid native_grid;
    assert(header.valid_extent(neptun_export::CacheHeader::extent(unsigned(g.count()),g.fft())));
    assert(header.decode(native_config,native_grid)&&native_grid.same_geometry(csv_snapshot.grid));
    for(unsigned i=0;i<native_grid.count();++i){
        neptun_module::Tile tile;assert(native_grid.tile(i,tile));
        neptun_export::CacheTile record{i,i+1,99,neptun_export::CacheTile::hash(i,i+1,99,bins,2048)};
        assert(record.valid(i,bins,2048));
        auto damaged=record;damaged.digest^=1;assert(!damaged.valid(i,bins,2048));
        for(unsigned k=0;k<2048;k+=128){
            const unsigned first=k>tile.first?k:tile.first,end=k+128<tile.end?k+128:tile.end;
            if(first<end)native_rows.append(reinterpret_cast<const char*>(bins+first),end-first);
        }
    }
    assert(csv_rows==native_rows);
    neptun_a05::ArchiveRows layout;assert(layout.setup(native_grid)&&layout.total==native_rows.size());
    // Serialize fixed blocks with the existing checked writer format, then
    // discard both source streams to prove projection is snapshot-only.
    std::vector<neptun_a05::ArchiveBlock> blocks;
    for(unsigned pos=0;pos<layout.total;pos+=neptun_a05::archive_block_size){
        neptun_a05::ArchiveBlock block{};const unsigned n=layout.total-pos<128?layout.total-pos:128;
        std::memcpy(block.bins,native_rows.data()+pos,n);block.digest=block.hash(pos/128u);blocks.push_back(block);
    }
    a.clear();b.clear();csv_rows.clear();native_rows.clear();
    neptun_a05::SavedTrace replay;replay.config=native_config;replay.grid=native_grid;replay.rate=csv_snapshot.rate;
    replay.clear_levels();assert(replay.set_view(c.start_khz,c.stop_khz));
    unsigned pos=0;
    for(const auto& block:blocks){
        const unsigned n=layout.total-pos<128?layout.total-pos:128;
        assert(block.digest==block.hash(pos/128u));
        auto bad=block;bad.bins[0]^=1;assert(bad.digest!=bad.hash(pos/128u));
        assert(layout.project(replay,pos,block.bins,n));pos+=n;
    }
    assert(pos==layout.total);
    for(unsigned x=0;x<205;++x){assert(replay.level[x]==csv_snapshot.level[x]);if(replay.level[x]!=255)assert(replay.key[x]==csv_snapshot.key[x]);}
    uint8_t bad_level=81;assert(!layout.project(replay,0,&bad_level,1));
    assert(!layout.project(replay,layout.total,&bad_level,1));
    assert(!layout.project(replay,layout.total+1,&bad_level,0));
    // Target Grid vs independent generic geometry for exact clipped and interior tiles.
    for(unsigned fs:{1250000u,2500000u,5000000u,10000000u,20000000u})for(unsigned n:{256u,512u,1024u,2048u})for(unsigned w:{fs,fs/2,10000000u,15000000u})for(unsigned span:{1u,10u,625u,626u,20001u,7100000u}){
        oracle_module::Grid old;const bool aa=g.configure_praline(0,span,fs,n,w),bb=(w%1000u==0&&old.configure(0,int64_t(span)*1000,7100000000LL,fs,n,w));assert(aa==bb);if(!aa)continue;
        for(uint32_t i:{uint32_t(0),g.count()/2,g.count()-1}){neptun_module::Tile x;oracle_module::Tile y;assert(g.tile(i,x)&&old.tile(i,y));assert(x.center_hz==y.center_hz&&x.low_hz==y.low_hz&&x.high_hz==y.high_hz&&x.first==y.first&&x.end==y.end);}
    }
    // Compare production compact range to the unchanged legacy Hz search.
    for(unsigned fs:{1250000u,2500000u,5000000u,10000000u,20000000u})for(unsigned n:{256u,512u,1024u,2048u})for(unsigned w:{fs,fs/2,10000000u,15000000u})for(unsigned span:{1u,10u,625u,626u,20001u,7100000u}){
        if(!g.configure_praline(0,span,fs,n,w)||g.count()>710)continue;
        for(unsigned lo:{0u,span/2,span-1,span})for(unsigned hi:{span/2,span,7100000u}){
            unsigned a=123,b=456,x=a,y=b;
            assert(neptun_a05::raw_tile_range(g,int64_t(lo)*1000,int64_t(hi)*1000,a,b)==
                   neptun_a05::raw_tile_range_khz(g,lo,hi,x,y));
            assert(a==x&&b==y);
        }
        for(unsigned i:{0u,g.count()/2,g.count()-1}){
            neptun_module::Tile t;assert(g.tile(i,t));
            auto f=g.bin(t,t.first);
            for(unsigned k=t.first;k<t.end;++k,f+=g.step())assert(f==g.bin(t,k));
        }
    }
    // F18.8: same requested bins and exact half-open limits after
    // normalization. Existing legacy parser and public wire remain unchanged.
    for(unsigned fs:{1250000u,2500000u,5000000u,10000000u,20000000u})for(unsigned n:{256u,512u,1024u,2048u})for(unsigned lo:{0u,1u,123456u,7000000u})for(unsigned span:{1u,625u,626u,10001u,70001u,7000000u}){
        const unsigned hi=span>7100000u-lo?7100000u:lo+span;
        if(!g.configure_praline(lo,hi,fs,n,fs>10000000u?10000000u:fs)||g.count()>710)continue;
        neptun_a05::ArchiveRows rows;if(!rows.setup(g))continue;
        for(unsigned f:{0u,lo,lo+(hi-lo)/2,hi-1u,hi,7100000u})assert(rows.lower_uniform(g,f,fs/1000u)==rows.lower(g,int64_t(f)*2048000));
        for(unsigned i:{0u,g.count()/2,g.count()-1}){
            neptun_module::Tile tile;assert(g.tile(i,tile));
            for(auto edge:{tile.low_hz,tile.high_hz})if(edge>=0&&edge<=7100000000LL){
                const unsigned f=unsigned(edge/1000);
                assert(rows.lower_uniform(g,f,fs/1000u)==rows.lower(g,int64_t(f)*2048000));
                if(f<7100000u)assert(rows.lower_uniform(g,f+1u,fs/1000u)==rows.lower(g,int64_t(f+1u)*2048000));
            }
        }
    }
    std::cout<<"F187/F188 actual target CSV/lease/parser/geometry equivalence PASS\n";
}

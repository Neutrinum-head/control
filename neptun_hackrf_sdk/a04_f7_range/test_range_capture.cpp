// SPDX-License-Identifier: GPL-2.0-or-later
#include "range_capture.hpp"
#include <cassert>
#include <cstdio>
#include <vector>
using namespace neptun_range;
static Evidence evidence(const Plan& p,unsigned i,uint32_t seq){
    Tile t{};assert(tile(p,i,t));
    Evidence e{};e.index=i;e.programmed_center=t.center;
    e.qualified_low=t.center-p.width/2;e.qualified_high=t.center+p.width/2;
    e.rate=fs;e.first_seq=seq;e.last_seq=seq+fft_size(p)/128u-1u;
    e.tick=100+i;e.cfg=p.cfg;e.model_ok=true;e.tune_ok=true;e.complete=true;e.coverage_qualified=true;
    return e;
}
static void run_grid(const Request& r,unsigned shift){
    Channel cfg{};cfg.fft_shift=uint8_t(shift);
    Plan p{};assert(make_plan(r,cfg,p));assert(p.width<=r.usable_hz&&p.width%quantum==0);
    const size_t required=required_bins(p);assert(required&&required<=max_tiles*fft_size(p));
    std::vector<uint8_t> output(required,255),input(fft_size(p),0),expected;
    uint8_t reduced[display_points]{},mask[display_points]{},preview[display_points];
    for(auto& v:preview)v=0xff;
    int64_t preview_hz=-1,expected_hz=0;uint8_t preview_level=255;
    Snapshot snap;assert(snap.begin(p,output.data(),output.size()));
    assert(!snap.preview_into(preview,preview_hz,preview_level));
    int64_t prior=0,peak=0;uint8_t peak_level=0;uint32_t seq=19;
    const int64_t step=20000000000LL>>(8u+shift);
    for(unsigned i=0;i<p.tiles;++i){
        Tile t{};Selection s{};assert(tile(p,i,t)&&select(p,t,s));
        assert(t.center>=r.low&&t.center<r.high);
        if(!i){assert(t.low==r.low);}
        if(i+1==p.tiles){assert(t.high==r.high);}
        for(unsigned k=0;k<input.size();++k)input[k]=uint8_t((k+3u*i)%80u);
        for(unsigned k=s.first;k<s.end;++k){
            const int64_t hz=bin_millihz(p,t,k);
            assert(hz>=r.low*1000&&hz<r.high*1000);
            if(!expected.empty())assert(hz-prior==step);
            prior=hz;expected.push_back(input[k]);
            const unsigned pix=unsigned((hz-r.low*1000)*display_points/((r.high-r.low)*1000));
            assert(pix<display_points);
            if(!mask[pix]||input[k]>reduced[pix])reduced[pix]=input[k];
            mask[pix]=1;
            if(input[k]>peak_level){peak_level=input[k];peak=hz;expected_hz=nominal_hz(p,t,k);}
        }
        auto e=evidence(p,i,seq);assert(snap.accept(e,input.data(),input.size()));
        seq=e.last_seq+1u;
        assert(snap.preview_into(preview,preview_hz,preview_level));
        assert(preview_level==peak_level&&preview_hz==expected_hz);
        for(unsigned q=0;q<display_points;++q)assert(preview[q]==(mask[q]?reduced[q]:0xff));
        if(i+1<p.tiles)assert(!snap.ready()&&!snap.bins()&&!snap.display()&&!snap.record(0));
    }
    assert(snap.ready()&&snap.coverage_qualified()&&snap.bin_count()==required&&expected.size()==required&&output==expected);
    assert(snap.peak_level()==peak_level&&snap.peak_millihz()==peak);
    size_t off=0;
    for(unsigned i=0;i<p.tiles;++i){const auto* rec=snap.record(i);assert(rec&&rec->offset==off);off+=rec->count;}
    assert(off==required&&!snap.record(p.tiles));
    for(unsigned i=0;i<display_points;++i){assert(snap.display()[i]==reduced[i]);assert(snap.display_present()[i]==mask[i]);}
    assert(snap.restart()&&!snap.ready()&&!snap.bins()&&!snap.display()&&!snap.record(0));
    assert(!snap.restart());
    assert(!snap.preview_into(preview,preview_hz,preview_level));
    uint8_t prior_display[display_points];
    for(unsigned q=0;q<display_points;++q){prior_display[q]=preview[q];mask[q]=0;reduced[q]=0;}
    for(unsigned i=0;i<p.tiles;++i){
        for(auto& v:input)v=uint8_t(20+i);
        auto e=evidence(p,i,seq);assert(snap.accept(e,input.data(),input.size()));
        seq=e.last_seq+1u;
        Tile tile_data{};Selection sel{};assert(tile(p,i,tile_data)&&select(p,tile_data,sel));
        for(unsigned k=sel.first;k<sel.end;++k){
            const unsigned q=unsigned((bin_millihz(p,tile_data,k)-p.low*1000)*display_points/((p.high-p.low)*1000));
            if(!mask[q]||input[k]>reduced[q])reduced[q]=input[k];
            mask[q]=1;
        }
        assert(snap.preview_into(preview,preview_hz,preview_level));
        assert(preview_level==20+i);
        for(unsigned q=0;q<display_points;++q)assert(preview[q]==(mask[q]?reduced[q]:prior_display[q]));
        if(i+1<p.tiles)assert(!snap.ready()&&!snap.bins()&&!snap.record(0));
    }
    assert(snap.ready()&&snap.bins()==output.data()&&snap.bin_count()==required);
    assert(snap.peak_level()==20+p.tiles-1);
    for(unsigned i=0;i<p.tiles;++i){
        const auto* rec=snap.record(i);assert(rec);
        for(unsigned j=0;j<rec->count;++j)assert(output[rec->offset+j]==20+i);
    }
    assert(snap.restart());
    assert(!snap.accept(evidence(p,0,19),input.data(),input.size()));
    assert(snap.state()==State::Failed&&!snap.ready());
    assert(!snap.preview_into(preview,preview_hz,preview_level));
    snap.abort();assert(!snap.ready()&&!snap.bins()&&!snap.plan()&&!snap.bin_count());
}
int main(){
    for(unsigned sh=0;sh<4;++sh){
        run_grid({23000001,88123457,11000000},sh);
        run_grid({0,20000001,2500000},sh);
        run_grid({7070000123LL,7100000000LL,8000000},sh);
        run_grid({100000000,260000000,10000000},sh);
    }
    Channel cfg{};Plan p{};
    assert(!make_plan({0,20000000,10000000},cfg,p));
    assert(!make_plan({0,160000001,10000000},cfg,p));
    assert(!make_plan({0,30000000,1249999},cfg,p));
    assert(!make_plan({-1,30000000,10000000},cfg,p));
    assert(!make_plan({7080000000LL,7100000001LL,10000000},cfg,p));
    assert(make_plan({89000000,150000000,10000000},cfg,p));
    std::vector<uint8_t> data(required_bins(p)),input(fft_size(p),42);
    Snapshot snap;
    assert(!snap.begin(p,data.data(),data.size()-1));
    assert(!snap.begin(p,nullptr,data.size()));
    auto invalid=[&](Evidence e){
        assert(snap.begin(p,data.data(),data.size()));
        assert(!snap.accept(e,input.data(),input.size()));
        assert(snap.state()==State::Failed&&!snap.ready()&&!snap.bins()&&!snap.record(0));
    };
    auto e=evidence(p,0,5);
    auto x=e;x.coverage_qualified=false;invalid(x);
    x=e;x.qualified_low+=p.width;invalid(x);
    x=e;x.qualified_high=x.programmed_center+fs;invalid(x);
    x=e;x.complete=false;invalid(x);
    x=e;x.tune_ok=false;invalid(x);
    x=e;x.model_ok=false;invalid(x);
    x=e;++x.programmed_center;invalid(x);
    x=e;x.rate=10000000;invalid(x);
    x=e;x.cfg.lna=24;invalid(x);
    x=e;x.cfg.hann=1;invalid(x);
    x=e;x.cfg.average=2;invalid(x);
    x=e;x.first_seq=0;invalid(x);
    x=e;++x.last_seq;invalid(x);
    x=e;++x.index;invalid(x);
    assert(snap.begin(p,data.data(),data.size()));
    assert(!snap.accept(e,input.data(),input.size()-1));
    input[0]=81;invalid(e);input[0]=42;
    assert(snap.begin(p,data.data(),data.size()));assert(snap.accept(e,input.data(),input.size()));
    assert(!snap.accept(e,input.data(),input.size())&&!snap.ready());
    assert(snap.begin(p,data.data(),data.size()));assert(snap.accept(e,input.data(),input.size()));
    auto later=evidence(p,1,e.last_seq+2);assert(!snap.accept(later,input.data(),input.size())&&!snap.ready());
    assert(snap.begin(p,data.data(),data.size(),false));
    auto bad=evidence(p,0,100);bad.model_ok=false;
    assert(!snap.accept(bad,input.data(),input.size()));
    assert(snap.begin(p,data.data(),data.size(),false));
    uint32_t seq=100;
    for(unsigned i=0;i<p.tiles;++i){
        auto unqualified=evidence(p,i,seq);unqualified.coverage_qualified=false;unqualified.tune_ok=false;
        assert(snap.accept(unqualified,input.data(),input.size()));
        seq=unqualified.last_seq+1u;
    }
    assert(snap.ready()&&!snap.coverage_qualified()&&snap.bin_count()==data.size());
    assert(snap.peak_hz()>0);
    std::puts("F7 RANGE ALIGNED GRID / COVERAGE / FULL BIN SNAPSHOT HOST PASS");
}

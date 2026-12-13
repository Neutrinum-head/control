#include "f12_display_view.hpp"
#include <cassert>
#include <cstring>
#include <cstdio>
#include <initializer_list>
using namespace neptun::f12;
using namespace neptun::f12::display;
int main(){
    ScopeView v{};char line[columns+1];unsigned tests=0;
    assert(!v.update(nullptr));timing_line(nullptr,line);assert(line[0]=='-'&&line[10]=='-'&&line[20]=='-');++tests;
    for(unsigned n=1;n<=max_block;++n){
        Snapshot s{};s.context={1,4000000,0,100,10};s.count=n;s.bins=n<scope_bins?n:scope_bins;
        for(unsigned k=0;k<s.bins;++k){s.trace[k].lo=0;s.trace[k].hi=max_envelope;}
        assert(v.update(&s)&&v.bins==s.bins);for(unsigned k=0;k<v.bins;++k)assert(v.lo[k]==0&&v.hi[k]==31);
        assert(!v.update(&s));timing_line(&s,line);assert(line[0]=='-'&&line[10]=='-'&&line[20]=='-');
        s.trace[s.bins-1].hi=max_envelope+1;assert(v.update(&s)&&!v.bins);assert(!v.update(&s));
        ++tests;
    }
    Snapshot s{};s.context={1,4000000,0,100,10};s.count=64;s.bins=64;
    s.timing.widths=3;s.timing.width_sum=60;s.timing.periods=2;s.timing.period_sum=200;s.timing.period_min=s.timing.period_max=100;
    timing_line(&s,line);assert(!std::memcmp(line,"5.0 us",6)&&!std::memcmp(line+10,"25.0 us",7)&&!std::memcmp(line+20,"40.0 kHz",8));++tests;
    s.timing.period_max=200;timing_line(&s,line);assert(line[0]=='5'&&line[10]=='-'&&line[20]=='-');++tests;
    for(unsigned a=0;a<=max_envelope;++a){assert(ScopeView::pixel(a)<plot_height);if(a)assert(ScopeView::pixel(a)>=ScopeView::pixel(a-1));++tests;}
    for(uint64_t x: {0ull,1ull,999ull,1000ull,9999ull,99999ull,999999ull,1000000ull,1000000000ull,4000000000ull,1073741823750ull}){
        char f[11];std::memset(f,'X',sizeof f);cell(f+1,true,x,false);assert(f[0]=='X'&&f[10]=='X');cell(f+1,true,x,true);assert(f[0]=='X'&&f[10]=='X');++tests;
    }
    std::printf("F12_DISPLAY_VIEW_PASS cases=%u; synthetic snapshots only\n",tests);
}

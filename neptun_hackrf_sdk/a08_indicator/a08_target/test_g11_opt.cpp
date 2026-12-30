// SPDX-License-Identifier: GPL-2.0-or-later
// Build via check_g11_opt.py. Both sides execute the real present/paint bodies.
#include <array>
#include <cassert>
#include <cstdio>
#include <string_view>
#include <cstring>
#include "meter_render.hpp"
#define meter_render g11_reference
#include "reference.hpp"
#undef meter_render

namespace pv=neptun_indicator::presentation;
namespace geom {constexpr unsigned segments=60;}
namespace model::c {enum class Quality {Fresh,Invalid};}
namespace cr {
struct Record {
    pv::Row row{};
    model::c::Quality q{model::c::Quality::Fresh};
    model::c::Quality quality()const{return q;}
};
}
using MeterPeaks=uint32_t;
// Identical mock geometry, fixed font ID and unique colors from G03.
#include "geometry.inc"
struct Painter {
    std::array<unsigned,240*30> screen{};
    uint64_t fills{},strings{};
    void fill_rectangle(Rect r,Color c){
        assert(r.x>=0&&r.y>=0&&r.x+r.w<=240&&r.y+r.h<=30);
        for(int y=r.y;y<r.y+r.h;++y)
            for(int x=r.x;x<r.x+r.w;++x)screen[240*y+x]=c.rgb;
        ++fills;
    }
    void draw_string(Point p,Style s,std::string_view v){
        assert(p.x==186&&(p.y==4||p.y==17)&&v.size()==7);
        assert(s.font==font::fixed_5x8&&s.bg.rgb==0);
        // Symbolic opaque pixels retain glyph identity + color. This is
        // stricter than comparing bitmaps with visually identical glyphs.
        for(unsigned i=0;i<v.size();++i){
            assert(v[i]>=32&&v[i]<=126);
            const unsigned id=(unsigned(v[i])<<24)|s.fg.rgb;
            for(int y=0;y<8;++y)
                for(int x=0;x<5;++x)screen[(p.y+y)*240+p.x+i*5+x]=id;
        }
        ++strings;
    }
};
#include "methods.inc"

struct Pair {
    baseline::Meter a;
    candidate::Meter b;
    Parent parent{};
    Painter left,right;
    unsigned frames{};
    void step(cr::Record v,uint16_t rails=0,uint32_t peaks=0,uint8_t guard=0,
              bool invalidate=false,int width=240){
        a.root=b.root=&parent;
        parent.is_dirty=invalidate;
        a.area.w=b.area.w=width;
        a.present(v,rails,peaks,guard);
        b.present(v,rails,peaks,guard);
        assert(a.dirty==b.dirty);
        if(a.dirty||invalidate){
            if(invalidate){left.screen.fill(0xdeadbeef);right.screen.fill(0xdeadbeef);}
            a.paint(left);
            b.paint(right);
            a.dirty=b.dirty=false;
        }
        assert(a.paint_valid_==b.paint_valid_);
        assert(left.strings==right.strings);
        static_assert(sizeof(a.desired_)==12&&sizeof(b.desired_)==12);
        assert(!std::memcmp(&a.desired_,&b.desired_,12));
        assert(!std::memcmp(&a.painted_,&b.painted_,12));
        assert(left.screen==right.screen&&left.fills==right.fills);
        ++frames;
    }
};
static cr::Record valid(){
    cr::Record v;
    v.row.flags=pv::Fresh|pv::PrimaryBar|pv::SecondaryBar;
    v.row.primary_count=17;
    v.row.secondary_count=30;
    return v;
}
static uint32_t random_word(){
    static uint32_t s=20261225u;
    s^=s<<13;s^=s>>17;s^=s<<5;
    return s;
}
int main(){
    namespace ref=neptun_indicator::g11_reference;
    namespace opt=neptun_indicator::meter_render;
    for(int n=-32768;n<=32767;++n)for(unsigned j=0;j<2;++j)
    for(bool visible:{false,true})for(bool relative:{false,true})for(bool overload:{false,true}){
        ref::Frame original{};
        opt::Frame actual{};
        original.db[j]=actual.db[j]=int16_t(n);
        original.guard=actual.guard=relative?255:0;
        original.available=actual.available=visible;
        original.rails=actual.rails=overload?uint16_t(n):0;
        char expected[8],out[8];
        ref::text<true,true>(original,j,expected);
        opt::text<true,true>(actual,j,out);
        assert(!std::memcmp(expected,out,8));
    }
    std::puts("G11 full labels 1048576 exact");
    auto v=valid();
    Pair ramp;
    for(int n=-32768;n<=32767;++n){
        v.row.primary=int16_t(n);
        v.row.secondary=int16_t(-1-n);
        ramp.step(v);
    }
    assert(ramp.right.strings==ramp.left.strings);
    assert(ramp.a.queries==2*65535u);
    assert(ramp.b.queries==(EXPECT_OPT?65535u:2*65535u));
    std::printf("parent queries=%u/%u\n",ramp.a.queries,ramp.b.queries);
    std::printf("Db10 both directions frames=%u strings=%llu/%llu\n",ramp.frames,
        (unsigned long long)ramp.left.strings,(unsigned long long)ramp.right.strings);
    uint64_t before=0,after=0;
    for(int slot=0;slot<6;++slot){
        Pair p;
        for(int i=0;i<1000;++i){
            v.row.primary=int16_t(-500-10*slot+i%9-4);
            v.row.secondary=int16_t(-300-10*slot-i%9+4);
            p.step(v);
        }
        before+=p.left.strings;after+=p.right.strings;
        assert(p.left.strings==2000);
        assert(p.right.strings==2000);
    }
    std::printf("stable labels 6x1000 strings=%llu/%llu\n",
        (unsigned long long)before,(unsigned long long)after);
    Pair edge;
    for(unsigned i=0;i<18000;++i){
        v=valid();
        const auto n=random_word();
        v.row.primary=int16_t(n);
        v.row.secondary=int16_t(n>>16);
        if(i%3==0)v.row.primary=int16_t(-400+i%4);
        if(i%11==0)v.q=model::c::Quality::Invalid;
        if(i%13==0)v.row.flags=0;
        if(i%17==0)v.row.primary_count=61;
        if(i%23==0)v.row.secondary_count=61;
        const uint16_t rails=i%19==0?uint16_t(n|1):0;
        const uint8_t guard=i%7<3?255:uint8_t(i%61);
        edge.step(v,rails,random_word(),guard,i%97==0,i%211?240:239);
    }
    assert(edge.right.strings==edge.left.strings);
    std::printf("mixed frames=%u strings=%llu/%llu fills=%llu PASS\n",edge.frames,
        (unsigned long long)edge.left.strings,(unsigned long long)edge.right.strings,
        (unsigned long long)edge.right.fills);
}

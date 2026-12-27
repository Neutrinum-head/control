// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdint>
#include <cassert>
#include <cstring>
#include <iostream>
#include "channel_config.hpp"
#include "../neptun_core/frequency_range.hpp"
#include "calibration.hpp"
#include "spectrum_controls.hpp"
#include "settings_codec.hpp"
#include "setup_controls.hpp"
#include "../neptun_core/trace_tools.hpp"
#include "plot_columns.hpp"
struct Line {char data[40];unsigned len=0;void ch(char c){assert(len<sizeof data);data[len++]=c;}void str(const char* s){while(*s)ch(*s++);}void s64(int64_t v){const auto s=std::to_string(v);str(s.c_str());}};
int main(){
    using namespace neptun_a05;
    neptun_config::Channel c;Markers m;neptun_cal::Reference ref;
    c.start_khz=246000;c.stop_khz=296000;keep_markers_visible(c,m);
    assert(marker_column(246000000,296000000,246000000)==0);
    assert(marker_column(246000000,296000000,295999999)==204);
    assert(marker_column(246000000,296000000,296000000)==no_row);
    assert(marker_column(0,7100000000LL,7099999999LL)==204);
    neptun_module::Column cols[plot_width]{};neptun_module::Peak peak{};
    cols[4].valid=true;cols[4].generation=1;cols[4].frequency=204800000;
    assert(marker_sample(cols,4,204800001,160000000,peak)&&peak.column==4);
    assert(!marker_sample(cols,100,2048000000,160000000,peak));
    assert(marker_sample(cols,3,204800001,160000000,peak)&&peak.column==4);
    m.mode=3;m.level=-70;c.depth=40;keep_markers_visible(c,m);
    assert(m.level==-40&&visible_quick_field(9,m)==19);
    assert(adjust_quick(c,m,19,3)&&m.level==-37);
    assert(apply_quick_number(c,m,19,21000000)==NumberResult::Ok&&m.level==-21);
    assert(apply_quick_number(c,m,19,41000000)==NumberResult::Invalid);
    assert(quick_value(c,m,19)==21000000);
    assert(settings_rows(false)==6&&settings_row(false,4)==14&&settings_rows(true)==4&&settings_row(true,3)==14);
    for(unsigned shift=0;shift<4;++shift){c.fft_shift=shift;c.average=1;
        for(unsigned v=1;v<=8;v*=2){auto t=c;assert(edit_setup_value(t,ref,m,6,0,false,int64_t(v)*1000000)==(v<=(8u>>shift)));}
    }
    for(const auto hz:{0LL,1LL,-1234LL,1234567LL,-7100000000LL}){
        Line l;grouped_delta(l,hz);l.ch(0);
        const char* expected=hz==0?"0Hz":hz==1?"1Hz":hz==-1234?"-1k234Hz":hz==1234567?"1M234k567Hz":"-7G100M000k000Hz";
        assert(std::strcmp(l.data,expected)==0);
    }
    // Differential overlay compositor: old image plus dirty writes == new image.
    uint32_t seed=72;auto rnd=[&](){seed=seed*1664525u+1013904223u;return seed>>16;};
    for(unsigned n=0;n<30000;++n){
        const unsigned height=16+rnd()%193;
        ColumnRun a,b;a.reset();b.reset();if(rnd()%2){unsigned y=rnd()%height;a.add(y,y);}if(rnd()%2){unsigned y=rnd()%height;b.add(y,y);}
        const unsigned av=rnd()%3,bv=rnd()%3,ah=rnd()%2?rnd()%height:no_row,bh=rnd()%2?rnd()%height:no_row,at=rnd()%2?rnd()%height:no_row,bt=rnd()%2?rnd()%height:no_row;
        const auto d=dirty_rows(a,b,height,false,av,bv,ah,bh,at,bt);
        for(unsigned y=0;y<height;++y){
            const auto old=overlay_layer(a,y,av,ah,at),next=overlay_layer(b,y,bv,bh,bt);
            assert((d.contains(y)?next:old)==next);
        }
    }
    std::cout<<"F5F5_MEASUREMENT_CONTROLS_HOST_PASS\n";
}

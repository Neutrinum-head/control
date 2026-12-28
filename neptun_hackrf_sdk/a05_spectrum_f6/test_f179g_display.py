#!/usr/bin/env python3
"""F17.9g dedicated edge ruler UI tests. Compile actual plot with F17.9d stock adapters."""
from pathlib import Path
import subprocess, tempfile, sys
lane=Path(__file__).resolve().parent
scope={'__file__':str(lane/'test_f179d_ring.py')}
exec((lane/'test_f179d_ring.py').read_text().split("tail=r'''",1)[0],scope)
pre,plot=scope['pre'],scope['plot']
# Exact production CompactButton, adapter is just pinned stock Widget behavior.
negative='--negative-button' in sys.argv
button_class=scope['cut']('class CompactButton final:public Button {','class M4LabView;')
if negative:
    base=subprocess.check_output(['git','-C',str(lane),'show','0dd00cfccb514fafc1b7a20e06f418dd79515c36:neptun_hackrf_sdk/a05_spectrum_f6/main.cpp'],text=True)
    a=base.index('class CompactButton final:public Button {')
    b=base.index('class M4LabView;',a)
    button_class=base[a:b]
button=r"""
struct Button:Widget {
 explicit Button(Rect r,const char*,bool):Widget(r){}
 void set_text(const char*){}
 bool highlighted()const{return false;}
};
"""+button_class
tail=r'''
int main(){
 using namespace neptun_a05;
 SpectrumPlot w; Painter p;p.quick=false;
 neptun_config::Channel c;c.start_khz=7099000;c.stop_khz=7100000;c.step_khz=1000000;
 w.set_channel(c);w.paint(p);
 unsigned labels=0,units=0;
 for(const auto& item:p.lines){
    const auto y=item.first/240;
    if(y!=0&&y!=8&&y!=248&&y!=264)continue;
    const auto color=p.colors[item.first];
    if(item.second=="MHz"||item.second=="kHz"||item.second=="dBFS"||item.second=="dBm"){assert(color==pal::accent);++units;}
    else if(item.second=="START"||item.second=="CTR"||item.second=="END"||item.second=="STEP"||item.second=="SPAN"||item.second=="BASE"||item.second=="M1:"||item.second=="M2:"||item.second=="H1:"||item.second=="H2:"||item.second=="VGA:"||item.second=="LNA:"){assert(color==pal::accent);++labels;}
    else assert(color==pal::primary);
 }
 assert(labels==12&&units==8);
 // Four directions retain existing left/right order; up/down swaps paired cells.
 for(unsigned i=0;i<12;++i){
    w.quick_index_=i;
    assert(w.on_key(KeyEvent::Down));assert(w.quick_index_==(i+(i%6u<3u?3u:9u))%12u);
    assert(w.on_key(KeyEvent::Up));assert(w.quick_index_==i);
    assert(w.on_key(KeyEvent::Right));assert(w.quick_index_==(i+1u)%12u);
    assert(w.on_key(KeyEvent::Left));assert(w.quick_index_==i);
 }
 auto& lcd=portapack::display;
 CompactButton full{{133,278,50,26},"FULL"},view{{185,278,51,26},"VIEW"};
 for(unsigned i=0;i<20;++i){
    full.set_parent_rect({133,278,103,26});full.set_text("BACK");full.paint(p);
    for(int y=278;y<304;++y)for(int x=133;x<236;++x)assert(lcd.visual(x,y)==pal::panel);
    full.set_parent_rect({133,278,50,26});full.set_text("FULL");full.paint(p);view.paint(p);
    for(int y=278;y<304;++y)for(int x=133;x<236;++x)assert(lcd.visual(x,y)==(x==183||x==184?pal::bg:pal::panel));
 }
 w.release_band();w.ensure_history();
 unsigned ticks=UINT32_MAX-100u;
 const unsigned lut[]={0x000000,0x081838,0x103070,0x1248A0,0x0068D0,0x0097D8,0x00BEB5,0x00AA62,0x16CD37,0x75DD00,0xC7E000,0xFFF000,0xFFB800,0xFF7300,0xFF3000,0xF00020};
 auto fill=[&](unsigned gen){for(unsigned x=0;x<205;++x)w.render_.columns[x]={x,gen,uint8_t((gen*7u+x*3u)%81u),true};};
 auto expected=[&](unsigned gen,unsigned col){return Color::RGB(lut[1u+((gen*7u+col*3u)%81u)*14u/80u]);};
 for(unsigned i=0;i<32;++i){ticks+=50u+i*3u;fill(i+1u);assert(w.waterfall_.push(w.render_.columns,i+1u,ticks,w.render_.display.history.pending_ticks));}
 // Overflow discards the oldest timestamp with the row, not merely its pixels.
 for(unsigned i=32;i<40;++i){ticks+=50u+i*3u;fill(i+1u);assert(w.waterfall_.push(w.render_.columns,i+1u,ticks,w.render_.display.history.pending_ticks));}
 unsigned oldest_ticks=ticks;
 for(unsigned i=39;i>8;--i)oldest_ticks-=50u+i*3u;
 assert(w.waterfall_.ticks(w.render_.display.history.pending_ticks)==oldest_ticks);
 p.fill_rectangle(Rect{5,60,234,184},pal::bg);w.paint_waterfall(p,5,60,184,true,25,75);
 assert(w.time_count_==32&&w.write_y_==62&&w.render_.display.history.ticks[0]==oldest_ticks&&w.render_.display.history.ticks[31]==ticks&&w.time_step_>0);
 unsigned red=0;
 for(unsigned y=60;y<244;++y)red+=lcd.visual(235,y)==pal::danger;
 assert(red>0);
 const unsigned m1=5+screen_begin(25),m2=5+screen_begin(75);
 auto square=[&](unsigned col,unsigned y,Color color){unsigned pos=screen_begin(col);pos=pos<2?0:pos>228?226:pos-2;for(unsigned yy=y;yy<y+4;++yy)for(unsigned x=5+pos;x<9+pos;++x)assert(lcd.visual(x,yy)==color);};
 for(unsigned y:{56u,244u}){square(25,y,pal::success);square(75,y,pal::danger);
   for(unsigned tick:{0u,46u,92u,138u,184u,229u})for(unsigned yy=y;yy<y+3;++yy)assert(lcd.visual(5+tick,yy)==pal::primary);}
 for(unsigned y=60;y<244;++y)for(unsigned x=5;x<235;++x){
    unsigned row=(y-60)/2;
    assert(lcd.visual(x,y)==(row<32?expected(row+9,data_column(x-5)):pal::bg));
 }
 for(unsigned y=60;y<244;++y)for(unsigned x=236;x<239;++x)assert(lcd.visual(x,y)==lcd.visual(235,y));
 w.last_m1_=25;w.last_m2_=75;
 unsigned gen_at[92]{};for(unsigned i=0;i<32;++i)gen_at[i]=9u+i;
 for(unsigned f=40;f<220;++f){
    ticks+=50u+f%17u;fill(f+1u);assert(w.waterfall_.push(w.render_.columns,f+1u,ticks,w.render_.display.history.pending_ticks));
    w.paint_waterfall(p,5,60,184,false,25,75);
    assert(w.render_.display.history.ticks[w.write_y_/2]==ticks);gen_at[w.write_y_/2]=f+1u;
    assert(w.time_count_==(f+1u<100u?f-7u:92u));
    if(w.time_count_==92u){const unsigned o=(w.write_y_/2+1u)%92u;assert(!(lcd.visual(235,60+2*o)==pal::danger));}

 }
 // Clock crosses uint32 wrap above; elapsed row age stays bounded and measured.
 const unsigned newest=w.write_y_/2,oldest=(newest+1)%92u;
 assert(w.render_.display.history.ticks[newest]-w.render_.display.history.ticks[oldest]<600000u&&w.time_step_>0);
 const auto old_pixels=lcd.pixels;
 auto image_unchanged=[&](){for(unsigned y=60;y<244;++y)for(unsigned x=5;x<235;++x)assert(old_pixels[y*240+x]==lcd.pixels[y*240+x]);};
 w.paint_waterfall(p,5,60,184,false,25,120);image_unchanged();
 for(unsigned y:{56u,244u}){square(25,y,pal::success);square(120,y,pal::danger);assert(lcd.visual(m2,y)==pal::bg);}
 w.last_m2_=120;
 w.paint_waterfall(p,5,60,184,false,120,120);image_unchanged();
 unsigned left=5+screen_begin(120)-2;
 for(unsigned y:{56u,244u})for(unsigned x=left;x<left+4;++x){for(unsigned yy=y;yy<y+2;++yy)assert(lcd.visual(x,yy)==pal::success);for(unsigned yy=y+2;yy<y+4;++yy)assert(lcd.visual(x,yy)==pal::danger);}
 w.last_m1_=120;
 // Edge-clamped squares retain exact first and last frequency pixels.
 w.paint_waterfall(p,5,60,184,false,0,204);image_unchanged();
 for(unsigned y:{56u,244u}){square(0,y,pal::success);square(204,y,pal::danger);}
 w.last_m1_=0;w.last_m2_=204;
 w.paint_waterfall(p,5,60,184,false,255,255);image_unchanged();
 for(unsigned y:{56u,244u}){for(unsigned tick:{0u,46u,92u,138u,184u,229u})for(unsigned yy=y;yy<y+3;++yy)assert(lcd.visual(5+tick,yy)==pal::primary);}
 w.last_m1_=w.last_m2_=255;
 // Unbounded gap suppresses the scale instead of fabricating timing.
 ticks+=700000u;assert(w.waterfall_.push(w.render_.columns,221u,ticks,w.render_.display.history.pending_ticks));
 w.paint_waterfall(p,5,60,184,false,25,120);assert(w.time_step_==0);
 w.draw_scale({p,5,0,true},1000u,80u,0u);
 bool unknown=false;for(const auto& item:p.lines)if(item.second.find("--s/div")!=std::string::npos)unknown=true;assert(unknown);
 w.release_band();assert(!w.time_count_&&!w.time_step_);
 // Entry-point transition checks: timestamps are only supplied in full-waterfall mode.
 SpectrumPlot blank;blank.next_view();neptun_a05::Markers no_marks{};no_marks.mode=0;blank.set_markers(no_marks);blank.paint(p);
 for(unsigned y=60;y<244;++y)for(unsigned x=5;x<235;++x)assert(lcd.visual(x,y)==pal::bg);
 // No stale frame line and no fabricated waterfall pixels before first capture.
 for(unsigned y:{56u,244u})for(unsigned tick:{0u,46u,92u,138u,184u,229u})assert(lcd.visual(5+tick,y)==pal::primary);
 blank.quick_index_=6;blank.focus();blank.paint(p);for(unsigned tick:{0u,46u,92u,138u,184u,229u})assert(lcd.visual(5+tick,244)==pal::primary);
 SpectrumPlot modes;assert(!modes.history_active_);modes.next_view();assert(modes.waterfall_.mode()==1);
 // The production entry point starts the history lifetime before queuing any timestamp.
 neptun_config::Channel cc;cc.start_khz=95000;cc.stop_khz=105000;cc.step_khz=1000;
 neptun_khz::Grid grid{};assert(neptun_khz::csv_grid(grid,cc,neptun_config::sample_rate(cc),false));
 modes.set_channel(cc);assert(modes.configure_trace(grid));uint8_t bins[256]{};
 for(unsigned i=0;i<grid.count;++i)assert(modes.trace().accept(i,bins,256));
 assert(modes.trace().complete()&&!modes.history_active_);
 modes.data_ready();modes.waterfall_frame();assert(modes.history_active_&&modes.waterfall_.line());
 const auto first_tick=modes.waterfall_.ticks(modes.render_.display.history.pending_ticks);
 assert(first_tick==now);
 // Directly prove reset/discard and storage mode ownership on each real entry route.
 modes.release_band();
 for(unsigned i=0;i<32;++i)assert(modes.waterfall_.push(w.render_.columns,i+101,100+i,modes.render_.display.history.pending_ticks));
 modes.next_view();assert(modes.waterfall_.mode()==2&&!modes.waterfall_.line()&&!modes.time_count_);
 modes.paint(p);assert(!modes.history_active_);for(unsigned y:{118u,244u})assert(lcd.visual(5,y)==pal::primary);
 for(unsigned i=0;i<32;++i)assert(modes.waterfall_.push(w.render_.columns,i+1,100+i));
 modes.next_view();assert(modes.waterfall_.mode()==0&&!modes.waterfall_.line());
 modes.next_view();assert(modes.waterfall_.mode()==1);
 modes.ensure_history();assert(modes.history_active_);
 assert(modes.waterfall_.push(w.render_.columns,33,777,modes.render_.display.history.pending_ticks));
 modes.archive_flag(2,true);assert(!modes.waterfall_.line()&&!modes.time_count_);
 modes.paint(p);assert(!modes.history_active_);modes.archive_flag(2,false);
 modes.ensure_history();assert(modes.waterfall_.push(w.render_.columns,34,888,modes.render_.display.history.pending_ticks));
 modes.on_hide();assert(!modes.waterfall_.line()&&!modes.time_count_);
 static_assert(sizeof(SpectrumPlot::HistoryRows)<=sizeof(SpectrumPlot::GraphRuns));
 assert(sizeof(SpectrumPlot::HistoryRows)==(92+32)*sizeof(uint32_t));
 // Prove only the marked pixels changed; all 92 physical rows persisted.
 printf("RAM history=%zu graph=%zu plot=%zu\n",sizeof(SpectrumPlot::HistoryRows),sizeof(SpectrumPlot::GraphRuns),sizeof(SpectrumPlot));
 printf("PASS 12 field rows and 8 color-coded suffixes; 48 four-way paths; 20 BACK to FULL/VIEW pixel redraws; 32 queued timestamps + overflow, 180 physical writes with wrap, measured gap and exact four-pixel rulers, ruler square move/overlap/off/edges, all interior pixels unchanged\n");
}
'''
with tempfile.TemporaryDirectory() as td:
    p=Path(td)/'display.cpp'
    p.write_text(pre+'\n#define private public\n'+plot+'\n#undef private\n'+button+tail)
    for flags in [['-O2'],['-O1','-g','-fsanitize=undefined','-fno-sanitize-recover=all']]:
        for variant in [[],['-DNEPTUN_F10F_GRAPH_CONTEXT']]:
            out=Path(td)/'display'
            subprocess.run(['g++','-std=c++17','-I'+str(lane),'-I'+str(lane.parent/'p07a'),'-I'+str(lane.parent/'a04_f3'),'-I'+str(lane.parent/'a04_f7_target'),'-I'+str(lane.parent/'a04_f7'),*flags,*variant,str(p),'-o',str(out)],check=True)
            if negative:
                r=subprocess.run([str(out)],capture_output=True,text=True)
                assert r.returncode and "x==183||x==184?pal::bg:pal::panel" in r.stderr,r.stderr
                print("PASS negative control: original C2 CompactButton leaves old BACK pixels in the 2-pixel gutter")
                sys.exit(0)
            subprocess.run([str(out)],check=True)

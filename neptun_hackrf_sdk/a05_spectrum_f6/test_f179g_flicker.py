"""Actual quick edit, apply and painter; hardware lifecycle stubbed, not RF test."""
from pathlib import Path
import subprocess,tempfile,sys
lane=Path(__file__).resolve().parent
scope={'__file__':str(lane/'test_f179d_ring.py')}
prefix=(lane/'test_f179d_ring.py').read_text().split("tail=r'''",1)[0]
if '--negative' in sys.argv:
    prefix=prefix.replace("(lane/'main.cpp').read_text()", "subprocess.check_output(['git','show','799e752f24a394fe74e11e841eb06cc1a0e62302:neptun_hackrf_sdk/a05_spectrum_f6/main.cpp'],cwd=lane,text=True)")
exec(prefix,scope)
pre=scope['pre'].replace('bool quick=true;','unsigned full_clears=0;bool quick=true;').replace('void fill_rectangle(Rect r,Color c){','void fill_rectangle(Rect r,Color c){if(r.w==236&&r.h==276)++full_clears;')
methods=scope['cut']('F10E_UI_ATTR void M4LabView::quick_apply','void M4LabView::sample()')
owner=r'''
enum class LabState { Cold, Live, Error, Stopped };
struct M4LabView {
 SpectrumPlot plot{};
 neptun_config::Channel channel_{},captured_config_{};
 neptun_a05::Markers markers_{};
 neptun_cal::Reference reference_{};
 neptun_a05::SavedTrace saved_trace_{};
 bool captured_valid_=true,archive_ready_=false,archive_parser_ready_=false,live_running_=false,hold_=false,record_open_=false;
 LabState state_=LabState::Stopped;
 unsigned stopped=0,started=0,settings=0;
 void quick_apply(const neptun_config::Channel&,const neptun_a05::Markers&,bool);
 bool quick_edit(unsigned,int,unsigned,bool,bool);
 void invalidate_measurement(const neptun_config::Channel& c){captured_valid_=false;plot.set_channel(c);plot.message(2,{});}
 void set_note(const char* s){plot.message(1,s);}
 void project_reference(const neptun_config::Channel&,const neptun_a05::Markers&,bool){assert(false);}
 void project_hold(const neptun_config::Channel&,const neptun_a05::Markers&){assert(false);}
 void mark_settings_dirty(){++settings;}
 void refresh_reference(){}
 const neptun_config::Channel* view_bounds()const{return nullptr;}
 void disable_live_radio(){live_running_=false;++stopped;plot.trace().freeze();}
 void measure_live(bool){++started;live_running_=true;plot.clear();neptun_khz::Grid g{};assert(neptun_khz::csv_grid(g,channel_,neptun_config::sample_rate(channel_),false));assert(plot.configure_trace(g));plot.wait_for_data();}
};
'''
tail=r'''
void frame(SpectrumPlot& w,const neptun_config::Channel& c){
 neptun_khz::Grid g{};assert(neptun_khz::csv_grid(g,c,neptun_config::sample_rate(c),false));assert(w.configure_trace(g));
 uint8_t bins[256];for(unsigned i=0;i<256;++i)bins[i]=i==128?77:41;
 for(unsigned i=0;i<g.count;++i)assert(w.trace().accept(i,bins,256));
 assert(w.trace().complete());w.data_ready();w.waterfall_frame();
}
void edit(M4LabView& o,unsigned ordinal,int delta){
 o.plot.quick_index_=ordinal;assert(o.plot.on_encoder(delta));
 int d=o.plot.take_delta();assert(d==delta);
 assert(o.quick_edit(o.plot.quick_id(),d,255,false,o.live_running_));
}
int main(){
 for(unsigned mode=0;mode<3;++mode)for(bool live:{false,true}){
  M4LabView o;Painter p;p.quick=false;auto& w=o.plot;auto& lcd=portapack::display;
  o.channel_.start_khz=100000;o.channel_.stop_khz=101000;o.channel_.step_khz=10;o.channel_.depth=80;o.live_running_=live;
  w.set_channel(o.channel_);w.focus();for(unsigned i=0;i<mode;++i)w.next_view();
  w.paint(p);frame(w,o.channel_);w.paint(p);
  const int top=mode==1?60:122,h=mode==1?184:122;
  auto prior=lcd.pixels;
  unsigned full=p.full_clears;
  w.wait_for_data();edit(o,5,-1);w.paint(p);
  assert(p.full_clears==full&&w.display_depth()==79&&!w.waiting_&&o.started==0&&o.stopped==0);
  if(mode)for(int y=top;y<top+h;++y)for(int x=5;x<235;++x)assert(lcd.visual(x,y)==prior[y*240+x]);
  for(unsigned ordinal:{0u,3u,1u}){
    frame(w,o.channel_);w.paint(p);prior=lcd.pixels;auto old=o.channel_;
    edit(o,ordinal,1);assert(o.channel_.start_khz!=old.start_khz||o.channel_.stop_khz!=old.stop_khz);
    w.paint(p);assert(p.full_clears==full&&!w.waiting_);
    assert(w.render_.quick_cache[ordinal]==neptun_a05::quick_value(o.channel_,o.markers_,w.quick_id()));
    if(mode)for(int y=top;y<top+h;++y)for(int x=5;x<235;++x)assert(lcd.visual(x,y)==pal::bg);
    // Check next ordinary paint does not erase layout; compare graph raster to full repaint only in graph mode.
    w.paint(p);assert(p.full_clears==full);
    if(!mode){auto incremental=lcd.pixels;w.invalidate();w.paint(p);for(int y=58;y<242;++y)for(int x=5;x<235;++x)assert(lcd.visual(x,y)==incremental[y*240+x]);full=p.full_clears;}
  }
  w.next_view();w.paint(p);assert(p.full_clears==full+1);
  // Stock Painter clears dirty parent before forcing its child paint.
  Widget parent;parent.d=true;w.owner=&parent;lcd.pixels.fill(pal::bg);w.paint(p);
  if(w.waterfall_.mode()) {const int top=w.waterfall_.mode()==1?60:122,h=w.waterfall_.mode()==1?184:122;
   for(int y=top;y<top+h;++y)for(int x=5;x<239;++x)assert(lcd.visual(x,y)==pal::bg);}

 }
 // Compare BASE rescaling of saved reference and live spectrum to a fresh full redraw.
 M4LabView o;Painter p;p.quick=false;auto& w=o.plot;auto& lcd=portapack::display;
 o.channel_.start_khz=100000;o.channel_.stop_khz=101000;o.channel_.depth=80;
 w.set_channel(o.channel_);frame(w,o.channel_);neptun_khz::Grid g{};const auto rate=neptun_config::sample_rate(o.channel_);
 assert(neptun_khz::csv_grid(g,o.channel_,rate,false));neptun_a05::SavedTrace saved{};assert(saved.configure(g,o.channel_.start_khz,o.channel_.stop_khz));saved.config=o.channel_;saved.rate=rate;saved.valid=true;uint8_t v[256];for(auto& x:v)x=45;assert(saved.project_tile(0,v,256));w.reference_trace(&saved,3,true);w.paint(p);unsigned full=p.full_clears;
 edit(o,5,-1);w.paint(p);assert(p.full_clears==full);auto incremental=lcd.pixels;w.invalidate();w.paint(p);
 for(int y=58;y<242;++y)for(int x=5;x<235;++x)assert(lcd.visual(x,y)==incremental[y*240+x]);
 puts("PASS actual encoder quick_edit/apply: 3 modes, live/stopped, geometry resets only raster, BASE preserves history, reference parity and real view transition");
}
'''
with tempfile.TemporaryDirectory() as td:
 p=Path(td)/'flicker.cpp';p.write_text(pre+'\n#define private public\n'+scope['plot']+'\n#undef private\n'+owner+methods+tail)
 for flags in [['-O2'],['-O1','-g','-fsanitize=undefined','-fno-sanitize-recover=all']]:
  for variant in [[],['-DNEPTUN_F10F_GRAPH_CONTEXT']]:
   out=Path(td)/'flicker'
   subprocess.run(['g++','-std=c++17',*['-I'+str(lane.parent/d) for d in ['a05_spectrum_f6','p07a','a04_f3','a04_f7_target','a04_f7']],*flags,*variant,str(p),'-o',str(out)],check=True)
   result=subprocess.run([str(out)],capture_output=True,text=True)
   if '--negative' in sys.argv:
    assert result.returncode!=0 and 'p.full_clears==full' in result.stderr,result.stderr
    print('PASS original G full-screen fill detected')
   else:
    print(result.stdout,result.stderr,flush=True);result.check_returncode()

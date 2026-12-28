"""Verify ABOUT through the actual SET painter, without changing navigation or state."""
from pathlib import Path
import subprocess,tempfile
lane=Path(__file__).resolve().parent
base=subprocess.check_output(['git','-C',str(lane),'show','799e752f24a394fe74e11e841eb06cc1a0e62302:neptun_hackrf_sdk/a05_spectrum_f6/main.cpp'],text=True)
m=(lane/'main.cpp').read_text()
lines='    draw_literal(p,Point{x,y+176},label,"ABOUT: Vitalii Holovchenko");\n    draw_literal(p,Point{x,y+192},value,"Ukraine / head_sl@yahoo.com");\n'
# Exact independently audited flicker fix is allowed; all other production bytes must match G.
for after,before in [('    F10E_UI_ATTR void set_depth(unsigned value){if(value!=display_depth_){display_depth_=value;spectrum_dirty_=reference_dirty_=true;waiting_=false;set_dirty();}}\n', '    F10E_UI_ATTR void set_depth(unsigned value){if(value!=display_depth_){display_depth_=value;spectrum_dirty_=true;invalidate();}}\n'), ('    __attribute__((noipa)) void wait_for_data(){waiting_=render_valid_&&!geometry_changed_;set_dirty();}\n', '    __attribute__((noipa)) void wait_for_data(){waiting_=render_valid_;set_dirty();}\n'), ('        if(c.start_khz!=channel_.start_khz||c.stop_khz!=channel_.stop_khz){const bool valid=render_valid_;release_band();render_valid_=geometry_changed_=valid;waterfall_.clear();}\n', '        if(c.start_khz!=channel_.start_khz||c.stop_khz!=channel_.stop_khz){release_band();waterfall_.clear();}\n'), ('            write_y_=h-W::row_height;if(!full)fill_rect(p,x,top,234,h,pal::bg);full=true;\n', '            write_y_=h-W::row_height;full=true;fill_rect(p,x+230,top,4,h,pal::bg);\n'), ('        last_top_=top;last_x_=x;last_h_=h;render_valid_=true;geometry_changed_=false;\n', '        last_top_=top;last_x_=x;last_h_=h;render_valid_=true;\n'), ('    int last_top_{0},last_x_{0},last_h_{0};bool render_valid_{false},waiting_{false},geometry_changed_{false};\n', '    int last_top_{0},last_x_{0},last_h_{0};bool render_valid_{false},waiting_{false};\n')]:
    assert m.count(after)==1
    m=m.replace(after,before)
assert m.count(lines)==1 and m.replace(lines,'')==base
scope={'__file__':str(lane/'test_f179d_ring.py')}
exec((lane/'test_f179d_ring.py').read_text().split("tail=r'''",1)[0],scope)
tail=r'''
int main(){
 M4LabView owner; Painter p;p.quick=false;auto& sg=owner.setup_grid;sg.focus();sg.reset();
 for(unsigned i=0;i<11;++i){
  sg.paint(p);
  assert(p.lines.at(176*240+4)=="ABOUT: Vitalii Holovchenko");
  assert(p.lines.at(192*240+4)=="Ukraine / head_sl@yahoo.com");
  assert(sg.on_key(KeyEvent::Right));
 }
 assert(owner.setup_cursor_.index==0);
 for(int y=176;y<208;++y)for(int x=4;x<236;++x){
  assert(!sg.on_touch({TouchEvent::Type::Start,{x,y}}));
  assert(!sg.on_touch({TouchEvent::Type::End,{x,y}}));
  assert(owner.setup_cursor_.index==0&&!owner.setup_select_);
 }
 puts("PASS exact two ABOUT lines, all 11 settings remain accessible; 7424 ABOUT touch points non-interactive");
}
'''
with tempfile.TemporaryDirectory() as td:
 p=Path(td)/'about.cpp'
 p.write_text(scope['pre']+'\n#define private public\n'+scope['plot']+'\n#undef private\n'+scope['setup_class']+scope['setup_owner']+scope['setup_methods']+tail)
 for flags in [['-O2'],['-O1','-g','-fsanitize=undefined','-fno-sanitize-recover=all']]:
  out=Path(td)/'about'
  subprocess.run(['g++','-std=c++17',*['-I'+str(lane.parent/d) for d in ['a05_spectrum_f6','p07a','a04_f3','a04_f7_target','a04_f7']],*flags,str(p),'-o',str(out)],check=True)
  subprocess.run([str(out)],check=True)

#!/usr/bin/env python3
"""Independent F17.9e display/CSV HOST + UBSan audit; no production edits.
Usage: python3 F179E_INDEPENDENT_UI_AUDIT.py /path/to/repo
Compiles the actual candidate SpectrumPlot and actual navigation/storage
methods against the existing qualified F17.9d adapters, but with new criteria.
These tests are not ARM, target hardware, RF, formal CI or loader qualification.
"""
from pathlib import Path
import tempfile, subprocess, sys
repo=Path(sys.argv[1]).resolve();lane=repo/'neptun_hackrf_sdk/a05_spectrum_f6'
scope={};prefix=(lane/'test_f179d_ring.py').read_text().split("tail=r'''",1)[0].replace('lane=Path(__file__).resolve().parent',f'lane=Path({str(lane)!r})');exec(prefix,scope);pre=scope['pre'];plot=scope['plot']
speed=scope['cut']('F10E_UI_ATTR void M4LabView::show_speed()', 'F10E_UI_ATTR void M4LabView::show_frame').replace('M4LabView::show_speed','SpeedOwner::show_speed')
speed='struct SpeedOwner { neptun_config::Channel channel_{}; struct Clock { uint32_t n; uint32_t complete(unsigned){return n;} } speed_{}; SpectrumPlot plot; void show_speed(); };\n'+speed
tail=r'''
std::string row(const Painter& p,int y){ std::string s(48,' ');for(const auto& l:p.lines)if(l.first/240==y){auto x=l.first%240;for(size_t k=0;k<l.second.size()&&size_t(x/5)+k<s.size();++k)s[x/5+k]=l.second[k];}return s;}
int main(){
 using namespace neptun_a05;
 // Exact step domain is unchanged: 1,10,100,...,1000000 kHz.
 const char* step_text[]={"1.00kHz","0.01MHz","0.10MHz","1.00MHz","10.00MHz","100.00MHz","1000.00MHz"};
 neptun_config::Channel step_c;step_c.step_khz=1;for(unsigned i=0,k=1;i<7;++i,k*=10){char out[11];const unsigned n=display_frequency(step_c.step_khz*10u,out,true);assert(step_c.step_khz==k&&neptun_config::valid_step(k)&&std::string(out,n)==step_text[i]);neptun_config::edit_controls(step_c,9,1);}
 assert(step_c.step_khz==1);neptun_config::edit_controls(step_c,9,-1);assert(step_c.step_khz==1000000);
 for(const auto& item:std::map<unsigned,std::string>{{0,"0.00kHz"},{1,"0.10kHz"},{9999,"999.90kHz"},{10000,"1.00MHz"},{9999949,"999.99MHz"},{9999950,"1000.00MHz"},{70999990,"7100.00MHz"},{71000000,"7100.00MHz"}}){char out[11];const auto n=display_frequency(item.first,out);assert(n<=10&&std::string(out,n)==item.second);}
 printf("PASS seven exact steps, wrap, eight boundary display values\n");
 SpectrumPlot w; Painter p;p.quick=false;neptun_config::Channel c;c.start_khz=100000;c.stop_khz=101000;w.set_channel(c);neptun_a05::Markers m{};m.mode=0;w.set_markers(m);w.paint(p);
 // Differential oracle: original formatter is retained in headers, not used by new display path.
 for(int i=-120;i<=121;++i){w.manual_cal.offset=int8_t(i==121?127:i);for(unsigned level=0;level<=80;++level){
   char ref[8]{' ',' ',' ',' ','d','B','F','S'};neptun_measure::level(ref,level);w.manual_cal.peak_label(ref,level);
   char guarded[10];std::memset(guarded,0xa5,sizeof guarded);char* end=w.append_level(guarded+1,level);
   assert(end==guarded+9&&std::memcmp(guarded+1,ref,8)==0&&uint8_t(guarded[0])==0xa5&&uint8_t(guarded[9])==0xa5);
 }}
 w.manual_cal.offset=127;
 for(int n=-200;n<=200;++n){char guarded[8];std::memset(guarded,0xa5,sizeof guarded);char* end=w.append_integer(guarded+1,n);assert(end>=guarded+2&&end<=guarded+5&&std::string(guarded+1,end)==std::to_string(n)&&uint8_t(guarded[0])==0xa5&&uint8_t(guarded[7])==0xa5);}
 for(int n=-80;n<=80;++n){char guarded[8];std::memset(guarded,0xa5,sizeof guarded);char* end=w.append_db_delta(guarded+1,n);assert(end>=guarded+4&&end<=guarded+6&&std::string(guarded+1,end)==std::to_string(n)+"dB"&&uint8_t(guarded[0])==0xa5&&uint8_t(guarded[7])==0xa5);}
 { SpectrumPlot mx;Painter mp;mp.quick=false;neptun_config::Channel max;max.start_khz=0;max.stop_khz=7100000;mx.set_channel(max);
   for(bool negative:{false,true}){neptun_a05::Markers mm(negative?7099999u:0u,negative?0u:7099999u,negative?0:-80,negative?-80:0,30);mx.set_markers(mm);mx.paint(mp);
     const auto rowM=row(mp,32),rowH=row(mp,40);assert(rowM.find(negative?"Delta M1-M2=-7100.00MHz --dB *":"Delta M1-M2=7100.00MHz --dB *")!=std::string::npos);assert(rowH.find(negative?"Delta H1-H2=-80dB":"Delta H1-H2=80dB")!=std::string::npos);
     char guarded[48];std::memset(guarded,0xa5,sizeof guarded);char* end=mx.cursor_delta(guarded+1);end=mx.append_db_delta(end,negative?-79:79);*end++=' ';*end++='R';assert(end<=guarded+47&&uint8_t(guarded[0])==0xa5&&uint8_t(guarded[47])==0xa5&&std::string(guarded+1,end).find(negative?"-7100.00MHz -79dB R":"7100.00MHz 79dB R")!=std::string::npos);
   }
   max.start_khz=7099000;max.stop_khz=7100000;mx.set_channel(max);neptun_khz::Grid mg{};const auto rate=neptun_config::sample_rate(max);assert(neptun_khz::csv_grid(mg,max,rate,false));neptun_a05::SavedTrace saved{};assert(saved.configure(mg,max.start_khz,max.stop_khz));saved.config=max;saved.rate=rate;saved.valid=true;uint8_t values[256];for(unsigned i=0;i<256;++i)values[i]=i==128?77:15;assert(saved.project_tile(0,values,256));mx.reference_trace(&saved,3,true);mx.manual_cal.offset=-120;neptun_a05::Markers mm(7099500,7099700,-80,0,1);mx.set_markers(mm);mx.paint(mp);assert(row(mp,24).find("AUTO PEAK 7099.")!=std::string::npos&&row(mp,24).find("dBm~ R")!=std::string::npos);
 }
 printf("PASS 19602 raw/corrected eight-byte level outputs, 401 scalar + 161 delta outputs, max rows and R/* provenance\n");

 constexpr unsigned fields[]={0,8,9,1,15,7,17,19,3,18,24,2};unsigned hits[12]{};
 for(int y=0;y<276;++y)for(int x=0;x<232;++x){unsigned hit=quick_hit(x,y),column=x<77?0:x<154?1:2;unsigned expected=y<16?unsigned(y/8*3+column):y>=244?unsigned(6+(y-244)/16*3+column):12u;assert(hit==expected);if(hit<12)++hits[hit];}
 for(unsigned i=0;i<12;++i){assert(hits[i]==quick_width(i)*quick_height(i)&&visible_quick_field(i,m)==fields[i]);const int x=4+int(quick_x(i)+quick_width(i)-1),y=int(quick_y(i)+quick_height(i)-1);assert(w.on_touch({TouchEvent::Type::Start,{x,y}}));assert(w.on_touch({TouchEvent::Type::End,{x,y}}));assert(w.quick_id()==fields[i]&&w.take_edit());}
 for(unsigned i=0;i<12;++i){assert(w.on_key(KeyEvent::Right));assert(w.quick_id()==fields[i]);}
 printf("PASS actual 64,032 quick hit coordinates, 12 touch and 12 encoder focus paths\n");
 for(unsigned mode=0;mode<3;++mode){int top=w.last_top_,h=w.last_h_;assert(top==58&&h==(mode==2?61:184));for(unsigned mask=0;mask<32;++mask){m.mode=mask;w.set_markers(m);w.paint(p);assert(w.last_top_==top&&w.last_h_==h);}m.mode=0;w.set_markers(m);w.next_view();w.paint(p);}
 for(unsigned span:{1u,2u,4u,998u,999u,1000u,4999u,5000u,10000u,5000000u,7099999u,7100000u}){auto d=c;d.start_khz=0;d.stop_khz=span;w.set_channel(d);for(unsigned mode=0;mode<3;++mode){w.message(2,"SWT 4294967295ms R 1kHz/s");w.invalidate();w.paint(p);w.next_view();}}
 auto d=c;d.start_khz=7099999;d.stop_khz=7100000;d.step_khz=10;w.set_channel(d);w.invalidate();p.lines.clear();w.paint(p);
 auto a=row(p,0),b=row(p,8);printf("row0: %s\nrow8: %s\n",a.c_str(),b.c_str());assert(a.find("START")!=std::string::npos&&a.find("CTR")!=std::string::npos&&a.find("STEP")!=std::string::npos);assert(b.find("END")!=std::string::npos&&b.find("SPAN")!=std::string::npos&&b.find("BASE")!=std::string::npos);assert(a.find("7100.00")!=std::string::npos&&a.find("0.01")!=std::string::npos);
 printf("PASS independent actual SpectrumPlot 96 marker geometries, 36 scale cases, maximum labels\n");
 neptun_khz::Grid g{};const auto rate=neptun_config::sample_rate(c);w.set_channel(c);assert(neptun_khz::csv_grid(g,c,rate,false));assert(w.configure_trace(g));uint8_t bins[256];for(unsigned i=0;i<256;++i)bins[i]=i==128?77:15;for(unsigned i=0;i<g.count;++i)assert(w.trace().accept(i,bins,256));assert(w.trace().complete());w.data_ready();neptun_khz::Peak peak{};assert(w.spectrum_peak(peak));
 m.mode=31;m.level=-20;m.level2=-40;neptun_khz::set_screen_marker(c,m,0,25);neptun_khz::set_screen_marker(c,m,1,75);w.set_markers(m);w.paint(p);auto& lcd=portapack::display;const int top=w.last_top_,h=w.last_h_,x=w.last_x_;const int x1=x+int(neptun_a05::screen_begin(25)),x2=x+int(neptun_a05::screen_begin(75)),ap=x+int(neptun_a05::screen_begin(peak.column));const int y1=top+neptun_a05::plot_y(60,w.display_depth(),h),y2=top+neptun_a05::plot_y(40,w.display_depth(),h);unsigned p1=0,p2=0,pr=0,q1=0,q2=0;
 for(int y=top;y<top+h;++y){p1+=lcd.visual(x1,y)==pal::success;p2+=lcd.visual(x2,y)==pal::success;pr+=lcd.visual(ap,y)==pal::danger;}for(int col=x;col<x+230;++col){q1+=lcd.visual(col,y1)==pal::time;q2+=lcd.visual(col,y2)==pal::time;}
 printf("marker solid/dash green %u/%u red %u yellow %u/%u h=%d\n",p1,p2,pr,q1,q2,h);fflush(stdout);assert(p1>unsigned(h)*3/4&&p2>unsigned(h)/8&&p2<unsigned(h)*7/8&&pr>0&&q1>180&&q2>20&&q2<205);
 printf("AP: %s\n",row(p,24).c_str());assert(row(p,24).find("dBFS")!=std::string::npos);
 neptun_khz::set_screen_marker(c,m,0,peak.column);m.mode=1|2;w.set_markers(m);w.paint(p);printf("M1 or M2: %s\n",row(p,32).c_str());fflush(stdout);assert(row(p,32).find("dBFS")!=std::string::npos);
 neptun_khz::set_screen_marker(c,m,1,peak.column);m.mode=1|4;w.set_markers(m);w.paint(p);printf("M1 or M2: %s\n",row(p,32).c_str());fflush(stdout);assert(row(p,32).find("dBFS")!=std::string::npos);
 w.manual_cal.offset=10;w.invalidate();w.paint(p);assert(row(p,24).find("dBm~")!=std::string::npos&&row(p,32).find("dBm~")!=std::string::npos&&row(p,8).find("dBm")!=std::string::npos);
 w.manual_cal.offset=neptun_a05::ManualCal::off;neptun_khz::set_screen_marker(c,m,0,25);neptun_khz::set_screen_marker(c,m,1,75);m.mode=31;w.set_markers(m);w.invalidate();w.paint(p);
 printf("PASS raw and calibrated AP/M1/M2/BASE units\n");
 for(unsigned i=0;i<7;++i){neptun_khz::set_screen_marker(c,m,1,i%2==0?25:80+i);m.level2=i%2==0?-20:-40+int(i);w.set_markers(m);w.paint(p);const auto incremental=lcd.pixels;w.invalidate();w.paint(p);for(int y=top;y<top+h;++y)for(int col=x;col<x+230;++col)assert(incremental[y*240+col]==lcd.pixels[y*240+col]);}
 printf("PASS marker color/dash + incremental parity\n");
 SpeedOwner so;Painter sp;sp.quick=false;
 for(unsigned span:{1u,999u,10000u,600000u,7100000u}){
   so.channel_.start_khz=0;so.channel_.stop_khz=span;so.plot.set_channel(so.channel_);
   for(unsigned ms:{1u,9u,10u,99u,100u,999u,1000u,9999u,10000u,99999u,100000u,599999u,600000u}){
     so.speed_.n=ms;so.show_speed();const std::string expected="SWT "+std::to_string(ms<100000?ms:ms/1000)+(ms<100000?"ms ":"s ")+(span>=ms?std::to_string(span/ms)+"MHz/s":std::to_string(uint64_t(span)*1000/ms)+"kHz/s");
     assert(expected==so.plot.render_.messages[2]&&expected.size()<=22);
     for(unsigned v=0;v<3;++v){so.plot.invalidate();sp.lines.clear();so.plot.paint(sp);std::string r=row(sp,48);assert(r.find(expected)!=std::string::npos&&r.find("/div")!=std::string::npos);so.plot.next_view();}
   }
 }
 printf("PASS 195 actual SWT/speed and axis combinations, no truncation\n");
 // Physical pixel ring: independent row-position model, two full wraps in
 // each mode, while all five marker-mode bits change during genuine rows.
 SpectrumPlot rp;Painter pp;pp.quick=false;rp.set_channel(c);rp.next_view();rp.paint(pp);
 const unsigned lut[]={0x000000,0x081838,0x103070,0x1248A0,0x0068D0,0x0097D8,0x00BEB5,0x00AA62,0x16CD37,0x75DD00,0xC7E000,0xFFF000,0xFFB800,0xFF7300,0xFF3000,0xF00020};
 for(unsigned k=0;k<2;++k){
   const int start=k?120:58,cap=k?61:92;rp.configure_trace(g);std::vector<std::array<Color,230>> expected(cap);std::vector<bool> present(cap);unsigned next=0;
   for(unsigned f=0;f<unsigned(2*cap+3);++f){
     for(unsigned i=0;i<256;++i)bins[i]=uint8_t((f*7+i*3)%81);for(unsigned i=0;i<g.count;++i)assert(rp.trace().accept(i,bins,256));assert(rp.trace().complete());rp.data_ready();rp.waterfall_frame();auto line=rp.waterfall_.line();assert(line);
     for(unsigned x=0;x<230;++x){auto val=neptun_a05::WaterfallHistory::sample(line,neptun_a05::data_column(x));assert(val<=15);expected[next][x]=Color::RGB(lut[val]);}
     present[next]=true;next=(next+1)%cap;m.mode=f%32;rp.set_markers(m);rp.paint(pp);
     assert(rp.write_y_==2*((next+cap-1)%cap));for(int row=0;row<cap;++row)if(present[row])for(int x=0;x<230;++x)assert(lcd.visual(x+5,start+row*2)==expected[row][x]&&lcd.visual(x+5,start+row*2+1)==expected[row][x]);
     if(f+1<unsigned(2*cap+3))assert(rp.trace().begin_pass());
   }rp.next_view();rp.paint(pp);
 }
 printf("PASS genuine 92/61 physical rows, two full wraps each with all marker masks\n");
}
'''
with tempfile.TemporaryDirectory() as td:
 p=Path(td)/'audit.cpp';p.write_text(pre+'\n#define private public\n'+plot+'\n#undef private\n'+speed+tail)
 for flags in [['-O2'],['-O1','-g','-fsanitize=undefined','-fno-sanitize-recover=all']]:
  for var in [[],['-DNEPTUN_F10F_GRAPH_CONTEXT']]:
   out=Path(td)/'audit';subprocess.run(['g++','-std=c++17','-I'+str(lane),'-I'+str(lane.parent/'p07a'),'-I'+str(lane.parent/'a04_f3'),'-I'+str(lane.parent/'a04_f7_target'),'-I'+str(lane.parent/'a04_f7'),*flags,*var,str(p),'-o',str(out)],check=True);r=subprocess.run([str(out)],capture_output=True,text=True);print(flags,var,r.returncode,r.stdout,r.stderr,flush=True);r.check_returncode()
# Reuse actual bound operator routes and synthetic storage boundary. The old
# expectation that opening CSV changes plot.archive is intentionally inverted.
s=(lane/'test_f179d_nav.py').read_text().split('old_source=subprocess.check_output',1)[0].replace('lane=Path(__file__).resolve().parent',f'lane=Path({str(lane)!r})');ns={};exec(s,ns)
t=ns['tail'];before='assert(z.plot.archive&&z.plot.mode==1&&z.archive_menu_';after='assert(!z.plot.archive&&z.plot.mode==1&&z.archive_menu_';assert before in t;t=t.replace(before,after)
with tempfile.TemporaryDirectory() as td:
 p=Path(td)/'nav.cpp';p.write_text(ns['pre']+ns['funcs']+t)
 for flags in [['-O2'],['-O1','-g','-fsanitize=undefined','-fno-sanitize-recover=all']]:
    out=Path(td)/'nav';subprocess.run(['g++','-std=c++17','-I'+str(lane),'-I'+str(lane.parent/'p07a'),'-I'+str(lane.parent/'a04_f3'),*flags,str(p),'-o',str(out)],check=True);r=subprocess.run([str(out)],capture_output=True,text=True);print(flags,r.returncode,r.stdout,r.stderr,flush=True);r.check_returncode()

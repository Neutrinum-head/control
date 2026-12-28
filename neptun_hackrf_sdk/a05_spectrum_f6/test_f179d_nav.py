"""F17.8d explicit archive selector: execute exact UI/CSV event handlers with pinned-SDK input adapter and
synthetic FatFs, parser and physical acquisition boundary. No RF tests."""
from pathlib import Path
import ast,pathlib,subprocess,tempfile,re
lane=Path(__file__).resolve().parent
s=(lane/'main.cpp').read_text()
# Reuse the filesystem/actual CSV service fixture, not its direct-call test.
old=ast.parse((lane/'test_f178c_archive.py').read_text())
pre=next(ast.literal_eval(n.value) for n in old.body if isinstance(n,ast.Assign) and any(isinstance(t,ast.Name) and t.id=='pre' for t in n.targets))
def cut(a,b):return s[s.index(a):s.index(b,s.index(a))]
pre=pre.replace('int fattrib=0;};','int fattrib=0;uint16_t fdate=(46u<<9)|(12u<<5)|26u;};')
pre=pre.replace('#include <vector>','#include <vector>\n#include <functional>\n#include <cstdint>')
pre=pre.replace('unsigned chTimeNow(){return now++;}','unsigned chTimeNow(){return now;}')
pre=pre.replace('bool fail_rename=false,','bool fail_csv_open=false,fail_rename=false,')
pre=pre.replace('Name n(p);if(flags&FA_CREATE_NEW)','Name n(p);if((flags&FA_CREATE_NEW)&&fail_csv_open)return FR_DISK_ERR;if(flags&FA_CREATE_NEW)')
# Use actual FileSink and CsvWriter, not the old archive fixture's dummy writer.
a=pre.index('struct FileSink{');b=pre.index('struct M4LabView{',a)
helpers=cut('static __attribute__((noipa)) void accumulate_delta','class SpectrumPlot')
encoder=cut('    bool on_encoder(const EncoderEvent e) override {\n        if(!direction_)','private:\n    int* direction_').replace(' override','')
pre=pre[:a]+helpers+cut('static F10E_STORAGE_ATTR bool write_exact','// The stock SDK retains absolute Hz.')+r'''
const void* focus_owner=nullptr;
struct Rect {int x,y,w,h;};
struct Button {
 Rect placement{133,278,50,26};void set_parent_rect(Rect q){placement=q;}
 unsigned id=255;
 int* direction_=nullptr;std::function<void(Button&)> on_select;
 std::string label;bool is_hidden=false;void hidden(bool v){is_hidden=v;}
 void focus(){focus_owner=this;}
 void set_text(const char* x){label=x;}
 void direction(int* d){direction_=d;}
 using EncoderEvent=int;
'''+encoder+r'''
 // Pinned stock Button::on_key(Select) and on_touch(End with instant_exec=false)
 // execute on_select once. Visual highlighting/focus itself is peripheral here.
 void select(){assert(on_select);on_select(*this);}
 void touch_end(){assert(on_select);on_select(*this);}
};
struct SetupWidget{void focus(){focus_owner=this;}void set_dirty(){}void reset(){}};
'''+pre[b:]
pre=pre.replace('bool live_running_=false,','bool hold_capture_=false,settings_pending_=false,resume_quick_=false,live_running_=false,')
pre=pre.replace('archive_menu_=false,csv_auto_=false,pending_=false;','archive_menu_=false,pending_=false;\n uint8_t csv_auto_=0;')
pre=pre.replace('int csv_direction_=0,setup_delta_=0;bool setup_select_=false;','int csv_direction_=0,setup_delta_=0;bool setup_select_=false;\n neptun_a05::SetupCursor setup_cursor_{};unsigned run_label_=0,file_no_=0;')
pre=pre.replace('neptun_a05::Markers markers_{},target_markers_{};','neptun_a05::Markers markers_{},target_markers_{};neptun_cal::Reference reference_{};')
pre=pre.replace('struct{unsigned seq=0,tick=0;}export_tile;', 'neptun_export::CacheTile export_tile{};')
a=pre.index(' struct Plot{');b=pre.index(' bool storage_idle()const;',a)
pre=pre[:a]+r'''
 struct Plot {
  const neptun_a05::SavedTrace* ref=nullptr;unsigned number=0;bool waiting=false,static_archive=false;
  neptun_a05::SavedTrace held{};
  unsigned mode=0;bool archive=false;void archive_view(bool open){archive=open;}void next_view(){mode=(mode+1)%3;}unsigned depth=80;unsigned display_depth()const{return depth;}void set_depth(unsigned n){depth=n;}
  unsigned id=7,col=255,action=0;int delta=0,hz=0;bool edit=false,keypad=false;
  void fail_wait(){waiting=false;}
  void set_channel(const neptun_config::Channel&){}void set_markers(const neptun_a05::Markers&){}
  void set_quick_channel(const neptun_config::Channel&){}void focus(){focus_owner=this;}
  bool has_reference()const{return ref!=nullptr;}
  void clear_quick(){delta=0;edit=false;col=255;}
  void reference_trace(const neptun_a05::SavedTrace* p,unsigned n=0,bool static_open=false){ref=p;number=n;waiting=false;static_archive=p&&static_open;}
  void message(int,std::string_view){}
  bool restore_hold(const neptun_a05::SavedTrace& p,const neptun_config::Channel& view){if(!p.valid||!p.view_matches(view))return false;held=p;return true;}
  bool keypad_active(){return keypad;}unsigned keypad_action(){return action;}int keypad_hz(){return hz;}
  void keypad_end(){keypad=false;action=0;}
  unsigned quick_id(){return id;}int take_delta(){int d=delta;delta=0;return d;}bool take_edit(){bool e=edit;edit=false;return e;}
  unsigned take_column(){auto c=col;col=255;return c;}
 }plot;
 Button start_button,setup_save,setup_button,exit_button,view_button;SetupWidget setup_grid;int setup_result=0;
 neptun_khz::Diagnostic captured_diag_{};
 struct Captured{unsigned seq=0,tick=0;}captured_;
 neptun_khz::CsvWriter recording_{};
 std::string note,status;
 unsigned starts=0,physical_stops=0,settings_marks=0;
 void set_status(const char* a){status=a;}void set_note(const char* a){note=a;}void csv_status(const char* a){note=a;}
 void set_messages(const char* a,const char* b){status=a;note=b;}
 void sync_run_button();void live_fault(){state_=LabState::Error;}
 bool close_record();void csv_file_note(){}
 bool publish_hold();bool read_hold_tile(unsigned);bool open_hold_raw();bool export_cache();
 void hold_error(const char* n);
 void project_hold(const neptun_config::Channel&,const neptun_a05::Markers&);
 void mark_settings_dirty(){++settings_marks;settings_pending_=true;}
 void invalidate_measurement(const neptun_config::Channel& c){captured_valid_=false;plot.set_channel(c);}
 void stop_live(bool=true);
 // Receiver boundary is scripted: no hardware operations simulated or tested.
 // Exact stop_live, stop, storage_idle, save_measurement and storage callbacks are compiled below.
 void disable_live_radio(){++physical_stops;live_running_=rx_enabled_=pending_=false;live_quiet_=owned_;close_record();}
 void measure_live(bool=true,bool=false){++starts;live_running_=rx_enabled_=true;owned_=live_quiet_=true;state_=LabState::Live;}
 void ensure_image(){owned_=live_quiet_=true;}
 const char* live_block_reason()const{return nullptr;}
 bool valid_live_request()const{return neptun_config::valid_live_request(channel_);}
 void bind_button(Button&,unsigned);void button_selected(Button&);
 void cancel_csv();void accept_csv();void archive_menu(bool);void archive_step(int);void archive_command();
 void start(){measure_live();refresh_reference();}void stop();void full_snapshot();void save_measurement();
 void sample();const neptun_config::Channel* view_bounds()const;
 void quick_apply(const neptun_config::Channel&,const neptun_a05::Markers&,bool);bool quick_edit(unsigned,int,unsigned,bool,bool);
 void visibility(){}void setup_open(){setup_=true;}void setup_close(){setup_=false;}
 void edit_setup(int,bool,int=-1){}void flush_due(){}void flush_settings(){}void finish_live(){}
 void open_keypad(int){plot.keypad=true;}
 void refresh_reference();
 M4LabView(){setup_save.direction(&csv_direction_);unsigned id=0;for(auto* b:{&start_button,&setup_button,&setup_save,&exit_button,&view_button})bind_button(*b,id++);assert(start_button.id==0&&setup_button.id==1&&setup_save.id==2&&exit_button.id==3&&view_button.id==4);}
'''+pre[b:]
focus_line=re.search(r'^\s*void focus\(\) override \{if\(setup_\).*$',s,re.MULTILINE).group(0).strip().replace(' override','')
pre=pre.replace(' M4LabView(){',' '+focus_line+'\n M4LabView(){')
pre=pre.replace('bool project_cached(const neptun_config::Channel&);','bool project_cached(const neptun_config::Channel&);')
pre=pre.replace('void start_storage(const char* a){status=a;}','void start_storage(const char*);')
pre += '\nstatic bool ensure_dir(const char16_t*){return true;}\nvoid text_literal(int&,const char*){}\n'
funcs=cut('static F10E_STORAGE_ATTR bool read_exact','static bool read_exact_close')+cut('F10E_STORAGE_ATTR bool M4LabView::storage_idle()','F10E_STORAGE_ATTR void M4LabView::load_settings()')+cut('void M4LabView::sync_run_button()','bool M4LabView::prepare_grid')+cut('void M4LabView::stop_live','// Same stock FrequencyKeypadView')+cut('F10E_UI_ATTR void M4LabView::start_storage','F10E_UI_ATTR void M4LabView::setup_refresh')+cut('static constexpr char16_t csv_path_template','// Invoke the existing synchronous message')+cut('// Search filenames only, not payloads.','__attribute__((noipa)) void M4LabView::mark_settings_dirty')+cut('void M4LabView::refresh_reference()','bool M4LabView::channel_empty')+cut('__attribute__((noipa)) void M4LabView::bind_button','void M4LabView::visibility')+cut('void M4LabView::stop(){','__attribute__((noipa)) void M4LabView::flush_due')+cut('const neptun_config::Channel* M4LabView::view_bounds()const','void initialize_app')
# Both logger helpers are represented in UI fixture; avoid duplicate definition.
funcs=funcs.replace(cut('F10E_STORAGE_ATTR void M4LabView::csv_file_note','bool M4LabView::channel_empty'),'')
tail=r'''
struct Sink{std::string bytes;bool operator()(const char* p,unsigned n){bytes.append(p,n);return true;}};
void file(unsigned number,unsigned lo,unsigned hi){
 neptun_config::Channel c;c.start_khz=lo;c.stop_khz=hi;
 Sink sink;neptun_khz::CsvWriter w;assert(w.begin(sink,c,neptun_config::sample_rate(c)));
 uint8_t bins[256];for(unsigned i=0;i<256;++i)bins[i]=i%81;
 assert(w.append(sink,0,bins,256,1,1));assert(w.finish(sink,true));
 char16_t path[sizeof(csv_path_template)/2];csv_filename(path,number);sd[path]=sink.bytes;
}
void pump(M4LabView& v){for(unsigned i=0;i<10000&&v.storage_job_!=M4LabView::StorageJob::Idle;++i){++now;v.sample();}assert(v.storage_job_==M4LabView::StorageJob::Idle);}
bool has_file(unsigned n,unsigned kind=0){char16_t path[sizeof(csv_path_template)/2];csv_filename(path,n,kind);return sd.count(path);}
int main(){
 // Actual bound VIEW callback must preserve archive/storage/start-stop state.
 {M4LabView z;auto starts=z.starts,stops=z.physical_stops;z.view_button.select();assert(z.plot.mode==1);
 z.view_button.touch_end();assert(z.plot.mode==2);z.view_button.select();assert(z.plot.mode==0);
 assert(z.starts==starts&&z.physical_stops==stops&&!z.archive_menu_&&!z.csv_pending_.active());
 z.storage_job_=M4LabView::StorageJob::ReadCompare;z.view_button.select();
 assert(z.plot.mode==1&&z.storage_job_==M4LabView::StorageJob::ReadCompare&&z.starts==starts&&z.physical_stops==stops);
 z.storage_job_=M4LabView::StorageJob::Idle;z.view_button.select();z.view_button.select();assert(z.plot.mode==0);
 z.view_button.select();assert(z.plot.mode==1);z.setup_save.select();assert(z.plot.archive&&z.plot.mode==1&&z.archive_menu_&&z.view_button.is_hidden&&z.exit_button.placement.w==103);z.exit_button.select();assert(!z.plot.archive&&z.plot.mode==1&&!z.archive_menu_&&!z.view_button.is_hidden&&z.exit_button.placement.w==50);}
 sd.clear();file(3,100000,101000);file(7,105000,106000);
 // The new menu has four explicit commands. Initial filename scan,
 // input idles through timer wrap without auto-opening. Touch/Select only.
 M4LabView v;now=0xfffffc00u;
 auto menu=[&](M4LabView& x){x.setup_save.touch_end();x.sample();assert(x.archive_menu_&&x.start_button.label=="SAVE"&&x.exit_button.label=="BACK"&&x.exit_button.placement.w==103);};
 auto accept=[&](M4LabView& x){x.setup_button.select();x.sample();assert(x.storage_job_==M4LabView::StorageJob::ReadCompare);pump(x);};
 menu(v);assert(v.csv_pending_.number==7&&v.setup_button.label=="OPEN");
 assert(v.note=="K8_0007.csv 2026/12/26");
 v.setup_save.on_encoder(-1);v.sample();assert(v.csv_pending_.number==3);
 now+=4000;v.sample();assert(!v.saved_trace_.valid&&v.storage_job_==M4LabView::StorageJob::Idle);
 accept(v);assert(v.plot.static_archive);assert(v.csv_loaded_no_==3&&v.plot.number==3&&v.archive_ready_&&!v.live_running_&&v.starts==0);
 assert(v.channel_.start_khz==100000&&v.channel_.stop_khz==101000);
 const auto full_archive=v.channel_;
 v.plot.id=15;v.plot.delta=-1;v.sample();pump(v);
 assert(v.channel_.stop_khz-v.channel_.start_khz<full_archive.stop_khz-full_archive.start_khz);
 v.exit_button.touch_end();pump(v);
 assert(v.channel_.start_khz==full_archive.start_khz&&v.channel_.stop_khz==full_archive.stop_khz&&v.starts==0);
 // Next menu from current archive; touch OPEN must not save.
 menu(v);assert(v.csv_pending_.number==7);v.setup_button.touch_end();v.sample();
 assert(v.storage_job_==M4LabView::StorageJob::ReadCompare);
 v.setup_save.on_encoder(2);pump(v);assert(v.csv_loaded_no_==7&&!v.csv_pending_.active()&&v.csv_direction_==0);
 assert(v.channel_.start_khz==105000&&v.starts==0&&!has_file(0));
 // Failure via actual event path; preserve old ref and no automatic retry.
 menu(v);v.setup_save.on_encoder(-1);v.sample();assert(v.csv_pending_.number==3);
 fail_sync=true;accept(v);fail_sync=false;
 assert(v.csv_loaded_no_==7&&v.plot.number==7&&v.archive_ready_&&v.csv_pending_.number==3&&v.csv_auto_==0);
 now+=4000;v.sample();assert(v.storage_job_==M4LabView::StorageJob::Idle);
 menu(v);v.setup_save.on_encoder(-1);v.sample();accept(v);assert(v.csv_loaded_no_==3);
 // Explicit REF OFF can be selected after the final filename; no deleting.
 menu(v);v.focus();assert(focus_owner==&v.setup_save);
 v.setup_=true;v.focus();assert(focus_owner==&v.setup_grid);v.setup_=false;v.focus();assert(focus_owner==&v.setup_save);
 v.setup_save.touch_end();v.sample();assert(v.csv_pending_.number==neptun_a05::csv_off&&v.setup_button.label=="OFF");
 v.setup_button.touch_end();v.sample();assert(!v.archive_menu_&&!v.saved_trace_.valid&&has_file(3)&&has_file(7));
 v.focus();assert(focus_owner==&v.start_button);
 // Directory failure cannot implicitly clear an existing reference.
 menu(v);accept(v);assert(v.saved_trace_.valid);auto old=v.csv_loaded_no_;
 fail_dir=true;menu(v);fail_dir=false;assert(v.csv_pending_.number==neptun_a05::csv_off&&v.setup_button.label=="OFF");
 now+=4000;v.sample();assert(v.archive_menu_&&v.saved_trace_.valid&&v.csv_loaded_no_==old);
 v.exit_button.touch_end();assert(!v.archive_menu_&&v.saved_trace_.valid);
 fail_dir=true;menu(v);fail_dir=false;v.setup_button.select();v.sample();
 assert(!v.archive_menu_&&!v.saved_trace_.valid&&has_file(3)&&has_file(7));
 // LIVE REF and CANCEL after new selection, never resume automatically.
 M4LabView live;live.channel_.start_khz=100000;live.channel_.stop_khz=101000;live.measure_live();
 menu(live);assert(live.setup_button.label=="REF");live.setup_save.on_encoder(-1);live.sample();accept(live);
 assert(live.live_running_&&live.csv_loaded_no_==3&&live.starts==2&&live.channel_.start_khz==100000&&live.channel_.stop_khz==101000);
 menu(live);live.setup_button.touch_end();live.sample();assert(live.storage_job_==M4LabView::StorageJob::ReadCompare);
 live.start_button.touch_end();assert(!live.live_running_&&live.storage_job_==M4LabView::StorageJob::Idle&&live.csv_loaded_no_==3&&!live.csv_pending_.active()&&live.starts==2);
 now+=3000;live.sample();assert(!live.live_running_&&live.storage_job_==M4LabView::StorageJob::Idle);
 // Vertical scale directly responds one division, without modifying stored
 // metadata at intermediate values or triggering state transition.
 M4LabView scale;scale.plot.id=7;
 scale.plot.delta=-1;scale.sample();assert(scale.plot.display_depth()==79&&scale.channel_.depth==80);
 scale.plot.delta=-19;scale.sample();assert(scale.plot.display_depth()==60&&scale.channel_.depth==60);
 scale.plot.delta=1;scale.sample();assert(scale.plot.display_depth()==61&&scale.channel_.depth==60);
 scale.plot.action=1;scale.plot.hz=41*2000;scale.plot.keypad=true;scale.sample();assert(scale.plot.display_depth()==41);
 scale.plot.action=1;scale.plot.hz=41*2000+1;scale.plot.keypad=true;scale.sample();assert(scale.plot.display_depth()==41);
 M4LabView controls;controls.measure_live();
 for(unsigned field:{2u,3u,7u,19u,24u}){
   controls.plot.id=field;controls.plot.edit=true;controls.sample();
   assert(controls.live_running_&&!controls.plot.keypad&&controls.physical_stops==0&&controls.note=="ENC: ADJUST VALUE");
 }
 // Real frequency Select enters existing keypad path; range edits retire before edit.
 controls.plot.id=0;controls.plot.edit=true;controls.sample();assert(controls.plot.keypad&&!controls.live_running_);
 controls.plot.action=2;controls.sample();assert(controls.live_running_&&!controls.plot.keypad);

 // Exact STOP button entry and guard. For wide, inject create error BEFORE
 // acquisition boundary: STOP must already have retired, report error, no CSV.
 M4LabView w;w.channel_.start_khz=100000;w.channel_.stop_khz=140000;w.measure_live();
 fail_csv_open=true;w.start_button.select();fail_csv_open=false;
 assert(!w.live_running_&&w.physical_stops==1&&!w.record_open_&&!w.hold_capture_&&w.note=="SD OPEN ERROR");
 assert(!has_file(0)&&!has_file(0,1));
 // A successful RAW accept stops exactly once; continuation beyond acquisition
 // boundary is not simulated. This file is RAW, not an exported CSV.
 M4LabView raw;raw.channel_=w.channel_;raw.measure_live();raw.start_button.touch_end();
 assert(raw.physical_stops==1&&raw.record_open_&&raw.hold_capture_&&has_file(0,1)&&!has_file(0));
 raw.start_button.select();assert(raw.physical_stops==2&&!raw.record_open_&&!raw.hold_capture_);
 M4LabView narrow;narrow.channel_.start_khz=100000;narrow.channel_.stop_khz=101000;
 narrow.measure_live();narrow.captured_valid_=true;narrow.start_button.touch_end();
 assert(!narrow.live_running_&&narrow.hold_&&narrow.physical_stops==1);

 // Narrow HOLD zoom and FULL use actual projection, no acquisition.
 narrow.captured_config_=narrow.channel_;
 assert(neptun_khz::csv_grid(narrow.grid_,narrow.channel_,neptun_config::sample_rate(narrow.channel_),false));
 for(unsigned i=0;i<256;++i)narrow.buffers_.captured_bins[i]=i%81;
 const auto full_narrow=narrow.channel_;
 narrow.plot.id=15;narrow.plot.delta=-1;narrow.sample();
 assert(narrow.hold_&&narrow.plot.held.valid&&narrow.channel_.stop_khz-narrow.channel_.start_khz<full_narrow.stop_khz-full_narrow.start_khz);
 narrow.exit_button.select();assert(narrow.channel_.start_khz==full_narrow.start_khz&&narrow.channel_.stop_khz==full_narrow.stop_khz&&narrow.starts==1);
 // Seed valid persisted wide HOLD at the peripheral boundary; the operator
 // path below executes actual header/CRC/read/seek/project/commit/FULL.
 M4LabView held;held.channel_=w.channel_;held.captured_config_=held.channel_;
 held.state_=LabState::Stopped;held.owned_=held.live_quiet_=held.hold_=held.captured_valid_=true;held.hold_raw_no_=92;
 const auto full_wide=held.channel_;
 assert(neptun_khz::csv_grid(held.grid_,held.channel_,neptun_config::sample_rate(held.channel_),true));
 neptun_export::CacheHeader header;header.set(held.channel_,held.grid_.count);
 std::string raw_bytes((const char*)&header,sizeof header);
 for(unsigned i=0;i<held.grid_.count;++i){
   uint8_t b[2048];for(unsigned k=0;k<held.grid_.fft;++k)b[k]=(i+k)%81;
   neptun_export::CacheTile t{i,i+1,i+1,0};t.digest=t.hash(t.index,t.seq,t.tick,b,held.grid_.fft);
   raw_bytes.append((const char*)&t,sizeof t);raw_bytes.append((const char*)b,held.grid_.fft);
 }
 char16_t raw_path[sizeof(csv_path_template)/2];csv_filename(raw_path,92,1);sd[raw_path]=raw_bytes;
 held.plot.id=15;held.plot.delta=-1;held.sample();pump(held);
 assert(held.hold_&&held.plot.held.valid&&held.channel_.stop_khz-held.channel_.start_khz<full_wide.stop_khz-full_wide.start_khz&&held.starts==0);
 // A failed seek preserves exact existing view; retry then FULL.
 const auto before=held.channel_;fail_seek=true;held.exit_button.touch_end();fail_seek=false;
 assert(held.channel_.start_khz==before.start_khz&&held.channel_.stop_khz==before.stop_khz);
 held.exit_button.touch_end();pump(held);
 assert(held.channel_.start_khz==full_wide.start_khz&&held.channel_.stop_khz==full_wide.stop_khz&&held.starts==0&&sd.at(raw_path)==raw_bytes);
 // SAVE from narrow HOLD: full exact writer and owned staging rename.
 narrow.captured_config_=narrow.channel_;
 assert(neptun_khz::csv_grid(narrow.grid_,narrow.channel_,neptun_config::sample_rate(narrow.channel_),false));
 narrow.captured_diag_.model_ok=true;narrow.captured_.seq=1;narrow.captured_.tick=1;
 for(unsigned i=0;i<256;++i)narrow.buffers_.captured_bins[i]=i%81;
 menu(narrow);narrow.start_button.touch_end();
 unsigned first=narrow.csv_file_no_;
 assert(narrow.storage_job_==M4LabView::StorageJob::Narrow&&has_file(first,3)&&!has_file(first));
 pump(narrow);assert(has_file(first)&&!has_file(first,3));
 char16_t firstpath[sizeof(csv_path_template)/2];csv_filename(firstpath,first);
 const auto good=sd.at(firstpath);
 neptun_a05::SavedTrace tr{};tr.set_view(narrow.channel_.start_khz,narrow.channel_.stop_khz);
 neptun_khz::CsvDecoder decoder(tr);decoder.restart(narrow.channel_.start_khz,narrow.channel_.stop_khz);assert(decoder.feed(good.data(),good.size())&&decoder.finish());
 // Rename failure leaves only staging; previous verified CSV byte-identical.
 fail_rename=true;menu(narrow);narrow.start_button.touch_end();unsigned bad=narrow.csv_file_no_;pump(narrow);fail_rename=false;
 assert(!has_file(bad)&&has_file(bad,3)&&sd.at(firstpath)==good&&narrow.status=="CSV RENAME ERR");
 // Short write aborts original session-owned staging; no incomplete CSV.
 short_write=true;menu(narrow);narrow.start_button.touch_end();bad=narrow.csv_file_no_;short_write=false;
 pump(narrow);assert(!has_file(bad)&&!has_file(bad,3)&&sd.at(firstpath)==good);
 // FULL on archive already full is idempotent; no receiver call.
 v.exit_button.touch_end();assert(v.starts==0&&v.storage_job_==M4LabView::StorageJob::Idle);
 printf("F179A actual widget ID binding / VIEW / CSV menu / parser / rollback / retry / REF OFF / STOP/FULL and RAW acceptance PASS\n");
}
'''
# The precise existing virtual slot on rejected B selects START while the
# new menu state requires CSV focus. No claim that B had the new menu.
old_source=subprocess.check_output(['git','show','31fc2bfbed2c824edf85bc4e12fa673cbb4dd90d:neptun_hackrf_sdk/a05_spectrum_f6/main.cpp'],cwd=lane,text=True)
old_focus=re.search(r'^\s*void focus\(\) override \{if\(setup_\).*$',old_source,re.MULTILINE).group(0).strip().replace(' override','')
focus_oracle=r'''#include <cassert>
const void* owner=nullptr;
struct B{void focus(){owner=this;}};
struct View{bool setup_=false,archive_menu_=true;B setup_grid,setup_save,start_button;
METHOD
};
int main(){View v;v.focus();assert(owner==&v.setup_save);}
'''
with tempfile.TemporaryDirectory() as d:
 for method,old_case in [(old_focus,True),(focus_line,False)]:
    p=Path(d)/'focus.cpp';p.write_text(focus_oracle.replace('METHOD',method));out=Path(d)/'focus'
    subprocess.run(['g++','-std=c++17','-O2',str(p),'-o',str(out)],check=True)
    result=subprocess.run([str(out)],capture_output=True,text=True)
    if old_case:assert result.returncode==-6 and 'owner==&v.setup_save' in result.stderr
    else:result.check_returncode()
 print('Existing exact View::focus slot: old vs new menu-owner contract PASS')
with tempfile.TemporaryDirectory() as td:
 p=Path(td)/'test.cpp';p.write_text(pre+funcs+tail)
 for flags in [['-O2'],['-O1','-g','-fsanitize=undefined','-fno-sanitize-recover=all']]:
    out=Path(td)/'test'
    subprocess.run(['g++','-std=c++17','-I'+str(lane),'-I'+str(lane.parent/'p07a'),'-I'+str(lane.parent/'a04_f3'),*flags,str(p),'-o',str(out)],check=True)
    subprocess.run([str(out)],check=True)

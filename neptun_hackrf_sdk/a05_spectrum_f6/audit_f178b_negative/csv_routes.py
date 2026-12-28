from pathlib import Path
import subprocess,tempfile,re
src=Path('src/neptun_hackrf_sdk/a05_spectrum_f6').resolve()
s=(src/'main.cpp').read_text()
def cut(a,b):return s[s.index(a):s.index(b,s.index(a))]
pre=r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
namespace neptun_config_wire{constexpr unsigned offset=432;}
#include "csv_wire.hpp"
#include "native_ui.hpp"
#include "native_setup_cursor.hpp"
#define F10E_STORAGE_ATTR
#define F10E_UI_ATTR
#define MS2ST(x) x
using TCHAR=char16_t;
using FRESULT=int;
constexpr int FR_OK=0,FR_NO_FILE=1,FR_NO_PATH=2,FR_DISK_ERR=3,FA_READ=0,AM_DIR=16;
unsigned now=0;
unsigned chTimeNow(){return now;}
struct FIL{bool open=false;};
struct DIR{unsigned index=0;};
struct FILINFO{char16_t fname[32]{};int fattrib=0;};
bool fail_dir=false;
unsigned size=400;
FRESULT f_opendir(DIR* d,const TCHAR*){d->index=0;return fail_dir?FR_DISK_ERR:FR_OK;}
FRESULT f_readdir(DIR* d,FILINFO* i){i->fname[0]=0;if(d->index==0)std::memcpy(i->fname,u"K8_0007.csv",24);else if(d->index==1)std::memcpy(i->fname,u"K8_0019.csv",24);++d->index;return FR_OK;}
FRESULT f_closedir(DIR*){return FR_OK;}
FRESULT f_open(FIL* f,const TCHAR* p,int){auto name=std::u16string(p);if(name!=u"/NEPTUN/MEASUREMENTS/K8_0007.csv"&&name!=u"/NEPTUN/MEASUREMENTS/K8_0019.csv")return FR_NO_FILE;f->open=true;return FR_OK;}
FRESULT f_close(FIL* f){f->open=false;return FR_OK;}
unsigned f_size(FIL*){return size;}
enum class LabState {Cold,Live,Error,Stopped};
struct Button{int* direction_=nullptr;std::function<void(Button&)> on_select;void focus(){}
 using EncoderEvent=int;
'''
enc=cut('    bool on_encoder(const EncoderEvent e) override {\n        if(!direction_)','private:\n    int* direction_').replace(' override','')
pre+=enc+r'''
 void select(){if(on_select)on_select(*this);}
};
struct M4LabView {
 enum class StorageJob{Idle,Wide,Narrow,ReadCompare,ProjectHold,ProjectRef};
 StorageJob storage_job_=StorageJob::Idle;
 LabState state_=LabState::Cold;
 bool captured_valid_=false,hold_=false,hold_capture_=false,archive_ready_=false,record_open_=false,
      live_running_=false,resume_after_storage_=false,resume_quick_=false,setup_=false,pending_=false,live_quiet_=false,
      rx_enabled_=false,owned_=false,forced_block=false;
 neptun_config::Channel channel_{},captured_config_{};
 neptun_a05::Markers markers_{};
 neptun_cal::Reference reference_{};
 neptun_a05::SavedTrace saved_trace_{};
 int csv_direction_=0,setup_delta_=0;bool setup_select_=false;
 neptun_a05::CsvDeferred csv_pending_{};
 uint16_t csv_open_no_=0,csv_loaded_no_=0;
 unsigned opens=0,saves=0,started=0,stopped=0,storage_ticks=0,image_starts=0,archive_errors=0;
 std::string note;
 Button start_button,setup_button,setup_save,exit_button;
 M4LabView(){setup_save.direction_=&csv_direction_;for(auto* b:{&start_button,&setup_button,&setup_save,&exit_button})b->on_select=[this](Button& b){button_selected(b);};}
 struct{FIL cache_input;}buffers_;
 struct MockPlot {
   unsigned id=7,col=255,action=0;int delta=0,hz=0;bool edit=false,keypad=false;
   bool keypad_active(){return keypad;}unsigned keypad_action(){return action;}int keypad_hz(){return hz;}void keypad_end(){keypad=false;action=0;}
   unsigned quick_id(){return id;}int take_delta(){int d=delta;delta=0;return d;}bool take_edit(){bool e=edit;edit=false;return e;}
   unsigned take_column(){auto c=col;col=255;return c;}
   void set_quick_channel(const neptun_config::Channel&){}void set_markers(const neptun_a05::Markers&){}void focus(){}
   void reference_trace(const neptun_a05::SavedTrace*){}
 }plot;
 struct Widget{void focus(){}}setup_grid;
 int setup_result=0;
 void set_note(const char* a){note=a;}void csv_status(const char* a){note=a;}void setup_open(){setup_=true;}void setup_close(){setup_=false;}
 void full_snapshot(){}void start(){++started;live_running_=rx_enabled_=true;owned_=true;state_=LabState::Live;}void stop(){stop_live();}
 void finish_storage(bool){storage_job_=StorageJob::Idle;}
 void save_measurement(){++saves;}
 // Peripherals and payload/finish beyond begin are mocked, not tested here.
 void stop_live(bool=true){++stopped;live_running_=rx_enabled_=pending_=false;live_quiet_=owned_;state_=LabState::Stopped;}
 void measure_live(bool,bool=false){start();}
 void disable_live_radio(){stop_live();}
 void invalidate_measurement(const neptun_config::Channel&){}
 void project_reference(const neptun_config::Channel&,const neptun_a05::Markers&,bool){}
 void project_hold(const neptun_config::Channel&,const neptun_a05::Markers&){}
 void mark_settings_dirty(){}void refresh_reference(){}void storage_step(){++storage_ticks;}
 void visibility(){}void edit_setup(int,bool,int=-1){}void flush_due(){}void finish_live(){}
 void open_keypad(int){plot.keypad=true;}
 void ensure_image(){if(!owned_){owned_=true;live_quiet_=true;++image_starts;}}
 const char* live_block_reason()const{return forced_block?"FORCED MOCK BLOCK":nullptr;}
 bool make_archive(unsigned){return true;}
 bool begin_archive_job(StorageJob j,const neptun_config::Channel&,neptun_csv_wire::Packet&){storage_job_=j;++opens;return true;}
 void start_storage(const char* s){note=s;}
 void discard_archive(){}
 void archive_open_error(const char* why,bool opened){++archive_errors;if(opened)f_close(&buffers_.cache_input);note=why;}
 bool storage_idle()const;
 bool retire_for_archive(bool);
 void button_selected(Button&);
 void browse_csv(int);
 void open_csv(unsigned);
 const neptun_config::Channel* view_bounds()const;
 void quick_apply(const neptun_config::Channel&,const neptun_a05::Markers&,bool);
 void sample();
};
void text_literal(int&,const char*){}
'''
funcs=cut("F10E_STORAGE_ATTR bool M4LabView::storage_idle()","F10E_STORAGE_ATTR void M4LabView::load_settings()")+cut("__attribute__((noipa)) void M4LabView::button_selected","void M4LabView::visibility")+cut("static constexpr char16_t csv_path_template","// Session-owned scratch")+cut("static F10E_STORAGE_ATTR unsigned csv_neighbor(unsigned anchor,int direction,bool include){","__attribute__((noipa)) void M4LabView::stage_view")+cut("F10E_STORAGE_ATTR bool M4LabView::retire_for_archive","F10E_STORAGE_ATTR bool M4LabView::begin_archive_job")+cut("F10E_STORAGE_ATTR void M4LabView::open_csv","F10E_STORAGE_ATTR void M4LabView::project_reference")+cut("const neptun_config::Channel* M4LabView::view_bounds()const","void initialize_app")
tail=r'''
void report(const char* name,M4LabView& v){
 printf("%s: selected=%u opens=%u start=%u stop=%u save=%u owned=%d live=%d direction=%d note=%s\n",name,v.csv_pending_.number,v.opens,v.started,v.stopped,v.saves,v.owned_,v.live_running_,v.csv_direction_,v.note.c_str());
}
int main(){
 M4LabView cold;now=10;cold.setup_save.on_encoder(1);cold.sample();assert(cold.csv_pending_.number==7);
 now=2009;cold.sample();assert(cold.opens==0);
 now=2010;cold.sample();assert(cold.opens==1&&cold.image_starts==1&&!cold.live_running_&&!cold.rx_enabled_);report("cold archive at deadline",cold);
 M4LabView live;now=100;live.start();live.live_quiet_=true;live.setup_save.on_encoder(-1);live.sample();assert(live.csv_pending_.number==19);
 now=2099;live.sample();assert(live.opens==0);
 now=2100;live.pending_=true;live.sample();assert(live.opens==1&&live.stopped==1&&live.resume_after_storage_);report("live archive at deadline",live);
 M4LabView touch;now=0;touch.setup_save.on_encoder(1);touch.sample();assert(touch.csv_pending_.active());
 now=1000;touch.setup_save.select();now=3000;touch.sample();assert(touch.saves==1&&!touch.opens&&!touch.csv_pending_.active());report("CSV press cancels pending, selects SAVE",touch);
 M4LabView busy;now=100;busy.storage_job_=M4LabView::StorageJob::ReadCompare;busy.setup_save.on_encoder(1);busy.sample();assert(busy.csv_direction_==1&&busy.storage_ticks==1);report("rotation while storage busy retained",busy);
 M4LabView blocked;blocked.forced_block=true;now=0;blocked.setup_save.on_encoder(1);blocked.sample();now=2000;blocked.sample();assert(blocked.opens==0&&blocked.archive_errors==1&&blocked.note=="CSV INVALID / SIZE");report("blocked valid CSV mislabeled as size",blocked);
 M4LabView nodir;nodir.saved_trace_.valid=true;nodir.csv_loaded_no_=19;fail_dir=true;now=0;nodir.setup_save.on_encoder(1);nodir.sample();assert(nodir.csv_pending_.number==neptun_a05::csv_off);report("directory error presented as NONE",nodir);fail_dir=false;now=2000;nodir.sample();assert(!nodir.saved_trace_.valid&&nodir.note=="REF NONE");report("directory error subsequently switches REF OFF",nodir);
 M4LabView fast;now=0;fast.setup_save.on_encoder(2);fast.sample();assert(fast.csv_pending_.number==7);report("encoder delta+2 collapsed to one neighbor",fast);
 M4LabView transient;now=0;transient.setup_save.on_encoder(1);transient.sample();now=2000;transient.record_open_=true;transient.sample();assert(!transient.opens&&!transient.csv_pending_.active());report("due request lost if busy before acceptance",transient);
}
'''
with tempfile.TemporaryDirectory() as tmp:
 p=Path(tmp)/'test.cpp';p.write_text(pre+funcs+tail)
 for flags in [['-O2'],['-O1','-g','-fsanitize=undefined','-fno-sanitize-recover=all']]:
  out=Path(tmp)/'test'
  subprocess.run(['g++','-std=c++17','-I'+str(src),'-I'+str(src.parent/'p07a'),'-I'+str(src.parent/'a04_f3'),*flags,str(p),'-o',str(out)],check=True)
  subprocess.run([str(out)],check=True)

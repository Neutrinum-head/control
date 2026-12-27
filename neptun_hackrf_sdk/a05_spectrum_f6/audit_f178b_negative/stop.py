from pathlib import Path
import subprocess, tempfile
src=Path("src").resolve()
d=src/'neptun_hackrf_sdk/a05_spectrum_f6'
base=str(d.relative_to(src))+'/main.cpp'
refs={'CI103':'160166e53dd35422d9dfbde8ff1d0cbc2d8320a3','F17.8':'73d2f252c4af713bc088c1717935634f1f8f0aaa','F17.8b':'31fc2bfbed2c824edf85bc4e12fa673cbb4dd90d'}
def get(ref):
    return subprocess.check_output(['git','show',ref+':'+base],cwd=src,text=True)
def cut(s,a,b):
    i=s.index(a);return s[i:s.index(b,i)]
pre=r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include "channel_config.hpp"
#define F10E_STORAGE_ATTR
namespace neptun_a05 { constexpr unsigned csv_none=10000; }
enum class LabState {Cold,Live,Error,Stopped};
struct Button{void focus(){}};
struct M4LabView{
 enum class StorageJob{Idle,Busy};
 StorageJob storage_job_=StorageJob::Idle;
 LabState state_=LabState::Live;
 bool owned_=true,live_running_=true,rx_enabled_=true,record_open_=false,live_quiet_=false;
 bool captured_valid_=true,hold_=false,hold_capture_=false,resume_after_storage_=false,setup_=false;
 neptun_config::Channel channel_{},captured_config_{};
 unsigned hold_raw_no_=neptun_a05::csv_none;
 struct Pending{bool active(){return false;}void cancel(){}}csv_pending_;
 int csv_direction_=0;
 Button start_button,setup_button,setup_save,exit_button;
 unsigned stopped=0,saved=0,started=0,closed=0;
 std::string note;
 bool storage_idle()const;
 void button_selected(Button&);
 void stop();
 void full_snapshot();
 void start(){++started;live_running_=rx_enabled_=true;}
 // Only the mock retirement boundary: no receiver or DSP simulated.
 void stop_live(bool=true){++stopped;live_running_=rx_enabled_=false;live_quiet_=true;state_=LabState::Stopped;if(record_open_){record_open_=false;captured_valid_=hold_=hold_capture_=resume_after_storage_=false;}}
 void flush_settings(){}
 void set_status(const char* n){note=n;}
 void set_note(const char* n){note=n;}
 void set_messages(const char* a,const char* n){note=std::string(a)+n;}
 void finish_storage(bool){storage_job_=StorageJob::Idle;}
 void setup_open(){setup_=true;}void setup_close(){setup_=false;++closed;}
 void save_measurement(){++saved;assert(storage_idle());}
 struct Nav{void pop(){}}nav_;
};
'''
tail=r'''
static void print(const char* label,M4LabView& v){
 printf("%s: stop=%u save=%u live=%d enabled=%d hold=%d hold_capture=%d note=%s\n",label,v.stopped,v.saved,v.live_running_,v.rx_enabled_,v.hold_,v.hold_capture_,v.note.c_str());
}
int main(){
 M4LabView stop;stop.channel_.start_khz=100000;stop.channel_.stop_khz=140000;
 stop.button_selected(stop.start_button);print("wide LIVE STOP",stop);
 M4LabView csv;csv.channel_=stop.channel_;csv.button_selected(csv.setup_save);print("wide LIVE CSV select",csv);
 M4LabView narrow;narrow.channel_.start_khz=100000;narrow.channel_.stop_khz=101000;narrow.button_selected(narrow.start_button);print("narrow LIVE STOP",narrow);
 #ifdef FULL
 M4LabView full;full.channel_=stop.channel_;full.button_selected(full.exit_button);print("wide LIVE FULL",full);
 M4LabView idle;idle.channel_=stop.channel_;idle.live_running_=idle.rx_enabled_=false;idle.live_quiet_=true;idle.state_=LabState::Stopped;idle.button_selected(idle.exit_button);print("wide STOPPED FULL",idle);
 #endif
}
'''
for name,ref in refs.items():
 s=get(ref)
 print(name,flush=True)
 funcs=cut(s,"F10E_STORAGE_ATTR bool M4LabView::storage_idle()","F10E_STORAGE_ATTR void M4LabView::load_settings()")+cut(s,"__attribute__((noipa)) void M4LabView::button_selected","void M4LabView::visibility")+cut(s,"void M4LabView::stop(){","__attribute__((noipa)) void M4LabView::flush_due")
 for opts in [["-O2"],["-O1","-g","-fsanitize=undefined","-fno-sanitize-recover=all"]]:
  with tempfile.TemporaryDirectory() as tmp:
   p=Path(tmp)/"test.cpp";p.write_text(pre+funcs+tail);out=Path(tmp)/'test'
   cmd=['g++','-std=c++17','-I'+str(d),*opts]+(['-DFULL'] if name!='CI103' else [])+[str(p),'-o',str(out)]
   subprocess.run(cmd,check=True);subprocess.run([str(out)],check=True)

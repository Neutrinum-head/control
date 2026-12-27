"""Exact HOLD settings/STEP commit and re-entry using a checked FatFs fake."""
from pathlib import Path
import tarfile,io
import ast,subprocess,tempfile,sys
lane=Path(__file__).resolve().parent
old='--old' in sys.argv
s=(subprocess.check_output(['git','show','31fc2bfbed2c824edf85bc4e12fa673cbb4dd90d:neptun_hackrf_sdk/a05_spectrum_f6/main.cpp'],cwd=lane,text=True) if old else (lane/'main.cpp').read_text())
def cut(a,b):return s[s.index(a):s.index(b,s.index(a))]
pre=r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
namespace neptun_config_wire {constexpr unsigned offset=432;}
#include "csv_wire.hpp"
#include "native_ui.hpp"
#define F10E_STORAGE_ATTR
#define F10E_UI_ATTR
#define MS2ST(x) x
using TCHAR=char16_t;using UINT=unsigned;using FRESULT=int;
constexpr int FR_OK=0,FR_EXIST=1,FR_NO_FILE=2,FR_NO_PATH=3,FR_DISK_ERR=4,FA_READ=0,FA_WRITE=1,FA_CREATE_ALWAYS=2;
struct FIL{std::u16string name;unsigned pos=0;bool open=false;};
std::map<std::u16string,std::string> sd;
bool short_write=false;unsigned now=0;
unsigned chTimeNow(){return now;}
int f_mkdir(const TCHAR*){return FR_EXIST;}
int f_open(FIL* f,const TCHAR* p,int flags){assert(!f->open);if(flags&FA_CREATE_ALWAYS)sd[p].clear();else if(!sd.count(p))return FR_NO_FILE;f->name=p;f->pos=0;f->open=true;return FR_OK;}
int f_close(FIL* f){assert(f->open);f->open=false;return FR_OK;}
int f_sync(FIL* f){assert(f->open);return FR_OK;}
unsigned f_size(FIL* f){assert(f->open);return sd.at(f->name).size();}
int f_read(FIL* f,void* p,unsigned n,UINT* count){assert(f->open);auto& bytes=sd.at(f->name);*count=std::min<unsigned>(n,bytes.size()-f->pos);std::memcpy(p,bytes.data()+f->pos,*count);f->pos+=*count;return FR_OK;}
int f_write(FIL* f,const void* p,unsigned n,UINT* count){assert(f->open);*count=short_write?n-1:n;sd[f->name].append((const char*)p,*count);f->pos+=*count;return FR_OK;}
enum class LabState{Cold,Live,Stopped,Error};
struct M4LabView {
 enum class StorageJob{Idle};
 StorageJob storage_job_=StorageJob::Idle;
 LabState state_=LabState::Cold;
 bool live_running_=false,rx_enabled_=false,record_open_=false,owned_=false,live_quiet_=false,
      hold_=false,settings_pending_=false,captured_valid_=false,archive_ready_=false,archive_parser_ready_=false;
 neptun_config::Channel channel_{},captured_config_{};
 neptun_a05::Markers markers_{};
 neptun_cal::Reference reference_{};
 neptun_a05::SavedTrace saved_trace_{};
 neptun_a05::SettingsRecord saved_settings_{};
 unsigned settings_slot_=1;uint32_t settings_changed_=0;
 std::string note;
 struct Plot{void set_quick_channel(const neptun_config::Channel&){}void set_markers(const neptun_a05::Markers&){}void focus(){}}plot;
 bool storage_idle()const;void load_settings();bool save_settings();
 void mark_settings_dirty();void flush_due();void flush_settings();
 void quick_apply(const neptun_config::Channel&,const neptun_a05::Markers&,bool);
 void set_note(const char* s){note=s;}void set_status(const char* s){note=s;}
 void project_reference(const neptun_config::Channel&,const neptun_a05::Markers&,bool){}
 void project_hold(const neptun_config::Channel&,const neptun_a05::Markers&){}
 void measure_live(bool){}void disable_live_radio(){}
 void invalidate_measurement(const neptun_config::Channel&){}void refresh_reference(){}
};
'''
funcs=('' if old else cut('static __attribute__((noipa)) void accumulate_delta','class SpectrumPlot'))+cut('static F10E_STORAGE_ATTR bool write_exact','// Only formatted CSV uses the staging buffer.' if old else '// FatFs may bypass')+cut('static F10E_STORAGE_ATTR bool read_exact','const char* M4LabView::live_block_reason')+cut('__attribute__((noipa)) void M4LabView::mark_settings_dirty','void M4LabView::refresh_reference')+cut('__attribute__((noipa)) void M4LabView::flush_due','const neptun_config::Channel* M4LabView::view_bounds')+cut('F10E_UI_ATTR void M4LabView::quick_apply','// One exact entry for direct and keypad edits;' if not old else 'void M4LabView::sample')
tail=r'''
int main(){
 M4LabView v;v.load_settings();v.hold_=true;v.captured_valid_=true;
 v.captured_config_=v.channel_;v.captured_config_.step_khz=1000;v.captured_config_.depth=80;
 auto c=v.channel_;c.step_khz=10000;c.depth=60;
 now=12;v.quick_apply(c,v.markers_,false);assert(v.channel_.step_khz==10000);
 now=1011;v.flush_due();assert(sd.empty());
 now=1012;v.flush_due();assert(!v.settings_pending_);
 M4LabView loaded;loaded.load_settings();
 assert(loaded.channel_.step_khz==10000&&loaded.channel_.depth==60&&loaded.channel_.start_khz==v.captured_config_.start_khz);
 // short write of other slot cannot invalidate last successful config
 auto next=v.channel_;next.step_khz=100000;now=2000;v.quick_apply(next,v.markers_,false);
 now=3000;short_write=true;v.flush_due();short_write=false;
 M4LabView recovered;recovered.load_settings();
 assert(recovered.channel_.step_khz==10000&&recovered.channel_.depth==60);
 printf("F178D actual HOLD quick_apply / deferred settings save / re-entry / short-write rollback PASS\n");
}
'''
with tempfile.TemporaryDirectory() as td:
 include_lane=lane
 if old:
  archive=subprocess.check_output(['git','archive','31fc2bfbed2c824edf85bc4e12fa673cbb4dd90d',*['neptun_hackrf_sdk/a05_spectrum_f6', 'neptun_hackrf_sdk/p07a', 'neptun_hackrf_sdk/a04_f3']],cwd=lane.parent.parent)
  with tarfile.open(fileobj=io.BytesIO(archive),mode='r:') as z:z.extractall(td,filter='data')
  include_lane=Path(td)/'neptun_hackrf_sdk/a05_spectrum_f6'
 p=Path(td)/'t.cpp';p.write_text(pre+funcs+tail)
 for flags in [['-O2'],['-O1','-g','-fsanitize=undefined','-fno-sanitize-recover=all']]:
    out=Path(td)/'test'
    subprocess.run(['g++','-std=c++17','-I'+str(include_lane),'-I'+str(include_lane.parent/'p07a'),'-I'+str(include_lane.parent/'a04_f3'),*flags,str(p),'-o',str(out)],check=True)
    res=subprocess.run([str(out)],capture_output=True,text=True)
    print(res.stdout,end='');print(res.stderr,end='')
    if old:
        assert res.returncode==-6 and 'loaded.channel_.step_khz==10000&&loaded.channel_.depth==60&&loaded.channel_.start_khz==v.captured_config_.start_khz' in res.stderr, 'old F17.8b did not reproduce the specified defect'
        print('REJECTED exact F17.8b STEP persistence negative control correctly fails')
    else:res.check_returncode()

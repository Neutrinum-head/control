from pathlib import Path
import subprocess,tempfile
src=Path("src/neptun_hackrf_sdk/a05_spectrum_f6").resolve()
s=(src/'main.cpp').read_text()
def cut(a,b):return s[s.index(a):s.index(b,s.index(a))]
prefix=r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <new>
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
namespace neptun_config_wire{constexpr unsigned offset=432;}
#include "csv_wire.hpp"
#include "native_ui.hpp"
#include "native_setup_cursor.hpp"
#define F10E_STORAGE_ATTR
using TCHAR=char16_t;
using FRESULT=int;
constexpr int FR_OK=0,FA_READ=0;
struct FIL{};
int f_close(FIL*){return FR_OK;}
bool sync_close(FIL&){return true;}
unsigned f_size(FIL*){return 0;}
int f_lseek(FIL*,unsigned){return 0;}
int f_open(FIL*,const TCHAR*,int){return FR_OK;}
struct FileSink{FIL* file;char* buf;bool flush(){return true;}};
struct Recording{bool finish(FileSink&,bool){return true;}};
struct Button{void focus(){}};
enum class LabState{Cold,Live,Stopped,Error};
struct M4LabView{
 enum class StorageJob{Idle,Wide,Narrow,ReadCompare,ProjectHold,ProjectRef};
 StorageJob storage_job_=StorageJob::ReadCompare;
 bool live_running_=false,owned_=true,live_quiet_=true,rx_enabled_=false,record_open_=false,archive_ready_=true,archive_write_=true,archive_read_=false,
      resume_after_storage_=false,hold_=false,captured_valid_=false,setup_=false,fail_projection=false;
 LabState state_=LabState::Cold;
 unsigned csv_request_=12,archive_rows_=50,archive_pos_=0,archive_end_=0,archive_no_=7,hold_raw_no_=neptun_a05::csv_none;
 uint16_t csv_open_no_=7,csv_loaded_no_=0;
 int csv_direction_=0;
 unsigned patches=0,resumed=0,attach_count=0;
 neptun_config::Channel channel_{},captured_config_{},target_view_{},file_config_{};
 neptun_a05::Markers markers_{},target_markers_{};
 neptun_a05::SavedTrace saved_trace_{},staged_ref_{};
 struct Buffers{FIL record_file,cache_input;union Scratch{char output[1024];neptun_a05::SavedTrace incoming;Scratch():incoming{}{};}scratch;}buffers_;
 struct Plot{
  const neptun_a05::SavedTrace* ref=nullptr;unsigned number=0;bool waiting=false,ref_dirty=false;
  void clear(bool b=true){waiting=b;}
  void fail_wait(){waiting=false;}
  void set_markers(const neptun_a05::Markers&){}
  void clear_quick(){}
  void reference_trace(const neptun_a05::SavedTrace* p,unsigned n){ref=p;number=n;waiting=false;ref_dirty=true;}
 }plot;
 Button start_button,setup_grid;
 struct Diag{bool model_ok=true;}captured_diag_;
 Recording recording_;
 std::string note,status;
 void set_note(const char* a){note=a;}void set_messages(const char* a,const char* b){status=a;note=b;}
 void sync_run_button(){}
 void live_fault(){state_=LabState::Error;}
 bool close_record(){return true;}
 void csv_file_note(bool){}
 void discard_archive(){archive_ready_=false;}
 bool cache_rows(const uint8_t*,unsigned,bool){return true;}
 bool publish_hold(){return true;}
 void project_hold(const neptun_config::Channel&,const neptun_a05::Markers&){}
 void mark_settings_dirty(){}
 void invalidate_measurement(const neptun_config::Channel&){plot.clear(true);}
 bool storage_idle()const;
 void stop_live(bool){live_running_=rx_enabled_=false;}
 bool retire_for_archive(bool);
 void measure_live(bool,bool){++resumed;live_running_=true;}
 void stage_view(const neptun_config::Channel&,const neptun_a05::Markers&);
 void adopt_target_view();
 void attach_saved_reference();
 bool begin_archive_job(StorageJob,const neptun_config::Channel&,neptun_csv_wire::Packet&);
 void project_reference(const neptun_config::Channel&,const neptun_a05::Markers&,bool);
 void start_storage(const char* a){status=a;}
 void finish_storage(bool);
 // Only the explicit storage/RPC response boundary mocked. Meta/page decoding
 // and all selection/commit/cancel logic are exact application methods.
 bool csv_rpc(neptun_csv_wire::Packet& p,unsigned op,const uint8_t* data=nullptr,unsigned n=0){
  using namespace neptun_csv_wire;
  (void)data;(void)n;++csv_request_;p.data[0]=1;p.n=1;
  if(op==View){++patches;return !fail_projection;}
  if(op==Finish){p.n=5;neptun_spectrum::put32(p.data+1,archive_rows_);return true;}
  if(op==Meta){auto& i=buffers_.scratch.incoming;
      neptun_a05::SavedTrace payload;payload.config=file_config_;payload.rate=neptun_config::sample_rate(file_config_);payload.view_lo=i.view_lo;payload.view_hi=i.view_hi;
      encode_meta(payload,p,true);return true;}
  if(op==Page){uint8_t page=data[0];unsigned n=page_size(page);p.data[1]=page;p.n=uint8_t(2+5*n);for(unsigned j=0;j<n;++j){p.data[2+5*j]=255;neptun_spectrum::put32(p.data+3+5*j,0);}return true;}
  return true;
 }
};
'''
funcs=cut("F10E_STORAGE_ATTR bool M4LabView::storage_idle()","F10E_STORAGE_ATTR void M4LabView::load_settings()")+cut("static constexpr char16_t csv_path_template","// Session-owned scratch")+cut("__attribute__((noipa)) void M4LabView::stage_view","__attribute__((noipa)) void M4LabView::mark_settings_dirty")+cut("F10E_STORAGE_ATTR bool M4LabView::retire_for_archive","F10E_STORAGE_ATTR void M4LabView::open_csv")+cut("F10E_STORAGE_ATTR void M4LabView::project_reference","bool M4LabView::publish_hold")+cut("F10E_STORAGE_ATTR void M4LabView::finish_storage","F10E_STORAGE_ATTR void M4LabView::save_measurement")
tail=r'''
static void init(M4LabView& v,bool same=false){
 v.channel_.start_khz=100000;v.channel_.stop_khz=101000;
 v.file_config_=v.channel_;
 if(!same){v.file_config_.start_khz=105000;v.file_config_.stop_khz=106000;}
 assert(v.buffers_.scratch.incoming.set_view(v.channel_.start_khz,v.channel_.stop_khz));
}
static void report(const char* a,M4LabView& v){
 printf("%s: state=%d job=%d loaded=%u csv_valid=%d archive_ready=%d view=%u..%u ref=%d ref_no=%u ref_dirty=%d projection_requests=%u resume=%u queued_direction=%d status=%s\n",a,int(v.state_),int(v.storage_job_),v.csv_loaded_no_,v.saved_trace_.valid,v.archive_ready_,v.channel_.start_khz,v.channel_.stop_khz,bool(v.plot.ref),v.plot.number,v.plot.ref_dirty,v.patches,v.resumed,v.csv_direction_,v.status.c_str());
}
int main(){
 M4LabView same;init(same,true);same.finish_storage(true);assert(same.plot.ref&&same.csv_loaded_no_==7&&same.patches==0);report("cold read same view",same);
 M4LabView diff;init(diff);diff.finish_storage(true);assert(diff.plot.ref&&diff.channel_.start_khz==105000&&diff.patches==1);report("cold read diff view succeeds",diff);
 M4LabView fail;init(fail);fail.fail_projection=true;fail.finish_storage(true);assert(fail.saved_trace_.valid&&!fail.archive_ready_&&!fail.plot.ref&&fail.csv_loaded_no_==7);report("cold first read accepted then projection fails",fail);
 M4LabView prior;init(prior);prior.saved_trace_.valid=true;prior.saved_trace_.config=prior.channel_;prior.saved_trace_.set_view(prior.channel_.start_khz,prior.channel_.stop_khz);prior.plot.ref=&prior.saved_trace_;prior.plot.number=3;
 prior.fail_projection=true;prior.finish_storage(true);assert(prior.plot.ref==&prior.saved_trace_&&prior.plot.number==3&&prior.csv_loaded_no_==7&&prior.plot.ref->config.start_khz==105000&&!prior.plot.ref_dirty);report("old ref pointer overwritten without relabel/repaint on projection fail",prior);
 M4LabView busy;init(busy,true);busy.csv_direction_=1;busy.finish_storage(true);assert(busy.csv_direction_==1);report("pending encoder replay after read",busy);
 M4LabView cancel;init(cancel);cancel.resume_after_storage_=true;cancel.finish_storage(false);assert(cancel.resumed==1&&cancel.live_running_);report("STOP-as-cancel resumes prior live",cancel);
}
'''
with tempfile.TemporaryDirectory() as tmp:
 p=Path(tmp)/'test.cpp';p.write_text(prefix+funcs+tail)
 for opts in [['-O2'],['-O1','-g','-fsanitize=undefined','-fno-sanitize-recover=all']]:
  out=Path(tmp)/'test';subprocess.run(['g++','-std=c++17','-I'+str(src),'-I'+str(src.parent/'p07a'),'-I'+str(src.parent/'a04_f3'),*opts,str(p),'-o',str(out)],check=True)
  subprocess.run([str(out)],check=True)

"""Extract actual UI entry points and FatFs sink from main.cpp; test on stubbed I/O."""
import pathlib, subprocess, tempfile, sys
base=pathlib.Path(__file__).resolve().parent
s=(base/'main.cpp').read_text()
def cut(a,b):return s[s.index(a):s.index(b,s.index(a))]
sink=cut('static F10E_STORAGE_ATTR bool write_exact','// The stock SDK retains absolute Hz.')
buttons=cut('__attribute__((noipa)) void M4LabView::button_selected','void M4LabView::visibility')
stop=cut('void M4LabView::stop(){','__attribute__((noipa)) void M4LabView::flush_due')
pre=r'''
#include <cassert>
#include <cstring>
#include <cstdio>
#include <string>
#include <vector>
#include "native_csv.hpp"
#define F10E_STORAGE_ATTR
namespace neptun_a05 {constexpr unsigned csv_none=10000;}
using UINT=unsigned;
constexpr unsigned FR_OK=0;
struct FIL {std::string bytes;int calls=0;bool fail=false,short_write=false;};
static unsigned f_write(FIL* f,const void* data,unsigned n,UINT* count){++f->calls;if(f->fail)return 1;*count=f->short_write?n-1:n;f->bytes.append((const char*)data,*count);return 0;}
enum class LabState {Cold,Live,Error,Stopped};
struct Button{void focus(){}};
struct M4LabView {
  enum class StorageJob {Idle,Busy};StorageJob storage_job_=StorageJob::Idle;
  Button start_button,exit_button,setup_button,setup_save;
  struct Pending{bool active(){return false;}void cancel(){}}csv_pending_;
  int csv_direction_=0;bool setup_=false,record_open_=false,resume_after_storage_=false,live_running_=true,hold_=false,captured_valid_=true,hold_capture_=false;
  LabState state_=LabState::Live;neptun_config::Channel channel_{},captured_config_{};bool fail_capture=false;
  unsigned hold_raw_no_=32,save_count=0,start_count=0,stop_count=0,close_count=0;std::string note;
  void set_note(const char* n){note=n;}void setup_close(){++close_count;setup_=false;}void setup_open(){setup_=true;}
  void finish_storage(bool){storage_job_=StorageJob::Idle;}void flush_settings(){}
  bool storage_idle(){return storage_job_==StorageJob::Idle;}
  void stop_live(){if(record_open_){record_open_=false;captured_valid_=false;hold_capture_=false;}live_running_=false;state_=LabState::Stopped;++stop_count;}
  void start(){++start_count;live_running_=true;}
  void save_measurement(){++save_count;if(hold_capture_){assert(!hold_);if(!fail_capture){record_open_=true;live_running_=true;}}}
  void set_messages(const char* a,const char* b){note=std::string(a)+b;}
  void button_selected(Button& b);void stop();void full_snapshot();
};
'''
tail=r'''
struct TextSink{std::string bytes;bool operator()(const char* s,unsigned n){bytes.append(s,n);return true;}};
static unsigned batches(){
  using namespace neptun_khz;
  neptun_config::Channel c;c.start_khz=90000;c.stop_khz=110000;c.fft_shift=3;
  constexpr unsigned n=2048;uint8_t bins[n];for(unsigned i=0;i<n;++i)bins[i]=i%81;
  TextSink ref;CsvWriter w0,w1;
  assert(w0.begin(ref,c,neptun_config::sample_rate(c)));assert(w0.append(ref,0,bins,n,1,1));assert(w0.finish(ref,true));
  FIL f;char output[1024];FileSink h{&f,output};assert(w1.begin(h,c,neptun_config::sample_rate(c)));assert(h.flush());
  do {FileSink slice{&f,output};for(unsigned step=0;step<3;++step){assert(w1.append(slice,0,bins,n,1,1,64));if(!w1.partial())break;}assert(slice.flush());}while(w1.partial());
  assert(w1.finish(h,true)&&h.flush()&&f.bytes==ref.bytes);
  unsigned calls=f.calls;
  FIL old;char oldbuf[512];BaselineFileSink prior{&old,oldbuf};CsvWriter w2;
  assert(w2.begin(prior,c,neptun_config::sample_rate(c))&&prior.flush());
  do {BaselineFileSink step{&old,oldbuf};assert(w2.append(step,0,bins,n,1,1,64)&&step.flush());}while(w2.partial());
  assert(w2.finish(prior,true)&&prior.flush()&&old.bytes==ref.bytes);
  printf("CI103 original writes %d; new writes %u; byte identical %zu B\n",old.calls,calls,f.bytes.size());
  FIL bad;FileSink t{&bad,output};bad.short_write=true;assert(t("x",1)&&!t.flush());bad.short_write=false;bad.fail=true;assert(t("x",1)&&!t.flush());
  return calls;
}
int main(){
  M4LabView v;v.channel_.start_khz=100000;v.channel_.stop_khz=140000;
  v.button_selected(v.start_button);
  assert(v.stop_count==1&&v.save_count==1&&!v.hold_&&!v.captured_valid_&&v.live_running_&&v.record_open_&&v.hold_capture_);
  // FULL while a confirmed HOLD capture is active cannot duplicate it.
  v.button_selected(v.exit_button);assert(v.save_count==1&&v.record_open_);
  v.setup_=true;v.button_selected(v.exit_button);assert(!v.setup_&&v.close_count==1&&v.save_count==1);
  v.button_selected(v.start_button);assert(!v.record_open_&&!v.hold_&&!v.live_running_&&!v.hold_capture_&&v.save_count==1);
  v.button_selected(v.exit_button);assert(v.save_count==2&&v.live_running_&&v.hold_capture_&&v.record_open_);
  // Model completion publication: only now is full-bin HOLD valid.
  v.record_open_=v.hold_capture_=v.live_running_=false;v.hold_=v.captured_valid_=true;v.hold_raw_no_=42;
  unsigned stopped=v.stop_count;v.button_selected(v.exit_button);
  assert(v.note=="HOLD READY / CSV"&&v.save_count==2&&v.stop_count==stopped);
  v.channel_.stop_khz=v.channel_.start_khz+1000;
  v.button_selected(v.exit_button);assert(v.save_count==2&&v.hold_raw_no_==42&&v.hold_);
  M4LabView fail;fail.channel_.start_khz=100000;fail.channel_.stop_khz=140000;fail.fail_capture=true;
  fail.button_selected(fail.start_button);
  assert(fail.save_count==1&&!fail.hold_&&!fail.captured_valid_&&!fail.live_running_&&!fail.hold_capture_&&!fail.record_open_);
  M4LabView narrow;narrow.channel_.start_khz=100000;narrow.channel_.stop_khz=101000;
  narrow.button_selected(narrow.start_button);assert(narrow.hold_&&narrow.captured_valid_&&narrow.save_count==0);
  narrow.button_selected(narrow.exit_button);assert(narrow.save_count==0);
  printf("F178B STORAGE: UI STOP/FULL/BACK + recording guards PASS; byte exact CSV; short-write/error rejected; 1024-byte staging write calls %u\n",batches());
}
'''
with tempfile.TemporaryDirectory() as t:
  src=pathlib.Path(t)/'actual.cpp';exe=pathlib.Path(t)/'test'
  original=subprocess.check_output(['git','show','160166e53dd35422d9dfbde8ff1d0cbc2d8320a3:neptun_hackrf_sdk/a05_spectrum_f6/main.cpp'],cwd=base,text=True)
  baseline=original[original.index('struct FileSink {'):original.index('// The stock SDK retains absolute Hz.')].replace('struct FileSink {','struct BaselineFileSink {')
  src.write_text(pre+sink+baseline+buttons+stop+tail)
  for flags in [['-O2'],['-O1','-g','-fsanitize=undefined','-fno-sanitize-recover=all']]:
    subprocess.run(['g++','-std=c++17','-I'+str(base),*flags,str(src),'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)

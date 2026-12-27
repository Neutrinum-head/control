"""Actual archive client, actual M4 CSV Service and synthetic FatFs, no RF/SDK."""
import pathlib, subprocess, tempfile
lane=pathlib.Path(__file__).resolve().parent
s=(lane/'main.cpp').read_text()
def cut(a,b):return s[s.index(a):s.index(b,s.index(a))]
pre=r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <map>
#include <new>
#include <vector>
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
namespace neptun_config_wire{constexpr unsigned offset=432;}
#include "csv_wire.hpp"
#include "native_csv_service.hpp"
#include "native_ui.hpp"
#include "native_setup_cursor.hpp"
#define F10E_STORAGE_ATTR
#define F10E_UI_ATTR
#define MS2ST(x) x
using TCHAR=char16_t;using BYTE=unsigned char;using UINT=unsigned;using FRESULT=int;
constexpr int FR_OK=0,FR_EXIST=1,FR_NO_FILE=2,FR_NO_PATH=3,FR_DISK_ERR=4,FA_READ=0,FA_WRITE=1,FA_CREATE_NEW=2,AM_DIR=16;
using Name=std::u16string;
std::map<Name,std::string> sd;
struct FIL{Name name;unsigned pos=0;bool open=false;};
struct DIR{unsigned i=0;};struct FILINFO{char16_t fname[32]{};int fattrib=0;uint16_t fdate=0;};
bool fail_rename=false,fail_dir_read=false,fail_dir_close=false,fail_seek=false,short_write=false,fail_dir=false,fail_sync=false,fail_close=false,fail_tmp_read=false,fail_tmp_open=false;unsigned now=0;
unsigned chTimeNow(){return now++;}
bool tmp(const Name& n){return n.size()>4&&n.substr(n.size()-4)==u".tmp";}
int f_open(FIL* f,const TCHAR* p,int flags){assert(!f->open);Name n(p);if(flags&FA_CREATE_NEW){if(sd.count(n))return FR_EXIST;sd[n]={};}else if(!sd.count(n))return FR_NO_FILE;
 if(!(flags&FA_CREATE_NEW)&&tmp(n)&&fail_tmp_open)return FR_DISK_ERR;
 f->name=n;f->pos=0;f->open=true;return FR_OK;}
int f_close(FIL* f){assert(f->open);f->open=false;if(fail_close){fail_close=false;return FR_DISK_ERR;}return FR_OK;}
int f_sync(FIL*){return fail_sync?FR_DISK_ERR:FR_OK;}
int f_unlink(const TCHAR* n){sd.erase(Name(n));return FR_OK;}
int f_rename(const TCHAR* a,const TCHAR* b){if(fail_rename||!sd.count(a))return FR_DISK_ERR;if(sd.count(b))return FR_EXIST;sd[b]=sd[a];sd.erase(a);return FR_OK;}
unsigned f_size(FIL* f){assert(f->open);return sd.at(f->name).size();}
unsigned f_tell(FIL* f){return f->pos;}
int f_lseek(FIL* f,unsigned i){if(fail_seek||i>f_size(f))return FR_DISK_ERR;f->pos=i;return FR_OK;}
int f_read(FIL* f,void* d,unsigned n,UINT* got){assert(f->open);if(tmp(f->name)&&fail_tmp_read)return FR_DISK_ERR;
 const auto& data=sd.at(f->name);*got=std::min<unsigned>(n,data.size()-f->pos);std::memcpy(d,data.data()+f->pos,*got);f->pos+=*got;return FR_OK;}
int f_write(FIL* f,const void* d,unsigned n,UINT* got){assert(f->open&&f->pos==sd.at(f->name).size());*got=short_write&&n?n-1:n;sd.at(f->name).append((const char*)d,*got);f->pos+=*got;return FR_OK;}
int f_opendir(DIR* d,const TCHAR*){d->i=0;return fail_dir?FR_DISK_ERR:FR_OK;}
int f_readdir(DIR* d,FILINFO* e){e->fname[0]=0;if(fail_dir_read)return FR_DISK_ERR;if(d->i>=sd.size())return FR_OK;auto it=sd.begin();std::advance(it,d->i++);auto n=it->first.substr(it->first.rfind(u'/')+1);std::memcpy(e->fname,n.c_str(),2*(n.size()+1));return FR_OK;}
int f_closedir(DIR*){return fail_dir_close?FR_DISK_ERR:FR_OK;}
enum class LabState{Cold,Live,Stopped,Error};
struct FileSink{FIL* f;char* buf;bool flush(){return true;}};
struct Recording{bool finish(FileSink&,bool){return true;} bool append(FileSink&,unsigned,const uint8_t*,unsigned,unsigned,unsigned,unsigned){return true;}bool partial(){return false;}unsigned partial_rows(){return 0;}};
struct Button{void focus(){}void set_text(const char*){}};
struct M4LabView{
 enum class StorageJob{Idle,Wide,Narrow,ReadCompare,ProjectHold,ProjectRef};
 StorageJob storage_job_=StorageJob::Idle;
 bool live_running_=false,owned_=false,live_quiet_=false,rx_enabled_=false,record_open_=false,archive_ready_=false,archive_parser_ready_=false,archive_write_=false,archive_read_=false,
      resume_after_storage_=false,hold_=false,captured_valid_=false,setup_=false,archive_menu_=false,csv_auto_=false,pending_=false;
 LabState state_=LabState::Cold;
 unsigned csv_request_=0,archive_rows_=0,committed_rows_=0,archive_pos_=0,archive_end_=0,archive_no_=neptun_a05::csv_none,archive_candidate_=neptun_a05::csv_none,hold_raw_no_=neptun_a05::csv_none;
 uint16_t csv_open_no_=0,csv_loaded_no_=0;unsigned csv_file_no_=0;
 int csv_direction_=0,setup_delta_=0;bool setup_select_=false;neptun_a05::CsvDeferred csv_pending_{};
 unsigned export_index_=0,project_end_=0,project_seq_=0;neptun_khz::Grid grid_{};
 neptun_config::Channel channel_{},captured_config_{},target_view_{};
 neptun_a05::Markers markers_{},target_markers_{};
 neptun_a05::SavedTrace saved_trace_{},staged_ref_{};
 struct Buffers{FIL record_file,cache_input;neptun_a05::ArchiveBlock archive_block{};struct{unsigned seq=0,tick=0;}export_tile;uint8_t captured_bins[2048];
 union Scratch{char output[1024];neptun_a05::SavedTrace incoming;Scratch():incoming{}{};}scratch;}buffers_;
 struct Plot{
  const neptun_a05::SavedTrace* ref=nullptr;unsigned number=0;bool waiting=false;
  void fail_wait(){waiting=false;}
  void set_channel(const neptun_config::Channel&){}void set_markers(const neptun_a05::Markers&){}
  void clear_quick(){}
  void reference_trace(const neptun_a05::SavedTrace* p,unsigned n=0){ref=p;number=n;waiting=false;}
  void message(int,std::string_view){}
 }plot;
 Button start_button,setup_grid,setup_save,setup_button;
 struct Diag{bool model_ok=true;}captured_diag_;
 struct Captured{unsigned seq=0,tick=0;}captured_;
 Recording recording_;
 std::string note,status;
 void set_note(const char* a){note=a;}void csv_status(const char* a){note=a;}void set_messages(const char* a,const char* b){status=a;note=b;}
 void archive_menu(bool v){archive_menu_=v;}void sync_run_button(){}void live_fault(){state_=LabState::Error;}
 bool close_record(){return true;}void csv_file_note(){}
 bool publish_hold(){return true;}bool read_hold_tile(unsigned){return false;}
 void project_hold(const neptun_config::Channel&,const neptun_a05::Markers&){}
 void mark_settings_dirty(){}void invalidate_measurement(const neptun_config::Channel&){}
 void stop_live(bool){live_running_=rx_enabled_=pending_=false;live_quiet_=owned_;}
 void measure_live(bool,bool){live_running_=true;}
 void ensure_image(){owned_=live_quiet_=true;}
 const char* live_block_reason()const{return nullptr;}
 bool storage_idle()const;
 bool retire_for_archive(bool);void archive_open_error(const char*,bool);
 void stage_view(const neptun_config::Channel&,const neptun_a05::Markers&);void adopt_target_view();void attach_saved_reference();
 bool begin_archive_job(StorageJob,const neptun_config::Channel&,neptun_csv_wire::Packet&);
 bool open_csv(unsigned);void browse_csv(int);
 void project_reference(const neptun_config::Channel&,const neptun_a05::Markers&,bool);
 bool project_cached(const neptun_config::Channel&);
 void start_storage(const char* a){status=a;}
 void finish_storage(bool,const char* reason=nullptr);void storage_step();void storage_progress(const char*,unsigned);
 void discard_archive();void discard_candidate();void remove_archive(unsigned&);bool make_archive(unsigned);
 bool cache_rows(const uint8_t*,unsigned,bool=false);
 unsigned service_seq=0;uint8_t cache[128]{};neptun_csv_wire::Service parser{nullptr,0};
 bool csv_rpc(neptun_csv_wire::Packet& p,unsigned op,const uint8_t* data=nullptr,unsigned n=0){
  neptun_csv_wire::Packet q{};q.seq=++csv_request_;q.op=op;q.n=n;
  for(unsigned i=0;i<n;++i)q.data[i]=data[i];
  return parser.execute(q,p)&&p.n&&p.data[0]==1;
 }
};
'''
funcs=cut("static __attribute__((noipa)) void accumulate_delta","class SpectrumPlot")+cut("static F10E_STORAGE_ATTR bool write_exact","// FatFs may bypass")+cut("static F10E_STORAGE_ATTR bool read_exact","static bool read_exact_close")+cut("F10E_STORAGE_ATTR bool M4LabView::storage_idle()","F10E_STORAGE_ATTR void M4LabView::load_settings()")+cut("static constexpr char16_t csv_path_template","// Invoke the existing synchronous message")+cut("// Search filenames only, not payloads.","__attribute__((noipa)) void M4LabView::mark_settings_dirty")+cut("F10E_STORAGE_ATTR void M4LabView::archive_open_error","bool M4LabView::publish_hold")+cut("F10E_STORAGE_ATTR void M4LabView::storage_progress","F10E_STORAGE_ATTR void M4LabView::save_measurement")
tail=r'''
struct Sink{std::string bytes;bool operator()(const char* p,unsigned n){bytes.append(p,n);return true;}};
void file(unsigned number,unsigned lo,unsigned hi){
 neptun_config::Channel c;c.start_khz=lo;c.stop_khz=hi;
 Sink sink;neptun_khz::CsvWriter w;assert(w.begin(sink,c,neptun_config::sample_rate(c)));
 uint8_t bins[256];for(unsigned i=0;i<256;++i)bins[i]=i%81;
 assert(w.append(sink,0,bins,256,1,1));assert(w.finish(sink,true));
 char16_t path[sizeof(csv_path_template)/2];csv_filename(path,number);sd[path]=sink.bytes;
}
void pump(M4LabView& v){for(unsigned i=0;i<10000&&v.storage_job_!=M4LabView::StorageJob::Idle;++i)v.storage_step();assert(v.storage_job_==M4LabView::StorageJob::Idle);}
bool exists(unsigned n){char16_t path[sizeof(csv_path_template)/2];csv_filename(path,n,2);return sd.count(path);}
int main(){
 sd.clear();file(3,100000,101000);file(7,105000,106000);
 M4LabView v;v.channel_.start_khz=100000;v.channel_.stop_khz=101000;
 assert(v.open_csv(3));pump(v);assert(v.saved_trace_.valid&&v.csv_loaded_no_==3&&v.archive_ready_&&v.plot.number==3&&exists(3));
 auto orig=v.saved_trace_;auto old=v.archive_no_;
 assert(v.open_csv(7));fail_sync=true;pump(v);fail_sync=false;
 assert(v.saved_trace_.valid&&v.saved_trace_.view_lo==orig.view_lo&&v.saved_trace_.config.start_khz==100000&&v.csv_loaded_no_==3&&v.plot.number==3&&v.channel_.start_khz==100000&&v.archive_ready_&&v.archive_no_==old&&exists(old)&&exists(7)&&!v.csv_auto_&&v.archive_candidate_==neptun_a05::csv_none);
 auto c=v.channel_;c.start_khz+=100;c.stop_khz-=100;v.project_reference(c,v.markers_,false);assert(v.csv_pending_.number==3&&!v.csv_auto_&&v.note=="REOPEN REF"&&v.archive_no_==old&&exists(old));
 assert(v.open_csv(3));pump(v);assert(v.csv_loaded_no_==3&&v.archive_parser_ready_&&!exists(old));old=v.archive_no_;
 v.project_reference(c,v.markers_,false);pump(v);
 assert(v.channel_.start_khz==100100&&v.saved_trace_.view_lo==100100&&v.csv_loaded_no_==3&&exists(old));
 // Compare newly projected columns against a fresh actual decoder of same CSV
 // into the requested viewport, independent of binary cache and parser state.
 char16_t origpath[sizeof(csv_path_template)/2];csv_filename(origpath,3);
 neptun_a05::SavedTrace expected{};expected.set_view(c.start_khz,c.stop_khz);
 neptun_khz::CsvDecoder decoder(expected);decoder.restart(c.start_khz,c.stop_khz);
 const auto& bytes=sd.at(origpath);assert(decoder.feed(bytes.data(),bytes.size())&&decoder.finish());
 assert(std::memcmp(expected.level,v.saved_trace_.level,sizeof(expected.level))==0);
 for(unsigned i=0;i<neptun_khz::columns;++i)if(expected.level[i]!=255)assert(expected.key[i]==v.saved_trace_.key[i]);
 fail_close=true;assert(v.open_csv(7));pump(v);assert(v.note=="");assert(v.csv_loaded_no_==3&&exists(old));
 fail_sync=true;assert(v.open_csv(7));pump(v);fail_sync=false;assert(v.csv_loaded_no_==3&&exists(old));
 // Re-open old parser, then fail projection of old itself. Preserve
 // committed metadata and temp file; explicit reopen makes it usable again.
 assert(v.open_csv(3));pump(v);old=v.archive_no_;
 auto zoom=v.channel_;zoom.start_khz+=100;zoom.stop_khz-=100;
 v.project_reference(zoom,v.markers_,false);
 assert(v.storage_job_==M4LabView::StorageJob::ProjectRef);fail_tmp_read=true;pump(v);fail_tmp_read=false;
 assert(v.csv_loaded_no_==3&&v.archive_no_==old&&exists(old)&&!v.archive_parser_ready_);
 assert(v.open_csv(3));pump(v);old=v.archive_no_;
 v.project_reference(zoom,v.markers_,false);
 assert(v.storage_job_==M4LabView::StorageJob::ProjectRef);fail_close=true;pump(v);assert(v.csv_loaded_no_==3&&exists(old)&&v.status=="CSV CLOSE ERROR");
 assert(v.open_csv(7));pump(v);assert(v.csv_loaded_no_==7&&v.plot.number==7&&v.channel_.start_khz==105000&&v.archive_ready_&&!exists(old)&&exists(v.archive_no_));
 v.archive_menu_=true;fail_dir=true;v.browse_csv(1);fail_dir=false;assert(v.note=="SD DIR ERR"&&!v.csv_auto_&&v.csv_loaded_no_==7&&exists(v.archive_no_));
 // All directory failure classes preserve reference and suppress auto action.
 fail_dir_read=true;v.browse_csv(1);fail_dir_read=false;assert(v.note=="SD DIR ERR"&&!v.csv_auto_&&v.csv_loaded_no_==7);
 fail_dir_close=true;v.browse_csv(1);fail_dir_close=false;assert(v.note=="SD DIR ERR"&&!v.csv_auto_&&v.csv_loaded_no_==7);
 old=v.archive_no_;const auto before=v.saved_trace_;const auto before_ch=v.channel_;
 char16_t cache_name[sizeof(csv_path_template)/2];csv_filename(cache_name,old,2);const auto cache_bytes=sd.at(cache_name);
 assert(!v.open_csv(9998));assert(v.csv_loaded_no_==7&&v.archive_no_==old&&sd.at(cache_name)==cache_bytes&&v.note=="CSV OPEN ERROR");
 assert(v.open_csv(3));short_write=true;pump(v);short_write=false;
 assert(v.csv_loaded_no_==7&&v.archive_no_==old&&sd.at(cache_name)==cache_bytes&&v.saved_trace_.view_lo==before.view_lo&&v.channel_.start_khz==before_ch.start_khz);
 // Each cache projection failure must preserve the entire previous record.
 assert(v.open_csv(7));pump(v);old=v.archive_no_;
 auto verify_cache_error=[&](){
    assert(v.csv_loaded_no_==7&&v.archive_no_==old&&exists(old)&&v.channel_.start_khz==105000&&v.saved_trace_.view_lo==105000);
 };
 auto next=v.channel_;next.start_khz+=50;next.stop_khz-=50;
 fail_tmp_open=true;v.project_reference(next,v.markers_,false);fail_tmp_open=false;verify_cache_error();
 assert(v.open_csv(7));pump(v);old=v.archive_no_;csv_filename(cache_name,old,2);
 fail_seek=true;v.project_reference(next,v.markers_,false);fail_seek=false;verify_cache_error();
 assert(v.open_csv(7));pump(v);old=v.archive_no_;csv_filename(cache_name,old,2);
 sd[cache_name][0]^=1;const auto bad_cache=sd[cache_name];
 v.project_reference(next,v.markers_,false);pump(v);verify_cache_error();assert(sd.at(cache_name)==bad_cache);
 assert(v.open_csv(7));pump(v);old=v.archive_no_;csv_filename(cache_name,old,2);
 sd[cache_name].pop_back();const auto truncated=sd[cache_name];
 v.project_reference(next,v.markers_,false);pump(v);verify_cache_error();assert(sd.at(cache_name)==truncated);
 old=v.archive_no_;assert(v.open_csv(neptun_a05::csv_off));assert(!v.saved_trace_.valid&&!v.plot.ref&&!exists(old));
 M4LabView live;live.channel_.start_khz=100000;live.channel_.stop_khz=101000;live.owned_=live.live_running_=live.rx_enabled_=true;
 assert(live.open_csv(7));pump(live);assert(live.live_running_&&live.channel_.start_khz==100000&&live.saved_trace_.view_lo==100000&&live.saved_trace_.config.start_khz==105000);
 printf("F178D IMPLICIT COLD + LIVE explicit viewport: actual archive methods + service: atomic replacement, cache-open/read/sync/close rollback, exact levels/keys, old zoom, commit, directory failure, explicit REF OFF PASS\n");
}
'''
with tempfile.TemporaryDirectory() as tmp:
 p=pathlib.Path(tmp)/'test.cpp';p.write_text(pre+funcs+tail)
 for flags in [['-O2'],['-O1','-g','-fsanitize=undefined','-fno-sanitize-recover=all']]:
  out=pathlib.Path(tmp)/'test'
  subprocess.run(['g++','-std=c++17','-I'+str(lane),'-I'+str(lane.parent/'p07a'),'-I'+str(lane.parent/'a04_f3'),*flags,str(p),'-o',str(out)],check=True)
  subprocess.run([str(out)],check=True)

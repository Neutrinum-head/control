// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "session.hpp"
#include "log_batch.hpp"
#include "archive_stream.hpp"
#include "ff.h"
#include "rtc_time.hpp"
#include <cstdio>
namespace ui::external_app::neptun_ui_lab::hunter_pro::p03 {
static_assert(sizeof(TCHAR)==2,"pinned FatFs UTF16 configuration");
static inline const TCHAR* fat_path(const char16_t* p){return reinterpret_cast<const TCHAR*>(p);}
// Read civil RTC without formatting or a filesystem operation.
static inline ArchiveClock archive_clock_now(){
    const auto r=rtc_time::now();
    if(uint32_t(r.year())<2020||uint32_t(r.year())>2099||uint32_t(r.month())<1||uint32_t(r.month())>12||uint32_t(r.day())<1||uint32_t(r.day())>31||uint32_t(r.hour())>=24||uint32_t(r.minute())>=60||uint32_t(r.second())>=60)return {};
    const ArchiveClock t{uint32_t(r.year())*10000u+uint32_t(r.month())*100u+uint32_t(r.day()),
        uint32_t(r.hour())*10000u+uint32_t(r.minute())*100u+uint32_t(r.second())};
    return t.valid_or_unknown()?t:ArchiveClock{};
}
// No std::filesystem / std::u16string instantiation in the external image.
// File lifetime is bounded to stopped-side operations. Check close as well
// as sync; the destructor handles failure paths without discarding RAM.
class FatFile {
public:
    FatFile()=default;
    FatFile(const FatFile&)=delete;
    FatFile& operator=(const FatFile&)=delete;
    ~FatFile(){if(open_)(void)f_close(&file_);}
    bool open(const TCHAR* p,BYTE mode){if(open_)return false;result_=f_open(&file_,p,mode);open_=result_==FR_OK;return open_;}
    bool write(const void* p,UINT n){UINT done=0;if(!open_)return false;result_=f_write(&file_,p,n,&done);return result_==FR_OK&&done==n;}
    bool read(void* p,UINT n){UINT done=0;if(!open_)return false;result_=f_read(&file_,p,n,&done);return result_==FR_OK&&done==n;}
    bool finish(){if(!open_)return false;result_=f_sync(&file_);if(result_!=FR_OK)return false;result_=f_close(&file_);if(result_!=FR_OK)return false;open_=false;return true;}
    bool close_read(){
        if(!open_)return false;
        result_=f_close(&file_);open_=false;return result_==FR_OK;
    }
    unsigned error()const{return result_==FR_OK?99u:unsigned(result_);} // 99 = local validation/short transfer
    // A failed marker belongs to this writer only after exclusive creation.
    // Resume at the first unwritten byte. Never truncate a different prefix.
    bool complete_marker(const uint32_t (&id)[3]){
        const auto n=f_size(&file_);
        uint8_t prior[sizeof id];
        if(n>sizeof id||(n&&(!read(prior,UINT(n))||std::memcmp(prior,id,n))))return false;
        return (n==sizeof id||write(reinterpret_cast<const uint8_t*>(id)+n,UINT(sizeof id-n)))&&finish();
    }
    bool size_is(UINT n)const{return open_&&f_size(&file_)==n;}
    // Single open FIL: do not seek past end or accept a stale offset.
    bool seek_verified(uint32_t off){
        if(!open_||f_size(&file_)!=off)return false;
        result_=f_lseek(&file_,off);return result_==FR_OK&&f_tell(&file_)==off;
    }
    bool write(const char* p,uint32_t n,uint32_t& written){
        UINT done=0;written=0;if(!open_||uint32_t(UINT(n))!=n)return false;
        result_=f_write(&file_,p,UINT(n),&done);written=done;return result_==FR_OK;
    }
    bool sync(){if(!open_)return false;result_=f_sync(&file_);return result_==FR_OK;}
    // Never extend the file or discard a committed prefix. Any sticky FatFs
    // error that prevents verified rollback latches recovery_required.
    bool rollback_verified(uint32_t off){
        if(!open_||f_size(&file_)<off)return false;
        result_=f_lseek(&file_,off);if(result_!=FR_OK||f_tell(&file_)!=off)return false;
        result_=f_truncate(&file_);return result_==FR_OK&&f_size(&file_)==off&&sync();
    }
private:FIL file_{};bool open_=false;FRESULT result_=FR_OK;
};
// Continuous log transport. One owner and one newly created file per session.
// The caller must retain each pending batch until append returns committed.
// This class is not yet called by the RX owner; never do FatFs I/O in DSP/ISR.
class ContinuousFile {
public:
    bool begin(const TCHAR* path){if(active_||!file_.open(path,FA_WRITE|FA_CREATE_NEW))return false;journal_={};active_=true;return true;}
    neptun_f89::BatchResult append(const char* bytes,uint32_t n,uint32_t rows){
        if(!active_)return neptun_f89::BatchResult::invalid;
        return journal_.append(file_,bytes,n,rows);
    }
    bool finish(){if(!active_||journal_.recovery_required||!file_.finish())return false;active_=false;return true;}
    uint32_t committed_bytes()const{return journal_.committed_end;}
    uint32_t committed_rows()const{return journal_.committed_rows;}
    bool recovery_required()const{return journal_.recovery_required;}
private:FatFile file_{};neptun_f89::BatchJournal journal_{};bool active_=false;
};
// Framed observation journal transport. Does not open, write, or close from
// M4, ISR, or the paint path. Owner must establish the quiescent boundary.
// A new .tmp file is never renamed before a committed footer and close.
class ObservationFile {
public:
    bool begin(const TCHAR* temp,const TCHAR* dest,const Settings& settings){
        if(!settings.valid()||!open_paths(temp,dest))return false;
        phase_=1;return stream_.begin(settings)&&stream_.flush(file_);
    }
    bool begin(const TCHAR* temp,const TCHAR* dest,const ArchivePrefix& prefix){
        if(!open_paths(temp,dest))return false;
        // Failed prefix stays a .tmp; never finalize it as a complete journal.
        phase_=3;
        if(!stream_.begin_prefix(prefix,file_)){
            // No acquisition has started. If rollback and close are confirmed,
            // allow another START with a fresh name; preserve the .tmp for audit.
            if(!file_.recovery_required()&&file_.finish())phase_=0;
            return false;
        }
        phase_=1;return true;
    }
private:
    bool open_paths(const TCHAR* temp,const TCHAR* dest){
        if(phase_!=0)return false;
        unsigned n=0;while(n<79&&temp[n])++n;if(n==79)return false;
        unsigned m=0;while(m<79&&dest[m])++m;if(m==79)return false;
        if(f_stat(temp,nullptr)!=FR_NO_FILE||f_stat(dest,nullptr)!=FR_NO_FILE)return false;
        if(!file_.begin(temp))return false;
        for(unsigned i=0;i<=n;++i)temp_[i]=temp[i];
        for(unsigned i=0;i<=m;++i)dest_[i]=dest[i];
        return true;
    }
public:
    bool stage_origin(ArchiveClock before,ArchiveClock after){return phase_==1&&stream_.stage_origin(before,after);}
    bool stage_live_settings(uint32_t sequence,uint32_t epoch,const Settings& s){return phase_==1&&stream_.stage_live_settings(sequence,epoch,s);}
    bool stage(const p02::Observation& e,uint32_t merge){return phase_==1&&stream_.stage(e,merge);}
    bool full()const{return stream_.full();}
    bool can_stage()const{return phase_==1&&stream_.can_stage();}
    bool pending()const{return stream_.pending();}
    bool exhausted()const{return phase_==1&&stream_.exhausted();}
    bool flush_quiescent(){return phase_==1&&stream_.flush(file_);}
    bool active()const{return phase_!=0;}
    bool recovery_required()const{return phase_==3||file_.recovery_required();}
    uint32_t observations()const{return stream_.observations();}
    bool finish_quiescent(uint32_t duration,uint32_t fifo,uint32_t omitted,uint32_t detector,uint32_t reason){
        if(phase_==0||phase_==3)return false;
        if(phase_==1){
            if(!stream_.flush(file_))return false;
            if(stream_.phase()==ArchiveStream::Phase::open){if(!stream_.end(duration,fifo,omitted,detector,reason))return false;}
            if(!stream_.flush(file_)||stream_.phase()!=ArchiveStream::Phase::closed||!file_.finish())return false;
            phase_=2;
        }
        if(phase_==2||phase_==5){
            const TCHAR* leaf=dest_;
            for(const TCHAR* k=dest_;*k;++k)if(*k=='/')leaf=k+1;
            TCHAR p[80];fac::marker_path(p,0,leaf);
            uint32_t id[3]={stream_.committed_frames(),stream_.fingerprint(),0};
            id[2]=ArchiveEntry::crc(reinterpret_cast<const uint8_t*>(id),8);
            FatFile marker;
            if(!marker.open(p,FA_READ|FA_WRITE|(phase_==2?FA_CREATE_NEW:FA_OPEN_EXISTING)))return false;
            phase_=5;
            if(!marker.complete_marker(id))return false;
            phase_=4;
        }
        if(f_rename(temp_,dest_)!=FR_OK)return false;
        phase_=0;return true;
    }
private:
    ContinuousFile file_{};ArchiveStream stream_{};TCHAR temp_[80]{},dest_[80]{};uint8_t phase_=0;
};
// Only called on the stopped M0 side. No SD I/O in RX, DSP, retune or paint.
class StateStorageCore{
public:
    bool load(SavedStateV4& scratch_,Settings& settings,IgnoreList& ignores,uint32_t& filters,ManualFilters& manual){
        return restore(scratch_,settings,ignores,filters,manual,3,nullptr);
    }
    bool load(SavedStateV4& v,Settings& s,IgnoreList& ig,uint32_t& mask,ManualFilters& m,neptun_notification::Mode& mode){
        mode=neptun_notification::Mode::off;
        return restore(v,s,ig,mask,m,4,&mode);
    }
    bool known()const{return trusted_;}
    uint32_t generation()const{return current_.generation;}
    bool save(SavedStateV4& scratch_,const Settings& settings,const IgnoreList& ignores,uint32_t filters,const ManualFilters& manual){
        return save_impl(scratch_,settings,ignores,filters,manual,neptun_notification::Mode::off,3);
    }
    bool save(SavedStateV4& scratch_,const Settings& settings,const IgnoreList& ignores,uint32_t filters,const ManualFilters& manual,neptun_notification::Mode mode){
        return save_impl(scratch_,settings,ignores,filters,manual,mode,4);
    }
private:
    bool save_impl(SavedStateV4& scratch_,const Settings& settings,const IgnoreList& ignores,uint32_t filters,const ManualFilters& manual,neptun_notification::Mode mode,unsigned version){
        state_stage_=1;state_result_=99;
        if(!directories(false))return false;
        // An earlier failed load cannot turn defaults into a new generation.
        // Revalidate the media before selecting the inactive slot.
        state_stage_=7;
        Snapshot seen{};
        if(!probe(scratch_,version,seen)||!trusted_||!seen.same(current_))return false;
        scratch_.prepare(seen.generation+1u,settings,ignores,filters,manual,mode);
        state_stage_=6;state_result_=99;if(!scratch_.valid())return false;
        const unsigned target=1-seen.slot;
        {FatFile file;
            state_stage_=2;if(!open_state(file,target,version,FA_WRITE|FA_CREATE_ALWAYS)){state_result_=file.error();return false;}
            state_stage_=3;if(!file.write(&scratch_,version==4?sizeof(scratch_):sizeof(scratch_.prior))){state_result_=file.error();return false;}
            state_stage_=4;if(!file.finish()){state_result_=file.error();return false;}
        }
        const uint32_t g=scratch_.prior.base.generation,c=scratch_.crc;
        state_stage_=5;state_result_=99;
        Snapshot next{};
        if(!probe(scratch_,version,next)||next.slot!=target||next.generation!=g||
           next.crc!=c||next.version!=version)return false;
        current_=next;state_stage_=state_result_=0;return true;
    }
public:
    unsigned state_stage()const{return state_stage_;}
    unsigned state_result()const{return state_result_;}
    ArchiveClock begin(){
        const auto t=archive_clock_now();
        rtc_valid_=t.date!=0;
        if(rtc_valid_)std::snprintf(stamp_,sizeof(stamp_),"%08lu_%06lu",(unsigned long)t.date,(unsigned long)t.time);
        else std::memcpy(stamp_,"RTC_INVALID",12);
        return t;
    }
protected:
    // New files leave all V1/V2 rollback slots untouched.
    __attribute__((noinline,noipa)) static bool open_state(FatFile& file,unsigned slot,unsigned version,BYTE flags){
        if(slot>1||!version||version>4)return false;
        TCHAR path[28];
        constexpr unsigned prefix=sizeof(u"/NEPTUN/HUNTER/STATE")/2-1;
        static_assert(prefix+1+sizeof(u"_A.BIN")/2==28,"bounded state path");
        std::memcpy(path,u"/NEPTUN/HUNTER/STATE",prefix*2);
        unsigned n=prefix;
        if(version!=1)path[n++]=TCHAR('0'+version);
        std::memcpy(path+n,u"_A.BIN",sizeof(u"_A.BIN"));
        path[n+1]=TCHAR('A'+slot);
        return file.open(path,flags);
    }
    struct Snapshot {
        uint32_t generation=0,crc=0;
        uint8_t slot=0,version=0;
        bool same(const Snapshot& b)const{
            return generation==b.generation&&crc==b.crc&&slot==b.slot&&version==b.version;
        }
    };
    bool probe(SavedStateV4& v,unsigned version,Snapshot& best){
        for(;version;--version){
            bool invalid=false;
            for(unsigned slot=0;slot<2;++slot){
                const auto rc=read_slot(slot,v,version);
                if(rc==Read::io)return false;
                if(rc==Read::absent)continue;
                if(rc==Read::invalid){invalid=true;continue;}
                const auto gen=v.prior.base.generation;
                const uint32_t delta=gen-best.generation;
                if(best.version){
                    if(delta==0x80000000u||(!delta&&v.crc!=best.crc))return false;
                    if(!delta||delta>0x80000000u)continue;
                }
                best={gen,v.crc,uint8_t(slot),uint8_t(version)};
            }
            if(best.version)return true;
            if(invalid)return false;
        }
        return true;
    }
    bool restore(SavedStateV4& v,Settings& settings,IgnoreList& ignores,uint32_t& filters,ManualFilters& manual,unsigned version,neptun_notification::Mode* mode){
        current_={};trusted_=false;state_stage_=7;
        if(!probe(v,version,current_))return false;
        if(!current_.version){trusted_=true;state_stage_=0;return false;}
        if(read_slot(current_.slot,v,current_.version)!=Read::valid||v.crc!=current_.crc)return false;
        settings=v.prior.base.settings;ignores=v.prior.base.ignores;filters=v.prior.base.filters;
        manual=v.prior.manual;if(mode)*mode=static_cast<neptun_notification::Mode>(v.sound);
        trusted_=true;state_stage_=state_result_=0;return true;
    }
    bool mkdir(const char16_t* p){const auto r=f_mkdir(fat_path(p));if(r==FR_OK||r==FR_EXIST)return true;state_result_=unsigned(r);return false;}
    bool directories(bool log){return mkdir(u"/NEPTUN")&&mkdir(u"/NEPTUN/HUNTER")&&(!log||mkdir(u"/NEPTUN/HUNTER/LOG"));}
    enum class Read:uint8_t{absent,valid,invalid,io};
    Read read_slot(unsigned slot,SavedStateV4& state,unsigned version){
        FatFile f;
        const UINT length=version==4?sizeof(state):version==3?sizeof(state.prior):sizeof(state.prior.base)-(version==1?sizeof(uint32_t):0u);
        if(!open_state(f,slot,version,FA_READ|FA_OPEN_EXISTING)){
            state_result_=f.error();
            return state_result_==FR_NO_FILE||state_result_==FR_NO_PATH?Read::absent:Read::io;
        }
        if(!f.size_is(length))return f.close_read()?Read::invalid:Read::io;
        if(!f.read(&state,length)||!f.close_read()){state_result_=f.error();return Read::io;}
        if(version<4){
            if(version<3){
                if(!(version==1?state.prior.base.upgrade_legacy():state.prior.base.valid()))return Read::invalid;
                state.prior.upgrade();
            }
            if(!state.prior.valid())return Read::invalid;
            state.upgrade();
        }
        return state.valid()?Read::valid:Read::invalid;
    }
    static bool write(FatFile& f,const char* s,int n,unsigned limit){return n>=0&&unsigned(n)<limit&&f.write(s,unsigned(n));}
    Snapshot current_{};bool trusted_=true;char stamp_[24]{};bool rtc_valid_=false;uint8_t state_stage_=0,state_result_=0;
};
// Owning compatibility adapter for old CSV code and regression oracles.
// The production shared variant borrows storage only during stopped-side calls.
class StateStorage:public StateStorageCore{
public:
    bool load(Settings& s,IgnoreList& i,uint32_t& f,ManualFilters& m){return StateStorageCore::load(scratch_,s,i,f,m);}
    bool load(Settings& s,IgnoreList& i,uint32_t& f,ManualFilters& m,neptun_notification::Mode& a){return StateStorageCore::load(scratch_,s,i,f,m,a);}
    bool save(const Settings& s,const IgnoreList& i,uint32_t f,const ManualFilters& m){return StateStorageCore::save(scratch_,s,i,f,m);}
    bool save(const Settings& s,const IgnoreList& i,uint32_t f,const ManualFilters& m,neptun_notification::Mode a){return StateStorageCore::save(scratch_,s,i,f,m,a);}
private:SavedStateV4 scratch_{};
};
// Legacy stopped-side CSV writer, retained for regression tests.
class Storage:public StateStorage{
public:
    bool log(const CompactSessionStore& store,const IgnoreList& ignores,const Settings& settings,uint32_t lost,uint32_t detector_lost,uint32_t duration){
        if(!directories(true))return false;
        char name[80];TCHAR dest[80],temp[80];
        bool found=false;
        for(unsigned i=0;i<100;++i){
            int n=std::snprintf(name,sizeof(name),"/NEPTUN/HUNTER/LOG/HUNTER_%s_%02u.csv",stamp_,i);
            if(n<0||unsigned(n)>=sizeof(name))return false;
            for(int j=0;j<=n;++j)dest[j]=temp[j]=TCHAR(name[j]);
            temp[n-3]=u't';temp[n-2]=u'm';temp[n-1]=u'p';
            const auto a=f_stat(dest,nullptr),b=f_stat(temp,nullptr);
            if(a==FR_NO_FILE&&b==FR_NO_FILE){found=true;break;}
            if((a!=FR_OK&&a!=FR_NO_FILE)||(b!=FR_OK&&b!=FR_NO_FILE))return false;
        }
        if(!found)return false;
        FatFile file;if(!file.open(temp,FA_WRITE|FA_CREATE_NEW))return false;
        char line[192];
        int n=std::snprintf(line,sizeof(line),"start_rtc,%s,valid,%u,duration_m0_ms,%lu,pipe_lost,%lu,store_lost,%lu,detector_lost,%lu\r\n",
            stamp_,unsigned(rtc_valid_),static_cast<unsigned long>(duration),static_cast<unsigned long>(lost),static_cast<unsigned long>(store.omitted),static_cast<unsigned long>(detector_lost));
        if(!write(file,line,n,sizeof(line)))return false;
        n=std::snprintf(line,sizeof(line),"final_lna,%u,final_vga,%u,final_thr,%u,merge_khz,%lu\r\n",settings.lna,settings.vga,settings.threshold,static_cast<unsigned long>(settings.merge));
        if(!write(file,line,n,sizeof(line)))return false;
        const char header[]="freq_khz,peak_db10fs,background_db10fs,first_rx_ms,last_rx_ms,hits,width_khz,gain_epoch,ignore_at_stop\r\n";
        if(!write(file,header,sizeof(header)-1,sizeof(header)))return false;
        for(unsigned i=0;i<store.count;++i){
            const auto& e=store.rows[i];const auto r=e.snapshot();
            n=std::snprintf(line,sizeof(line),"%lu,%ld,%ld,%lu,%lu,%lu,%lu,%lu,%u\r\n",
                static_cast<unsigned long>(r.khz),static_cast<long>(r.db10),static_cast<long>(e.background()),
                static_cast<unsigned long>(r.tick_ms),static_cast<unsigned long>(r.last_tick_ms),static_cast<unsigned long>(r.hits),
                static_cast<unsigned long>(r.width_khz),static_cast<unsigned long>(e.epoch),unsigned(ignores.find(r.khz)>=0));
            if(!write(file,line,n,sizeof(line)))return false;
        }
        if(!file.finish())return false;
        return f_rename(temp,dest)==FR_OK;
    }
    // Resumable final CSV writer: one owned temporary file, immutable
    // stopped-side snapshot, exact acknowledged offset, and rename only
    // after successful close. Never clears the source store on failure.
    // Distinct from the continuous acquisition journal: RX must be stopped.
    bool log_transactional(const CompactSessionStore& store,const IgnoreList& ignores,const Settings& settings,uint32_t lost,uint32_t detector_lost,uint32_t duration){
        if(store.count>CompactSessionStore::capacity)return false;
        if(final_phase_==0){
            // Freeze even if the first SD access fails. User settings and
            // IGNORE may be changed after STOP, before SAVE is retried.
            final_count_=store.count;final_revision_=store.revision;final_omitted_=store.omitted;
            final_lost_=lost;final_detector_=detector_lost;final_duration_=duration;
            final_lna_=settings.lna;final_vga_=settings.vga;final_thr_=settings.threshold;final_merge_=settings.merge;
            for(auto& word:final_ignore_)word=0;
            for(unsigned i=0;i<final_count_;++i)if(ignores.find(store.rows[i].frequency())>=0)final_ignore_[i>>5]|=uint32_t(1)<<(i&31);
            final_next_=0;final_header_=false;final_phase_=1;
        }
        if(final_count_!=store.count||final_revision_!=store.revision||final_omitted_!=store.omitted||final_count_>CompactSessionStore::capacity)return false;
        if(final_phase_==1){
            if(!directories(true)||!choose_log_name()||!final_file_.begin(final_temp_))return false;
            final_phase_=2;
        }
        if(final_phase_==2){
            char batch[512];
            if(!final_header_){
                const int n=std::snprintf(batch,sizeof(batch),"start_rtc,%s,valid,%u,duration_m0_ms,%lu,pipe_lost,%lu,store_lost,%lu,detector_lost,%lu\r\nfinal_lna,%u,final_vga,%u,final_thr,%u,merge_khz,%lu\r\nfreq_khz,peak_db10fs,background_db10fs,first_rx_ms,last_rx_ms,hits,width_khz,gain_epoch,ignore_at_stop\r\n",
                    stamp_,unsigned(rtc_valid_),static_cast<unsigned long>(final_duration_),static_cast<unsigned long>(final_lost_),static_cast<unsigned long>(final_omitted_),static_cast<unsigned long>(final_detector_),
                    final_lna_,final_vga_,final_thr_,static_cast<unsigned long>(final_merge_));
                if(n<=0||unsigned(n)>=sizeof(batch)||final_file_.append(batch,uint32_t(n),1)!=neptun_f89::BatchResult::committed)return false;
                final_header_=true;
            }
            while(final_next_<final_count_){
                unsigned used=0,rows=0;
                while(final_next_+rows<final_count_){
                    const unsigned i=final_next_+rows;const auto& e=store.rows[i];const auto r=e.snapshot();
                    const int n=std::snprintf(batch+used,sizeof(batch)-used,"%lu,%ld,%ld,%lu,%lu,%lu,%lu,%lu,%u\r\n",
                        static_cast<unsigned long>(r.khz),static_cast<long>(r.db10),static_cast<long>(e.background()),static_cast<unsigned long>(r.tick_ms),static_cast<unsigned long>(r.last_tick_ms),static_cast<unsigned long>(r.hits),static_cast<unsigned long>(r.width_khz),static_cast<unsigned long>(e.epoch),unsigned((final_ignore_[i>>5]>>(i&31))&1u));
                    if(n<=0)return false;
                    if(unsigned(n)>=sizeof(batch)-used)break;
                    used+=unsigned(n);++rows;
                }
                if(!rows||final_file_.append(batch,used,rows)!=neptun_f89::BatchResult::committed)return false;
                final_next_+=rows;
            }
            if(!final_file_.finish())return false;
            final_phase_=3;
        }
        if(f_rename(final_temp_,final_dest_)!=FR_OK)return false;
        final_phase_=0;return true;
    }
    bool log_recovery_required()const{return final_phase_==2&&final_file_.recovery_required();}
private:
    bool choose_log_name(){
        char name[80];
        for(unsigned i=0;i<100;++i){
            const int n=std::snprintf(name,sizeof(name),"/NEPTUN/HUNTER/LOG/HUNTER_%s_%02u.csv",stamp_,i);
            if(n<3||unsigned(n)>=sizeof(name))return false;
            for(int j=0;j<=n;++j)final_dest_[j]=final_temp_[j]=TCHAR(name[j]);
            final_temp_[n-3]=u't';final_temp_[n-2]=u'm';final_temp_[n-1]=u'p';
            const auto a=f_stat(final_dest_,nullptr),b=f_stat(final_temp_,nullptr);
            if(a==FR_NO_FILE&&b==FR_NO_FILE)return true;
            if((a!=FR_OK&&a!=FR_NO_FILE)||(b!=FR_OK&&b!=FR_NO_FILE))return false;
        }
        return false;
    }
    ContinuousFile final_file_{};TCHAR final_dest_[80]{},final_temp_[80]{};
    uint32_t final_count_=0,final_revision_=0,final_omitted_=0,final_next_=0,final_lost_=0,final_detector_=0,final_duration_=0;
    unsigned final_lna_=0,final_vga_=0,final_thr_=0;uint32_t final_merge_=0,final_ignore_[8]{};
    uint8_t final_phase_=0;bool final_header_=false;
};
// New archive owner reuses state transport but does not allocate the old CSV writer.
template<class State> class BasicArchiveStorage:public State{
    using State::begin;using State::directories;using State::stamp_;
public:
    bool begin_session(const Settings& s){
        if(file_.active()||!s.valid())return false;
        begin();return open_session(s);
    }
    bool begin_session(const Settings& s,ArchivePrefix& prefix,const IgnoreList& ig,uint32_t mask,const ManualFilters& mf,neptun_notification::Mode sound,uint32_t version=fac::version){
        if(file_.active())return false;
        const auto t=begin();
        if(!prefix.build(s,t.date,t.time,ig,mask,mf,sound,version))return false;
        return open_session(prefix);
    }
private:
    template<class Header> bool open_session(const Header& header){
        if(!directories(true)||!this->mkdir(u"/NEPTUN/HUNTER/TRASH"))return false;
        const auto rc=f_mkdir(fat_path(u"/NEPTUN/HUNTER/PICKS"));
        if(rc==FR_OK){
            FatFile f;
            if(!f.open(fat_path(u"/NEPTUN/HUNTER/PICKS/0SCOPE"),FA_WRITE|FA_CREATE_NEW)||!f.finish())return false;
        }else if(rc!=FR_EXIST)return false;
        char name[80];TCHAR dest[80],temp[80];
        for(unsigned i=0;i<UINT32_MAX;++i){
            const int n=std::snprintf(name,sizeof(name),"/NEPTUN/HUNTER/LOG/HUNTER_%s_%02u.nhj",stamp_,i);
            if(n<3||unsigned(n)>=sizeof(name))return false;
            for(int j=0;j<=n;++j)dest[j]=temp[j]=TCHAR(name[j]);
            temp[n-3]=u't';temp[n-2]=u'm';temp[n-1]=u'p';
            const auto a=f_stat(dest,nullptr),b=f_stat(temp,nullptr);
            if(a==FR_NO_FILE&&b==FR_NO_FILE){
                // An archive may already be in TRASH or waiting for restore.
                // Reuse the temporary path buffer only before opening the file.
                bool free=true;
                for(unsigned k=0;k<32;++k){
                    fac::marker_path(temp,k,name+sizeof("/NEPTUN/HUNTER/LOG/")-1);
                    const auto rc=f_stat(temp,nullptr);
                    if(rc==FR_OK){free=false;break;}
                    if(rc!=FR_NO_FILE)return false;
                }
                if(!free)continue;
                for(int j=0;j<n-3;++j)temp[j]=dest[j];
                temp[n-3]=u't';temp[n-2]=u'm';temp[n-1]=u'p';temp[n]=0;
                return file_.begin(temp,dest,header);
            }
            if((a!=FR_OK&&a!=FR_NO_FILE)||(b!=FR_OK&&b!=FR_NO_FILE))return false;
        }return false;
    }
public:
    bool active()const{return file_.active();}
    bool can_stage()const{return file_.can_stage();}
    bool pending()const{return file_.pending();}
    bool exhausted()const{return file_.exhausted();}
    bool full()const{return file_.full();}
    bool stage_origin(ArchiveClock before,ArchiveClock after){return file_.stage_origin(before,after);}
    bool stage_live_settings(uint32_t sequence,uint32_t epoch,const Settings& s){return file_.stage_live_settings(sequence,epoch,s);}
    bool stage(const p02::Observation& e,uint32_t merge){return file_.stage(e,merge);}
    bool flush_quiescent(){return file_.flush_quiescent();}
    bool finish_quiescent(uint32_t duration,uint32_t fifo,uint32_t omitted,uint32_t detector,uint32_t reason){return file_.finish_quiescent(duration,fifo,omitted,detector,reason);}
    bool recovery_required()const{return file_.recovery_required();}
    uint32_t observations()const{return file_.observations();}
private:ObservationFile file_{};
};
using ArchiveStorage=BasicArchiveStorage<StateStorage>;
using SharedArchiveStorage=BasicArchiveStorage<StateStorageCore>;
}

// SPDX-License-Identifier: GPL-2.0-or-later
// Private P02 conducted-bench interface. Not the stock Spectrum Analyzer ABI.
#pragma once
#include "hunter_pro_measurement.hpp"
#include <atomic>
#include <type_traits>
#if defined(LPC43XX_M0) || defined(HP03_M0_NAMESPACE_TEST)
namespace ui::external_app::neptun_ui_lab::hunter_pro::p02 {
#else
namespace hunter_pro::p02 {
#endif
constexpr uint32_t magic = 0x38305048u; // HP08 little endian
constexpr unsigned fft_n = 2048, event_capacity = 8, background_cells = 32;
constexpr uint32_t fs_hz = 20000000u;
enum class State : uint32_t { learning=1, measuring=2, invalid=3, stopped=4, survey=5 };
struct Config {
    uint32_t signature=magic;
    uint32_t bytes=sizeof(Config);
    FrameSpec frame{};
    float threshold_db=12.0f;
    uint32_t reference_frames=16;
    uint32_t auto_learn=1, sweep=0, merge_khz=0, baseline_mode=0, gain_epoch=0;
    float baseline_floor=0;
};
inline bool valid_config(const Config& c) {
    return c.signature==magic && c.bytes==sizeof(Config) &&
      c.frame.fs_hz==fs_hz && c.frame.settings_id!=0 &&
      c.frame.center_hz>=10000000 && c.frame.center_hz<=7100000000LL &&
      c.frame.first<c.frame.end && c.frame.end<=fft_n &&
      std::isfinite(c.threshold_db) && c.threshold_db>=0 && c.threshold_db<=80 &&
      c.reference_frames>=2 && c.reference_frames<=1024 && c.auto_learn<=1 && c.sweep<=1 && c.merge_khz<=10000 && c.baseline_mode<=2 && std::isfinite(c.baseline_floor) && (c.baseline_mode!=2 || c.baseline_floor>0);
}
struct Status {
    State state=State::learning;
    uint32_t captured=0, skipped=0, processed=0, invalid=0;
    uint32_t reference_count=0, omitted=0, report_dropped=0, report_events_dropped=0;
    uint32_t dma_missed_raw=0, tick_ms=0;
    uint32_t event_count=0;
    int16_t background_cdb[background_cells]{};
    int16_t threshold_cdb[background_cells]{};
    uint32_t raw_valid=0, raw_tick=0, settings_id=0, peak_khz=0;
    int16_t peak_cdb=0;
    float baseline_floor=0;
};
struct Report : Status { Event events[event_capacity]{}; };
inline void barrier() {
#if defined(__arm__) || defined(__thumb__)
    __asm__ volatile("dmb" ::: "memory");
#else
    std::atomic_thread_fence(std::memory_order_seq_cst);
#endif
}
inline void saturating_inc(uint32_t& n) {if(n!=UINT32_MAX)++n;}
inline uint32_t saturating_add(uint32_t a,uint32_t b){return UINT32_MAX-a<b?UINT32_MAX:a+b;}
// The only event table is owned and updated by M4. A coherent snapshot is
// retained until M0 acknowledges; a busy mailbox cannot discard new records.
struct Record {
    uint32_t khz=0,tick_ms=0,width_khz=0;
    int32_t db10=0;
    uint16_t bin=0,reserved=0;
    uint32_t last_tick_ms=0,hits=0;
};
static_assert(sizeof(Record)==28 && offsetof(Record,bin)==16,"wire Record");
struct EventTable {
    static constexpr unsigned capacity=32;
    Record rows[capacity]{};
    uint32_t count=0,omitted=0,revision=0;
    bool ingest(const Report& r,uint32_t merge_khz=0){
        if((r.state!=State::measuring&&r.state!=State::survey)||r.event_count>event_capacity)return false;
        bool changed=false;uint32_t touched=0;
        for(unsigned i=0;i<r.event_count;++i){
            const auto& e=r.events[i];
            if(e.frequency_hz<0||e.frequency_hz>7100000000LL||e.peak_bin>=fft_n||!std::isfinite(e.level_dbfs)||e.level_dbfs<-400||e.level_dbfs>20||!std::isfinite(e.width_hz)||e.width_hz<0||e.width_hz>20000000)continue;
            const int32_t db10=int32_t(e.level_dbfs*10);
            const uint32_t khz=rf_positive_khz(e.frequency_hz);
            unsigned j=count;
            if(!merge_khz){j=0;while(j<count&&(rows[j].bin!=e.peak_bin||rows[j].khz!=khz))++j;}
            else {
                uint32_t best=merge_khz+1;
                for(unsigned k=0;k<count;++k){
                    const uint32_t delta=rows[k].khz>khz?rows[k].khz-khz:khz-rows[k].khz;
                    if(delta<best){best=delta;j=k;}
                }
            }
            if(j==count){
                if(count==capacity){saturating_inc(omitted);continue;}
                ++count;auto& row=rows[j];row.khz=khz;row.tick_ms=r.tick_ms;row.last_tick_ms=r.tick_ms;row.hits=1;row.bin=e.peak_bin;row.db10=db10;touched|=uint32_t(1)<<j;
                row.width_khz=e.width_hz>0?uint32_t(e.width_hz/1000.0f+0.5f):0;changed=true;
            }else{
                auto& row=rows[j];
                if(merge_khz&&!(touched&(uint32_t(1)<<j))){
                    touched|=uint32_t(1)<<j;saturating_inc(row.hits);
                    if(uint32_t(row.last_tick_ms-row.tick_ms)/1000u!=uint32_t(r.tick_ms-row.tick_ms)/1000u)changed=true;
                    row.last_tick_ms=r.tick_ms;
                }
                if(db10>row.db10){row.db10=db10;row.width_khz=e.width_hz>0?uint32_t(e.width_hz/1000.0f+0.5f):0;changed=true;}
            }
        }
        if(changed)++revision;
        return changed;
    }
};
struct Snapshot { Status status{}; EventTable table{}; };
struct Observation {
    uint32_t khz=0, session_ms=0, width_khz=0, epoch=0, frame=0;
    int32_t db10=0,bg10=0;
    uint16_t bin=0,reserved=0;
};
static_assert(sizeof(Observation)==32,"observation ABI");
// SPSC queue; producer never overwrites unacknowledged observations.
struct EventPipe{
    static constexpr unsigned capacity=64;
    Observation rows[capacity]{};
    volatile uint32_t written=0,read=0,lost=0;
    void reset(){written=0;read=0;lost=0;barrier();}
    bool push(const Observation& e){
        const uint32_t w=written;
        if(uint32_t(w-read)>=capacity){if(lost!=UINT32_MAX)++lost;return false;}
        barrier();rows[w&(capacity-1)]=e;barrier();written=w+1;return true;
    }
    bool pop(Observation& e){
        const uint32_t r=read;if(written==r)return false;
        barrier();e=rows[r&(capacity-1)];barrier();read=r+1;return true;
    }
};
static_assert(std::is_trivially_copyable<Snapshot>::value,"snapshot wire");
// Diagnostic counters have individual single writers and are not a coherent
// snapshot; M0 reads them even if DSP or the status mailbox is stalled.
struct Live { volatile uint32_t callbacks=0,captured=0,skipped=0,processed=0,invalid=0,reference_count=0; volatile uint32_t drop_busy=0,drop_format=0,drop_cursor=0,drop_time=0,drop_settle=0;
    volatile uint32_t cancelled=0,dsp_cycles=0,dsp_max=0,latency_max_ms=0,detector_omitted=0; };
struct alignas(8) Mailbox {
    Config config{};
    volatile uint32_t bound=0, stopped=0, learn_request=0;
    volatile uint32_t published=0, acknowledged=0;
    Live live{};
    Snapshot payload{};
    EventPipe events{};
    void reset(const Config& cfg){
        config=cfg;bound=0;stopped=0;learn_request=0;published=0;acknowledged=0;
        live.callbacks=0;live.captured=0;live.skipped=0;live.processed=0;live.invalid=0;live.reference_count=0;
        live.drop_busy=0;live.drop_format=0;live.drop_cursor=0;live.drop_time=0;live.drop_settle=0;
        live.cancelled=0;live.dsp_cycles=0;live.dsp_max=0;live.latency_max_ms=0;live.detector_omitted=0;events.reset();
        barrier(); // only when neither M4 nor DMA owns this object
    }
    bool publish(const Snapshot& r) {
        const uint32_t token=published;
        if(acknowledged!=token)return false;
        barrier();payload=r;barrier();published=token+1u;return true;
    }
    bool publish_status(const Status& s){
        const uint32_t token=published;if(acknowledged!=token)return false;
        barrier();payload.status=s;barrier();published=token+1u;return true;
    }
    void final_status(const Status& s){barrier();payload.status=s;barrier();++published;}
    bool read_status(Status& s){
        const uint32_t token=published;if(acknowledged==token)return false;
        barrier();s=payload.status;barrier();acknowledged=token;return true;
    }
    // Only after synchronous STOP request: M0 is waiting for acknowledgement,
    // no concurrent reader; replace pending telemetry with the final table.
    void publish_final(const Snapshot& r){barrier();payload=r;barrier();++published;}
    bool read(Snapshot& r) {
        const uint32_t token=published;
        if(acknowledged==token)return false;
        barrier();r=payload;barrier();acknowledged=token;return true;
    }
};
// Active HP08 transport: one status and the observation FIFO.
struct alignas(8) StatusMailbox {
    Config config{};
    volatile uint32_t bound=0, stopped=0, learn_request=0;
    volatile uint32_t published=0, acknowledged=0;
    Live live{};
    Status payload{};
    EventPipe events{};
    void reset(const Config& cfg){
        config=cfg;bound=0;stopped=0;learn_request=0;published=0;acknowledged=0;
        live.callbacks=0;live.captured=0;live.skipped=0;live.processed=0;live.invalid=0;live.reference_count=0;
        live.drop_busy=0;live.drop_format=0;live.drop_cursor=0;live.drop_time=0;live.drop_settle=0;
        live.cancelled=0;live.dsp_cycles=0;live.dsp_max=0;live.latency_max_ms=0;live.detector_omitted=0;events.reset();
        barrier(); // only when neither M4 nor DMA owns this object
    }
    bool publish_status(const Status& s){
        const uint32_t token=published;if(acknowledged!=token)return false;
        barrier();payload=s;barrier();published=token+1u;return true;
    }
    void final_status(const Status& s){barrier();payload=s;barrier();++published;}
    bool read_status(Status& s){
        const uint32_t token=published;if(acknowledged==token)return false;
        barrier();s=payload;barrier();acknowledged=token;return true;
    }
};
static_assert(sizeof(StatusMailbox)+sizeof(EventTable)<=sizeof(Mailbox),"remove unused wire table");
struct StatusView {
    Status status{};
    bool available=false;
    void reset(){available=false;status={};}
    bool poll_status(StatusMailbox& box){if(!box.read_status(status))return false;available=true;return true;}
};
// ADC/FFT may produce individual exact-zero bins. Clamp those to the explicitly
// nominal numerical floor; reject all-zero and nonfinite frames, never invent RF.
inline bool condition_power(std::array<float,fft_n>& p,unsigned first,unsigned end){
    if(first>=end||end>fft_n)return false;
    bool any=false;
    for(unsigned k=first;k<end;++k){if(!std::isfinite(p[k])||p[k]<0)return false;any|=p[k]>0;}
    if(!any)return false;
    for(unsigned k=first;k<end;++k)if(p[k]<1.0e-12f)p[k]=1.0e-12f;
    return true;
}
// One reference window, full-size linear powers. No tuner, UI or DMA calls.
class Measurement {
public:
    bool configure(const Config& c) {
        if(!valid_config(c)||!reference_.configure(c.frame))return false;
        if(!configured_||c.threshold_db!=config_.threshold_db)ratio_=std::pow(10.0f,c.threshold_db/10.0f);
        config_=c;report_={};report_.settings_id=c.frame.settings_id;
        learning_=c.auto_learn!=0;floor_sum_=0;floor_count_=0;configured_=true;return true;
    }
    bool start_learning(){
        if(!configured_||!reference_.configure(config_.frame))return false;
        learning_=true;report_.reference_count=0;return true;
    }
    const Report& process(std::array<float,fft_n>& power,uint32_t tick_ms,EventSink sink=nullptr,void* ctx=nullptr) {
        report_.tick_ms=tick_ms;report_.event_count=0;
        if(!configured_){report_.state=State::invalid;return report_;}
        saturating_inc(report_.processed);
        if(!condition_power(power,config_.frame.first,config_.frame.end))return bad();
        float peak=0;unsigned peak_bin=config_.frame.first;
        // Learned scalar mode only needs the peak. Skip the 32-cell local
        // estimator entirely when the configured floor is authoritative.
        float floor=config_.baseline_floor;
        if(config_.baseline_mode==2){
            for(unsigned k=config_.frame.first;k<config_.frame.end;++k)
                if(power[k]>peak){peak=power[k];peak_bin=k;}
        }else floor=estimate_floor(power,peak,peak_bin);
        // A single bin supplies no independent spatial noise reference.
        // Only older visits to this exact LO in this gain epoch may seed it.
        if(config_.frame.end-config_.frame.first<=2 && !config_.baseline_mode && !learning_ && !reference_.ready()){
            auto& ref=temporal();
            if(ref.used<3){
                ref.values[ref.used++]=floor;
                report_.reference_count=ref.used;
                report_.state=State::learning;report_.raw_valid=0;
                return report_;
            }
            auto a=ref.values[0],b=ref.values[1],c=ref.values[2];
            if(a>b){const auto tmp=a;a=b;b=tmp;}
            const float prior=c<a?a:c<b?c:b;
            if(peak<=prior*ratio_){
                ref.values[0]=ref.values[1];ref.values[1]=ref.values[2];ref.values[2]=floor;
            }
            floor=prior;
        }
        if(config_.baseline_mode==1){
            if(floor_count_<config_.reference_frames){floor_sum_+=floor;++floor_count_;}
            report_.reference_count=floor_count_;
            report_.baseline_floor=floor_sum_/float(floor_count_);
            report_.state=floor_count_>=config_.reference_frames?State::survey:State::learning;
            if(floor_count_==config_.reference_frames)report_.raw_valid=0;
            update_board(report_.baseline_floor,peak,peak_bin,tick_ms);
            return report_;
        }
        const float active_floor=config_.baseline_mode==2?config_.baseline_floor:floor;
        report_.baseline_floor=active_floor;
        if(!reference_.ready()&&!learning_){
            const auto r=reference_.measure_conditioned_floor(config_.frame,power,ratio_,active_floor,peak,uint64_t(tick_ms)*1000u,report_.events,event_capacity,sink,ctx);
            if(!r.valid)return bad();
            report_.event_count=uint32_t(r.written);report_.omitted=saturating_add(report_.omitted,uint32_t(r.omitted));
            report_.state=State::survey;
        }else if(!reference_.ready()){
            if(!reference_.add_reference(config_.frame,power))return bad();
            report_.reference_count=reference_.reference_count();
            if(report_.reference_count==config_.reference_frames)
                (void)reference_.freeze(config_.reference_frames);
            report_.state=reference_.ready()?State::measuring:State::learning;
            if(reference_.ready()){learning_=false;update_background();report_.raw_valid=0;}
        }else{
            const auto r=reference_.measure_ratio(config_.frame,power,ratio_,
                 uint64_t(tick_ms)*1000u,report_.events,event_capacity,sink,ctx);
            if(!r.valid)return bad();
            report_.event_count=uint32_t(r.written);
            report_.omitted=saturating_add(report_.omitted,uint32_t(r.omitted));
            report_.state=State::measuring;
        }
        update_board(active_floor,peak,peak_bin,tick_ms);
        return report_;
    }
private:
    static int16_t cdb(float p){
        const float v=1000.0f*std::log10(p);
        return int16_t(v<-32767.0f?-32767:v>32767.0f?32767:std::lround(v));
    }
    // Same FFT powers feed the detector and the schematic board. No per-cell
    // peak log conversion or full spectrum transfer.
    struct Temporal {
        uint32_t center=0,epoch=0;
        float values[3]{};
        uint16_t first=0,end=0;
        unsigned used=0;
    };
    // Up to two clipped windows for each of the 14 plan runs.
    // Eviction causes a new learning period, never a cross-window match.
    Temporal refs_[28]{};
    unsigned next_ref_=0;
    Temporal& temporal(){
        const auto& f=config_.frame;
        const auto center=rf_positive_khz(f.center_hz);
        for(auto& ref:refs_)if(ref.center==center&&ref.epoch==config_.gain_epoch&&
            ref.first==f.first&&ref.end==f.end)return ref;
        auto& r=refs_[next_ref_];
        if(++next_ref_==28)next_ref_=0;
        r={center,config_.gain_epoch,{},uint16_t(f.first),uint16_t(f.end),0};
        return r;
    }
    float estimate_floor(const std::array<float,fft_n>& p,float& peak,unsigned& peak_bin){
        const unsigned first=config_.frame.first,width=config_.frame.end-first;
        float means[background_cells];
        for(unsigned j=0;j<background_cells;++j){
            const unsigned a=first+j*width/background_cells;
            unsigned b=first+(j+1)*width/background_cells;
            if(b==a)b=a+1;
            float sum=0;
            for(unsigned k=a;k<b;++k){const float v=p[k];sum+=v;if(v>peak){peak=v;peak_bin=k;}}
            means[j]=sum/float(b-a);
        }
        for(unsigned i=1;i<background_cells;++i){float x=means[i];unsigned j=i;while(j&&means[j-1]>x){means[j]=means[j-1];--j;}means[j]=x;}
        return means[background_cells/2];
    }
    void update_board(float floor,float peak,unsigned peak_bin,uint32_t tick){
        if(report_.raw_valid&&uint32_t(tick-report_.raw_tick)<100u)return;
        if(!reference_.ready()){
            const int16_t bg=cdb(floor),thr=cdb(floor*ratio_);
            for(unsigned j=0;j<background_cells;++j){report_.background_cdb[j]=bg;report_.threshold_cdb[j]=thr;}
        }
        const int64_t hz=fixed_peak_trunc_hz(config_.frame.center_hz,peak_bin);
        report_.peak_khz=rf_positive_khz(hz);report_.peak_cdb=cdb(peak);
        report_.raw_tick=tick;report_.raw_valid=1;
    }
    // Schematic lower envelope of the exact learned per-bin mask; the
    // detector itself retains the original full-resolution reference.
    void update_background(){
        const auto& bg=reference_.background_power();
        const unsigned width=config_.frame.end-config_.frame.first;
        for(unsigned j=0;j<background_cells;++j){
            unsigned a=config_.frame.first+j*width/background_cells;
            unsigned b=config_.frame.first+(j+1)*width/background_cells;if(b==a)b=a+1;
            float low=bg[a];for(unsigned k=a+1;k<b;++k)if(bg[k]<low)low=bg[k];
            report_.background_cdb[j]=cdb(low);report_.threshold_cdb[j]=cdb(low*ratio_);
        }
    }
    const Report& bad(){saturating_inc(report_.invalid);report_.state=State::invalid;report_.raw_valid=0;return report_;}
    Config config_{}; float ratio_=1,floor_sum_=0;uint32_t floor_count_=0; ReferenceWindow<fft_n,true> reference_{}; Report report_{};bool configured_=false,learning_=false;
};
// Read into the M0-owned snapshot, avoiding a large automatic temporary.
struct ViewModel {
    Snapshot snapshot{};
    bool available=false;
    void reset(){available=false;snapshot.table.count=0;snapshot.table.omitted=0;snapshot.table.revision=0;snapshot.status={};}
    bool poll_status(Mailbox& box){if(!box.read_status(snapshot.status))return false;available=true;return true;}
    bool poll(Mailbox& box){
        if(!box.read(snapshot))return false;
        if(snapshot.table.count>EventTable::capacity||snapshot.status.event_count>event_capacity){reset();return false;}
        available=true;return true;
    }
};
static_assert(sizeof(StatusView)+sizeof(EventTable)<=sizeof(ViewModel),"remove unused local table");
}

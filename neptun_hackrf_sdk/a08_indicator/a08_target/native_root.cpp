// SPDX-License-Identifier: GPL-2.0-or-later
// Combined RC1 integration candidate; no deployment until all target gates and features pass.
#include "ui.hpp"
#if !defined(NEPTUN_RF_CAL_ROLE)
// The pinned SDK defines View() and View(Rect) inline. With two flat
// app screens GCC otherwise emits a weak SDK constructor in an unowned
// .text section. Force its actual body into the app-owned call sites.
// This source-local attribute changes neither SDK files nor the ABI.
#if defined(__UI_WIDGET_H__) || defined(View)
#error "INDICATOR View constructor annotation must guard the first SDK include"
#endif
#define View(...) __attribute__((always_inline)) View(__VA_ARGS__)
#include "ui_widget.hpp"
#undef View
#else
#include "ui_widget.hpp"
#endif
#include "ui_navigation.hpp"
#include "external_app.hpp"
#include "event_m0.hpp"
#include "baseband_api.hpp"
#include "portapack_shared_memory.hpp"
#include "portapack.hpp"
#include "radio.hpp"
#include "portapack_persistent_memory.hpp"
#include "audio.hpp"
#include "file.hpp"
#include "ch.h"
#include "lpc43xx_cpp.hpp"
#include "portapack_dma.hpp"
#include <cstring>
#include <type_traits>
#include <cstdint>
#include <cstddef>
#include <memory>
#include <limits>
#include <cmath>
#include <algorithm>
#include "local_button.cpp"
#include "native_view.cpp"
#include "/sdk/a08_indicator/a08_target/native_profile.hpp"
namespace ui::external_app::neptun_indicator {
#define NEPTUN_REGISTERED_OWNER 1
#include "/sdk/a08_indicator/a08_target/native_ipc.cpp"
#undef NEPTUN_REGISTERED_OWNER
#include "/sdk/a08_indicator/a08_target/audio_ack.hpp"
#include "/sdk/a08_indicator/a08_target/band_plan.hpp"
#include "/sdk/a08_indicator/a08_target/rf_diag.hpp"
#include "/sdk/a08_indicator/a08_target/gain_reset.hpp"
#include "/sdk/a08_indicator/a08_target/auto_range.hpp"
#include "/sdk/a08_indicator/a08_target/scale_calibration.hpp"
#include "/sdk/a08_indicator/a08_target/native_storage.hpp"
#include "/sdk/a08_indicator/a08_target/rx_cycle.hpp"
#include "/sdk/a08_indicator/a08_target/rf_lifecycle.hpp"
#if !defined(NEPTUN_RF_CAL_ROLE)
#include "/sdk/a08_indicator/a08_target/scan_release.hpp"
#include "/sdk/a08_indicator/a08_target/half_gate.hpp"
#endif
#include "/core_pin/core_audio/audio_client.hpp"
namespace ctl=neptun_indicator::controller_audio;
namespace gate=neptun_indicator::session_gate;
namespace ps=neptun_indicator::profile_setup;
namespace ni=neptun_indicator::native_ipc;
namespace aa=neptun_indicator::audio_ack;
namespace cal=neptun_indicator::scale_calibration;
namespace gr=neptun_indicator::gain_reset;
namespace gs=neptun_indicator::gain_step;
namespace rc=neptun_indicator::rx_cycle;
namespace rfctl=neptun_indicator::rf_lifecycle;
namespace mb=neptun_indicator::rx_mailbox;
// One ownership transfer, using the pinned native push_view API.
__attribute__((noipa)) void show_owned(NavigationView& nav,View* v){
    nav.push_view(std::unique_ptr<View>(v));
}
}
#include "/sdk/a08_indicator/a08_target/rf_menu.hpp"
namespace ui::external_app::neptun_indicator {
#if defined(NEPTUN_RF_CAL_ROLE)
class ControllerView final:public NativeView {
#else
class ControllerView final:public View {

public:
    void init_view(Actions actions);
    std::string title() const override {return title_value();}
    void focus_view();
    void set_profile(std::string_view name,bool running,unsigned bank=10);
#if defined(NEPTUN_RF_CAL_ROLE)
    Meter& cal_meter(){return rows_[0].meter;}
    LocalButton& cal_control(){return footer_[0];}
    LocalButton& cal_status(){return profile_;}
    void cal_context(std::string_view text){rows_[0].name.set_text(text);}
#endif
#if defined(NEPTUN_RF_CAL_ROLE)
    void present_metadata(unsigned slot,std::string_view name,std::string_view range,bool enabled,bool audio,bool automatic=false,uint8_t guard=0);
#else
#if defined(NEPTUN_D16_LOCAL) && !defined(NEPTUN_RF_CAL_ROLE)
    __attribute__((optimize("no-tree-forwprop","no-move-loop-invariants")))
#endif
    void present_metadata(unsigned slot,std::string_view name,std::string_view range,bool enabled,bool audio,bool automatic=false,uint8_t guard=0,bool initialized=true);
#endif
    void clear(unsigned slot);
    void update_meter(unsigned slot,const cr::Record& record,uint16_t rails,MeterPeaks peaks,uint8_t guard=0){
        rows_[slot].meter.present(record,rails,peaks,guard);
    }
private:
    struct Row {
        Row() {}
        LocalButton name,audio,enable,frequency;
        void set_initialized(bool value);
        Meter meter{};
        bool initialized{};
    };
    void bind(LocalButton& button,geom::Region r,int16_t id,LocalButton::Rotate rotate=nullptr);
    void dispatch(LocalButton& button);
    static void selected(void* owner,LocalButton& button);
    static void bank_rotated(void*,LocalButton&,int32_t);
    Actions actions_{};
#if defined(NEPTUN_RF_CAL_ROLE)
    Style small_{font::fixed_5x8,Color::black(),Color::white()};
    Style heading_{font::fixed_5x8,Color::black(),Color::cyan()};
#else
    Style small_{font::fixed_5x8,Color{::neptun::ui_common::dark::background},Color{::neptun::ui_common::dark::primary}};
#endif
    LocalButton profile_;
    Row rows_[geom::visible_rows];
    LocalButton footer_[3];
    LocalButton& run_button(){return footer_[0];}
    bool running_{};
    uint8_t bank_{};
#endif
public:
#if defined(NEPTUN_D16_LOCAL) && !defined(NEPTUN_RF_CAL_ROLE) && (NEPTUN_D16_LOCAL & 8)
    __attribute__((optimize("no-tree-forwprop","no-move-loop-invariants")))
#endif
    __attribute__((noipa)) explicit ControllerView(NavigationView& nav)
#if defined(NEPTUN_RF_CAL_ROLE)
        :NativeView(Actions{this,request}),nav_(nav),storage_(true)
#else
        // All UI members above are already constructed. Place them before
        // controller members initialize, exactly as the former base ctor.
        :nav_((init_view(Actions{this,request}),nav))
#endif
        {
#if defined(NEPTUN_RF_CAL_ROLE)
        cal_port_={&cal_meter(),&cal_control(),false,false,&cal_status(),true};
#else
        active_.name.assign("LAB PROFILE");
        active_.generation=1;active_.revision=1;
        active_.entries=banks_.active();active_.capacity=capacity;
        general_.volume=uint8_t(portapack::receiver_model.normalized_headphone_volume());
        const bool have_general=storage_.load_general(general_);
        storage_.load(active_,banks_.draft());
        if(have_general&&general_.bank!=0&&!storage_.select(general_.bank,active_,banks_.draft()))general_.bank=0;
        general_.bank=uint8_t(storage_.bank());
        neptun_indicator::native_storage::fill_slots(active_,general_);
        if(have_general)apply_volume();
        refresh();
#endif
    }
    ~ControllerView() {stop_live();stop_watchdog();}
    void focus() override {
        // Returning from editor by system Back cancels uncommitted draft.
        // Retire a preview before freeing/reusing its borrowed draft.
#if !defined(NEPTUN_RF_CAL_ROLE)
        if(preview_)stop_live();
        editor_.cancel();
        refresh();
#endif
#if defined(NEPTUN_RF_CAL_ROLE)
        NativeView::focus();
#else
        focus_view();
#endif
    }
private:
    // Internal integration storage bound only. Product capacity and heap
    // acceptance must be established separately.
#if defined(NEPTUN_RF_CAL_ROLE)
    static constexpr size_t capacity=1;
#else
    static constexpr size_t capacity=8;
#endif
    static constexpr int64_t lo=0,hi=7000000000LL;
    NavigationView& nav_;
#if !defined(NEPTUN_RF_CAL_ROLE)
    pe::EntryBanks<capacity> banks_;
    pe::Profile active_{};
    pe::Editor editor_;
#endif
    neptun_indicator::native_storage::Store storage_{};
#if !defined(NEPTUN_RF_CAL_ROLE)
    neptun_indicator::native_storage::General general_{};
    bool dirty_{},general_dirty_{};
    using Zero=cal::ZeroRun<ns::channel_slots>;
    Zero zero_;
#endif
    // Internal state only; preserve initialization order and exact types.
    // The serialized RX owner holds one immutable tuned context until
    // completion/retirement. Do not copy its slice into each consumer.
    struct CaptureContext {
        bp::Slice slice{};
        uint64_t center{};
        uint32_t rate{};
        size_t index{};
        systime_t settle_tick{};
#if !defined(NEPTUN_RF_CAL_ROLE)
        uint8_t blocks{};
        bool whole_band{},shared_center{};
#endif
    };
    struct SessionState {
        size_t page{},next{};
        bool owned{},running{},rx_enabled{},tuned{},audio_ready{};
        rfctl::Snapshot<ReceiverModel::Mode> saved_rf{};
        CaptureContext capture{};
        systime_t last_tick{chTimeNow()};
        uint64_t local_us{};
    } session_;
    ChannelRuntime runtime_[capacity];
    // The normal six-channel profile never uses the eighth runtime slot.
    // A preview borrows exactly one validated draft entry and reuses that
    // spare slot. No second receiver, controller, IQ buffer or SD owner.
    // Resolve entry/runtime base pointers once on admission/retirement;
    // no per-access choice between normal and preview storage in RX.
#if defined(NEPTUN_RF_CAL_ROLE)
    const pe::Entry* rx_entries_{};
#else
    const pe::Entry* rx_entries_{banks_.active()};
#endif
    ChannelRuntime* rx_states_{runtime_};
    PreviewPort* preview_{};
#if defined(NEPTUN_RF_CAL_ROLE)
    PreviewPort cal_port_{};
    bool cal_confirmed_{};
    // Allocated only during a guided GLOBAL CAL session; no second
    // RX owner and no permanent multi-context M4 state allocation.
    using CalContext=neptun_indicator::rf_observation::Context;
    using CalValue=neptun_indicator::rf_observation::Calibration;
    struct CalState {
        ns::rfcal::Plan plan;
        ns::cal_heap::Array<CalValue> storage;
        ns::rfcal::Table active{},staged{},readback{};
        ns::CalibrationRun run;
        pe::Entry entry{};
        unsigned attempts{};
        const ns::rfcal::PlanPoint& point()const{return plan.points[run.completed()];}
    };
    ns::cal_heap::Object<CalState> calibration_{};
    bool cal_transition_{};
    size_t rx_count()const{return preview_?1:0;}
    bool source_ready()const{return preview_&&calibration_&&rx_entries_;}
#else
    static_assert(capacity>neptun_indicator::native_storage::channel_slots,"preview runtime slot");
    size_t rx_count()const{return preview_&&!zero_.active()?1:active_.count;}
    bool source_ready()const{return active_.count==neptun_indicator::native_storage::channel_slots;}
#endif
#if !defined(NEPTUN_RF_CAL_ROLE)
    __attribute__((noipa))
#endif
    const pe::Entry& rx_entry(size_t j)const{return rx_entries_[j];}
    bool rx_enabled(size_t j)const{return preview_||rx_entry(j).enabled;}
#if !defined(NEPTUN_RF_CAL_ROLE)
    __attribute__((noipa))
#endif
    ChannelRuntime& rx_state(size_t j){return rx_states_[j];}
#if !defined(NEPTUN_RF_CAL_ROLE)
    __attribute__((noipa))
#endif
    const ChannelRuntime& rx_state(size_t j)const{return rx_states_[j];}
    __attribute__((noipa)) void restore_rx_source(){
        preview_=nullptr;rx_states_=runtime_;
#if defined(NEPTUN_RF_CAL_ROLE)
        rx_entries_=nullptr;
#else
        rx_entries_=banks_.active();
#endif
    }
    uint8_t reset_pending_{};
#if !defined(NEPTUN_RF_CAL_ROLE)
    // Local state only, valid for the accepted scan transaction.
    bool scan_prepared_{};
    uint64_t scan_center_{},scan_stop_{};
    systime_t scan_tick_{};
    uint8_t bank_divider_{},live_mask_{};
    bool uniform_band_{};
    uint32_t tune_cycles_{};
    // Same physical tuner for prime_next and speculative SCAN. Mark only after
    // successful RF readback. No TIMER/RIT reconfiguration, locks, or M4 changes.
    systime_t mark_tune(){tune_cycles_=halGetCounterValue();return chTimeNow();}
    bool fine_settled(uint32_t tick,bool full)const{
        return half_gate(tick,session_.capture.settle_tick,tune_cycles_,full,
            []{return halGetCounterValue();},[]{return chTimeNow();},
            []{return LPC_RITIMER->COMPVAL;});
    }
    rc::ReuseGroup reuse_{};
    rc::VisitRound visit_round_{};
    uint32_t requested_source_{};
    // GUARD reuses its existing persisted comparison field as LED position.
    // The legacy comparison mathematics is no longer used by INDICATOR.
    static __attribute__((noipa)) uint8_t guard_level(const pe::Entry& e){
        if(e.settings.mode!=pe::c::Mode::Guard)return 0;
        int level=0;
        if(!cal::checked_trunc(e.settings.comparison.threshold_db,level))return 60;
        return uint8_t(std::clamp(level,1,60));
    }
#endif
    neptun_ipc::SharedWindow wire_{shared_memory.bb_data.data,512};
    neptun_audio::AudioClient audio_;
    ctl::Controller controller_{wire_,{this,audio_command}};
    // Embedded working area, no separate allocation or STL callback list.
    WORKING_AREA(watchdog_wa_,512);
    Thread* watchdog_thread_{};
    struct CaptureTiming {
        uint64_t capture_begin{};
        uint32_t issue_end_tick{},last_finish_tick{},issue_start_tick{},issue_delay{},audio_ticks{};
        bool next_queued{},have_finish{};
    } timing_;
    // Keep the three exact SDK registrations and their lifetime/order,
    // but use one callable type and one std::function construction path.
    enum class EventRoute:uint8_t {Frame,Capture,Kick};
    void handle_event(EventRoute route,Message* m){
        if(route==EventRoute::Frame){sample();return;}
        if(route==EventRoute::Capture){
            const auto& msg=*static_cast<const SpecAnCapturedMessage*>(m);
            const auto id=controller_.transaction_identity();
            if(controller_.pending()&&msg.gen==uint16_t(id.epoch)&&msg.seq==id.transaction)on_capture();
            return;
        }
        timing_.next_queued=false;watchdog();
    }
    static __attribute__((noipa)) std::function<void(Message*)> event_callback(ControllerView* owner,EventRoute route){
        return [owner,route](Message* m){owner->handle_event(route,m);};
    }
    MessageHandlerRegistration frame_handler_{Message::ID::DisplayFrameSync,event_callback(this,EventRoute::Frame)};
    MessageHandlerRegistration capture_handler_{Message::ID::SpecAnCaptured,event_callback(this,EventRoute::Capture)};
    MessageHandlerRegistration kick_handler_{Message::ID::UpdateSpectrum,event_callback(this,EventRoute::Kick)};
    static constexpr uint8_t resources=gate::Image|gate::Transport|gate::Audio;
    static bool audio_command(void* p,uint16_t hz){
        auto& self=*static_cast<ControllerView*>(p);
        if(!hz)return self.session_.audio_ready; // previous finite burst must already be drained
        const auto began=chTimeNow();
        if(!self.session_.audio_ready||!self.audio_.tone(hz)||
           !aa::collect(shared_memory.bb_data.data,512,self.controller_.transaction_identity(),hz)){
            self.audio_.mute_fault();return false;
        }
        self.timing_.audio_ticks=chTimeNow()-began;
        return true;
    }
#if defined(NEPTUN_D16_LOCAL) && !defined(NEPTUN_RF_CAL_ROLE)
    __attribute__((optimize("no-split-wide-types")))
#endif
    __attribute__((noipa)) bool clock_now(uint64_t& value){
        static_assert(CH_FREQUENCY==1000,"M0 millisecond clock");
        const auto tick=chTimeNow();
        const uint32_t delta=tick-session_.last_tick;
        if(delta>0x7fffffffu)return false;
        const uint64_t elapsed=uint64_t(delta)*1000u;
        if(session_.local_us>UINT64_MAX-elapsed)return false;
        session_.local_us+=elapsed;session_.last_tick=tick;value=session_.local_us;return true;
    }
    bool prepare_audio(){
        // Readback of the exact divider programmed by pinned ClockManager.
        const uint32_t divider=LPC_CGU->IDIVD_CTRL.word;
        const uint32_t common=(1u<<11)|(8u<<24);
        audio::Rate prior=audio::Rate::Hz_48000;
        if(divider==common)prior=audio::Rate::Hz_48000;
        else if(divider==(common|4u))prior=audio::Rate::Hz_24000;
        else if(divider==(common|12u))prior=audio::Rate::Hz_12000;
        else return false;
        const bool stopped=(LPC_I2S0->DAO&(1u<<3))&&
            !(LPC_GPDMA->CH[portapack::i2s0_tx_gpdma_channel_number].CONFIG&((1u<<0)|(1u<<17)))&&
            !(LPC_GPDMA->CH[portapack::i2s0_rx_gpdma_channel_number].CONFIG&((1u<<0)|(1u<<17)));
        session_.audio_ready=audio_.acquire(prior,stopped);return session_.audio_ready;
    }
    __attribute__((noipa)) bool image_idle()const{
        return ni::transport_matches(session_.owned);
    }
    __attribute__((noipa)) void fail_live(){
        if(session_.rx_enabled){portapack::receiver_model.disable();session_.rx_enabled=false;}
        audio_.mute_fault();session_.running=false;
        chDbgPanic("NEPTUN A08 OWNER");
    }
    // The only thread-side action is a stock thread-safe message enqueue.
    // No access to ControllerView or RF/IPC state from the watchdog worker.
    static __attribute__((noipa)) bool post_kick(){
        UpdateSpectrumMessage msg;
        if(!shared_memory.app_local_queue.push(msg))return false;
        EventDispatcher::events_flag(EVT_MASK_LOCAL);return true;
    }
    static msg_t watchdog_main(void*){
        while(!chThdShouldTerminate()){
            chThdSleepMilliseconds(50);
            if(!chThdShouldTerminate())post_kick();
        }
        return 0;
    }
    void stop_watchdog(){
        if(!watchdog_thread_)return;
        chThdTerminate(watchdog_thread_);
        chThdWait(watchdog_thread_);
        watchdog_thread_=nullptr;
    }
    // Preserve sentinel 10: keep the displayed bank.
#if defined(NEPTUN_RF_CAL_ROLE)
    __attribute__((noipa)) void status(std::string_view message,bool running,bool update_bank=false){
#else
    __attribute__((noipa)) void status(const char* literal,bool running,bool update_bank=false){
        const std::string_view message{literal};
#endif
#if defined(NEPTUN_RF_CAL_ROLE)
        (void)update_bank;set_profile(message,running);
#else
        set_profile(message,running,update_bank?storage_.bank():10);
#endif
    }
#if defined(NEPTUN_D16_LOCAL) && !defined(NEPTUN_RF_CAL_ROLE)
    __attribute__((optimize("no-tree-forwprop","no-move-loop-invariants")))
#endif
    __attribute__((noipa)) bool report_resources(bool done){
        const uint8_t live=done?0:resources,quiet=done?resources:0;
        return controller_.observe({controller_.epoch(),resources,live,quiet,quiet});
    }
#if defined(NEPTUN_D16_LOCAL) && !defined(NEPTUN_RF_CAL_ROLE)
    __attribute__((optimize("no-tree-forwprop","no-move-loop-invariants")))
#endif
    void start_live(){
        if(session_.running||session_.owned||!source_ready()||!controller_.editable()||
           !image_idle()||!ps::Window(shared_memory.bb_data.data,512).empty()||
           portapack::get_antenna_bias()||portapack::persistent_memory::config_converter()||
           portapack::persistent_memory::config_freq_rx_correction()!=0){
            status("RX START BLOCKED",false);return;
        }
        const size_t count=rx_count();
        bool any=false;
        for(size_t j=0;j<count;++j){
            const auto& e=rx_entry(j);
#if defined(NEPTUN_RF_CAL_ROLE)
            if(!preview_&&!e.enabled)continue;
#else
            if(count!=1&&!e.enabled)continue; // only a draft preview can ignore ON/OFF
#endif
            const auto& range=e.settings.range;
            const auto width=range.stop-range.start;
            if(width<=0||!bp::valid(e.rf)){status("INVALID PROFILE",false);return;}
            any=true;
        }
        if(!any){status("ENABLE CHANNEL",false);return;}
        if(watchdog_thread_){status("WATCHDOG BUSY",false);return;}
        watchdog_thread_=chThdCreateStatic(watchdog_wa_,sizeof watchdog_wa_,NORMALPRIO-1,watchdog_main,nullptr);
        if(!watchdog_thread_){status("WATCHDOG FAILED",false);return;}
        auto& rx=portapack::receiver_model;
        rfctl::save(rx,session_.saved_rf);
        baseband::run_image(portapack::spi_flash::image_tag_t{'N','I','N','1'});
        session_.owned=true;
        if(!image_idle()||!prepare_audio()){fail_live();return;}
        for(size_t j=0;j<count;++j){
            const auto& e=rx_entry(j);
#if !defined(NEPTUN_RF_CAL_ROLE)
            rx_state(j).guard={guard_level(e),false};
#endif
            // Live setup retains metrics for immediate SND/MUT toggles.
            // Preview and CAL are silent; no unused LOG/EXP tone work.
            ps::Identity id{controller_.epoch()+1,uint32_t(j),uint32_t(count),true,e.rf};
#if defined(NEPTUN_RF_CAL_ROLE)
            if(calibration_){id.usable_hz=calibration_->point().usable;
                id.response_id=calibration_->point().context.response_id;}
#endif
            if(!ni::setup_controlled(controller_,id,e.settings,session_.owned,!preview_)){
                fail_live();return;
            }
        }
        if(!controller_.begin(true)||!report_resources(false)){fail_live();return;}
        rfctl::start(rx,session_.saved_rf);session_.rx_enabled=true;
        session_.running=true;session_.tuned=false;session_.next=0;reset_pending_=0;timing_.have_finish=false;
#if !defined(NEPTUN_RF_CAL_ROLE)
        bank_divider_=refresh_membership();
        session_.capture.rate=0; // first prime must establish a new settle origin
        reuse_.clear();visit_round_.clear();requested_source_=0;
#endif
        reset_channels(Reset::Start);
#if !defined(NEPTUN_RF_CAL_ROLE)
        if(!preview_)refresh();
#endif
        kick();
    }
    void request_stop(){
        if(!session_.running)return;
        session_.running=false;timing_.next_queued=false;
        if(!controller_.pending())stop_live();
        else status("STOPPING",true,true);
    }
#if defined(NEPTUN_D16_LOCAL) && !defined(NEPTUN_RF_CAL_ROLE)
    __attribute__((optimize("no-tree-forwprop","no-move-loop-invariants")))
#endif
    __attribute__((noipa)) void stop_live(){
        if(!session_.owned)return;
        session_.running=false;timing_.next_queued=false;
        if(!drain_capture(false)){fail_live();return;}
        session_.tuned=false;
        if(!controller_.stop()){fail_live();return;}
        auto& rx=portapack::receiver_model;
        if(session_.rx_enabled){
            // Preserve the native STOP ordering: clear the lease
            // immediately after disable, before restoring the model.
            rx.disable();session_.rx_enabled=false;
            rx.set_target_frequency(session_.saved_rf.center);
            rfctl::apply_base(rx,session_.saved_rf.mode,session_.saved_rf.rate,session_.saved_rf.bandwidth);
            rfctl::apply_gain(rx,session_.saved_rf.gain,true);
        }
        baseband::shutdown();
        neptun_ipc::shared_barrier();
        const bool retired=!shared_memory.baseband_ready&&!shared_memory.baseband_message&&
            !shared_memory.m4_panic_msg[0]&&ps::Window(shared_memory.bb_data.data,512).empty();
        if(!audio_.release(retired)||!retired||!report_resources(true)||!controller_.close()){
            fail_live();return;
        }
        session_.owned=false;session_.audio_ready=false;
        stop_watchdog();
#if !defined(NEPTUN_RF_CAL_ROLE)
        if(!preview_)save_profile();
#endif
        reset_channels(Reset::Stop);
        if(preview_){
            auto* port=preview_;
            restore_rx_source();
            port->active=port->requested=false;
            port->meter->present(empty_record());
#if defined(NEPTUN_RF_CAL_ROLE)
            port->control->set_text("START CAL");
            if(!cal_transition_){calibration_.reset();port->status->set_text("CAL CANCELLED");}
#else
            const auto result=zero_.stop();
            const char* label="PREVIEW";
            if(result==Zero::Ready){
                editor_.cancel();
                label=write_zero()?"ZERO SAVED":"ZERO FAIL";
                (void)begin_editor();
            }else if(result==Zero::Retry){
                zero_retry_text(*port->control);return;
            }else if(result!=Zero::Idle)label="ZERO CANCELLED";
            port->control->set_text(label);
#endif
            return;
        }
#if !defined(NEPTUN_RF_CAL_ROLE)
        refresh();
#endif
    }
    __attribute__((noipa)) size_t enabled_from(size_t j)const{
#if !defined(NEPTUN_RF_CAL_ROLE)
        // Collect implies zero_.active(), so it always uses the bank count.
        // Outside Collect only a normal bank needs the count for the walk.
        const size_t count=active_.count;
        if(zero_.state==Zero::Collect)return first_pending(j,count,zero_.remaining);
        // One synchronous walk. Preview always admits the current index.
        // Re-read live flags each time, including after ON/OFF during SCAN.
        if(preview_)return j;
        for(size_t left=count;left&&!rx_entries_[j].enabled;--left){if(++j==count)j=0;}
#else
        const size_t count=rx_count();
        for(size_t k=0;k<count&&!rx_enabled(j);++k){if(++j==count)j=0;}
#endif
        return j;
    }
#if defined(NEPTUN_D16_LOCAL) && !defined(NEPTUN_RF_CAL_ROLE)
    __attribute__((optimize("no-tree-forwprop","no-move-loop-invariants")))
#endif
    __attribute__((noipa)) bool reset_gain(size_t j){
        if(!(reset_pending_&(1u<<j)))return true;
#if !defined(NEPTUN_RF_CAL_ROLE)
        reuse_.clear();
#endif
        const auto id=controller_.transaction_identity();
        if(id.transaction){
            unsigned ack_index=0;
            if(!image_idle()||controller_.state()!=gate::State::Ready||
               !gr::send(shared_memory.bb_data.data,512,id,j,gr::request))return false;
            baseband::spectrum_streaming_stop();
            if(!image_idle()||!gr::receive(shared_memory.bb_data.data,512,id,gr::ack,ack_index)||ack_index!=j)return false;
        }
        reset_pending_&=uint8_t(~(1u<<j));return true;
    }
    __attribute__((noipa)) gs::Applied applied_gain(size_t j)const{
        const auto& e=rx_entry(j);
#if !defined(NEPTUN_RF_CAL_ROLE)
        if(zero_.active())return gs::applied(e.lna,e.vga,0);
#endif
        return gs::applied(e.lna,e.vga,rx_state(j).range.step);
    }
#if !defined(NEPTUN_RF_CAL_ROLE)
    __attribute__((noipa)) static unsigned first_pending(unsigned start,unsigned count,uint8_t mask){
        // Both callers supply a subset of [0,count). Wrap once, outside
        // the bit scan. A zero mask retains the no-channel sentinel.
        unsigned bits=unsigned(mask)>>start;
        if(!bits){
            if(!mask)return count;
            start=0;bits=mask;
        }
        while(!(bits&1u)){bits>>=1;++start;}
        return start;
    }
    __attribute__((noipa)) uint32_t reuse_analog(unsigned j)const{
        auto& rx=portapack::receiver_model;
        return uint32_t(rx_entry(j).rf.dc)|(uint32_t(rx.lna())<<8)|(uint32_t(rx.vga())<<16)|(uint32_t(rx.rf_amp())<<24);
    }
    // Live membership changes only on START or after a drained edit.
    // Preview and ZERO use their own selection paths, never a live round.
#if defined(__ARM_ARCH_6M__) && defined(NEPTUN_D16_LOCAL) && !defined(NEPTUN_RF_CAL_ROLE)
    __attribute__((optimize("no-guess-branch-probability")))
#endif
    __attribute__((noipa)) uint8_t refresh_membership(){
        const auto* entries=rx_entries_;
        const unsigned n=rx_count();
        const bool all=n==1&&preview_;
        const uint8_t choice=bp::bank_rate(entries,n,all);
        unsigned mask=0,different=0;
        if(!all){
            static_assert(neptun_indicator::native_storage::channel_slots<=8,"live mask capacity");
            const auto* first=entries;
            using Range=decltype(first->settings.range);
            static_assert(sizeof(Range)==16&&std::has_unique_object_representations<Range>::value,
                          "compare only the two exact 64-bit endpoints");
            const auto* e=entries;
            const unsigned end=1u<<n;
            for(unsigned bit=1;bit<end;bit<<=1,++e){
                if(!e->enabled)continue;
                if(!mask)first=e;
                different|=e->settle_ms^first->settle_ms;
                different|=unsigned(std::memcmp(&e->settings.range,&first->settings.range,sizeof(Range)));
                mask|=bit;
            }
            // A bank preview is ZERO. Freeze the START divider and mask.
            // Multi-channel ZERO uses remaining, never live nominations.
            if(preview_){
                zero_.remaining=uint8_t(mask);
                if(choice&4u)mask=0;
            }
        }
        live_mask_=uint8_t(mask);
        uniform_band_=different==0;
        return choice&3u;
    }
    // One prepared geometry for nomination and actual dispatch.
    // No change to whole-band eligibility or translated-source admission.
    struct VisitGeometry {bp::Slice slice;uint64_t center;uint32_t rate,width;bool whole;};
#if defined(NEPTUN_D16_LOCAL) && !defined(NEPTUN_RF_CAL_ROLE)
    __attribute__((optimize("no-cse-follow-jumps")))
#endif
    __attribute__((noipa)) VisitGeometry visit_geometry(unsigned j,uint64_t cursor)const{
        const auto& e=rx_entry(j);const auto& st=e.settings;
        const uint64_t lo=st.range.start,start=cursor?cursor:lo;
        const uint64_t left=uint64_t(st.range.stop)-start;
        auto rf=e.rf;rf.rate=bank_divider_;
        const uint32_t cap=bp::max_width(rf);
        const bp::Slice slice{start,start+bp::tile_width(left,cap)};
        const bool whole=start==lo&&left&&left<=cap;
        const auto p=bp::plan_visit(slice,rf,false);
        return {slice,p.center,p.rate,p.width,whole};
    }
#if defined(NEPTUN_D16_LOCAL) && !defined(NEPTUN_RF_CAL_ROLE)
    __attribute__((optimize("no-tree-forwprop","no-move-loop-invariants")))
#endif
    __attribute__((noipa)) unsigned group_leader(unsigned anchor,unsigned count,uint8_t pending,
                                                 const VisitGeometry& anchor_plan)const{
        if(reset_pending_||count>neptun_indicator::native_storage::channel_slots)return anchor;
        rc::GroupOffer offers[neptun_indicator::native_storage::channel_slots];
        uint8_t eligible=0;
        for(unsigned j=0;j<count;++j){
            if(!(pending&(1u<<j)))continue;
            const auto& e=rx_entry(j);const auto& st=e.settings;
            if(!st.audio&&!rx_state(j).cursor){
                VisitGeometry peer;
                const VisitGeometry* plan=&anchor_plan;
                if(j!=anchor){
                    peer=visit_geometry(j,0);
                    plan=&peer;
                }
                if(plan->whole){
                    const auto gain=applied_gain(j);
                    offers[j]={plan->center,plan->width,plan->rate,
                        uint32_t(e.rf.dc)|(uint32_t(gain.lna)<<8)|(uint32_t(gain.vga)<<16)|(uint32_t(e.amp)<<24),e.settle_ms};
                    eligible|=uint8_t(1u<<j);
                    continue;
                }
            }
            // No candidate can replace an ineligible anchor, even if
            // later channels would cover one another.
            if(j==anchor)return anchor;
        }
        return rc::group_leader(offers,count,eligible,anchor);
    }
    // One admission implementation, run once when nominating a channel
    // and again immediately pre-IPC with live readback and a fresh timestamp.
    __attribute__((noipa)) bool cached_visit(unsigned j,uint64_t now)const{
        const auto& e=rx_entry(j);
        // Credits 0/1 are fine-proven 0.5/1 ms respectively. A nominal
        // 2-tick donor can lose a boundary on each core; a later wait
        // cannot stabilize its earlier DMA data. >=3 proves both settings.
        if(e.settle_ms<=1&&reuse_.settled_ticks==2)return false;
        static_assert(CH_FREQUENCY==1000,"SETTLE credits require 1-kHz OS clock");
        // Do not pass wire slot 0 to ChibiOS MS2ST: its ceiling macro
        // subtracts 1UL and wraps when given zero.
        if(reuse_.settled_ticks<e.settle_ms||!reuse_.fresh(j,now,e.settings.max_age_us))return false;
        auto& rx=portapack::receiver_model;
        const auto& k=reuse_.key;
        return !k.hi&&k.lo==uint64_t(rx.target_frequency())&&k.rate==rx.sampling_rate()&&
            k.bandwidth==rx.baseband_bandwidth()&&k.analog==reuse_analog(j);
    }
#endif
#if defined(NEPTUN_D16_LOCAL) && !defined(NEPTUN_RF_CAL_ROLE)
    __attribute__((optimize("no-split-wide-types")))
#endif
    __attribute__((noipa)) void prime_next(){
#if defined(NEPTUN_RF_CAL_ROLE)
        size_t fallback=enabled_from(session_.next);
#endif
        auto& rx=portapack::receiver_model;
#if !defined(NEPTUN_RF_CAL_ROLE)
        uint8_t candidates=0,pending=0;
        uint64_t source_now=0;
        const unsigned count=rx_count();
        if(rc::multiple_pending(live_mask_)){
            pending=visit_round_.pending(live_mask_);
            if(!pending){visit_round_.clear();reuse_.clear();pending=live_mask_;}
            if(reuse_.source&&!reset_pending_&&rx.modulation()==ReceiverModel::Mode::SpectrumAnalysis&&
               clock_now(source_now))candidates=uint8_t(pending&~reuse_.seen);
        }
        for(;;){
        const bool translated=candidates!=0;
        const auto choices=translated?candidates:pending;
        size_t j=choices?first_pending(session_.next,count,choices):enabled_from(session_.next);
        if(!rx_enabled(j))return;
        // A tiled anchor cannot be replaced. Keep the plan local to this
        // attempt so a rejected translation never leaks into the next one.
        auto plan=visit_geometry(j,rx_state(j).cursor);
        // A replacement must cover the anchor and strictly more peers.
        // For equal ranges and SETTLE any such peer has matching analog
        // (including DC), common Fs and thus identical center and coverage.
        if(!translated&&!uniform_band_&&plan.whole&&rc::multiple_pending(pending)){
            const auto anchor=j;
            j=group_leader(anchor,count,pending,plan);
            if(j!=anchor)plan=visit_geometry(j,rx_state(j).cursor);
        }
#else
        const size_t j=fallback;
#endif
        const auto& e=rx_entry(j);
#if defined(NEPTUN_RF_CAL_ROLE)
        if(!rx_enabled(j))return;
        if(!reset_gain(j)){fail_live();return;}
#endif
        const auto& st=e.settings;

#if defined(NEPTUN_RF_CAL_ROLE)
        const auto slice=bp::slice(st.range.start,st.range.stop,rx_state(j).cursor,e.rf);
        const bool fast_visit=bp::fast_visit(true,st.range.start,st.range.stop,slice.start,slice.stop);
        const auto g=applied_gain(j);
        const auto rf=bp::effective_visit(slice.stop-slice.start,e.rf,fast_visit);
        const auto center=bp::tune(slice.start,slice.stop,rf);
        const auto rate=bp::sample_rate(rf);
#else
        const auto g=applied_gain(j);
        const auto slice=plan.slice;
        const bool fast_visit=plan.whole;
        const auto rate=plan.rate;
        const auto center=translated?reuse_.key.lo:plan.center;
        const auto actual=rfctl::matches(rx,center,rate,{g.lna,g.vga,e.amp});
        if(translated){
            int32_t offset=0;
            // A tiled recipient must use its native LO and exactly one block.
            if(st.audio||(!fast_visit&&e.rf.average)||!actual||!cached_visit(j,source_now)||
               (center!=plan.center&&(!fast_visit||e.rf.dc==2||!rc::covers(center,plan.center,rate,plan.width,offset)))){
                candidates&=uint8_t(~(1u<<j));continue;
            }
        }
        session_.capture.shared_center=translated;
        const bool changed=!session_.capture.rate||!actual;
        if(!reset_gain(j)){fail_live();return;}
        // An exact match already proves that every setter would be idle.
        // Keep the final readback and both transaction boundary checks.
        if(!actual){
#endif
        // Fixed within a bank. A membership change uses the stock RX setter.
        if(rx.sampling_rate()!=rate)rx.set_sampling_rate(rate);
        rfctl::apply_gain(rx,{g.lna,g.vga,e.amp},false);
        if(uint64_t(rx.target_frequency())!=center){
            // Preserve scoped stock fast-retune and configured SETTLE.
            const bool fast=rate==20000000u;
            if(fast)radio::set_fast_retune(true);
            rx.set_target_frequency(center);
            if(fast)radio::set_fast_retune(false);
        }
#if !defined(NEPTUN_RF_CAL_ROLE)
        }
#endif
        if(!rfctl::frequency_matches(rx,center,rate)){fail_live();return;}
        session_.capture.slice=slice;session_.capture.center=center;session_.capture.rate=rate;
        session_.capture.index=j;session_.tuned=true;
#if !defined(NEPTUN_RF_CAL_ROLE)
        session_.capture.whole_band=fast_visit;
        if(changed){session_.capture.settle_tick=mark_tune();reuse_.clear();}
        return;
        }
#else
        session_.capture.settle_tick=chTimeNow();
#endif
    }
    // Re-read applied model state at both ends of the finite transaction.
    // The pre-dispatch and post-retirement checks are intentionally separate.
    __attribute__((noipa)) bool tuned_context_matches()const{
        const auto& e=rx_entry(session_.capture.index);
        auto& rx=portapack::receiver_model;
        const auto g=applied_gain(session_.capture.index);
        const auto& cap=session_.capture;
#if defined(NEPTUN_RF_CAL_ROLE)
        if(calibration_){
            const auto& p=calibration_->point();const auto& k=p.context;
            // All plan geometry and gain must match the immutable entry.
            // Re-read actual model state at BOTH dispatch and retirement.
            // The subsequent CAL consumer uses this accepted context;
            // it never reconstructs an independent RF observation.
            if(cap.slice.start!=p.start||cap.slice.stop!=p.start+k.width||
               cap.center!=k.center||cap.rate!=k.rate||
               bp::filter_width(cap.slice.stop-cap.slice.start,e.rf)!=k.width||
               g.lna!=k.lna||g.vga!=k.vga||e.amp!=(k.amp!=0)||
               e.rf.dc!=k.dc||rx_state(cap.index).range.automatic||
               rx.baseband_bandwidth()!=p.rf_bandwidth)return false;
        }
#endif
        return rfctl::matches(rx,cap.center,cap.rate,{g.lna,g.vga,e.amp});
    }
    bool ready_capture()const{return mb::done_hint(shared_memory.bb_data.data);}
#if !defined(NEPTUN_RF_CAL_ROLE)
    // Only the next segment of the same immutable logical channel; never an
    // early tune for a MUX partner, audio, ZERO, auto gain or preview.
    __attribute__((noipa)) uint64_t scan_next_center(){
        const auto& cap=session_.capture;const auto& e=rx_entry(cap.index);
        if(portapack::receiver_model.modulation()!=ReceiverModel::Mode::SpectrumAnalysis||preview_||cap.shared_center||
           cap.rate!=20000000u||rx_state(cap.index).range.automatic||
           e.settings.mode!=pe::c::Mode::Manual||cap.slice.stop>=uint64_t(e.settings.range.stop))return 0;
        const auto plan=visit_geometry(cap.index,cap.slice.stop);
        scan_stop_=plan.slice.stop;return plan.rate==cap.rate&&plan.center!=cap.center?plan.center:0;
    }
    void try_scan_early(){
        if(!session_.running||!scan_center_||scan_prepared_||!image_idle())return;
        const auto id=controller_.transaction_identity();const auto& cap=session_.capture;
        const auto& e=rx_entry(cap.index);
        const auto center=scan_center_;
        if(!scan_release_probe::read(shared_memory.bb_data.data,512,id,e.settings.id)||
           !tuned_context_matches())return;
        auto& rx=portapack::receiver_model;
        radio::set_fast_retune(true);rx.set_target_frequency(center);radio::set_fast_retune(false);
        // Physical old context was checked before retuning, captured slice and
        // request identity remain immutable. Store only the new live center.
        session_.capture.center=center;
        if(!tuned_context_matches()){fail_live();return;}
        scan_tick_=mark_tune();scan_prepared_=true;
    }

#endif
    __attribute__((noipa)) void queue_next(){
        if(session_.running&&!timing_.next_queued&&!controller_.pending())timing_.next_queued=post_kick();
    }
#if defined(NEPTUN_D16_LOCAL) && (NEPTUN_D16_LOCAL & 4) && !defined(NEPTUN_RF_CAL_ROLE)
    __attribute__((optimize("no-tree-forwprop","no-move-loop-invariants")))
#endif
    void kick(){
        if(!session_.running||controller_.pending())return;
        const uint32_t started=chTimeNow();
        if(!image_idle()){fail_live();return;}
        if(!session_.tuned||!rx_enabled(session_.capture.index)){
            session_.tuned=false;
            prime_next();
            if(!session_.running)return;
            if(!session_.tuned){stop_live();return;}
        }
        const auto& e=rx_entry(session_.capture.index);
        const auto& s=e.settings;
#if defined(NEPTUN_RF_CAL_ROLE)
        if(calibration_&&portapack::receiver_model.baseband_bandwidth()!=calibration_->point().rf_bandwidth){
            end_cal("CAL RF MISMATCH",false);return;
        }
#endif
        if(!tuned_context_matches()||!clock_now(timing_.capture_begin)){fail_live();return;}
        const auto tick=chTimeNow();
#if defined(NEPTUN_RF_CAL_ROLE)
        const auto required=MS2ST(e.settle_ms);
#else
        // Both small settings use the same fine timer. A single OS-tick
        // boundary alone does not prove a full millisecond has elapsed.
        const bool fine=e.settle_ms<=1;
        const uint32_t required=fine?0u:uint32_t(e.settle_ms);
#endif
        const auto delay=rc::settle_remaining(tick,session_.capture.settle_tick,required);
#if !defined(NEPTUN_RF_CAL_ROLE)
        const size_t j=session_.capture.index;
        const bool muted=preview_||!s.audio;
        auto& cap=session_.capture;
        // Both SOLO and early SCAN require mute. A sounding channel
        // cannot use either path, so it needs no second channel walk.
        const bool only=muted&&live_mask_==(1u<<j);
        const bool solo=rc::solo_pair(only,
            cap.whole_band&&!cap.shared_center,!s.audio,!rx_state(j).range.automatic,!e.rf.average);
        // Recompute on each dispatch, including when the tuned context is reused.
        // Enabling another channel during LIVE must not keep the prior batch size.
        cap.blocks=uint8_t(solo?2:bp::visit_blocks(e.rf,cap.whole_band));
        // Do not let early preparation change the MUX visit order.
        scan_center_=rc::scan_same_turn(only,solo,muted)?scan_next_center():0;
        // Overlap local visit planning with the original TIMER3 dwell.
        // Keep the pre-plan tick for timeout, donor age and integer SETTLE.
        // No reuse, RF retune or request publication before this check.
        if(fine&&!fine_settled(tick,e.settle_ms!=0)){fail_live();return;}
        if(!session_.running)return;
        auto& rx=portapack::receiver_model;
        const bool share=!preview_&&muted&&!only&&cap.blocks==1&&!reset_pending_&&
            rx.modulation()==ReceiverModel::Mode::SpectrumAnalysis;
        requested_source_=0;
        if(share&&!delay&&cached_visit(j,timing_.capture_begin)){
            requested_source_=reuse_.source;reuse_.mark(j);
            // Preserve the original conservative time bound on M0, too.
            timing_.capture_begin=reuse_.oldest;
        }else{
            reuse_.clear();
            // An expired translated request MUST NOT become a physical
            // capture at the shared center. Re-prime its native RF first.
            if(cap.shared_center){session_.tuned=false;queue_next();return;}
            // Waiting after DMA cannot stabilize an earlier IQ block.
            if(share)reuse_.begin({cap.center,0,cap.rate,rx.baseband_bandwidth(),reuse_analog(j)},
                                  j,rc::capture_oldest(timing_.capture_begin,delay),
                                  fine?e.settle_ms:uint32_t(tick-cap.settle_tick)+delay);
        }
#endif
        if(!ni::dispatch_controlled(controller_,{s.profile_generation,s.id,session_.capture.slice.start,session_.capture.slice.stop},
                                    session_.owned,uint16_t(delay)
#if !defined(NEPTUN_RF_CAL_ROLE)
                                    ,uint8_t((bank_divider_<<3)|(scan_center_?5:solo?4:muted?3:1)),requested_source_
#endif
                                    )){fail_live();return;}
        timing_.issue_end_tick=chTimeNow();
        if(!controller_.pending()){fail_live();return;}
        // Retain the previous complete timing snapshot during a pending
        // request, including when STOP discards that unfinished request.
        timing_.issue_start_tick=started;timing_.issue_delay=delay;
    }
#if defined(NEPTUN_D16_LOCAL) && (NEPTUN_D16_LOCAL & 2) && !defined(NEPTUN_RF_CAL_ROLE)
    __attribute__((optimize("no-tree-forwprop","no-move-loop-invariants")))
#endif
    __attribute__((noipa)) bool finish_capture(bool publish,bool recovered=false){
        const uint32_t started=chTimeNow();
        const auto id=controller_.transaction_identity();
        if(!image_idle())return false;
        uint64_t now;
        if(!clock_now(now)){fail_live();return false;}
        const auto& capture=session_.capture;
        const size_t j=capture.index;const auto& e=rx_entry(j);auto& state=rx_state(j);
        const auto& s=e.settings;const auto& slice=capture.slice;const auto rate=capture.rate;
        // Snapshot the retired request before collect may emit a tone ACK.
        uint16_t measured_rails=0;
        rd::Stats discarded{};
#if defined(NEPTUN_RF_CAL_ROLE)
        const bool fast=bp::fast_visit(s.mode==pe::c::Mode::Manual,s.range.start,s.range.stop,slice.start,slice.stop);
        const unsigned blocks=bp::visit_blocks(e.rf,fast);
#else
        const unsigned blocks=capture.blocks;
#endif
        if(!aa::collect_retired(shared_memory.bb_data.data,512,id,rate,publish?state.diag:discarded,
                               measured_rails,publish?blocks:0))
            return false;
        #if defined(NEPTUN_RF_CAL_ROLE)
        if(publish&&!tuned_context_matches())return false;
#else
        if(publish&&!tuned_context_matches())return false;
#endif
        if(!controller_.pending_sound(publish&&!preview_&&s.audio)){fail_live();return false;}
        // Submission is an oldest bound on capture time, including any
        // deferred settling. No subtraction of unrelated M4/M0 clocks.
        timing_.audio_ticks=0;
        const bool fresh=controller_.collect(true,{true,timing_.capture_begin},now,s.max_age_us
#if !defined(NEPTUN_RF_CAL_ROLE)
            ,publish?&state.guard:nullptr
#endif
            );
        if(controller_.state()==gate::State::Fault){fail_live();return false;}
        if(controller_.pending()){fail_live();return false;}
        if(!publish){session_.tuned=false;
#if !defined(NEPTUN_RF_CAL_ROLE)
            reuse_.clear();
#endif
            return true;}
        // Native Complete coverage/rate/rails checked during retirement,
        // before CORE collect and before any AUDIO command.
        state.record=fresh?controller_.view():empty_record();
        state.rails=fresh?0:measured_rails;
        if(state.rails)state.record.end_us=timing_.capture_begin;
        state.band=fresh?state.record.row.absolute:neptun_indicator::presentation::unavailable;
        if(!image_idle()){fail_live();return false;}
#if !defined(NEPTUN_RF_CAL_ROLE)
        // state.record is a display-only copy after CORE/ALARM collection.
        // Remap just the two LED counters; the raw dB and all measurements
        // remain absolute. Reuse the original visual history and Painter.
        bool visible=fresh;
        if(state.relative.active()&&(!fresh||!state.relative.update(state.record.row))){
            visible=false;state.relative.suspend();
            state.peaks.reset();
        }
#endif
        const auto& row=state.record.row;
#if !defined(NEPTUN_RF_CAL_ROLE)
        if(visible&&(row.flags&neptun_indicator::presentation::Fresh))observe_visual(state,row,chTimeNow());
        else state.peaks.flash.reset();
        if(state.rails&&state.range.automatic)state.peaks.clip.observe(1,chTimeNow());
#else
        if(fresh&&(row.flags&neptun_indicator::presentation::Fresh)){
            const uint32_t tick=chTimeNow();
            if(row.flags&neptun_indicator::presentation::PrimaryBar)state.peaks.avg.observe(row.primary_count,tick);
            if(row.flags&neptun_indicator::presentation::SecondaryBar)state.peaks.act.observe(row.secondary_count,tick);
        }
#endif
#if defined(NEPTUN_RF_CAL_ROLE)
        const bool whole_band=slice.start==uint64_t(s.range.start)&&slice.stop==uint64_t(s.range.stop);
#else
        const bool whole_band=capture.whole_band;
        // A refused source has an empty retirement. Retry the same tile
        // physically. Advance before an AR change can clear the stats.
        if(!requested_source_||state.diag.rate)state.cursor=bp::advance(slice,s.range.stop);
#endif
        const bool changed=
#if !defined(NEPTUN_RF_CAL_ROLE)
            !zero_.active()&&
#endif
            state.range.observe(e.lna,e.vga,state.diag.rate==rate,fresh,state.rails,state.diag.peak_power);
#if defined(NEPTUN_RF_CAL_ROLE)
        if(changed){clear_channel(j);reset_pending_|=uint8_t(1u<<j);}
#else
        if(changed){clear_channel(j,true);reset_pending_|=uint8_t(1u<<j);}
#endif
#if !defined(NEPTUN_RF_CAL_ROLE)
        if(!fresh||changed)reuse_.clear();
        else if(reuse_.seen&&!requested_source_)reuse_.source=id.transaction;
        // RX and SH count only qualified observations.
        if(fresh){
            auto& visits=requested_source_?state.shared_visits:state.physical_blocks;
            const auto added=requested_source_?1u:blocks;
            if(visits<=UINT32_MAX-added)visits+=added;
        }
#endif
#if defined(NEPTUN_RF_CAL_ROLE)
        state.cursor=bp::advance(slice,s.range.stop);
#else
        const bool scan_chain=scan_prepared_&&fresh&&!changed&&state.cursor&&rx_enabled(j);
        if(!scan_chain&&!preview_&&(!requested_source_||fresh))visit_round_.mark(j);
        if(!requested_source_)
#endif
        {
#if !defined(NEPTUN_RF_CAL_ROLE)
            session_.next=scan_chain?j:j+1;
#else
            session_.next=j+1;
#endif
            if(session_.next==rx_count())session_.next=0;
        }
        session_.tuned=!changed&&whole_band
#if !defined(NEPTUN_RF_CAL_ROLE)
            &&!capture.shared_center
#endif
            &&enabled_from(session_.next)==j;
#if !defined(NEPTUN_RF_CAL_ROLE)
        if(scan_prepared_){
            session_.capture.settle_tick=scan_tick_;
            if(scan_chain){
                session_.capture.slice.start=state.cursor;
                session_.capture.slice.stop=scan_stop_;
                session_.tuned=true;
            }
            scan_prepared_=false;
        }
#endif
        state.timing[0]=timing_.issue_end_tick-timing_.issue_start_tick;
        state.timing[3]=timing_.have_finish?timing_.issue_start_tick-timing_.last_finish_tick:0;
        state.timing[4]=timing_.issue_delay;
        timing_.last_finish_tick=chTimeNow();timing_.have_finish=true;
        state.timing[1]=started-timing_.issue_end_tick;
        state.timing[2]=timing_.last_finish_tick-started;
        state.timing[5]=recovered?1:0;
        state.timing[6]=timing_.audio_ticks;
#if !defined(NEPTUN_RF_CAL_ROLE)
        if(fresh&&controller_.acknowledged_tone())state.timing[6]|=rd::audio_acknowledged_bit;
#endif
        state.timing_valid=true;
#if !defined(NEPTUN_RF_CAL_ROLE)
        if(zero_.active()){
            if(!zero_.capture(j,row,!state.cursor,false))session_.running=false;
            else if(!(zero_.remaining&(1u<<j)))session_.tuned=false;
        }
#endif
        return true;
    }
    bool drain_capture(bool publish){
        if(!controller_.pending())return true;
        if(!ready_capture())baseband::spectrum_streaming_stop();
        return finish_capture(publish);
    }
    __attribute__((noipa)) void on_capture(bool recovered=false){
#if defined(NEPTUN_RF_CAL_ROLE)
        if(!session_.owned||!controller_.pending()||!ready_capture())return;
        const auto id=controller_.transaction_identity();
#else
        if(!session_.owned||!controller_.pending())return;
        if(!ready_capture()){try_scan_early();return;}
#endif
        if(!finish_capture(session_.running,recovered)){fail_live();return;}
#if defined(NEPTUN_RF_CAL_ROLE)
        if(session_.running&&calibration_&&cal_step(id))return;
#endif
        // One retired transaction may issue exactly one next request.
        // The M4 completion remains deferred; no loop or new RX owner.
        // Avoid a second M0 queue hop on the normal capture path.
        if(session_.running)kick();else stop_live();
    }
#if !defined(NEPTUN_RF_CAL_ROLE)
    __attribute__((noipa))
#endif
    void watchdog(){
        if(!session_.owned)return;
#if !defined(NEPTUN_RF_CAL_ROLE)
        // ZERO is bounded by progress, not by total span or sweep count.
        const auto now=chTimeNow();
        const bool zero_stalled=zero_.active()&&uint32_t(now-timing_.last_finish_tick)>=MS2ST(20000);
        if(!zero_stalled){
            if(!controller_.pending()){if(session_.running)kick();return;}
            if(ready_capture()){on_capture(true);return;}
            if(uint32_t(now-timing_.issue_end_tick)<MS2ST(2000))return;
        }
        if(zero_.active())zero_.retry(session_.capture.index,true);
        stop_live();
#else
        if(!controller_.pending()){if(session_.running)kick();return;}
        if(ready_capture()){on_capture(true);return;}
        if(uint32_t(chTimeNow()-timing_.issue_end_tick)>=MS2ST(2000))stop_live();
#endif
    }
    void sample(){
        if(!session_.running)return;
        uint64_t now=0;
        if(!clock_now(now)){fail_live();return;}
        // Display event only ages and renders. Recovery uses periodic local wake.
        for(size_t j=0;j<rx_count();++j){
            const auto& state=rx_state(j);
            if(cr::expired(state.record,state.rails,now,rx_entry(j).settings.max_age_us))
                clear_reading(j);
        }
        if(preview_){
#if !defined(NEPTUN_RF_CAL_ROLE)
            if(zero_.active())return;
#endif
            const auto& state=rx_state(0);
            preview_->meter->present(state.record,state.rails,state.peaks.display(chTimeNow()));
        }
#if !defined(NEPTUN_RF_CAL_ROLE)
        else refresh_rows(false);
#endif
    }
    static void request(void* p,Command c,unsigned slot){
        static_cast<ControllerView*>(p)->dispatch_request(c,slot);
    }
    static bool stopped(void* p){return !static_cast<ControllerView*>(p)->session_.owned;}
#if !defined(NEPTUN_RF_CAL_ROLE)
    // The one existing visual-history owner follows whichever UI scale
    // is currently displayed. No measurement/IPC/ALARM state is changed.
    static __attribute__((noipa)) void observe_visual(ChannelRuntime& state,const pv::Row& row,uint32_t tick){
        if(row.flags&pv::PrimaryBar)state.peaks.avg.observe(row.primary_count,tick);
        if(row.flags&pv::SecondaryBar){
            state.peaks.act.observe(row.secondary_count,tick);state.peaks.flash.observe(row.secondary_count,tick);
        }else state.peaks.flash.reset();
    }
#endif
    __attribute__((noipa)) void clear_reading(size_t j,bool peak=false){
        auto& state=rx_state(j);state.record=empty_record();state.rails=0;
#if !defined(NEPTUN_RF_CAL_ROLE)
        if(state.relative.active()){state.relative.suspend();peak=true;}
#endif
        if(peak)state.peaks.reset();
#if !defined(NEPTUN_RF_CAL_ROLE)
        else state.peaks.flash.reset();
        state.guard.active=false;
#endif
    }
    __attribute__((noipa)) void clear_channel(size_t j
#if !defined(NEPTUN_RF_CAL_ROLE)
        ,bool automatic=false
#endif
    ){
        auto& state=rx_state(j);state.diag.rate=0;
#if !defined(NEPTUN_RF_CAL_ROLE)
        // Never freeze the display or learn a new reference after an RF change.
        state.relative.reset();
        // OVL already has an empty record, actual rail count and capture
        // timestamp. Never substitute an amplitude for clipped samples.
        if(automatic&&state.rails)return;
        clear_reading(j,!automatic);state.band=neptun_indicator::presentation::unavailable;
#else
        clear_reading(j,true);state.band=neptun_indicator::presentation::unavailable;
#endif
    }
    // Keep last stopped diagnostics, clear all observations for a new
    // session, and reset gain policy only when the active profile changes.
    enum class Reset:uint8_t {Stop,Start,Profile};
    __attribute__((noipa)) void reset_channels(Reset mode){
#if !defined(NEPTUN_RF_CAL_ROLE)
        scan_center_=0;scan_prepared_=false;
#endif
        for(size_t j=0;j<(preview_?rx_count():capacity);++j){
            auto& state=rx_state(j);
#if !defined(NEPTUN_RF_CAL_ROLE)
            if(mode==Reset::Stop)state.relative.reset();
#endif
            if(mode==Reset::Stop){clear_reading(j,true);continue;}
            clear_channel(j);state.timing_valid=false;
            if(mode==Reset::Start){state.cursor=0;state.range.reset_run();
#if !defined(NEPTUN_RF_CAL_ROLE)
                state.physical_blocks=state.shared_visits=0;
#endif
            }
            else state.range.mode(false);
        }
        if(mode==Reset::Profile){
            reset_pending_=0;
        }
    }
#if !defined(NEPTUN_RF_CAL_ROLE)
    __attribute__((noipa)) void save_profile(){if(!session_.owned&&dirty_&&storage_.save(active_,banks_.draft()))dirty_=false;}
    __attribute__((noipa)) void apply_volume(){
        auto& rx=portapack::receiver_model;
        rx.set_headphone_volume(volume_t::decibel(int(general_.volume)-99)+audio::headphone::volume_range().max);
    }
    static bool save_general(void* p,const neptun_indicator::native_storage::General& g){
        auto& self=*static_cast<ControllerView*>(p);
        if(self.session_.owned||!self.storage_.save_general(g))return false;
        self.general_=g;self.general_dirty_=false;self.apply_volume();return true;
    }
    static unsigned current_bank(void* p){return static_cast<ControllerView*>(p)->storage_.bank();}
#endif
    // Native CAL acquisition uses the existing single-channel preview
    // lease, but the input is a measured global plan, not a profile draft.
    // Rebind only after a fully retired context; keep staged results until
    // all contexts are acquired and the existing A/B commit has verified.
#if defined(NEPTUN_RF_CAL_ROLE)
    __attribute__((noipa))
#endif
    bool start_preview(const pe::Entry* e,PreviewPort* port){
#if !defined(NEPTUN_RF_CAL_ROLE)
        if(!e){zero_.start();timing_.last_finish_tick=chTimeNow();}
        else
#endif
        {rx_entries_=e;rx_states_=runtime_+capacity-1;rx_state(0).range.mode(false);}
        preview_=port;
        port->requested=true;port->active=true;
        start_live();
        if(!session_.owned||!session_.running){
            if(!session_.owned&&preview_)restore_rx_source();
#if !defined(NEPTUN_RF_CAL_ROLE)
            zero_.stop();
#endif
            port->requested=port->active=false;
            return false;
        }
        return true;
    }
#if defined(NEPTUN_RF_CAL_ROLE)
    bool start_cal_context(PreviewPort* port){
        if(!calibration_||!calibration_->run.active()||session_.owned||preview_)return false;
        auto& c=*calibration_;
        const auto& point=c.point();const auto& k=point.context;
        if(!c.run.next()||!neptun_indicator::rf_observation::same(k,*c.run.next()))return false;
        auto& e=c.entry;
        e.settings.profile_generation=1;e.settings.id=1;
        e.settings.range={int64_t(point.start),int64_t(point.start+k.width)};
        e.settings.max_age_us=1000000;e.settings.mode=pe::c::Mode::Manual;e.settings.audio=false;
        e.enabled=true;e.lna=k.lna;e.vga=k.vga;e.amp=k.amp!=0;e.rf=point.rf();
        e.settle_ms=200;c.attempts=0;
        if(!pe::valid_gain(e)||!neptun_indicator::settings_validation::valid(e.settings,lo,hi))return false;
        port->status->set_text("CAL ACQUIRE");
        const auto frequency=pe::format_rf_hz(k.center);
        cal_context(frequency.data);
        return start_preview(&e,port);
    }
    bool begin_cal(PreviewPort* port){
        if(!port->status||session_.owned||preview_||calibration_||controller_.epoch()==UINT64_MAX)return false;
        auto c=ns::cal_heap::object<CalState>();
        if(!c||!storage_.load_response_plan(c->plan)){port->status->set_text("CAL PLAN FAIL");return false;}
        const unsigned n=c->plan.count;
        c->storage=ns::cal_heap::array<CalValue>(3u*n);
        if(!c->storage){port->status->set_text("CAL NO MEMORY");return false;}
        auto* data=c->storage.get();
        c->active={data,0,n,0};c->staged={data+n,0,n,0};c->readback={data+2u*n,0,n,0};
        storage_.load_calibration(c->active,c->readback);
        if(!c->run.begin_from(storage_,c->active,c->staged,c->readback,c->plan.points.get(),n,
                              controller_.epoch()+1,true,30,true)){
            port->status->set_text("CAL STORAGE FAIL");return false;
        }
        calibration_=std::move(c);
        if(start_cal_context(port))return true;
        if(!session_.owned){calibration_.reset();port->status->set_text("CAL START FAIL");}
        return false;
    }
    void end_cal(const char* reason,bool commit){
        auto* port=preview_;
        cal_transition_=true;stop_live();cal_transition_=false;
        if(session_.owned)return;
        if(commit)reason=calibration_->run.commit(true)?"CAL SAVED":"CAL SD FAIL";
        calibration_.reset();
        if(port){port->requested=port->active=false;port->status->set_text(reason);}
    }
    bool cal_step(neptun_ipc::Identity id){
        namespace ro=neptun_indicator::rf_observation;
        namespace an=neptun_indicator::adaptive_noise;
        using R=ns::CalibrationRun::Result;
        auto& c=*calibration_;
        const auto& state=rx_state(0);const auto& d=state.diag;
        // Sole caller is on_capture after finish_capture(true) succeeded.
        // The exact context passed tuned_context_matches before dispatch
        // and again after physical retirement. CAL is fixed gain; no
        // audio command or range update can modify that accepted context.
        const auto& actual=c.point().context;
        const bool good=state.record.quality()==pe::c::Quality::Fresh&&rd::valid(d)&&
            d.rate==actual.rate&&rd::full_coverage(d.coverage)&&!state.rails&&
            d.noise_candidate&&d.noise_bw_hz;
        const unsigned bits=d.noise_candidate&65535u;
        const int16_t density=int16_t(bits<=32767u?int(bits):int(bits)-65536);
        const ro::NoiseFrame frame{{actual,id.epoch,id.transaction,state.rails,good},
            {good?an::Status::Ready:an::Status::Invalid,good?density:an::unavailable},
            state.record.row.absolute,false};
        const auto result=c.run.observe(frame);
        if(result==R::Complete){end_cal("CAL SAVED",true);return true;}
        if(result==R::ContextComplete){
            auto* port=preview_;
            cal_transition_=true;stop_live();cal_transition_=false;
            if(session_.owned)return true;
            if(controller_.epoch()!=UINT64_MAX&&c.run.rebind(controller_.epoch()+1,true)&&start_cal_context(port))return true;
            if(!session_.owned){calibration_.reset();port->requested=port->active=false;
                port->status->set_text("CAL NEXT FAIL");}
            return true;
        }
        if(++c.attempts>=256){end_cal("CAL UNSTABLE",false);return true;}
        char progress[]="CAL 00/32";
        const unsigned n=c.run.samples();progress[4]=char('0'+n/10);progress[5]=char('0'+n%10);
        preview_->status->set_text(progress);
        return false;
    }
#endif
#if !defined(NEPTUN_RF_CAL_ROLE)
    __attribute__((noipa)) void zero_retry_text(LocalButton& button){
        char retry[]="ZERO RETRY CH1 INVALID";
        retry[13]=char('1'+zero_.failed_channel());
        if(zero_.timed_out())std::memcpy(retry+15,"TIMEOUT",7);
        button.set_text(retry);
    }
    __attribute__((noipa)) bool write_zero(){
        auto pending=active_;
        pending.entries=banks_.draft();
        ++pending.revision;
        pe::copy_entries(pending.entries,active_.entries,active_.count);
        for(size_t j=0;j<ns::channel_slots;++j){
            if(!pending.entries[j].enabled)continue;
            auto& e=pending.entries[j].settings;
            if(!cal::zero_two(e.avg_scale,zero_.channels[j].avg)||!cal::zero_two(e.act_scale,zero_.channels[j].act))return false;
        }
        // The inactive bank is also the readback scratch, after encode.
        // A failed write or decode cannot modify the live profile.
        if(!storage_.save(pending,pending.entries))return false;
        // Publish the complete validated readback, like Editor::commit.
        // The staged copy changed only the enabled channels' scale pairs.
        pe::copy_entries(active_.entries,pending.entries,active_.count);
        for(size_t j=0;j<ns::channel_slots;++j){
            if(!active_.entries[j].enabled)continue;
            runtime_[j].range.step=0; // match the calibrated nominal gain on START
        }
        active_.revision=pending.revision;
        return true;
    }
    static bool preview_request(void* p,size_t index,PreviewPort* port){
        auto& self=*static_cast<ControllerView*>(p);
        if(!port){
            if(self.preview_)self.stop_live();
            return !self.session_.owned&&!self.preview_;
        }
        if(self.session_.owned||self.preview_||!port->meter||!port->control||
           self.active_.count!=neptun_indicator::native_storage::channel_slots)return false;
        if(index==ns::channel_slots){
            if(self.dirty_||self.active_.revision==UINT64_MAX)return false;
            if(!self.start_preview(nullptr,port))return false;
            port->control->set_text("ZERO RUN...");return true;
        }
        const auto* e=pe::preview_entry(self.active_,self.editor_,index,lo,hi);
        return e&&self.start_preview(e,port);
    }
    bool change_bank(int delta){
        if(session_.owned||!delta)return false;
        save_profile();if(dirty_)return false;
        constexpr int banks=neptun_indicator::native_storage::Store::banks;
        const unsigned bank=unsigned(mr::wrap(int(storage_.bank()),delta,banks));
        if(!storage_.select(bank,active_,banks_.draft()))return false;
        neptun_indicator::native_storage::fill_slots(active_,general_);
        general_.bank=uint8_t(bank);
        general_dirty_=!storage_.save_general(general_);
        reset_channels(Reset::Profile);session_.page=0;refresh();return true;
    }
    __attribute__((noipa)) bool begin_editor(){
        return editor_.begin(active_,banks_.draft(),capacity,lo,hi)==pe::Result::Ok;
    }
    static bool editor_bank(void* p,int delta){
        auto& self=*static_cast<ControllerView*>(p);self.editor_.cancel();
        const bool changed=self.change_bank(delta);
        const bool opened=self.begin_editor();
        return changed&&opened;
    }
    static void finished(void* p,bool applied){
        auto& self=*static_cast<ControllerView*>(p);
        if(applied){self.reset_channels(Reset::Profile);self.dirty_=true;self.save_profile();}
        self.nav_.pop();
    }
    // Both the full refresh and the frame event consume the same accepted
    // channel record. Metadata is regenerated only for a full refresh.
#if defined(NEPTUN_D16_LOCAL) && (NEPTUN_D16_LOCAL & 8) && !defined(NEPTUN_RF_CAL_ROLE)
    __attribute__((optimize("no-tree-forwprop","no-move-loop-invariants")))
#endif
    __attribute__((noipa)) void refresh_rows(bool metadata){
        const uint32_t tick=chTimeNow();
        for(unsigned i=0;i<geom::visible_rows;++i){
            const size_t j=session_.page+i;
            if(j>=active_.count){if(metadata)clear(i);else break;continue;}
            const auto& e=banks_.active()[j];const auto& state=runtime_[j];
            if(metadata)refresh_metadata(i,j);
            update_meter(i,e.enabled&&!state.relative.suspended()?state.record:empty_record(),
                e.enabled?state.rails:0,e.enabled?state.peaks.display(tick):0,
                e.enabled&&state.peaks.clip.value(tick)?60:state.relative.active()?255:state.guard.level);
        }
    }
    __attribute__((noipa)) void refresh_metadata(unsigned i,size_t j){
        const auto& e=banks_.active()[j];
        // Write the final range once, without two padded temporary strings.
        // Two exact Hz endpoints (up to ten digits each) + delimiter.
        // SCAN status remains on the RF/DSP page, not in the frequency field.
        char range[21];char* end=range;
        end=pe::append_rf_hz(end,e.settings.range.start);
        *end++='-';
        end=pe::append_rf_hz(end,e.settings.range.stop);
        auto& state=runtime_[j];state.guard.level=guard_level(e);
        present_metadata(i,e.name.text(),std::string_view(range,size_t(end-range)),e.enabled,e.settings.audio,state.range.automatic,state.guard.level);
    }
    __attribute__((noipa)) void refresh(){
        if(session_.page>=active_.count)session_.page=0;
        const char* msg=active_.count>neptun_indicator::native_storage::channel_slots?"LEGACY >6 / F16":dirty_&&!session_.owned?"SD SAVE FAILED":general_dirty_?"SET SAVE FAILED":storage_.recovery_pending()?"SD RECOVERY PENDING":nullptr;
        set_profile(msg?std::string_view{msg}:active_.name.text(),session_.running,storage_.bank());
        refresh_rows(true);
    }
    void edit(size_t index,bool settings=false,bool overview=false){
        // Menu is a stopped editor, not a second RX owner. Complete
        // the existing safe stop path before opening it; no auto restart.
        if(session_.owned)stop_live();
        if(session_.owned)return;
        if(active_.count!=neptun_indicator::native_storage::channel_slots){status("LEGACY >6 / F16",false,true);return;}
        if(!begin_editor())return;
        const ProfileActions actions{this,stopped,finished};
        __attribute__((section(".rodata.ui.external_app.neptun_indicator.config_actions"),used))
        static const ConfigActions config{editor_bank,save_general,current_bank,preview_request};
        show_owned(nav_,new ConfigMenu(nav_,editor_,active_,actions,index,runtime_,settings,overview,general_,config));
    }
    __attribute__((noipa)) void invalidate_rx(unsigned j){
        if(!session_.owned)return;
        // This runs after drain_capture; never change either core mid-request.
        const uint8_t next=refresh_membership();
        for(unsigned i=0;i<ns::channel_slots;++i){
            if(!rx_enabled(i))reset_pending_&=uint8_t(~(1u<<i));
            else if(i==j||bank_divider_!=next){
                if(bank_divider_!=next)clear_channel(i);
                reset_pending_|=uint8_t(1u<<i);
            }
        }
        bank_divider_=next;
        // Live gain/membership changes use the same re-nomination path.
        session_.tuned=false;
    }
    __attribute__((noipa)) void refresh_and_resume(){refresh();queue_next();}
    __attribute__((noipa)) void save_edit(){++active_.revision;dirty_=true;save_profile();}
#if defined(NEPTUN_D16_LOCAL) && (NEPTUN_D16_LOCAL & 1) && !defined(NEPTUN_RF_CAL_ROLE)
    __attribute__((optimize("no-tree-forwprop","no-move-loop-invariants")))
#endif
    void dispatch_request(Command c,unsigned slot){
        if(zero_.active())return;
        const size_t j=session_.page+slot;
        if(c==Command::Run){if(session_.running)request_stop();else if(!session_.owned)start_live();return;}
        if(session_.owned&&!session_.running)return;
        if(c==Command::BankNext||c==Command::BankPrev){
            if(session_.owned){status("STOP BEFORE PROFILE",session_.running,true);return;}
            if(!change_bank(c==Command::BankNext?1:-1))status("PROFILE READ FAILED",false,true);
            return;
        }
        if(c==Command::Page){
            session_.page+=geom::visible_rows;if(session_.page>=active_.count)session_.page=0;refresh();return;
        }
        if(c==Command::Profiles){edit(0,false,true);return;}
        if(c==Command::Settings){edit(enabled_from(session_.page),true);return;}
        if(active_.count!=neptun_indicator::native_storage::channel_slots||j>=active_.count)return;
        auto& e=banks_.active()[j];auto& state=runtime_[j];
        if(c==Command::Select){
            if(!session_.running){edit(j);return;}
            if((!e.enabled||state.guard.level)&&!state.relative.active())return;
            sample();
            if(session_.running){
                auto& r=state.record;
                if(state.relative.active())state.relative.restore(r.row);
                else if(state.rails||r.quality()!=model::c::Quality::Fresh||!state.relative.start(e.settings,r.row))return;
                // Discard only incompatible visual peak history at the
                // scale transition, then seed both indicators immediately.
                state.peaks.reset();
                if(r.quality()==model::c::Quality::Fresh)observe_visual(state,r.row,chTimeNow());
                refresh_rows(false);
            }
            return;
        }
        if(c==Command::GuardUp||c==Command::GuardDown){
            auto& level=state.guard.level;
            if(!level||active_.revision==UINT64_MAX)return;
            const auto next=uint8_t(mr::bounded(level,c==Command::GuardUp?1:-1,1,60));
            if(next==level)return;
            state.guard={next,false};e.settings.comparison.threshold_db=next;e.settings.comparison.hysteresis_db=0;
            save_edit();refresh_rows(false);return;
        }
        const bool gain=c==Command::AutoGain||c==Command::FixedGain;
        const bool on=c==Command::AutoGain;
        if(gain){
            if(on&&e.settings.mode!=pe::c::Mode::Manual){
                status("AR: MANUAL MODE",session_.running,true);return;
            }
            if(on==state.range.automatic)return;
        }else if(active_.revision==UINT64_MAX||(c!=Command::Enable&&c!=Command::Audio))return;
        // All three live mutations retire exactly one prior request
        // before any profile, gain or audio state can change.
        if(!drain_capture(true)){fail_live();return;}
        reuse_.clear();visit_round_.clear();
        if(gain){
            state.range.mode(on);clear_channel(j);
            invalidate_rx(j);
            refresh_and_resume();return;
        }
        if(c==Command::Enable){
            e.enabled=!e.enabled;clear_channel(j);
            // Any membership change restarts nomination at the changed slot.
            // The existing complete drain above has retired the old capture.
            session_.next=j;
            // Disabled intervals must not carry a rolling MANUAL average.
            invalidate_rx(j);
        }
        else{
            auto& on=e.settings.audio;
            on=!on;state.guard.active=false;
        }
        save_edit();refresh_and_resume();
    }
#else
    void dispatch_request(Command command,unsigned){
        if(command!=Command::Run)return;
        if(session_.owned){cal_confirmed_=false;stop_live();return;}
        if(!cal_confirmed_){
            cal_confirmed_=true;cal_status().set_text("CONNECT 50 OHM");
            cal_control().set_text("CONFIRM 50 OHM");return;
        }
        cal_confirmed_=false;
        if(!begin_cal(&cal_port_))cal_control().set_text("START CAL");
        else cal_control().set_text("STOP CAL");
    }
#endif
};
}
#if !defined(NEPTUN_RF_CAL_ROLE)
#define NEPTUN_INDICATOR_VIEW_METHODS
#include "native_view.cpp"
#undef NEPTUN_INDICATOR_VIEW_METHODS
#endif
namespace ui::external_app::neptun_indicator {
void initialize_app(NavigationView& nav){show_owned(nav,new ControllerView(nav));}
}
extern "C" {
__attribute__((section(".external_app.app_neptun_indicator.application_information"),used))
application_information_t _application_information_neptun_indicator={
    (uint8_t*)0,ui::external_app::neptun_indicator::initialize_app,
    CURRENT_HEADER_VERSION,VERSION_MD5,
#if defined(NEPTUN_RF_CAL_ROLE)
    "n-RF-CAL",
#else
    "n-INDICATOR",
#endif
    {0,0,0,0,0,0,0,0,0xF0,0x0F,0x10,0x08,0x10,0x08,0x10,0x08,
     0x10,0x08,0x10,0x08,0xF0,0x0F,0,0,0,0,0,0,0,0,0,0},
    ui::Color::cyan().v,app_location_t::UTILITIES,
#if defined(NEPTUN_RF_CAL_ROLE)
    -1,
#else
    1,  // Second Utilities tile, leaving room for the optional back button.
#endif
    {'N','I','N','1'},0
};
}

// SPDX-License-Identifier: GPL-2.0-or-later
// Combined RC1 integration candidate; no deployment until all target gates and features pass.
#include "ui.hpp"
#include "ui_widget.hpp"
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
#include <cstdint>
#include <cstddef>
#include <memory>
#include <limits>
#include <cmath>
#include <algorithm>
#if defined(NEPTUN_RF_CAL_ROLE)
#include <optional>
#include "usb_serial_host_to_device.hpp"
#endif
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
#if defined(NEPTUN_RF_CAL_ROLE)
#include "/sdk/a08_indicator/a08_target/rfcal_bench_protocol.hpp"
namespace rb=neptun_indicator::rfcal_bench;
namespace pc=neptun_indicator::practical_cal;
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
class ControllerView final:public NativeView {
public:
    __attribute__((noipa)) explicit ControllerView(NavigationView& nav)
        :NativeView(Actions{this,request}),nav_(nav)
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
    ~ControllerView() {
#if defined(NEPTUN_RF_CAL_ROLE)
        disarm_bench();
#endif
        stop_live();stop_watchdog();
    }
    void focus() override {
        // Returning from editor by system Back cancels uncommitted draft.
        // Retire a preview before freeing/reusing its borrowed draft.
#if !defined(NEPTUN_RF_CAL_ROLE)
        if(preview_)stop_live();
        editor_.cancel();
        refresh();
#endif
        NativeView::focus();
    }
private:
    // Internal integration storage bound only. Product capacity and heap
    // acceptance must be established separately.
#if defined(NEPTUN_RF_CAL_ROLE)
    static constexpr size_t capacity=1;
#else
    static constexpr size_t capacity=8;
#endif
    static constexpr int64_t lo=0,hi=int64_t(bp::max_hz);
    NavigationView& nav_;
#if !defined(NEPTUN_RF_CAL_ROLE)
    pe::EntryBanks<capacity> banks_;
    pe::Profile active_{};
    pe::Editor editor_;
#endif
#if defined(NEPTUN_RF_CAL_ROLE)
    // No FatFs directory operations on launch or USB LINK. Construct
    // the existing store only after confirmed local calibration start.
    std::optional<neptun_indicator::native_storage::Store> storage_{};
#else
    neptun_indicator::native_storage::Store storage_{};
#endif
#if !defined(NEPTUN_RF_CAL_ROLE)
    neptun_indicator::native_storage::General general_{};
    ns::ReceiverCalibration receiver_calibration_{};
    bool dirty_{},general_dirty_{};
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
    bool cal_confirmed_{},gain_pending_{},field_pending_{},full_pending_{},full_running_{};
    enum class MatrixAction:uint8_t {None,Import,Rollback};
    MatrixAction matrix_pending_{MatrixAction::None};
    pc::Active import_candidate_{},rollback_current_{};
    // Autonomous NPM2 noise sweep reuses the same single USB/RX entry.
    bool local_noise_{},cal_transition_{};
    unsigned noise_index_{};
    pc::NoiseSamples noise_samples_{};
    // Locally armed diagnostic bridge. No persistent calibration writes.
    inline static ControllerView* bench_owner_{};
    std::optional<UsbSerialInputHandler> bench_usb_{};
    rb::Input bench_input_{};
    rb::Gate bench_gate_{};
    rb::Batch bench_batch_{};
    rb::Request bench_request_{};
    pe::Entry bench_entry_{};
    systime_t bench_tick_{};
    bool bench_pending_{},bench_running_{},bench_connected_{},bench_hold_{};
    size_t rx_count()const{return preview_?1:0;}
    bool source_ready()const{return preview_&&(local_noise_||bench_running_)&&rx_entries_;}
#else
    static_assert(capacity>neptun_indicator::native_storage::channel_slots,"preview runtime slot");
    size_t rx_count()const{return preview_?1:active_.count;}
    bool source_ready()const{return active_.count==neptun_indicator::native_storage::channel_slots;}
#endif
    const pe::Entry& rx_entry(size_t j)const{return rx_entries_[j];}
    bool rx_enabled(size_t j)const{return preview_||rx_entry(j).enabled;}
    ChannelRuntime& rx_state(size_t j){return rx_states_[j];}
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
    neptun_ipc::SharedWindow wire_{shared_memory.bb_data.data,512};
    neptun_audio::AudioClient audio_;
    ctl::Controller controller_{wire_,{this,audio_command}};
    // Embedded working area, no separate allocation or STL callback list.
    WORKING_AREA(watchdog_wa_,512);
    Thread* watchdog_thread_{};
    struct CaptureTiming {
        uint64_t capture_begin{};
        uint32_t issue_end_tick{},last_finish_tick{},issue_start_tick{},issue_delay{};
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
#if defined(NEPTUN_RF_CAL_ROLE)
        // CAL setup has tone_metrics=false and all admitted entries are
        // silent. Keep physical audio acquire/release and fault handling,
        // but do not link the INDICATOR tone and tone-ACK producer path.
        if(ctl::silent_cal_command(self.session_.audio_ready,hz))return true;
        if(hz)self.audio_.mute_fault();
        return false;
#else
        if(!hz)return self.session_.audio_ready; // previous finite burst must already be drained
        if(!self.session_.audio_ready||!self.audio_.tone(hz)||
           !aa::collect(shared_memory.bb_data.data,512,self.controller_.transaction_identity(),hz)){
            self.audio_.mute_fault();return false;
        }
        return true;
#endif
    }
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
        return shared_memory.baseband_ready==session_.owned&&shared_memory.baseband_message==nullptr&&
            !shared_memory.m4_panic_msg[0]&&!shared_memory.request_m4_performance_counter;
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
    __attribute__((noipa)) void status(const char* message,bool running,bool update_bank=false){
#if defined(NEPTUN_RF_CAL_ROLE)
        (void)update_bank;set_profile(message,running);
#else
        set_profile(message,running,update_bank?storage_.bank():10);
#endif
    }
    void start_live(){
        if(session_.running||session_.owned||!source_ready()||!controller_.editable()||
           !image_idle()||!ps::Window(shared_memory.bb_data.data,512).empty()||
           portapack::get_antenna_bias()||portapack::persistent_memory::config_converter()||
           portapack::persistent_memory::config_freq_rx_correction()!=0){
            status("RX START BLOCKED",false);return;
        }
#if defined(NEPTUN_RF_CAL_ROLE)
        // source_ready() requires the single borrowed preview entry.
        // Retain the same range/RF validity checks, without multi-channel traversal.
        constexpr size_t count=1;
        const auto& entry=rx_entry(0);
        if(entry.settings.range.stop<=entry.settings.range.start||!bp::valid(entry.rf)){
            status("INVALID PROFILE",false);return;
        }
#else
        const size_t count=rx_count();
        bool any=false;
        for(size_t j=0;j<count;++j){
            const auto& e=rx_entry(j);
            if(!preview_&&!e.enabled)continue;
            const auto& range=e.settings.range;
            const auto width=range.stop-range.start;
            if(width<=0||!bp::valid(e.rf)){status("INVALID PROFILE",false);return;}
            any=true;
        }
        if(!any){status("ENABLE CHANNEL",false);return;}
#endif
        if(watchdog_thread_){status("WATCHDOG BUSY",false);return;}
#if !defined(NEPTUN_RF_CAL_ROLE)
        // Missing/stale calibration must not block absolute MANUAL RX.
        // Load a read-only snapshot before starting any RX/DMA owner.
        receiver_calibration_.load();
#endif
        watchdog_thread_=chThdCreateStatic(watchdog_wa_,sizeof watchdog_wa_,NORMALPRIO-1,watchdog_main,nullptr);
        if(!watchdog_thread_){
#if !defined(NEPTUN_RF_CAL_ROLE)
            receiver_calibration_.reset();
#endif
            status("WATCHDOG FAILED",false);return;
        }
        auto& rx=portapack::receiver_model;
        rfctl::save(rx,session_.saved_rf);
        baseband::run_image(portapack::spi_flash::image_tag_t{'N','I','N','1'});
        session_.owned=true;
        if(!image_idle()||!prepare_audio()){fail_live();return;}
        for(size_t j=0;j<count;++j){
            const auto& e=rx_entry(j);
            // Live setup retains metrics for immediate SND/MUT toggles.
            // Preview and CAL are silent; no unused LOG/EXP tone work.
            ps::Identity id{controller_.epoch()+1,uint32_t(j),uint32_t(count),true,e.rf};
            if(!ni::setup_controlled(controller_,id,e.settings,session_.owned,!preview_)){
                fail_live();return;
            }
        }
        if(!controller_.begin(true)||
           !controller_.observe({controller_.epoch(),resources,resources,0,0})){
            fail_live();return;
        }
#if defined(NEPTUN_RF_CAL_ROLE)
        auto initial=session_.saved_rf;
        if(bench_running_||local_noise_)initial.gain={0,0,false};
        rfctl::start(rx,initial);
#else
        rfctl::start(rx,session_.saved_rf);
#endif
        session_.rx_enabled=true;
        session_.running=true;session_.tuned=false;session_.next=0;reset_pending_=0;timing_.have_finish=false;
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
        if(!audio_.release(retired)||!retired||
           !controller_.observe({controller_.epoch(),resources,0,resources,resources})||!controller_.close()){
            fail_live();return;
        }
        session_.owned=false;session_.audio_ready=false;
#if defined(NEPTUN_RF_CAL_ROLE)
        if(bench_running_&&!bench_usb_){
            bench_running_=false;bench_batch_.reset();
            cal_field_control().set_text("QUICK CHECK");
            cal_status().set_text("FIELD STOPPED");
            cal_hint("RX OFF / SOURCE OFF MANUAL");
        }
#endif
        stop_watchdog();
#if !defined(NEPTUN_RF_CAL_ROLE)
        if(!preview_)save_profile();
        receiver_calibration_.reset();
#endif
        reset_channels(Reset::Stop);
        if(preview_){
            auto* port=preview_;
            restore_rx_source();
            port->active=port->requested=false;
            port->meter->present(empty_record());
#if defined(NEPTUN_RF_CAL_ROLE)
            port->control->set_text("NOISE CAL");
            if(local_noise_&&!cal_transition_){
                local_noise_=false;full_running_=false;storage_->noise_cancel();
                cal_full_control().set_text("FULL CAL");port->status->set_text("CAL CANCELLED");
            }
#else
            port->control->set_text("PREVIEW");
#endif
            return;
        }
#if !defined(NEPTUN_RF_CAL_ROLE)
        refresh();
#endif
    }
    __attribute__((noipa)) size_t enabled_from(size_t j)const{
        const size_t count=rx_count();
        for(size_t k=0;k<count&&!rx_enabled(j);++k){if(++j==count)j=0;}
        return j;
    }
    __attribute__((noipa)) bool reset_gain(size_t j){
        if(!(reset_pending_&(1u<<j)))return true;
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
        return gs::applied(e.lna,e.vga,rx_state(j).range.step);
    }
    __attribute__((noipa)) void prime_next(){
#if defined(NEPTUN_RF_CAL_ROLE)
        // One admitted preview is the only possible RF-CAL source.
        if(!preview_||!source_ready()||session_.next!=0){fail_live();return;}
        constexpr size_t j=0;
#else
        const size_t j=enabled_from(session_.next);
        if(!rx_enabled(j))return;
#endif
        const auto& e=rx_entry(j);
#if defined(NEPTUN_RF_CAL_ROLE)
        // Every CAL source is a fixed-gain preview; only the excluded
        // INDICATOR auto-range/profile actions set reset_pending_.
        // Unexpected state faults rather than emitting a dynamic reset.
        if(reset_pending_||rx_state(j).range.automatic||rx_state(j).range.step){
            fail_live();return;
        }
#else
        if(!reset_gain(j)){fail_live();return;}
#endif
        const auto& s=e.settings;
        const auto slice=bp::slice(s.range.start,s.range.stop,rx_state(j).cursor,e.rf);
        const auto rf=bp::effective(slice.stop-slice.start,e.rf);
        const auto center=bp::tune(slice.start,slice.stop,rf);
        const auto rate=bp::sample_rate(rf);
        auto& rx=portapack::receiver_model;
        if(rx.sampling_rate()!=rate)rx.set_sampling_rate(rate);
        const auto g=applied_gain(j);
        rfctl::apply_gain(rx,{g.lna,g.vga,e.amp},false);
        if(uint64_t(rx.target_frequency())!=center){
            // SPECTRUM F4-F3 uses this scoped stock switch with finite DMA.
            // Do not alter INDICATOR's configured settle or filter width.
            const bool fast=rate==20000000u;
            if(fast)radio::set_fast_retune(true);
            rx.set_target_frequency(center);
            if(fast)radio::set_fast_retune(false);
        }
        if(!rfctl::frequency_matches(rx,center,rate)){fail_live();return;}
        session_.capture.slice=slice;session_.capture.center=center;session_.capture.rate=rate;
        session_.capture.index=j;session_.tuned=true;session_.capture.settle_tick=chTimeNow();
    }
    // Re-read applied model state at both ends of the finite transaction.
    // The pre-dispatch and post-retirement checks are intentionally separate.
    __attribute__((noipa)) bool tuned_context_matches()const{
        const auto& e=rx_entry(session_.capture.index);
        auto& rx=portapack::receiver_model;
        const auto g=applied_gain(session_.capture.index);
        const auto& cap=session_.capture;
#if defined(NEPTUN_RF_CAL_ROLE)
        // Bench is a fixed conducted context, not a measured response plan.
        // Recheck bias, analog bandwidth and fixed gain before/after DMA.
        if((bench_running_||local_noise_)&&(portapack::get_antenna_bias()||
            rx.baseband_bandwidth()!=12000000u||g.lna!=rb::lna(bench_request_)||
            g.vga!=rb::vga(bench_request_)||e.amp!=rb::amp(bench_request_)||e.rf.dc!=2||
            cap.rate!=rb::rate_hz||cap.center!=bp::tune(e.settings.range.start,e.settings.range.stop,e.rf)||
            cap.slice.start!=uint64_t(e.settings.range.start)||
            cap.slice.stop!=uint64_t(e.settings.range.stop)||
            rx_state(cap.index).range.automatic))return false;

#endif
        return rfctl::matches(rx,cap.center,cap.rate,{g.lna,g.vga,e.amp});
    }
    bool ready_capture()const{return mb::done_hint(shared_memory.bb_data.data);}
    __attribute__((noipa)) void queue_next(){
        if(session_.running&&!timing_.next_queued&&!controller_.pending())timing_.next_queued=post_kick();
    }
    void kick(){
        if(!session_.running||controller_.pending())return;
        const uint32_t started=chTimeNow();
        if(!image_idle()){fail_live();return;}
        if(session_.tuned&&!rx_enabled(session_.capture.index))session_.tuned=false;
        if(!session_.tuned){prime_next();if(!session_.running)return;}
        if(!session_.tuned){stop_live();return;}
        const auto& e=rx_entry(session_.capture.index);
        const auto& s=e.settings;
        if(!tuned_context_matches()||!clock_now(timing_.capture_begin)){fail_live();return;}
        const auto delay=rc::settle_remaining(chTimeNow(),session_.capture.settle_tick,MS2ST(e.settle_ms));
        if(!ni::dispatch_controlled(controller_,{s.profile_generation,s.id,session_.capture.slice.start,session_.capture.slice.stop},
                                    session_.owned,uint16_t(delay))){fail_live();return;}
        timing_.issue_end_tick=chTimeNow();
        if(!controller_.pending()){fail_live();return;}
        // Retain the previous complete timing snapshot during a pending
        // request, including when STOP discards that unfinished request.
        timing_.issue_start_tick=started;timing_.issue_delay=delay;
    }
    __attribute__((noipa)) bool finish_capture(bool publish,bool recovered=false){
#if !defined(NEPTUN_RF_CAL_ROLE)
        const uint32_t started=chTimeNow();
#endif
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
        if(!aa::collect_retired(shared_memory.bb_data.data,512,id,rate,publish?state.diag:discarded,
                               measured_rails,publish?bp::blocks(e.rf):0))
            return false;
        if(publish&&!tuned_context_matches())return false;
#if defined(NEPTUN_RF_CAL_ROLE)
        if(!preview_||s.audio||!controller_.pending_sound(false)){fail_live();return false;}
#else
        if(!controller_.pending_sound(publish&&!preview_&&s.audio)){fail_live();return false;}
#endif
        // Submission is an oldest bound on capture time, including any
        // deferred settling. No subtraction of unrelated M4/M0 clocks.
        const bool fresh=controller_.collect(true,{true,timing_.capture_begin},now,s.max_age_us);
        if(controller_.state()==gate::State::Fault){fail_live();return false;}
        if(controller_.pending()){fail_live();return false;}
        if(!publish){session_.tuned=false;return true;}
        // Native Complete coverage/rate/rails checked during retirement,
        // before CORE collect and before any AUDIO command.
        state.record=fresh?controller_.view():empty_record();
        state.rails=fresh?0:measured_rails;
        if(state.rails)state.record.end_us=timing_.capture_begin;
        state.band=fresh?state.record.row.absolute:neptun_indicator::presentation::unavailable;
#if !defined(NEPTUN_RF_CAL_ROLE)
        // Both RF readbacks and retired identity/coverage were checked
        // above. Keep this diagnostic separate from AUTO/GUARD and dBFS.
        const auto gain=applied_gain(j);
        state.receiver_excess=receiver_calibration_.project(
            {slice.start,slice.stop,capture.center,rate,
             portapack::receiver_model.baseband_bandwidth(),
             gain.lna,gain.vga,uint8_t(e.amp),e.rf.dc},
            id.epoch,id.transaction,state.rails,
            fresh&&rd::full_coverage(state.diag.coverage)&&state.diag.rate==rate,
            state.band);
#endif
        if(!image_idle()){fail_live();return false;}
#if !defined(NEPTUN_RF_CAL_ROLE)
        const auto& row=state.record.row;
        if(fresh&&(row.flags&neptun_indicator::presentation::Fresh)){
            const uint32_t tick=chTimeNow();
            if(row.flags&neptun_indicator::presentation::PrimaryBar)state.peaks.avg.observe(row.primary_count,tick);
            if(row.flags&neptun_indicator::presentation::SecondaryBar)state.peaks.act.observe(row.secondary_count,tick);
        }
#endif
        const bool whole_band=slice.start==uint64_t(s.range.start)&&slice.stop==uint64_t(s.range.stop);
#if defined(NEPTUN_RF_CAL_ROLE)
        // Fixed gain was admitted by start_preview and checked at both
        // ends of capture. No auto-range mutation or multi-channel walk.
        if(j!=0||!preview_||state.range.automatic||state.range.step)return false;
        state.cursor=bp::advance(slice,s.range.stop);
        session_.next=0;
        session_.tuned=whole_band;
#else
        const bool changed=state.range.observe(e.lna,e.vga,state.diag.rate==rate,fresh,state.rails,state.diag.peak_power);
        if(changed){clear_channel(j);reset_pending_|=uint8_t(1u<<j);}
        state.cursor=bp::advance(slice,s.range.stop);
        session_.next=j+1;if(session_.next==rx_count())session_.next=0;
        session_.tuned=!changed&&whole_band&&enabled_from(session_.next)==j;
#endif
#if !defined(NEPTUN_RF_CAL_ROLE)
        state.timing[0]=timing_.issue_end_tick-timing_.issue_start_tick;
        state.timing[3]=timing_.have_finish?timing_.issue_start_tick-timing_.last_finish_tick:0;
        state.timing[4]=timing_.issue_delay;
        timing_.last_finish_tick=chTimeNow();timing_.have_finish=true;
        state.timing[1]=started-timing_.issue_end_tick;
        state.timing[2]=timing_.last_finish_tick-started;
        state.timing[5]=recovered?1:0;
        state.timing_valid=true;
#else
        (void)recovered;
#endif
        return true;
    }
    bool drain_capture(bool publish){
        if(!controller_.pending())return true;
        if(!ready_capture())baseband::spectrum_streaming_stop();
        return finish_capture(publish);
    }
    __attribute__((noipa)) void on_capture(bool recovered=false){
        if(!session_.owned||!controller_.pending()||!ready_capture())return;
#if defined(NEPTUN_RF_CAL_ROLE)
        const auto id=controller_.transaction_identity();
#endif
        if(!finish_capture(session_.running,recovered)){fail_live();return;}
#if defined(NEPTUN_RF_CAL_ROLE)
        if(session_.running&&bench_running_){bench_complete(id);return;}
        if(session_.running&&local_noise_&&cal_step(id))return;
#endif
        // One retired transaction may issue exactly one next request.
        // The M4 completion remains deferred; no loop or new RX owner.
        // Avoid a second M0 queue hop on the normal capture path.
        if(session_.running)kick();else stop_live();
    }
    void watchdog(){
        if(!session_.owned)return;
        if(!controller_.pending()){if(session_.running)kick();return;}
        if(ready_capture()){on_capture(true);return;}
        if(uint32_t(chTimeNow()-timing_.issue_end_tick)>=MS2ST(2000))stop_live();
    }
    void sample(){
#if defined(NEPTUN_RF_CAL_ROLE)
        service_bench();
        // Finite bench display is published only by the accepted completion.
        if(bench_running_)return;
#endif
        if(!session_.running)return;
        uint64_t now=0;
        if(!clock_now(now)){fail_live();return;}
        // Display event only ages and renders. Recovery uses periodic local wake.
#if defined(NEPTUN_RF_CAL_ROLE)
        if(preview_){
            const auto& state=rx_state(0);
            if(cr::expired(state.record,state.rails,now,rx_entry(0).settings.max_age_us))
                clear_reading(0);
        }
#else
        for(size_t j=0;j<rx_count();++j){
            const auto& state=rx_state(j);
            if(cr::expired(state.record,state.rails,now,rx_entry(j).settings.max_age_us))
                clear_reading(j);
        }
#endif
        if(preview_){
            const auto& state=rx_state(0);
#if defined(NEPTUN_RF_CAL_ROLE)
            // RF-CAL displays the accepted integrated raw measurement,
            // not INDICATOR's envelope bars or peak-history diagnostics.
            // Expired and rejected data remains explicitly unavailable.
            preview_->meter->present_raw(state.record.quality()==pe::c::Quality::Fresh&&!state.rails?
                state.band:neptun_indicator::presentation::unavailable);
#else
            preview_->meter->present(state.record,state.rails,state.peaks.packed(chTimeNow()));
#endif
        }
#if !defined(NEPTUN_RF_CAL_ROLE)
        else refresh_rows(false);
#endif
    }
    static void request(void* p,Command c,unsigned slot){
        static_cast<ControllerView*>(p)->dispatch_request(c,slot);
    }
    static bool stopped(void* p){return !static_cast<ControllerView*>(p)->session_.owned;}
    __attribute__((noipa)) void clear_reading(size_t j,bool peak=false){
        auto& state=rx_state(j);state.record=empty_record();state.rails=0;
        if(peak)state.peaks.reset();
    }
    __attribute__((noipa)) void clear_channel(size_t j){
        auto& state=rx_state(j);state.diag.rate=0;
        clear_reading(j,true);state.band=neptun_indicator::presentation::unavailable;
#if !defined(NEPTUN_RF_CAL_ROLE)
        state.receiver_excess=neptun_indicator::adaptive_noise::unavailable;
#endif
    }
    // Keep last stopped diagnostics, clear all observations for a new
    // session, and reset gain policy only when the active profile changes.
    enum class Reset:uint8_t {Stop,Start,Profile};
    __attribute__((noipa)) void reset_channels(Reset mode){
        for(size_t j=0;j<(preview_?1:capacity);++j){
            auto& state=rx_state(j);
            if(mode==Reset::Stop){clear_reading(j,true);continue;}
            clear_channel(j);state.timing_valid=false;
            if(mode==Reset::Start){state.cursor=0;state.range.reset_run();}
            else state.range.mode(false);
        }
        if(mode==Reset::Profile)reset_pending_=0;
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
    bool start_preview(const pe::Entry& e,PreviewPort* port){
        rx_entries_=&e;rx_states_=runtime_+capacity-1;preview_=port;
        rx_state(0).range.mode(false);
        port->requested=true;port->active=true;
        start_live();
        if(!session_.owned||!session_.running){
            if(!session_.owned&&preview_)restore_rx_source();
            port->requested=port->active=false;
            return false;
        }
        return true;
    }
#if defined(NEPTUN_RF_CAL_ROLE)
    static void bench_rx(const uint8_t* data,size_t n){
        auto* self=bench_owner_;
        if(!self||!self->bench_usb_)return;
        for(size_t i=0;i<n;++i){
            rb::Request r{};
            if(self->bench_input_.byte(data[i],r)&&!self->bench_pending_&&!self->bench_running_&&
               self->bench_gate_.admit(r)){
                self->bench_request_=r;self->bench_pending_=true;
            }
        }
    }
    __attribute__((noipa)) void bench_reply(rb::Status status,const rb::Observation* v=nullptr){
        if(!bench_usb_)return;
        uint8_t response[rb::reply_bytes];
        rb::encode_reply_from(response,bench_request_,status,v);
        // TIME_IMMEDIATE: no blocking in the USB/UI event loop.
        // An incomplete or dropped reply fails host CRC/timeout.
        bench_usb_->write(response,sizeof response);
    }
    void clear_bench_display(){
        bench_hold_=false;cal_meter().present(empty_record());
    }
    __attribute__((noipa)) void bench_text(const char* context,const char* info,const char* hint){
        cal_context(context);cal_info(info);cal_hint(hint);
    }
    __attribute__((noipa)) void bench_idle_text(){
        bench_text("GLOBAL RECEIVER NOISE","CONNECT 50 OHM / NO RF INPUT","MEASURED PLAN REQUIRED");
    }
    void disarm_bench(bool completed=false){
        if(!bench_usb_)return;
        if(bench_running_&&session_.owned)stop_live();
        bench_running_=bench_pending_=bench_connected_=false;
        cal_confirmed_=gain_pending_=false;
        bench_usb_.reset();bench_owner_=nullptr;
        bench_input_.reset();bench_gate_.reset();bench_batch_.reset();
        cal_usb_control().set_text("USB BENCH");
        cal_gain_control().set_text("GAIN CAL");
        cal_link_control().set_text("USB LINK");
        cal_control().set_text("NOISE CAL");
        cal_status().set_text("USB BENCH OFF");
        if(completed&&bench_hold_){
            cal_hint("HOLD / LAST SAMPLE / RX OFF");
        }else{
            clear_bench_display();
            bench_idle_text();
        }
    }
    void arm_bench(bool link_only,bool conducted=false){
        if(bench_usb_){disarm_bench();return;}
        clear_bench_display();
        bench_idle_text();
        if(session_.owned||preview_||local_noise_||usb_serial_active_input_handler||
           portapack::get_antenna_bias()){
            cal_status().set_text("USB BENCH BLOCKED");return;
        }
        const bool wide_allowed=!link_only&&!conducted&&cal_confirmed_;
        cal_confirmed_=gain_pending_=false;
        bench_input_.reset();bench_gate_.reset(link_only,wide_allowed,conducted);bench_batch_.reset();
        cal_link_control().set_text("USB LINK");
        bench_pending_=bench_running_=false;
        bench_connected_=portapack::usb_serial.serial_connected();
        bench_tick_=chTimeNow();bench_owner_=this;
        bench_usb_.emplace(bench_rx);
        if(conducted){
            cal_usb_control().set_text("USB STOP");
            cal_gain_control().set_text("GAIN STOP");
            bench_text("GAIN / RAW DBFS","CONDUCTED ONLY","RF OFF / HOST ADMISSION");
            cal_status().set_text("USB GAIN READY");
        }else if(link_only){
            cal_link_control().set_text("LINK STOP");
            bench_text("USB ONLY / NO RX","NO RF SOURCE","HELLO / END ONLY");
            cal_status().set_text("USB LINK READY");
        }else{
            cal_usb_control().set_text("USB STOP");
            bench_text("100 MHz / RAW DBFS","LNA 16 / VGA 16 / AMP OFF","WAITING FOR MEASURE");
            cal_status().set_text("USB BENCH READY");
        }
    }
    // Match the previously qualified NativeProfile::set_range pattern.
    // Keep constant endpoint pairs out of anonymous global .rodata.
    static __attribute__((noipa)) void assign_cal_range(pe::Entry& e,int64_t start,int64_t stop){
        e.settings.range.start=start;e.settings.range.stop=stop;
    }
    // As with assign_cal_range, keep the runtime scalar stores separate
    // from caller constants. The ARM external image cannot own an
    // anonymous aggregate constant pool outside its registered sections.
    static __attribute__((noipa)) void assign_cal_rf(pe::Entry& e,uint8_t rate,uint8_t dc,uint8_t average){
        e.rf.rate=rate;e.rf.dc=dc;e.rf.average=average;
    }
    // Shared fixed manual entry initialization, preserving caller geometry/gain.
    static __attribute__((noipa)) void prepare_cal_entry(pe::Entry& e){
        e.settings.profile_generation=1;e.settings.id=1;
        e.settings.max_age_us=1000000;e.settings.mode=pe::c::Mode::Manual;
        e.settings.audio=false;e.enabled=true;e.settle_ms=200;
    }
    static __attribute__((noipa)) bool cal_entry_valid(const pe::Entry& e){
        return pe::valid_gain(e)&&neptun_indicator::settings_validation::valid(e.settings,lo,hi);
    }
    __attribute__((noipa)) void show_cal_frequency(uint64_t hz){
        const auto frequency=pe::format_rf_hz(hz);
        cal_context(frequency.data);
    }
    __attribute__((noipa)) void bench_invalid_display(){
        cal_status().set_text("USB RAW INVALID");
        cal_hint("NO VALID SAMPLE");
    }
    __attribute__((noipa)) void bench_reject(){
        bench_reply(rb::Invalid);bench_invalid_display();
    }
    __attribute__((noipa)) bool prepare_bench_entry(){
        auto& e=bench_entry_;e=pe::Entry{};
        prepare_cal_entry(e);
        const auto hz=rb::frequency(bench_request_);
        const auto width=rb::width(bench_request_);
        assign_cal_range(e,int64_t(hz-width/2),int64_t(hz+width/2));
        e.lna=uint8_t(rb::lna(bench_request_));e.vga=uint8_t(rb::vga(bench_request_));
        e.amp=rb::amp(bench_request_);assign_cal_rf(e,0,2,3);
        if(rb::grid(bench_request_))show_cal_frequency(hz);
        return cal_entry_valid(e);
    }
    void service_bench(){
        if(!bench_usb_)return;
        const bool connected=portapack::usb_serial.serial_connected();
        if((bench_connected_&&!connected)||uint32_t(chTimeNow()-bench_tick_)>=MS2ST(60000)){
            disarm_bench();return;
        }
        bench_connected_=connected;
        if(bench_running_&&!session_.owned){
            bench_running_=false;bench_batch_.reset();bench_reply(rb::Invalid);
            clear_bench_display();cal_hint("NO VALID SAMPLE");
            cal_status().set_text("USB RX FAILED");
        }
        if(!bench_pending_||bench_running_)return;
        bench_pending_=false;bench_tick_=chTimeNow();
        if(bench_request_.op==rb::Hello||bench_request_.op==rb::LinkHello||bench_request_.op==rb::GridHello||bench_request_.op==rb::WideHello||bench_request_.op==rb::CheckHello||bench_request_.op==rb::GainHello){
            if(bench_request_.op==rb::GridHello||bench_request_.op==rb::WideHello){
                cal_context("GRID / RAW DBFS");
                cal_info(bench_request_.op==rb::WideHello?"WIDE / 50 OHM / HOST":"AMP OFF / HOST CONTEXT");
            }
            bench_reply(rb::Ready);return;
        }
        if(bench_request_.op==rb::End){
            bench_reply(rb::Ended);disarm_bench(true);return;
        }
        clear_bench_display();cal_hint("MEASURE / NO SAMPLE YET");
        if(session_.owned||preview_||local_noise_||portapack::get_antenna_bias()||
           portapack::receiver_model.rf_amp()){
            bench_reject();return;
        }
        if(!prepare_bench_entry()){bench_reject();return;}
        bench_batch_.begin(bench_request_);
        bench_running_=true;cal_status().set_text("USB RX MEASURE");
        if(!start_preview(bench_entry_,&cal_port_)){
            bench_running_=false;bench_batch_.reset();bench_reply(rb::Invalid);
            if(session_.owned)stop_live();
            clear_bench_display();bench_invalid_display();
        }
    }
    __attribute__((noipa)) bool cal_observation(neptun_ipc::Identity id,rb::Observation& v,bool bounded){
        const auto& s=rx_state(0);const auto& d=s.diag;
        v.epoch=id.epoch;v.transaction=id.transaction;v.rate=d.rate;v.sum=d.sum_power;
        v.peak=d.peak_power;v.coverage=d.coverage;v.rails=uint16_t(d.rails);v.db10=s.band;
        return s.record.quality()==pe::c::Quality::Fresh&&rd::valid(d)&&!s.rails&&
            tuned_context_matches()&&(bounded?rb::batch_valid(v):rb::valid(v));
    }
    void bench_complete(neptun_ipc::Identity id){
        // Consume the same accepted finite RX result, then retire owner.
        // No second FFT, no noise-plan synthesis, no unqualified dBm.
        rb::Observation v;
        const bool field=!bench_usb_;
        const bool check=field||bench_gate_.checking();
        const bool good=cal_observation(id,v,field||rb::batch(bench_request_)||rb::gain(bench_request_));
        const auto completed=bench_batch_.retire(good,session_.tuned);
        if(completed==rb::Completion::Continue){
            // Existing finite transaction is retired; do not restart RF or M4.
            // Next dispatch uses the same original settle tick and readbacks.
            bench_tick_=chTimeNow();bench_reply(rb::Raw,&v);kick();return;
        }
        stop_live();bench_running_=false;
        const bool accepted=completed==rb::Completion::Final&&!session_.owned;
        bench_reply(accepted?rb::Raw:rb::Invalid,&v);
        bench_hold_=accepted&&neptun_indicator::presentation::finite(v.db10);
        // stop_live cleared the old display. Publish only the scalar already
        // copied into the reply, after RX/IPC ownership has been retired.
        if(bench_hold_){
            cal_meter().present_raw(v.db10);
            if(check){
                if(!storage_)storage_.emplace(true);
                pc::Match m{};
                pc::VerifiedClient<1> client;
                pc::Binding binding{};
                pc::Context ctx{};
                ctx.frequency_hz=rb::reference_hz;ctx.sample_rate=rb::rate_hz;
                ctx.width_hz=rb::width_hz;ctx.rf_bandwidth=12000000u;
                ctx.lna=16;ctx.vga=16;ctx.dc=2;
                ctx.metric=pc::Context::Metric::SelectedBandIntegrated;
                const bool ok=storage_->prepare_import_owner(client,&ctx,1,binding)&&
                    client.get(binding,ctx,m)&&m.found;
                const int16_t dbm=ok?pc::nominal_dbm(m.value,v.db10):pc::unavailable;
                if(dbm!=pc::unavailable){
                    char number[8],line[16];
                    neptun_indicator::local_format::decimal(dbm,number);
                    line[0]='~';line[1]=' ';
                    unsigned n=2;for(unsigned i=0;number[i];++i)line[n++]=number[i];
                    line[n++]=' ';line[n++]='d';line[n++]='B';line[n++]='m';line[n]=0;
                    cal_info(line);
                }else cal_info("NO MATCHING MATRIX");
            }
        }else clear_bench_display();
        cal_status().set_text(field?(accepted?"FIELD RAW READY":"FIELD INVALID"):
            (accepted?"USB RAW READY":"USB RAW INVALID"));
        if(!rb::grid(bench_request_))cal_context("100 MHz / RAW DBFS");
        cal_hint(field?"RX OFF / SOURCE OFF MANUAL":
            (bench_hold_?"HOLD / LAST SAMPLE / RX OFF":"NO VALID SAMPLE"));
    }
    void start_field_check(){
        clear_bench_display();
        if(session_.owned||preview_||local_noise_||bench_usb_||
           portapack::get_antenna_bias()||portapack::receiver_model.rf_amp()){
            cal_status().set_text("FIELD BLOCKED");return;
        }
        bench_request_.sequence=1;bench_request_.op=rb::Measure;
        bench_request_.mhz=0;bench_request_.gain=0;
        if(!prepare_bench_entry()){cal_status().set_text("FIELD INVALID");return;}
        bench_batch_.begin(bench_request_);bench_running_=true;
        cal_field_control().set_text("STOP CHECK");
        cal_status().set_text("FIELD ACQUIRE");
        if(!start_preview(bench_entry_,&cal_port_)){
            bench_running_=false;bench_batch_.reset();
            if(session_.owned)stop_live();
            cal_field_control().set_text("QUICK CHECK");
            cal_status().set_text("FIELD FAILED");
            cal_hint("SOURCE OFF MANUAL");
        }
    }
    bool start_cal_context(){
        const auto key=pc::noise_key(noise_index_);
        if(!pc::key_valid(key)||session_.owned||preview_)return false;
        bench_request_={1,uint8_t(key.amp?rb::WideBatchOn:rb::WideBatchOff),key.frequency,key.gain};
        noise_samples_.reset();
        if(!prepare_bench_entry())return false;
        cal_status().set_text("NOISE ACQUIRE");
        if(!start_preview(bench_entry_,&cal_port_))return false;
        cal_control().set_text("STOP CAL");return true;
    }
    bool begin_cal(PreviewPort*){
        if(session_.owned||preview_||local_noise_||portapack::get_antenna_bias()||
           portapack::receiver_model.rf_amp())return false;
        if(!storage_)storage_.emplace(true);
        if(!storage_->noise_begin()){cal_status().set_text("CAL SD FAIL");return false;}
        noise_index_=0;local_noise_=true;
        if(start_cal_context())return true;
        local_noise_=false;storage_->noise_cancel();
        cal_status().set_text("CAL START FAIL");return false;
    }
    bool cal_step(neptun_ipc::Identity id){
        rb::Observation v;
        const bool good=cal_observation(id,v,true)&&noise_samples_.add(v.db10);
        if(good&&noise_samples_.count<32&&session_.tuned)return false;
        const bool complete=good&&noise_samples_.count==32;
        const auto floor=noise_samples_.result();
        cal_transition_=true;stop_live();cal_transition_=false;
        if(session_.owned)return true;
        if(complete&&storage_->noise_append(floor)){
            if(++noise_index_==pc::noise_count){
                local_noise_=false;
                const bool saved=storage_->noise_finish();
                cal_status().set_text(saved?(full_running_?"FULL: NEXT GAIN":"NOISE FILE SAVED"):"CAL SD FAIL");
                cal_hint(saved&&full_running_?"PC GAIN / REUSE NOISE_NEW":"STAGED NPM2 / NOT ACTIVE");
                full_running_=false;cal_full_control().set_text("FULL CAL");return true;
            }
            if(start_cal_context())return true;
        }
        local_noise_=false;full_running_=false;storage_->noise_cancel();
        cal_full_control().set_text("FULL CAL");
        cal_status().set_text("NOISE CAL FAILED");return true;
    }
#endif
#if !defined(NEPTUN_RF_CAL_ROLE)
    static bool preview_request(void* p,size_t index,PreviewPort* port){
        auto& self=*static_cast<ControllerView*>(p);
        if(!port){
            if(self.preview_)self.stop_live();
            return !self.session_.owned&&!self.preview_;
        }
        if(self.session_.owned||self.preview_||!port->meter||!port->control||
           self.active_.count!=neptun_indicator::native_storage::channel_slots)return false;
        const auto* e=pe::preview_entry(self.active_,self.editor_,index,lo,hi);
        if(!e)return false;
        return self.start_preview(*e,port);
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
    __attribute__((noipa)) void refresh_rows(bool metadata){
        const uint32_t tick=chTimeNow();
        for(unsigned i=0;i<geom::visible_rows;++i){
            const size_t j=session_.page+i;
            if(j>=active_.count){if(metadata)clear(i);else break;continue;}
            const auto& e=banks_.active()[j];const auto& state=runtime_[j];
            if(metadata)refresh_metadata(i,j);
            update_meter(i,e.enabled?state.record:empty_record(),
                e.enabled?state.rails:0,e.enabled?state.peaks.packed(tick):0);
        }
    }
    __attribute__((noipa)) void refresh_metadata(unsigned i,size_t j){
        const auto& e=banks_.active()[j];
        const auto a=pe::format_rf_hz(e.settings.range.start);
        const auto b=pe::format_rf_hz(e.settings.range.stop);
        // Only the initialized prefix is passed to the length-aware widget.
        char range[42];size_t n=0;
        if(uint64_t(e.settings.range.stop-e.settings.range.start)>bp::max_width(e.rf))range[n++]='~';
        for(const char* x=a.data;*x&&n<19;++x)range[n++]=*x;
        range[n++]='-';
        for(const char* x=b.data;*x&&n<39;++x)range[n++]=*x;
        const auto& state=runtime_[j];
        present_metadata(i,e.name.text(),std::string_view(range,n),e.enabled,e.settings.audio,state.range.automatic);
    }
    __attribute__((noipa)) void refresh(){
        if(session_.page>=active_.count)session_.page=0;
        set_profile(active_.count>neptun_indicator::native_storage::channel_slots?std::string_view("LEGACY >6 / F16"):dirty_&&!session_.owned?std::string_view("SD SAVE FAILED"):general_dirty_?std::string_view("SET SAVE FAILED"):storage_.recovery_pending()?std::string_view("SD RECOVERY PENDING"):active_.name.text(),session_.running,storage_.bank());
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
    void dispatch_request(Command c,unsigned slot){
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
        if(c==Command::Select){edit(j);return;}
        if(c==Command::AutoGain||c==Command::FixedGain){
            const bool on=c==Command::AutoGain;
            if(on&&banks_.active()[j].settings.mode!=pe::c::Mode::Manual){
                status("AR: MANUAL MODE",session_.running,true);return;
            }
            if(on==runtime_[j].range.automatic)return;
            if(!drain_capture(true)){fail_live();return;}
            runtime_[j].range.mode(on);clear_channel(j);
            if(session_.owned){reset_pending_|=uint8_t(1u<<j);if(session_.capture.index==j)session_.tuned=false;}
            refresh();queue_next();return;
        }
        if(active_.revision==UINT64_MAX)return;
        if(c==Command::Enable){
            if(!drain_capture(true)){fail_live();return;}
            banks_.active()[j].enabled=!banks_.active()[j].enabled;clear_reading(j,true);
        }
        else if(c==Command::Audio)banks_.active()[j].settings.audio=!banks_.active()[j].settings.audio;
        else return;
        ++active_.revision;dirty_=true;save_profile();refresh();queue_next();
    }
#else
    __attribute__((noipa)) LocalButton& matrix_button(MatrixAction action){
        return action==MatrixAction::Rollback?cal_rollback_control():cal_import_control();
    }
    __attribute__((noipa)) void clear_matrix_pending(){
        const auto action=matrix_pending_;
        matrix_pending_=MatrixAction::None;
        matrix_button(action).set_text(action==MatrixAction::Rollback?"ROLLBACK":"IMPORT");
    }
    void matrix_action(MatrixAction action){
        if(session_.owned||bench_usb_||local_noise_)return;
        if(!storage_)storage_.emplace(true);
        const bool rollback=action==MatrixAction::Rollback;
        if(matrix_pending_==action){
            clear_matrix_pending();
            const bool ok=rollback?storage_->rollback_import_owner(rollback_current_,import_candidate_):
                storage_->activate_import(import_candidate_);
            cal_status().set_text(ok?(rollback?"MATRIX RESTORED":"MATRIX ACTIVE"):
                (rollback?"ROLLBACK FAILED":"IMPORT FAILED"));
            cal_hint(ok?(rollback?"PREVIOUS MATRIX / NEW REV":"NOMINAL / PAIRED PROFILE"):
                (rollback?"CHECK ACTIVE MATRIX":"PREVIOUS PROFILE RETAINED"));
            return;
        }
        clear_bench_display();
        const bool ready=rollback?storage_->read_rollback(rollback_current_,import_candidate_):
            storage_->read_import(import_candidate_);
        if(!ready){cal_status().set_text(rollback?"NO PRIOR MATRIX":"NO IMPORT RECEIPT");return;}
        if(rollback){
            bench_text("RESTORE PRIOR MATRIX","CURRENT PAYLOAD RETAINED","ROLLBACK=CONFIRM");
            cal_status().set_text("CONFIRM ROLLBACK");
        }else{
            // Explicit operator pairing, not automatic hardware identity.
            char token[17];uint64_t value=import_candidate_.binding.device_token;
            for(int i=15;i>=0;--i){const unsigned d=unsigned(value&15u);
                token[i]=char(d<10?'0'+d:'A'+d-10);value>>=4;}
            token[16]=0;
            cal_context("CONFIRM PAIRED MATRIX");cal_info(token);
            cal_hint("IMPORT=CONFIRM / OTHER=CANCEL");cal_status().set_text("VERIFY PC TOKEN");
        }
        matrix_pending_=action;matrix_button(action).set_text("CONFIRM");
    }
    void dispatch_request(Command command,unsigned){
        const auto action=command==Command::Page?MatrixAction::Import:
            command==Command::Enable?MatrixAction::Rollback:MatrixAction::None;
        if(matrix_pending_!=MatrixAction::None){
            if(action==matrix_pending_){matrix_action(action);return;}
            const bool rollback=matrix_pending_==MatrixAction::Rollback;
            clear_matrix_pending();bench_idle_text();
            cal_status().set_text(rollback?"ROLLBACK CANCELLED":"IMPORT CANCELLED");return;
        }
        if(full_pending_){
            full_pending_=false;cal_full_control().set_text("FULL CAL");
            if(command==Command::BankNext){
                full_running_=true;
                if(begin_cal(&cal_port_)){cal_full_control().set_text("STOP FULL");return;}
                full_running_=false;cal_control().set_text("NOISE CAL");return;
            }
            bench_idle_text();cal_status().set_text("FULL CANCELLED");return;
        }
        if(full_running_){
            if(command==Command::BankNext||command==Command::Run)stop_live();
            return;
        }
        if(command==Command::BankNext&&!bench_usb_&&!session_.owned&&!cal_confirmed_&&!gain_pending_&&!field_pending_){
            clear_bench_display();full_pending_=true;
            cal_full_control().set_text("CONFIRM");
            bench_text("FULL CAL / STEP 1","50 OHM / NO SOURCE","NOISE THEN PC GAIN / IMPORT");
            cal_status().set_text("CONFIRM 50 OHM");return;
        }
        if(field_pending_){
            field_pending_=false;cal_field_control().set_text("QUICK CHECK");
            if(command==Command::Audio){start_field_check();return;}
            bench_idle_text();cal_status().set_text("FIELD CANCELLED");return;
        }
        if(bench_running_&&!bench_usb_){
            if(command==Command::Run||command==Command::Audio)stop_live();
            return;
        }
        if(action!=MatrixAction::None){
            if(!bench_usb_&&!session_.owned&&!cal_confirmed_&&!gain_pending_)matrix_action(action);
            return;
        }
        if(command==Command::Audio&&!bench_usb_&&!session_.owned&&!cal_confirmed_&&!gain_pending_){
            clear_bench_display();field_pending_=true;
            cal_field_control().set_text("CONFIRM CHECK");
            bench_text("100 MHz / NOMINAL -60 dBm","CONDUCTED / AMP+BIAS OFF","VERIFY INPUT / CONFIRM");
            cal_status().set_text("FIELD QUICK CHECK");return;
        }
        if(bench_usb_){
            if(command==Command::Run||command==Command::Settings||command==Command::Profiles||command==Command::Select)disarm_bench();
            return;
        }
        if(gain_pending_){
            gain_pending_=false;cal_gain_control().set_text("GAIN CAL");
            if(command==Command::Select||command==Command::Profiles){arm_bench(false,true);return;}
            cal_control().set_text("NOISE CAL");
            cal_link_control().set_text("USB LINK");
            bench_idle_text();cal_status().set_text("GAIN CANCELLED");return;
        }
        if((command==Command::Select||(command==Command::Profiles&&cal_confirmed_))&&!session_.owned){
            cal_confirmed_=false;gain_pending_=true;
            cal_control().set_text("CANCEL");
            cal_link_control().set_text("CONFIRM GAIN");
            cal_gain_control().set_text("CONFIRM");
            bench_text("GAIN / CONDUCTED ONLY","RF OFF / ATT / BIAS OFF","CONFIRM ACTUAL CONNECTION");
            return;
        }
        if(command==Command::Settings||command==Command::Profiles){arm_bench(command==Command::Profiles);return;}
        if(command!=Command::Run)return;
        if(session_.owned){cal_confirmed_=false;stop_live();return;}
        if(!cal_confirmed_){
            clear_bench_display();
            bench_text("GLOBAL RECEIVER NOISE","CONNECT 50 OHM / NO RF INPUT","USB BENCH=NOISE / GAIN SET");
            cal_link_control().set_text("GAIN SET");
            cal_confirmed_=true;cal_status().set_text("CONNECT 50 OHM");
            cal_control().set_text("CONFIRM 50 OHM");return;
        }
        cal_confirmed_=false;
        cal_link_control().set_text("USB LINK");
        if(!begin_cal(&cal_port_))cal_control().set_text("NOISE CAL");
        else cal_control().set_text("STOP CAL");
    }
#endif
};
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
    ui::Color::cyan().v,app_location_t::UTILITIES,-1,{'N','I','N','1'},0
};
}

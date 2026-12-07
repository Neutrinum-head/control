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
#include "/core_pin/core_audio/audio_client.hpp"
namespace ctl=neptun_indicator::controller_audio;
namespace gate=neptun_indicator::session_gate;
namespace ps=neptun_indicator::profile_setup;
namespace ni=neptun_indicator::native_ipc;
namespace aa=neptun_indicator::audio_ack;
namespace cal=neptun_indicator::scale_calibration;
namespace gr=neptun_indicator::gain_reset;
namespace gs=neptun_indicator::gain_step;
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
        :NativeView(Actions{this,request}),nav_(nav){
        active_.name.assign("LAB PROFILE");
        active_.generation=1;active_.revision=1;
        active_.entries=entries_;active_.capacity=capacity;
        general_.volume=uint8_t(portapack::receiver_model.normalized_headphone_volume());
        const bool have_general=storage_.load_general(general_);
        storage_.load(active_,draft_);
        if(have_general&&general_.bank!=0&&!storage_.select(general_.bank,active_,draft_))general_.bank=0;
        general_.bank=uint8_t(storage_.bank());
        neptun_indicator::native_storage::fill_slots(active_,general_);
        if(have_general)apply_volume();
        refresh();
    }
    ~ControllerView() {stop_live();}
    void focus() override {
        // Returning from editor by system Back cancels uncommitted draft.
        editor_.cancel();
        refresh();NativeView::focus();
    }
private:
    // Internal integration storage bound only. Product capacity and heap
    // acceptance must be established separately.
    static constexpr size_t capacity=8;
    static constexpr int64_t lo=0,hi=7000000000LL;
    NavigationView& nav_;
    pe::Entry entries_[capacity]{},draft_[capacity]{};
    pe::Profile active_{};
    pe::Editor editor_{};
    neptun_indicator::native_storage::Store storage_{};
    neptun_indicator::native_storage::General general_{};
    bool dirty_{},general_dirty_{};
    size_t page_{},next_{},tuned_index_{};
    uint64_t cursor_[capacity]{};
    bool owned_{},running_{},rx_enabled_{},tuned_{},audio_ready_{};
    uint32_t saved_rate_{},saved_bandwidth_{};
    int64_t saved_center_{};
    ReceiverModel::Mode saved_mode_{ReceiverModel::Mode::SpectrumAnalysis};
    unsigned saved_lna_{},saved_vga_{};
    bool saved_amp_{};
    bp::Slice tuned_slice_{};
    uint64_t tuned_center_{};
    uint32_t tuned_rate_{};
    systime_t settle_tick_{},last_tick_{chTimeNow()};
    uint64_t local_us_{};
    model::ViewRecord records_[capacity]{};
    uint16_t rails_[capacity]{};
    neptun_indicator::auto_range::State ranges_[capacity]{};
    uint8_t reset_pending_{};
    neptun_indicator::visual_peak::Pair peaks_[capacity]{};
    cal::Noise noise_[capacity]{};
    rd::Stats diagnostics_[capacity]{};
    int16_t last_band_[capacity]{};
    neptun_ipc::SharedWindow wire_{shared_memory.bb_data.data,512};
    neptun_audio::AudioClient audio_;
    ctl::Controller controller_{wire_,{this,audio_command}};
    MessageHandlerRegistration frame_handler_{Message::ID::DisplayFrameSync,[this](Message* const){sample();}};
    static constexpr uint8_t resources=gate::Image|gate::Transport|gate::Audio;
    static bool audio_command(void* p,uint16_t hz){
        auto& self=*static_cast<ControllerView*>(p);
        if(!hz)return self.audio_ready_; // previous finite burst must already be drained
        if(!self.audio_ready_||!self.audio_.tone(hz)||
           !aa::collect(shared_memory.bb_data.data,512,self.controller_.transaction_identity(),hz)){
            self.audio_.mute_fault();return false;
        }
        return true;
    }
    __attribute__((noipa)) bool clock_now(uint64_t& value){
        static_assert(CH_FREQUENCY==1000,"M0 millisecond clock");
        const auto tick=chTimeNow();
        const uint32_t delta=tick-last_tick_;
        if(delta>0x7fffffffu||local_us_>UINT64_MAX-uint64_t(delta)*1000u)return false;
        local_us_+=uint64_t(delta)*1000u;last_tick_=tick;value=local_us_;return true;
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
        audio_ready_=audio_.acquire(prior,stopped);return audio_ready_;
    }
    __attribute__((noipa)) bool image_idle()const{
        return shared_memory.baseband_ready==owned_&&shared_memory.baseband_message==nullptr&&
            !shared_memory.m4_panic_msg[0]&&!shared_memory.request_m4_performance_counter;
    }
    __attribute__((noipa)) void fail_live(){
        if(rx_enabled_){portapack::receiver_model.disable();rx_enabled_=false;}
        audio_.mute_fault();running_=false;
        chDbgPanic("NEPTUN A08 OWNER");
    }
    void start_live(){
        if(running_||owned_||active_.count!=neptun_indicator::native_storage::channel_slots||!controller_.editable()||
           !image_idle()||!ps::Window(shared_memory.bb_data.data,512).empty()||
           portapack::get_antenna_bias()||portapack::persistent_memory::config_converter()||
           portapack::persistent_memory::config_freq_rx_correction()!=0){
            set_profile("RX START BLOCKED",false);return;
        }
        bool any=false;
        for(size_t j=0;j<active_.count;++j){
            if(!entries_[j].enabled)continue;
            const auto& range=entries_[j].settings.range;
            const auto width=range.stop-range.start;
            if(width<=0||!bp::valid(entries_[j].rf)){set_profile("INVALID PROFILE",false);return;}
            any=true;
        }
        if(!any){set_profile("ENABLE CHANNEL",false);return;}
        auto& rx=portapack::receiver_model;
        saved_rate_=rx.sampling_rate();saved_bandwidth_=rx.baseband_bandwidth();
        saved_mode_=rx.modulation();saved_center_=rx.target_frequency();
        saved_lna_=rx.lna();saved_vga_=rx.vga();saved_amp_=rx.rf_amp();
        baseband::run_image(portapack::spi_flash::image_tag_t{'N','I','N','1'});
        owned_=true;
        if(!image_idle()||!prepare_audio()){fail_live();return;}
        for(size_t j=0;j<active_.count;++j){
            auto settings=entries_[j].settings;
            // Generate tone metrics independently from the user output switch.
            // Only M0 enables the physically acknowledged audio command.
            settings.audio=true;
            if(!ni::setup_controlled(controller_,{controller_.epoch()+1,uint32_t(j),uint32_t(active_.count),true,entries_[j].rf},settings,owned_)){
                fail_live();return;
            }
        }
        if(!controller_.begin(true)||
           !controller_.observe({controller_.epoch(),resources,resources,0,0})){
            fail_live();return;
        }
        rx.set_modulation(ReceiverModel::Mode::SpectrumAnalysis);
        rx.set_sampling_rate(20000000);rx.set_baseband_bandwidth(12000000);
        rx.set_rf_amp(false);rx.set_lna(saved_lna_);rx.set_vga(saved_vga_);rx.set_hidden_offset(0);
        rx.enable();rx_enabled_=true;
        running_=true;tuned_=false;next_=0;reset_pending_=0;
        clear_diagnostics();
        for(size_t j=0;j<capacity;++j){cursor_[j]=0;ranges_[j].reset_run();}
        refresh();
    }
    void stop_live(){
        if(!owned_)return;
        running_=false;tuned_=false;
        if(!controller_.stop()){fail_live();return;}
        auto& rx=portapack::receiver_model;
        if(rx_enabled_){
            rx.disable();rx_enabled_=false;
            rx.set_target_frequency(saved_center_);rx.set_modulation(saved_mode_);
            rx.set_sampling_rate(saved_rate_);rx.set_baseband_bandwidth(saved_bandwidth_);
            rx.set_rf_amp(saved_amp_);rx.set_lna(saved_lna_);rx.set_vga(saved_vga_);
        }
        baseband::shutdown();
        neptun_ipc::shared_barrier();
        const bool retired=!shared_memory.baseband_ready&&!shared_memory.baseband_message&&
            !shared_memory.m4_panic_msg[0]&&ps::Window(shared_memory.bb_data.data,512).empty();
        if(!audio_.release(retired)||!retired||
           !controller_.observe({controller_.epoch(),resources,0,resources,resources})||!controller_.close()){
            fail_live();return;
        }
        owned_=false;audio_ready_=false;
        save_profile();
        for(size_t j=0;j<capacity;++j){clear_reading(j);peaks_[j].reset();}
        refresh();
    }
    __attribute__((noipa)) size_t enabled_from(size_t j)const{
        for(size_t k=0;k<active_.count&&!entries_[j].enabled;++k){if(++j==active_.count)j=0;}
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
        return gs::applied(entries_[j].lna,entries_[j].vga,ranges_[j].step);
    }
    __attribute__((noipa)) void prime_next(){
        const size_t j=enabled_from(next_);
        const auto& e=entries_[j];
        if(!e.enabled)return;
        if(!reset_gain(j)){fail_live();return;}
        const auto& s=e.settings;
        const auto slice=bp::slice(s.range.start,s.range.stop,cursor_[j],e.rf);
        const auto rf=bp::effective(slice.stop-slice.start,e.rf);
        const auto center=bp::tune(slice.start,slice.stop,rf);
        const auto rate=bp::sample_rate(rf);
        auto& rx=portapack::receiver_model;
        if(rx.sampling_rate()!=rate)rx.set_sampling_rate(rate);
        if(rx.rf_amp()!=e.amp)rx.set_rf_amp(e.amp);
        const auto g=applied_gain(j);
        if(rx.lna()!=g.lna)rx.set_lna(g.lna);
        if(rx.vga()!=g.vga)rx.set_vga(g.vga);
        if(uint64_t(rx.target_frequency())!=center)rx.set_target_frequency(center);
        if(uint64_t(rx.target_frequency())!=center||rx.sampling_rate()!=rate){fail_live();return;}
        tuned_slice_=slice;tuned_center_=center;tuned_rate_=rate;
        tuned_index_=j;tuned_=true;settle_tick_=chTimeNow();
    }
    void sample(){
        if(!running_)return;
        uint64_t now=0;
        if(!clock_now(now)||!image_idle()){fail_live();return;}
        for(size_t j=0;j<active_.count;++j){
            auto& v=records_[j];
            if((v.quality==model::c::Quality::Fresh||rails_[j])&&
               (now<v.record.identity.end_us||now-v.record.identity.end_us>entries_[j].settings.max_age_us))
                clear_reading(j);
        }
        const size_t j=tuned_?tuned_index_:enabled_from(next_);
        const auto& e=entries_[j];
        if(!e.enabled){
            tuned_=false;next_=enabled_from(next_);
            if(!entries_[next_].enabled)stop_live();else refresh_meters();
            return;
        }
        if(!tuned_){prime_next();refresh_meters();return;}
        if(chTimeNow()-settle_tick_<MS2ST(e.settle_ms)){refresh_meters();return;}
        const auto& s=e.settings;
        const auto slice=tuned_slice_;
        const auto center=tuned_center_;
        const auto rate=tuned_rate_;
        auto& rx=portapack::receiver_model;
        const auto g=applied_gain(j);
        if(uint64_t(rx.target_frequency())!=center||rx.sampling_rate()!=rate||rx.rf_amp()!=e.amp||rx.lna()!=g.lna||rx.vga()!=g.vga||!controller_.sound(false)){
            fail_live();return;
        }
        const auto begin=now;
        if(!ni::dispatch_controlled(controller_,{s.profile_generation,s.id,slice.start,slice.stop},owned_)||
           !clock_now(now)){
            fail_live();return;
        }
        // Snapshot the retired request before collect may emit a tone ACK.
        if(!rd::collect(shared_memory.bb_data.data,512,controller_.transaction_identity(),diagnostics_[j])||
           diagnostics_[j].rate!=rate)diagnostics_[j].rate=0;
        if(!controller_.sound(s.audio)){fail_live();return;}
        // Completion is synchronous, so capture lies within this local
        // bracket. Use the conservative oldest bound for freshness only.
        const bool fresh=controller_.collect(true,{true,begin},now,s.max_age_us);
        if(controller_.state()==gate::State::Fault){fail_live();return;}
        records_[j]=fresh?controller_.view():empty_record();
        rails_[j]=fresh?0:diagnostics_[j].rate?uint16_t(diagnostics_[j].rails):
            aa::overload_count(shared_memory.bb_data.data,512,controller_.transaction_identity());
        if(rails_[j])records_[j].record.identity.end_us=begin;
        last_band_[j]=fresh?records_[j].record.row.absolute:neptun_indicator::presentation::unavailable;
        if(!image_idle()){fail_live();return;}
        const auto& row=records_[j].record.row;
        if(fresh&&(row.flags&neptun_indicator::presentation::Fresh)){
            const uint32_t tick=chTimeNow();
            if(row.flags&neptun_indicator::presentation::PrimaryBar)peaks_[j].avg.observe(row.primary_count,tick);
            if(row.flags&neptun_indicator::presentation::SecondaryBar)peaks_[j].act.observe(row.secondary_count,tick);
        }
        noise_[j].observe(row.absolute,row.secondary,!ranges_[j].automatic&&fresh&&!rails_[j]&&diagnostics_[j].rate==rate&&
            s.mode==pe::c::Mode::Manual&&slice.start==uint64_t(s.range.start)&&slice.stop==uint64_t(s.range.stop));
        const bool changed=ranges_[j].observe(e.lna,e.vga,diagnostics_[j].rate==rate,fresh,rails_[j],diagnostics_[j].peak_power);
        if(changed){clear_channel(j);reset_pending_|=uint8_t(1u<<j);}
        cursor_[j]=bp::advance(slice,s.range.stop);
        next_=j+1;if(next_==active_.count)next_=0;
        tuned_=!changed&&slice.start==uint64_t(s.range.start)&&slice.stop==uint64_t(s.range.stop)&&enabled_from(next_)==j;
        if(!tuned_)prime_next();
        refresh_meters();
    }
    static void request(void* p,Command c,unsigned slot){
        static_cast<ControllerView*>(p)->dispatch_request(c,slot);
    }
    static bool stopped(void* p){return !static_cast<ControllerView*>(p)->owned_;}
    __attribute__((noipa)) void clear_reading(size_t j){records_[j]=empty_record();rails_[j]=0;}
    __attribute__((noipa)) void clear_channel(size_t j){
        diagnostics_[j].rate=0;noise_[j].reset();peaks_[j].reset();
        clear_reading(j);last_band_[j]=neptun_indicator::presentation::unavailable;
    }
    __attribute__((noipa)) void clear_diagnostics(){for(size_t j=0;j<capacity;++j)clear_channel(j);}
    __attribute__((noipa)) void clear_attenuation(){for(auto& a:ranges_)a.mode(false);reset_pending_=0;}
    __attribute__((noipa)) void save_profile(){if(!owned_&&dirty_&&storage_.save(active_,draft_))dirty_=false;}
    __attribute__((noipa)) void apply_volume(){
        auto& rx=portapack::receiver_model;
        rx.set_headphone_volume(volume_t::decibel(int(general_.volume)-99)+audio::headphone::volume_range().max);
    }
    static bool save_general(void* p,const neptun_indicator::native_storage::General& g){
        auto& self=*static_cast<ControllerView*>(p);
        if(self.owned_||!self.storage_.save_general(g))return false;
        self.general_=g;self.general_dirty_=false;self.apply_volume();return true;
    }
    static unsigned current_bank(void* p){return static_cast<ControllerView*>(p)->storage_.bank();}
    bool change_bank(int delta){
        if(owned_||!delta)return false;
        save_profile();if(dirty_)return false;
        constexpr int banks=neptun_indicator::native_storage::Store::banks;
        const unsigned bank=unsigned((int(storage_.bank())+delta%banks+banks)%banks);
        if(!storage_.select(bank,active_,draft_))return false;
        neptun_indicator::native_storage::fill_slots(active_,general_);
        general_.bank=uint8_t(bank);
        general_dirty_=!storage_.save_general(general_);
        clear_attenuation();clear_diagnostics();page_=0;refresh();return true;
    }
    static bool editor_bank(void* p,int delta){
        auto& self=*static_cast<ControllerView*>(p);self.editor_.cancel();
        const bool changed=self.change_bank(delta);
        const bool opened=self.editor_.begin(self.active_,self.draft_,capacity,lo,hi)==pe::Result::Ok;
        return changed&&opened;
    }
    static void finished(void* p,bool applied){
        auto& self=*static_cast<ControllerView*>(p);
        if(applied){self.clear_attenuation();self.clear_diagnostics();self.dirty_=true;self.save_profile();}
        self.nav_.pop();
    }
    __attribute__((noipa)) void refresh_meters(){
        const uint32_t tick=chTimeNow();
        for(unsigned i=0;i<geom::visible_rows&&page_+i<active_.count;++i){
            const size_t j=page_+i;
            const bool enabled=entries_[j].enabled;
            update_meter(i,enabled?records_[j]:empty_record(),enabled?rails_[j]:0,enabled?peaks_[j].packed(tick):0);
        }
    }
    __attribute__((noipa)) void refresh(){
        const uint32_t tick=chTimeNow();
        if(page_>=active_.count)page_=0;
        set_profile(active_.count>neptun_indicator::native_storage::channel_slots?std::string_view("LEGACY >6 / F16"):dirty_&&!owned_?std::string_view("SD SAVE FAILED"):general_dirty_?std::string_view("SET SAVE FAILED"):active_.name.text(),running_,storage_.bank());
        for(unsigned i=0;i<geom::visible_rows;++i){
            const size_t j=page_+i;
            if(j>=active_.count){clear(i);continue;}
            const auto& e=entries_[j];
            const auto a=pe::format_hz(e.settings.range.start);
            const auto b=pe::format_hz(e.settings.range.stop);
            char range[42]{};size_t n=0;
            if(uint64_t(e.settings.range.stop-e.settings.range.start)>bp::max_width(e.rf))range[n++]='~';
            for(const char* x=a.data;*x&&n<19;++x)range[n++]=*x;
            range[n++]='-';
            for(const char* x=b.data;*x&&n<39;++x)range[n++]=*x;
            present(i,e.name.text(),std::string_view(range,n),e.enabled,e.settings.audio,records_[j],rails_[j],peaks_[j].packed(tick),ranges_[j].automatic);
        }
    }
    void edit(size_t index,bool settings=false,bool overview=false){
        if(owned_){if(settings)set_profile("STOP BEFORE SET",running_);return;}
        if(active_.count!=neptun_indicator::native_storage::channel_slots){set_profile("LEGACY >6 / F16",false,storage_.bank());return;}
        if(editor_.begin(active_,draft_,capacity,lo,hi)!=pe::Result::Ok)return;
        const ProfileActions actions{this,stopped,finished};
        __attribute__((section(".rodata.ui.external_app.neptun_indicator.config_actions"),used))
        static const ConfigActions config{editor_bank,save_general,current_bank};
        show_owned(nav_,new ConfigMenu(nav_,editor_,active_,actions,index,diagnostics_,last_band_,noise_,settings,overview,general_,config));
    }
    void dispatch_request(Command c,unsigned slot){
        const size_t j=page_+slot;
        if(c==Command::Run){if(running_)stop_live();else start_live();return;}
        if(c==Command::BankNext||c==Command::BankPrev){
            if(owned_){set_profile("STOP BEFORE PROFILE",running_,storage_.bank());return;}
            if(!change_bank(c==Command::BankNext?1:-1))set_profile("PROFILE READ FAILED",false,storage_.bank());
            return;
        }
        if(c==Command::Page){
            page_+=geom::visible_rows;if(page_>=active_.count)page_=0;refresh();return;
        }
        if(c==Command::Profiles){edit(0,false,true);return;}
        if(c==Command::Settings){edit(page_,true);return;}
        if(active_.count!=neptun_indicator::native_storage::channel_slots||j>=active_.count)return;
        if(c==Command::Select){edit(j);return;}
        if(c==Command::AutoGain||c==Command::FixedGain){
            const bool on=c==Command::AutoGain;
            if(on&&entries_[j].settings.mode!=pe::c::Mode::Manual)return;
            if(on==ranges_[j].automatic)return;
            ranges_[j].mode(on);clear_channel(j);
            if(owned_){reset_pending_|=uint8_t(1u<<j);if(tuned_index_==j)tuned_=false;}
            refresh();return;
        }
        if(active_.revision==UINT64_MAX)return;
        if(c==Command::Enable){entries_[j].enabled=!entries_[j].enabled;peaks_[j].reset();clear_reading(j);}
        else if(c==Command::Audio)entries_[j].settings.audio=!entries_[j].settings.audio;
        else return;
        ++active_.revision;dirty_=true;save_profile();refresh();
    }
};
void initialize_app(NavigationView& nav){show_owned(nav,new ControllerView(nav));}
}
extern "C" {
__attribute__((section(".external_app.app_neptun_indicator.application_information"),used))
application_information_t _application_information_neptun_indicator={
    (uint8_t*)0,ui::external_app::neptun_indicator::initialize_app,
    CURRENT_HEADER_VERSION,VERSION_MD5,"n-INDICATOR",
    {0,0,0,0,0,0,0,0,0xF0,0x0F,0x10,0x08,0x10,0x08,0x10,0x08,
     0x10,0x08,0x10,0x08,0xF0,0x0F,0,0,0,0,0,0,0,0,0,0},
    ui::Color::cyan().v,app_location_t::UTILITIES,-1,{'N','I','N','1'},0
};
}

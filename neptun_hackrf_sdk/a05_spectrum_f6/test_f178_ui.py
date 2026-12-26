"""Exercise the actual F17.8 DisplayFrameSync route with mocked peripherals."""
from pathlib import Path
import subprocess,tempfile
base=Path(__file__).resolve().parent
s=(base/'main.cpp').read_text()
entry=s[s.index('const neptun_config::Channel* M4LabView::view_bounds()const'):s.index('void initialize_app(NavigationView& nav)')]
prefix=r'''
#include <cassert>
#include <cstdio>
#include "spectrum_wire.hpp"
#include "rx_result.hpp"
namespace neptun_config_wire {constexpr unsigned offset=432;}
#include "csv_wire.hpp"
#include "native_ui.hpp"
#define F10E_UI_ATTR
#define MS2ST(x) x
static unsigned chTimeNow(){return 0;}
enum class LabState {Cold,Live,Error,Stopped};
struct M4LabView{
 enum class StorageJob {Idle,Busy};StorageJob storage_job_=StorageJob::Idle;
 LabState state_=LabState::Live;
 neptun_config::Channel channel_{},captured_config_{};
 neptun_a05::Markers markers_{};
 neptun_cal::Reference reference_{};
 neptun_a05::SavedTrace saved_trace_{};
 bool captured_valid_=true,hold_=false,archive_ready_=true,record_open_=false,
      live_running_=true,resume_quick_=false,setup_=false,pending_=false,live_quiet_=true;
 int csv_direction_=0,setup_delta_=0;
 bool setup_select_=false;
 struct MockPlot{
    unsigned id=7,col=255,action=0;int delta=0,hz=0;bool edit=false,keypad=false;
    neptun_config::Channel channel;neptun_a05::Markers marks;
    bool keypad_active(){return keypad;}unsigned keypad_action(){return action;}
    int keypad_hz(){return hz;}void keypad_end(){keypad=false;action=0;}
    unsigned quick_id(){return id;}
    int take_delta(){int d=delta;delta=0;return d;}bool take_edit(){bool e=edit;edit=false;return e;}
    unsigned take_column(){unsigned c=col;col=255;return c;}
    void set_quick_channel(const neptun_config::Channel& c){channel=c;}
    void set_markers(const neptun_a05::Markers& m){marks=m;}void focus(){}
 } plot;
 struct Pending{unsigned number=0;bool active(){return false;}void cancel(){}bool due(unsigned,unsigned){return false;}} csv_pending_;
 struct Widget{void focus(){}}setup_grid;int setup_result=0;
 unsigned stopped=0,started=0,invalidated=0,projects=0,hold_projects=0,notes=0;
 void set_note(const char*){++notes;}void disable_live_radio(){live_running_=false;++stopped;}
 void stop_live(bool){disable_live_radio();}
 void measure_live(bool){live_running_=true;++started;}
 void invalidate_measurement(const neptun_config::Channel&){++invalidated;}
 void project_reference(const neptun_config::Channel& c,const neptun_a05::Markers& m,bool){++projects;channel_=c;markers_=m;}
 void project_hold(const neptun_config::Channel&,const neptun_a05::Markers&){++hold_projects;}
 void mark_settings_dirty(){}void refresh_reference(){}void storage_step(){}
 void visibility(){}void edit_setup(int,bool,int=-1){}void flush_due(){}
 void browse_csv(int){}void open_csv(unsigned){}void finish_live(){}
 void open_keypad(int){plot.keypad=true;}
 const neptun_config::Channel* view_bounds()const;
 void quick_apply(const neptun_config::Channel&,const neptun_a05::Markers&,bool);
 void sample();
};
static void text_literal(int&,const char*){}
'''
tail=r'''
int main(){
 M4LabView v;v.channel_.depth=60;
 v.plot.id=7;v.plot.delta=1;v.sample();
 assert(v.channel_.depth==80&&v.stopped==0&&v.started==0&&v.invalidated==0);
 v.plot.edit=true;v.sample();assert(v.plot.keypad&&v.live_running_&&v.stopped==0);
 v.plot.action=1;v.plot.hz=40*2000;v.sample();
 assert(v.channel_.depth==40&&v.stopped==0&&v.started==0&&v.invalidated==0);
 v.plot.id=17;v.plot.col=101;v.sample();assert(v.markers_.screen[0]==101&&v.stopped==0);
 const auto prior=v.markers_.a_khz;v.plot.delta=1;v.sample();assert(v.markers_.a_khz==prior+v.channel_.step_khz&&v.markers_.screen[0]==255&&v.stopped==0);
 v.plot.id=24;v.plot.delta=1;v.sample();assert(v.stopped==0);
 // RF edits still go through exactly the pre-existing stop/start boundary.
 const auto anchor=neptun_khz::screen_marker(v.channel_,v.markers_,0);
 v.plot.id=0;v.plot.delta=1;v.sample();assert(v.stopped==1&&v.started==1&&v.invalidated==1);
 v.live_running_=false;v.captured_valid_=false;v.saved_trace_.valid=true;
 v.saved_trace_.config=v.channel_;v.plot.id=15;v.plot.delta=-1;v.sample();
 assert(v.projects==1&&v.stopped==1&&v.started==1&&v.markers_.screen[0]==anchor);
 v.saved_trace_.valid=false;v.hold_=true;v.captured_config_=v.channel_;
 v.plot.id=0;v.plot.delta=1;v.sample();assert(v.hold_projects==0&&v.notes>0);
 v.captured_valid_=true;v.plot.delta=1;v.sample();assert(v.hold_projects==1);
 puts("F17.8b ACTUAL UI ROUTE PASS: depth/markers/metadata keypad, existing acquisition boundary, archive viewport, unavailable HOLD cache guard");
}
'''
with tempfile.TemporaryDirectory() as t:
    src=Path(t)/'ui.cpp'; src.write_text(prefix+entry+tail)
    for flags in [['-O2'],['-O1','-g','-fsanitize=undefined','-fno-sanitize-recover=all']]:
        exe=Path(t)/'ui'
        subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror',*flags,'-I'+str(base),'-I'+str(base.parent/'p07a'),'-I'+str(base.parent/'a04_f3'),str(src),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)

"""Compile exact stock-keypad adapter with mock stock View/Navigation boundary."""
from pathlib import Path
import tempfile,subprocess
lane=Path(__file__).resolve().parent
s=(lane/'main.cpp').read_text()
code=s[s.index('static __attribute__((noipa)) void show_owned('):s.index('// One lightweight grid owns SET')]
pre=r'''
#include <cstdint>
#include <cassert>
#include <functional>
#include <memory>
#include <cstring>
#include <cstdio>
namespace rf{using Frequency=int64_t;}
struct View{virtual ~View()=default;};
struct NavigationView{
 std::unique_ptr<View> child;
 std::function<void()> pop_cb;
 bool fail=false;
 View* push_view(std::unique_ptr<View> v){assert(!child);child=std::move(v);return child.get();}
 bool set_on_pop(std::function<void()> f){if(fail)return false;pop_cb=std::move(f);return true;}
 void pop(){child.reset();if(pop_cb){auto fn=std::move(pop_cb);fn();}}
};
struct FrequencyKeypadView:View{
 rf::Frequency prefill;std::function<void(rf::Frequency)> on_changed;
 FrequencyKeypadView(NavigationView&,rf::Frequency v):prefill(v){}
};
struct Plot{
 unsigned action=0;int32_t value=-1;bool active=false;
 void keypad_begin(){active=true;action=0;value=-1;}
 void keypad_result(unsigned a,int32_t v){action=a;value=v;}
 unsigned keypad_action(){return action;}
 void keypad_end(){active=false;action=0;}
};
struct M4LabView {
 NavigationView nav_;Plot plot;
 bool resume_quick_=true;unsigned vis=0;const char* note="";
 void open_keypad(int32_t);
 void visibility(){++vis;}
 void set_note(const char* s){note=s;}
};
'''
tail=r'''
int main(){
 for(int32_t v:{0,1,2,2001,199999,7100000,14200000,19999800,20000000}){
   M4LabView x;x.open_keypad(v);assert(x.plot.active&&x.nav_.child);
   auto* p=static_cast<FrequencyKeypadView*>(x.nav_.child.get());
   assert(p->prefill==int64_t(v)*500);
   p->on_changed(p->prefill);x.nav_.pop();
   assert(x.plot.action==1&&x.plot.value==v&&!x.nav_.child);
 }
 for(rf::Frequency v:{-1LL,1LL,499LL,501LL,3999999999LL,7100000001LL,10000000001LL}){
   M4LabView x;x.open_keypad(200000);
   static_cast<FrequencyKeypadView*>(x.nav_.child.get())->on_changed(v);x.nav_.pop();
   assert(x.plot.action==1&&x.plot.value==-1);
 }
 M4LabView canceled;canceled.open_keypad(1);canceled.nav_.pop();
 assert(canceled.plot.action==2&&canceled.plot.value==-1);
 M4LabView failed;failed.nav_.fail=true;failed.open_keypad(1);
 assert(!failed.nav_.child&&!failed.plot.active&&!failed.resume_quick_&&failed.vis==1&&!strcmp(failed.note,"EDITOR NAV ERROR"));
 printf("Stock G11 FrequencyKeypadView adapter: explicit OK, exact 500-Hz grid, rejection, cancel and navigation error PASS\n");
}
'''
with tempfile.TemporaryDirectory() as d:
    src=Path(d)/'keypad.cpp';src.write_text(pre+code+tail)
    for flags in (['-O2'],['-O1','-g','-fsanitize=undefined','-fno-sanitize-recover=all']):
      exe=Path(d)/'test';subprocess.run(['g++','-std=c++17',*flags,str(src),'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)

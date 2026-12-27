"""Run actual display transition methods against a tiny mock, not a copied algorithm."""
from pathlib import Path
import tempfile, subprocess
root=Path(__file__).resolve().parent
s=(root/'main.cpp').read_text()
methods=s[s.index('    F10E_UI_ATTR void clear(bool'):s.index('    bool waterfall_enabled()const')]
live=s[s.index('    void live_changed()'):s.index('    __attribute__((noipa)) bool spectrum_peak')]
ref=s[s.index('    void reference_trace('):s.index('    bool has_reference()')]
branch=s[s.index('        if(waiting_&&!full&&!rx_fault)'):s.index('        for(unsigned i=0;i<12;++i)quick_text')]
pre=r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#define F10E_UI_ATTR
namespace neptun_khz {struct Peak{};}
namespace neptun_a05 {struct SavedTrace{};}
struct Model {
    struct Trace{bool data=false,done=false;unsigned freezes=0;
      void freeze(){++freezes;}bool complete(){return done;}
    }trace_;
    struct Waterfall{unsigned clears=0;void clear(){++clears;}}waterfall_;
    struct Render{struct Column{bool valid=true;};Column columns[205];}render_;
    bool render_valid_=true,waiting_=false,spectrum_dirty_=false,reference_dirty_=false;
    int peak_state_=1;unsigned dirty=0,new_draws=0,old_draws=0,ref_number_=0;
    const neptun_a05::SavedTrace* ref_trace_=nullptr;
    void set_dirty(){++dirty;}
    bool spectrum_peak(neptun_khz::Peak&){return trace_.data;}
    struct HeaderPaint{};
    void cached_line(const HeaderPaint&,unsigned slot,int,const char* text){assert(slot==5&&!strcmp(text,"OLD TRACE / WAIT"));++old_draws;}
'''
post=r'''
    void paint(bool full,bool rx_fault){
        HeaderPaint hp;const int oy=0;
'''
tail=r'''
        ++new_draws;
    }
};
int main(){
    Model m;m.clear(true);
    assert(m.waiting_&&m.trace_.freezes==1&&m.waterfall_.clears==1&&m.spectrum_dirty_);
    for(auto& c:m.render_.columns)assert(!c.valid);
    m.paint(false,false);assert(m.old_draws==1&&m.new_draws==0);
    m.data_ready();assert(m.waiting_);m.paint(false,false);assert(m.old_draws==2);
    m.trace_.data=true;m.data_ready();assert(!m.waiting_);m.paint(false,false);assert(m.new_draws==1);
    // No valid new data: cancel/fault clears the stale preview.
    m.clear(true);m.trace_.data=false;m.fail_wait();assert(!m.waiting_);m.paint(false,false);assert(m.new_draws==2);
    m.clear(true);m.paint(true,false);m.paint(false,true);assert(m.new_draws==4);
    // A fully qualified saved view is a fresh data source, not an old live preview.
    neptun_a05::SavedTrace ref;m.reference_trace(&ref,7);assert(m.ref_trace_==&ref&&m.ref_number_==7&&!m.waiting_&&m.reference_dirty_);
    m.clear(true);m.trace_.done=true;m.data_ready();assert(!m.waiting_);
    m.render_valid_=false;m.clear(true);assert(!m.waiting_);
    puts("F17.8b actual display preview route PASS: old data withheld, partial results, full saved view, cancel, fault");
}
'''
with tempfile.TemporaryDirectory() as tmp:
    p=Path(tmp)/'test.cpp';p.write_text(pre+live+methods+ref+post+branch+tail)
    for flags in [['-O2'],['-O1','-g','-fsanitize=undefined','-fno-sanitize-recover=all']]:
        out=Path(tmp)/'test'
        subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror',*flags,str(p),'-o',str(out)],check=True)
        subprocess.run([str(out)],check=True)

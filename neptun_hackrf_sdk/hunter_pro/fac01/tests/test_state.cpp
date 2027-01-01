// SPDX-License-Identifier: GPL-2.0-or-later
#define HP03_M0_NAMESPACE_TEST
#include "storage.hpp"
#include <cassert>
namespace hp=ui::external_app::neptun_ui_lab::hunter_pro;
using namespace hp::p03;
struct Probe:StateStorageCore{using StateStorageCore::open_state;};
int main(){
    for(unsigned v=1;v<=4;++v)for(unsigned b=0;b<2;++b){
        FatFile f;
        std::u16string path=u"/NEPTUN/HUNTER/STATE";
        if(v>1)path+=char16_t('0'+v);
        path+=b?u"_B.BIN":u"_A.BIN";
        assert(Probe::open_state(f,b,v,FA_CREATE_NEW|FA_WRITE)&&f.finish()&&files.count(path));
    }
    namespace plan=ui::external_app::neptun_ui_lab::neptun_f92;
    for(unsigned mask=0;mask<16;++mask)for(unsigned j=0;j<10;++j){
        const auto& b=plan::preset_bands[j];
        for(auto k:{b.lo-1,b.lo,b.hi-1,b.hi}){
            const bool inside=(k>=b.lo&&k<b.hi);
            constexpr unsigned bits[]={1,2,2,2,2,2,2,4,8,8};
            assert(band_hidden(k,mask)==(inside&&(bits[j]&mask)));
        }
    }
    for(unsigned i=0;i<10;++i){
        for(int delta:{INT32_MIN,-1100000,-1,0,1,1100000,INT32_MAX}){
            Editor e;e.begin();e.field=i;
            Settings ref=e.draft;const int64_t d=delta;
            switch(i){
            case 0: ref.start=Editor::clamp(ref.start+d*ref.step,10000,7099999);break;
            case 1: ref.end=Editor::clamp(ref.end+d*ref.step,10001,7100000);break;
            case 2: ref.step=Editor::clamp(ref.step+d*10,1,1000000);break;
            case 3: ref.threshold=Editor::clamp(ref.threshold+d,1,80);break;
            case 4: ref.lna=Editor::clamp(ref.lna+d*8,0,40);break;
            case 5: ref.vga=Editor::clamp(ref.vga+d*2,0,62);break;
            case 6: ref.amp=Editor::clamp(ref.amp+d,0,1);break;
            case 7: ref.att=Editor::clamp(ref.att+d,0,120);break;
            case 8: ref.merge=Editor::clamp(ref.merge+d*10,0,10000);break;
            default:ref.baseline=Editor::clamp(ref.baseline+d,0,1);
            }
            e.adjust(delta);assert(e.draft.same(ref));
        }
    }
    const auto off=neptun_notification::Mode::off;
    for(unsigned n=1;n<=3;++n){
        files.clear();
        ArchiveStorage writer;hp::p03::Settings s;IgnoreList ig;ManualFilters m;
        assert(ig.toggle(271000,500));
        for(unsigned k=1;k<=n;++k){s.threshold=20+k;assert(writer.save(s,ig,0,m,off));}
        const auto before=files;
        ArchiveStorage session;hp::p03::Settings draft;IgnoreList empty;uint32_t mask=0;auto mode=off;
        fail_open=true;assert(!session.load(draft,empty,mask,m,mode));assert(!session.known());fail_open=false;
        draft.threshold=45;
        assert(!session.save(draft,empty,mask,m,off)&&files==before);
        assert(session.load(draft,empty,mask,m,mode)&&session.known()&&empty.count==1);
        draft.threshold=45;
        assert(session.save(draft,empty,mask,m,off));
        ArchiveStorage check;
        assert(check.load(s,ig,mask,m,mode)&&s.threshold==45&&ig.count==1);
        const auto committed=files;
        assert(!writer.save(s,ig,mask,m,off)&&files==committed);
        short_write=true;assert(!check.save(s,ig,mask,m,off));short_write=false;
        assert(session.load(s,ig,mask,m,mode)&&ig.count==1&&s.threshold==45);
    }
    puts("PASS A/B generations, failed load, stale writer, short write, reboot");
}

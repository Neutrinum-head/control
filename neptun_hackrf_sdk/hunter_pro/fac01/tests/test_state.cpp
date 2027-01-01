// SPDX-License-Identifier: GPL-2.0-or-later
#define HP03_M0_NAMESPACE_TEST
#include "storage.hpp"
#include <cassert>
namespace hp=ui::external_app::neptun_ui_lab::hunter_pro;
using namespace hp::p03;
int main(){
    const auto off=neptun_notification::Mode::off;
    for(unsigned n=1;n<=3;++n){
        files.clear();
        ArchiveStorage writer;hp::Settings s;IgnoreList ig;ManualFilters m;
        assert(ig.toggle(271000,500));
        for(unsigned k=1;k<=n;++k){s.threshold=20+k;assert(writer.save(s,ig,0,m,off));}
        const auto before=files;
        ArchiveStorage session;hp::Settings draft;IgnoreList empty;uint32_t mask=0;auto mode=off;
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

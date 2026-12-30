// SPDX-License-Identifier: GPL-2.0-or-later
#include "profile_editor.hpp"
#include <cstdlib>
#include <iostream>
#include <new>
#include <cstring>
namespace p=neptun_indicator::profiles;
constexpr int64_t lo=0,hi=7000000000LL;
static unsigned checks=0;
static void check(bool ok,const char* name){++checks;if(!ok){std::cerr<<"FAIL "<<name<<" "<<checks<<"\n";std::exit(1);}}
static p::Entry entry(uint64_t id){
    p::Entry e{};e.name.assign("LAB");e.settings.profile_generation=5;e.settings.id=id;
    e.settings.range={6000000001LL,6000001002LL};e.settings.max_age_us=10000;e.enabled=true;return e;
}
int main(){
#if defined(NEPTUN_A09_SPARSE_ENTRY) || defined(NEPTUN_A09_DIRECT_ENTRY)
    {
    // Compare every named field with the independent typed default.
    constexpr p::Entry reference{p::Entry::DefaultTag{}};
    alignas(p::Entry) unsigned char poisoned[sizeof(p::Entry)];
    std::memset(poisoned,0xa5,sizeof poisoned);
    auto* e=new (poisoned) p::Entry;
    const auto& a=e->settings;const auto& b=reference.settings;
    check(e->name.length==reference.name.length&&
          std::memcmp(e->name.bytes,reference.name.bytes,sizeof e->name.bytes)==0&&
          e->enabled==reference.enabled&&e->lna==reference.lna&&e->vga==reference.vga&&
          e->amp==reference.amp&&e->settle_ms==reference.settle_ms&&
          e->rf.rate==reference.rf.rate&&e->rf.dc==reference.rf.dc&&e->rf.average==reference.rf.average,
          "all entry defaults");
    check(a.profile_generation==b.profile_generation&&a.id==b.id&&a.range.start==b.range.start&&
          a.range.stop==b.range.stop&&a.max_age_us==b.max_age_us&&a.mode==b.mode&&a.audio==b.audio&&
          a.avg_scale.segments==b.avg_scale.segments&&a.act_scale.segments==b.act_scale.segments,
          "all scalar settings defaults");
    for(uint8_t offset:neptun_indicator::settings_validation::field_offsets)
        check(std::memcmp(reinterpret_cast<const unsigned char*>(&a)+offset,
                          reinterpret_cast<const unsigned char*>(&b)+offset,8)==0,"exact double default");
    e->~Entry();
    }
#endif
    p::EntryBanks<8> banks{};
    p::EntryBanks<8> default_banks;
    p::Editor default_editor;
    check(!default_editor.draft(),"default editor closed");
    // No assumption that heap storage begins zeroed.
    alignas(p::EntryBanks<8>) unsigned char bank_memory[sizeof(p::EntryBanks<8>)];
    alignas(p::Editor) unsigned char editor_memory[sizeof(p::Editor)];
    std::memset(bank_memory,0xa5,sizeof bank_memory);
    std::memset(editor_memory,0xa5,sizeof editor_memory);
    auto* dirty_banks=new (bank_memory) p::EntryBanks<8>{};
    auto* dirty_editor=new (editor_memory) p::Editor{};
    check(!dirty_editor->draft(),"poisoned editor closed");
    for(size_t i=0;i<8;++i){
        for(const auto* e:{dirty_banks->active()+i,dirty_banks->draft()+i}){
            check(!e->name.length&&!e->enabled&&!e->amp&&e->lna==16&&e->vga==16&&e->settle_ms==20&&
                  !e->settings.profile_generation&&!e->settings.id&&!e->settings.max_age_us&&
                  e->settings.avg_scale.low==-60&&e->settings.avg_scale.step==1&&
                  e->settings.act_scale.low==-60&&e->settings.act_scale.segments==60&&
                  !e->rf.rate&&!e->rf.dc&&!e->rf.average,"poisoned entry defaults");
            for(char c:e->name.bytes)check(c==0,"poisoned name zero");
        }
    }
    dirty_editor->~Editor();dirty_banks->~EntryBanks();
    // Compare named fields, not padding bytes. Both value/default
    // construction paths must retain exact nonzero RF/measurement defaults.
    for(size_t i=0;i<8;++i){
        const auto& x=default_banks.active()[i];const auto& y=banks.active()[i];
        check(x.name.length==y.name.length&&x.lna==y.lna&&x.vga==y.vga&&x.amp==y.amp&&
              x.settle_ms==y.settle_ms&&x.enabled==y.enabled&&x.rf.rate==y.rf.rate&&
              x.settings.max_age_us==y.settings.max_age_us&&x.settings.avg_scale.low==y.settings.avg_scale.low&&
              x.settings.act_scale.step==y.settings.act_scale.step,"default bank construction");
    }
    check(banks.draft()==banks.active()+8&&p::separate(banks.active(),8,banks.draft(),8),"flat banks separate");
    const auto& read_only=banks;
    check(read_only.active()==banks.active()&&read_only.draft()==banks.draft(),"const bank view");
    for(size_t i=0;i<8;++i){
        const auto& a=banks.active()[i];const auto& b=banks.draft()[i];
        check(a.lna==16&&b.lna==16&&a.vga==16&&b.vga==16&&a.settle_ms==20&&b.settle_ms==20&&
              !a.enabled&&!b.enabled&&!a.name.length&&!b.name.length,"flat banks default entries");
    }
    p::Profile compact{};compact.name.assign("BANK");compact.generation=5;compact.revision=1;
    compact.entries=banks.active();compact.count=8;compact.capacity=8;
    for(size_t i=0;i<8;++i)compact.entries[i]=entry(i+1);
    p::Editor compact_edit;
    check(compact_edit.begin(compact,banks.draft(),8,lo,hi)==p::Result::Ok,"flat begin");
    banks.draft()[7].lna=40;
    check(compact.entries[7].lna==16,"flat draft isolated");
    check(compact_edit.commit(compact,true)==p::Result::Ok&&compact.entries[7].lna==40&&
          compact.entries[0].settings.id==1&&compact.revision==2,"flat commit");
    p::Entry a[10]{},b[10]{};
    p::Profile active{};active.name.assign("PROFILE");active.generation=5;active.revision=9;
    active.entries=a;active.count=7;active.capacity=10;
    for(size_t i=0;i<7;++i)a[i]=entry(i+1);
    check(p::valid(active,lo,hi),"seven entries independent of visible rows");
    p::Editor e;
    check(e.begin(active,a,10,lo,hi)==p::Result::Invalid,"alias");
    check(e.begin(active,a+1,9,lo,hi)==p::Result::Invalid,"overlap");
    check(e.begin(active,b,6,lo,hi)==p::Result::Capacity,"capacity");
    check(e.begin(active,b,10,lo,hi)==p::Result::Ok,"begin");
    check(e.begin(active,b,10,lo,hi)==p::Result::Busy,"open");
    check(p::preview_entry(active,e,0,lo,hi)==b&&p::preview_entry(active,e,6,lo,hi)==b+6,"preview borrows draft only");
    check(!p::preview_entry(active,e,7,lo,hi),"preview bounds");
    b[0].enabled=false;b[0].lna=32;
    check(p::preview_entry(active,e,0,lo,hi)==b&&a[0].enabled&&a[0].lna==16,"preview disabled draft isolation");
    b[0].lna=3;
    check(!p::preview_entry(active,e,0,lo,hi),"preview invalid gain rejected");
    b[0]=a[0];
    ++active.revision;
    check(!p::preview_entry(active,e,0,lo,hi),"preview stale revision rejected");
    --active.revision;
    check(e.rename("NEW")==p::Result::Ok,"rename");
    check(e.rename("")==p::Result::Invalid,"empty name");
    check(e.rename("01234567890123456789012345678901")==p::Result::Invalid,"no name truncation");
    auto x=entry(1);x.settings.range={6000000003LL,6000002001LL};x.enabled=false;
    x.settings.audio=true;x.settings.mode=p::c::Mode::Auto;x.lna=40;x.vga=22;
    auto bad_gain=x;bad_gain.lna=3;check(e.replace(0,bad_gain)==p::Result::Invalid,"invalid LNA");
    bad_gain=x;bad_gain.vga=63;check(e.replace(0,bad_gain)==p::Result::Invalid,"invalid VGA");
    check(e.replace(0,x)==p::Result::Ok,"edit");
    check(e.replace(1,x)==p::Result::Invalid,"duplicate");
    auto y=entry(8);y.settings.range.stop=hi+1;
    check(e.append(y)==p::Result::Invalid,"outside range");
    y.settings.range.stop=6000001002LL;
    check(e.append(y)==p::Result::Ok,"append");
    check(e.remove(4)==p::Result::Ok,"remove");
    check(active.count==7&&active.name.text()=="PROFILE"&&a[0].enabled&&a[0].settings.range.start==6000000001LL,"draft isolated");
    check(e.commit(active,false)==p::Result::Running,"no commit running");
    ++active.revision;
    check(e.commit(active,true)==p::Result::Conflict&&active.name.text()=="PROFILE","stale revision");
    e.cancel();check(!e.draft()&&e.commit(active,true)==p::Result::NoDraft,"cancel");
    check(!p::preview_entry(active,e,0,lo,hi),"closed editor cannot preview");
    check(e.begin(active,b,10,lo,hi)==p::Result::Ok,"restart");
    check(e.rename("NEW")==p::Result::Ok&&e.replace(0,x)==p::Result::Ok&&e.append(y)==p::Result::Ok,"edit again");
    check(e.remove(4)==p::Result::Ok,"remove again");
    check(e.commit(active,true)==p::Result::Ok,"commit");
    check(active.revision==11&&active.name.text()=="NEW"&&active.count==7&&!e.draft(),"committed metadata");
    check(a[0].settings.range.start==6000000003LL&&a[0].settings.range.stop==6000002001LL&&
      a[0].settings.audio&&a[0].settings.mode==p::c::Mode::Auto&&!a[0].enabled,"exact settings retained");
    check(a[0].lna==40&&a[0].vga==22,"independent gain retained");
    check(a[4].settings.id==6&&a[6].settings.id==8,"ordering");
    // Defaults affect all draft channels, not identities, names or ranges.
    const auto saved=a[0];
    check(e.defaults()==p::Result::NoDraft,"reset requires draft");
    check(e.begin(active,b,10,lo,hi)==p::Result::Ok,"reset draft");
    check(e.defaults()==p::Result::Ok,"defaults");
    for(size_t i=0;i<active.count;++i){
        const auto& q=b[i];const auto& old=a[i];
        check(q.name.text()==old.name.text()&&q.settings.id==old.settings.id&&
            q.settings.profile_generation==old.settings.profile_generation&&
            q.settings.range.start==old.settings.range.start&&q.settings.range.stop==old.settings.range.stop,"identity retained");
        check(q.lna==16&&q.vga==16&&!q.amp&&q.settle_ms==20&&!q.enabled&&!q.settings.audio&&
            q.settings.mode==p::c::Mode::Manual&&q.settings.max_age_us==1000000&&
            q.settings.avg_scale.low==-60&&q.settings.act_scale.low==-60&&
            q.rf.rate==0&&q.rf.dc==0&&q.rf.average==0,"default settings");
    }
    check(a[0].lna==saved.lna&&a[0].settings.mode==saved.settings.mode,"draft isolated");
    e.cancel();
    check(a[0].lna==saved.lna&&a[0].settings.mode==saved.settings.mode,"reset cancelled");
    check(e.begin(active,b,10,lo,hi)==p::Result::Ok&&e.defaults()==p::Result::Ok,"reset again");
    check(e.commit(active,false)==p::Result::Running,"reset stopped only");
    check(e.commit(active,true)==p::Result::Ok&&active.count==7&&active.name.text()=="NEW"&&
          a[0].lna==16&&!a[0].enabled&&a[0].settings.id==saved.settings.id,"reset commit");
    // Unified CONFIG edits the one isolated draft across pages.
    check(e.begin(active,b,10,lo,hi)==p::Result::Ok,"config begin");
    const auto old_range=a[0].settings.range;
    b[0].settings.range.start=b[0].settings.range.stop;
    b[0].lna=32;b[0].settings.audio=true;
    check(e.commit(active,true)==p::Result::Invalid&&a[0].lna==16&&a[0].settings.range.start==old_range.start,"invalid intermediate range");
    b[0].settings.range.start=old_range.start;
    check(e.commit(active,true)==p::Result::Ok&&a[0].lna==32&&a[0].settings.audio,"cross page commit");
    p::Entry empty_entries[2]{},empty_draft[2]{};
    p::Profile empty{};empty.name.assign("P2");empty.generation=5;empty.revision=1;empty.entries=empty_entries;empty.capacity=2;
    check(e.begin(empty,empty_draft,2,lo,hi)==p::Result::Ok&&e.rename("EMPTY BANK")==p::Result::Ok,"empty config rename");
    check(e.append(entry(1))==p::Result::Ok&&e.remove(0)==p::Result::Ok&&e.append(entry(2))==p::Result::Ok,"empty config add remove");
    check(e.commit(empty,true)==p::Result::Ok&&empty.count==1&&empty.name.text()=="EMPTY BANK","empty config commit");
    active.revision=UINT64_MAX;
    check(e.begin(active,b,10,lo,hi)==p::Result::Ok&&e.commit(active,true)==p::Result::Exhausted,"revision exhaustion");
    e.cancel();
    std::cout<<"NEPTUN_A08_PROFILE_EDITOR_HOST_PASS checks="<<checks<<" ENTRY="<<sizeof(p::Entry)<<" EDITOR="<<sizeof(p::Editor)<<" NO_STORAGE_OR_HARDWARE\n";
}

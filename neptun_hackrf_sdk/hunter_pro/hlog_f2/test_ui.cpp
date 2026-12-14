// Exercise exact application source using a small HOST-only SDK event adapter.
#define main browser_test_entry
#include "test_browser.cpp"
#undef main
#include "main.cpp"
int main(int argc,char** argv){assert(argc==2);std::ifstream in(argv[1],std::ios::binary);data.assign(std::istreambuf_iterator<char>(in),{});assert(!data.empty());
    entries={{"HUNTER_one.nhj"},{"HUNTER_two.nhj"},{"HUNTER_three.nhj"}};
    ui::NavigationView nav;Page page(nav);page.begin();
    auto paint=[&](){ui::Painter p;unsigned old=reads;page.paint(p);assert(reads==old);return p;};
    auto press=[&](ui::KeyEvent k){assert(page.on_key(k));};
    auto scroll=[&](int n){assert(page.on_encoder(n));};
    using K=ui::KeyEvent;
    auto p=paint();assert(p.has("NHJ LOGS")&&p.has("one")&&p.has("two")&&p.has("three")&&p.has("START")&&p.has("~END")&&p.has("RECORDS"));
    scroll(1);p=paint();bool selected=false;for(auto& t:p.drawn)if(t.s=="two")selected=t.bg==ui::Color::dark_blue().v;assert(selected);
    press(K::Down);press(K::Select);p=paint();assert(p.has("INITIAL SCAN")&&p.has("LNA")&&p.has("BACKGROUND")&&p.has("MERGE kHz"));
    press(K::Down);press(K::Select);p=paint();assert(p.has("SETTINGS / EPOCH")&&p.has("FIFO")&&p.has("STORE")&&p.has("DURATION ms"));
    press(K::Down);press(K::Down);press(K::Select);p=paint();assert(p.has("REC")&&p.has("dBFS")&&p.has("BG")&&!p.has("HEADER")&&!p.has("LIVE SETTINGS"));
    scroll(4);p=paint();assert(p.has("REC"));press(K::Down);scroll(1);p=paint();assert(p.has("t(ms)")&&p.has("EPOCH"));
    press(K::Down);press(K::Select);p=paint();assert(p.has("NHJ LOGS"));selected=false;for(auto& t:p.drawn)if(t.s=="two")selected=t.bg==ui::Color::dark_blue().v;assert(selected);
    // Confirm central key opens native keyboard adapter; edit selected file only.
    press(K::Down);press(K::Down);press(K::Select);assert(nav.editing&&*nav.editing=="two"&&nav.done);*nav.editing="renamed";nav.done(*nav.editing);assert(renames==1&&lookup("HUNTER_renamed.nhj")!=entries.end());p=paint();assert(p.has("renamed"));
    press(K::Down);press(K::Down);press(K::Down);press(K::Select);p=paint();assert(p.has("DELETE SELECTED NHJ?")&&p.has("HUNTER_renamed.nhj")&&!deletes);press(K::Select);assert(!deletes);p=paint();assert(p.has("NHJ LOGS"));
    press(K::Down);press(K::Down);press(K::Down);press(K::Select);
    using T=ui::TouchEvent::Type;assert(page.on_touch({{180,260},T::Start}));assert(!deletes);assert(page.on_touch({{180,240},T::Move}));assert(page.on_touch({{180,240},T::End}));assert(!deletes);
    assert(page.on_touch({{180,260},T::Start}));assert(!deletes);assert(page.on_touch({{180,260},T::End}));assert(deletes==1&&lookup("HUNTER_renamed.nhj")==entries.end());p=paint();assert(p.has("NHJ LOGS"));
    std::cout<<"F2 UI HOST PASS: file list/encoder/selection, INFO, observation/detail, return selection, keyboard rename, cancel and confirm delete, no disk I/O in paint, 240x280 geometry\n";
}

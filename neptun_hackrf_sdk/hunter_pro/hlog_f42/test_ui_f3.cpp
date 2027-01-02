// Exact F2 FatFs mock and NHJ reader are reused, not replaced by the synthetic adapter.
#include <cstdio>
#define main browser_test_entry
#include "test_browser.cpp"
#undef main
#include "main.cpp"
int main(int argc,char** argv){
    assert(argc==2);std::ifstream in(argv[1],std::ios::binary);data.assign(std::istreambuf_iterator<char>(in),{});assert(!data.empty());
    unsigned observations=0;for(unsigned i=0;i<data.size()/48;++i)if(uint8_t(data[i*48])==2)++observations;assert(observations>11);
    for(unsigned i=0;i<45;++i){char stem[24];std::snprintf(stem,sizeof stem,"HUNTER_%02u.nhj",i);entries.push_back({stem});}
    std::reverse(entries.begin(),entries.end()); // FAT order intentionally not display order
    ui::NavigationView nav;Page page(nav);page.begin();
    auto paint=[&](){ui::Painter p;unsigned old=reads,old_dirs=dirs;page.paint(p);assert(reads==old&&dirs==old_dirs);return p;};
    auto tap=[&](int x,int y){using T=ui::TouchEvent::Type;assert(page.on_touch({{ui::Coord(x),ui::Coord(y)},T::Start}));assert(page.on_touch({{ui::Coord(x),ui::Coord(y)},T::End}));};
    auto key=[&](ui::KeyEvent k){assert(page.on_key(k));};
    auto p=paint();assert(p.has("ARCHIVE")&&p.has("1/45")&&p.has("PREVIEW - UNVERIFIED"));
    bool selected=false;for(const auto& t:p.drawn)if(t.s=="00")selected=t.bg==pal::selection&&t.fg==pal::primary;assert(selected);
    assert(page.on_encoder(9));p=paint();assert(p.has("10/45"));assert(page.on_encoder(-9));p=paint();assert(p.has("1/45"));
    tap(90,260);p=paint();assert(p.has("OLD")&&p.has("1/45"));tap(90,260);p=paint();assert(p.has("NEW"));
    tap(30,260);p=paint();assert(p.has("SCAN INFO")&&p.has("FREQUENCY")&&p.has("RF SETTINGS")&&p.has("MRG kHz"));
    tap(90,260);p=paint();assert(p.has("REC NAV")&&p.has("BW kHz")&&p.has("BG"));
    const std::string last=std::to_string(observations)+"/"+std::to_string(observations);
    tap(40,8);tap(120,224);p=paint();assert(p.has(("1/"+std::to_string(observations)).c_str()));tap(40,8);tap(210,260);p=paint();assert(p.has(last.c_str()));
    tap(150,260);p=paint();assert(p.has("~TIME"));tap(90,260);p=paint();assert(p.has("SCAN INFO"));key(ui::KeyEvent::Back);p=paint();assert(p.has(last.c_str())&&p.has("~TIME"));
    tap(40,8);tap(30,260);p=paint();assert(p.has(("1/"+std::to_string(observations)).c_str()));
    key(ui::KeyEvent::Back);p=paint();assert(p.has("ARCHIVE")&&p.has("1/45"));
    tap(150,260);p=paint();assert(p.has("FILE TOOLS"));tap(90,260);assert(nav.editing&&nav.done&&*nav.editing=="00");*nav.editing="renamed";nav.done(*nav.editing);assert(renames==1&&lookup("HUNTER_renamed.nhj")!=entries.end());p=paint();assert(p.has("renamed"));
    tap(150,260);tap(150,260);p=paint();assert(p.has("DELETE SELECTED")&&p.has("HUNTER_renamed.nhj")&&p.has("CANCEL IS DEFAULT"));key(ui::KeyEvent::Select);assert(!deletes);
    tap(150,260);using T=ui::TouchEvent::Type;assert(page.on_touch({{180,260},T::Start}));assert(page.on_touch({{180,240},T::Move}));assert(page.on_touch({{180,240},T::End}));assert(!deletes);
    tap(180,260);assert(deletes==1&&lookup("HUNTER_renamed.nhj")==entries.end());p=paint();assert(p.has("ARCHIVE")&&p.has("/44"));
    tap(30,260);tap(150,260);p=paint();assert(p.has("SETTINGS HISTORY")&&p.has("FIFO")&&p.has("STORE")&&p.has("EPOCH ONLY / NO RTC"));
    std::cout<<"F3 exact F2 NHJ/FatFs UI regression PASS: sort, page, first/last, time, state, INFO, history, rename/delete, no I/O in paint\n";
}

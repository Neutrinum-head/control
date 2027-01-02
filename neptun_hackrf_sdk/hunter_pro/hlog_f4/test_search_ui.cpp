#define main browser_test_entry
#include "test_browser.cpp"
#undef main
#include "main.cpp"
int main(int argc,char** argv){
    assert(argc==2);std::ifstream in(argv[1],std::ios::binary);data.assign(std::istreambuf_iterator<char>(in),{});assert(!data.empty());
    for(unsigned i=0;i<45;++i){char stem[24];std::snprintf(stem,sizeof stem,"HUNTER_%02u.nhj",i);entries.push_back({stem});}
    ui::NavigationView nav;Page page(nav);page.begin();
    auto paint=[&](){ui::Painter p;const unsigned old=reads,old_dirs=dirs;page.paint(p);assert(old==reads&&old_dirs==dirs);return p;};
    auto tap=[&](int x,int y){using T=ui::TouchEvent::Type;assert(page.on_touch({{ui::Coord(x),ui::Coord(y)},T::Start}));assert(page.on_touch({{ui::Coord(x),ui::Coord(y)},T::End}));};
    auto back=[&](){assert(page.on_key(ui::KeyEvent::Back));};
    auto finish=[&](){for(unsigned i=0;i<1000;++i){page.search_tick();auto p=paint();if(p.has("FOUND FILES")||p.has("FOUND RECORDS"))return p;}assert(false);return paint();};
    tap(88,8);assert(paint().has("ARCHIVE SEARCH"));tap(120,40);assert(nav.editing&&nav.done);*nav.editing="10.100,10.200";nav.done(*nav.editing);
    tap(150,260);assert(paint().has("SEARCHING"));auto p=finish();assert(p.has("FOUND FILES")&&p.has("1/45"));
    assert(page.on_encoder(9));assert(paint().has("SEARCHING"));p=finish();assert(p.has("10/45"));assert(page.on_encoder(-1));p=finish();assert(p.has("9/45"));
    tap(90,260);p=paint();assert(p.has("FOUND RECORDS")&&p.has("1/90"));tap(150,260);p=paint();assert(p.has("REC NAV")&&p.has("2/129"));back();assert(paint().has("FOUND RECORDS"));back();assert(paint().has("ARCHIVE SEARCH"));back();assert(paint().has("ARCHIVE"));
    tap(88,8);tap(150,260);tap(60,260);assert(paint().has("PARTIAL / STOPPED"));back();back();assert(paint().has("ARCHIVE"));
    tap(30,260);tap(90,260);assert(page.on_encoder(4));assert(paint().has("5/129"));tap(88,8);assert(paint().has("THIS FILE"));tap(90,260);tap(150,260);p=finish();assert(p.has("1/1"));tap(90,260);assert(paint().has("1/129"));tap(150,260);assert(paint().has("1/129"));back();back();back();assert(paint().has("5/129"));
    assert(!renames&&!deletes);std::cout<<"F4 UI SEARCH PASS: archive/current file, filter, pages, STOP, exact original record, restoration; paint read-only\n";
}

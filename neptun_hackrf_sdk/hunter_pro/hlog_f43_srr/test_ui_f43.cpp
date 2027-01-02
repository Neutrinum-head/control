// Exact NHJ v3 parser / FatFs mock and F4 UI, including changed pixel-band contract.
#define main browser_test_entry
#include "test_browser.cpp"
#undef main
#include "main.cpp"
int main(int argc,char** argv){
    assert(argc==2);std::ifstream in(argv[1],std::ios::binary);data.assign(std::istreambuf_iterator<char>(in),{});assert(!data.empty());
    for(unsigned i=0;i<45;++i){char stem[24];std::snprintf(stem,sizeof stem,"HUNTER_%02u.nhj",i);entries.push_back({stem});}
    ui::NavigationView nav;Page page(nav);page.begin();
#ifdef HLOG_SRR_RASTER
    ui::Painter previous;
#endif
    auto paint=[&](bool full=false){if(full)page.invalidate();ui::Painter p;
#ifdef HLOG_SRR_RASTER
        p.raster=previous.raster;
#endif
        const unsigned old=reads,old_dirs=dirs;page.paint(p);assert(old==reads&&old_dirs==dirs);
#ifdef HLOG_SRR_RASTER
        ui::Painter fresh;page.invalidate();page.paint(fresh);assert(p.raster==fresh.raster);assert(old==reads&&old_dirs==dirs);previous.raster=p.raster;
#endif
        return p;};
    auto tap=[&](int x,int y){using T=ui::TouchEvent::Type;assert(page.on_touch({{ui::Coord(x),ui::Coord(y)},T::Start}));assert(page.on_touch({{ui::Coord(x),ui::Coord(y)},T::End}));};
    auto back=[&](){assert(page.on_key(ui::KeyEvent::Back));};
    auto finish=[&](){for(unsigned i=0;i<1000;++i){page.search_tick();auto p=paint(true);if(p.has("FOUND FILES")||p.has("FOUND RECORDS"))return p;}assert(false);return paint(true);};
    auto p=paint();assert(p.has("ARCHIVE")&&p.has("FIND")&&!p.has("EXIT"));assert(!paint().fills);
    assert(page.on_encoder(1));p=paint();assert(p.has("2/45")&&p.fills>0&&p.area<240u*280u);assert(!paint().fills);
    assert(page.on_encoder(-1));p=paint();assert(p.has("1/45"));
    assert(!page.on_key(ui::KeyEvent::Up));assert(page.on_key(ui::KeyEvent::Down));assert(page.on_key(ui::KeyEvent::Up));assert(!page.on_key(ui::KeyEvent::Up));
    tap(210,260);assert(paint(true).has("ARCHIVE SEARCH"));
    auto edit=[&](int x,int y,const char* value){tap(x,y);assert(nav.editing&&nav.done);*nav.editing=value;nav.done(*nav.editing);};
    assert(!page.on_key(ui::KeyEvent::Up));
    edit(120,56,"10,100");assert(nav.keyboard_mode==1&&paint(true).has("10.100"));
    edit(200,56,"10.200");assert(paint(true).has("10.200"));
    edit(200,56,"9");p=paint(true);assert(p.has("MIN > MAX")&&p.has("10.200"));
    edit(200,56,"10.200");assert(!paint(true).has("MIN > MAX"));tap(225,56);assert(paint(true).has("[X]"));tap(225,56);assert(!paint(true).has("[X]"));
    edit(120,72,"bad");assert(paint(true).has("INVALID NUMBER"));edit(120,72,"");
    edit(120,152,"20260230");assert(paint(true).has("INVALID DATE / TIME"));edit(120,152,"");
    edit(120,184,"HUNTER");assert(nav.keyboard_mode==0&&paint(true).has("HUNTER"));edit(120,184,"");
    tap(120,56);*nav.editing="999";assert(paint(true).has("10.100")); // no OK: committed value unchanged
    tap(120,56);assert(*nav.editing=="10.100");nav.done(*nav.editing);
    tap(200,260);assert(paint(true).has("SEARCHING"));p=finish();assert(p.has("FOUND FILES")&&p.has("1/45"));
    assert(page.on_encoder(9));assert(paint(true).has("SEARCHING"));p=finish();assert(p.has("10/45"));assert(page.on_encoder(-1));p=finish();assert(p.has("9/45"));
    tap(90,260);p=paint(true);assert(p.has("FOUND RECORDS")&&p.has("1/90"));tap(150,260);p=paint(true);assert(p.has("REC NAV")&&p.has("2/129")&&p.has("~TIME")&&p.has("Background:")&&p.has("Delta:")&&!p.has("FLAGS")&&!p.has("FRAME"));
    for(const auto& t:p.drawn){if(t.s=="MHz")assert(t.p.x()==96);if(t.s=="dBFS")assert(t.p.x()==152);}
    for(unsigned i=0;i<8;++i){page.search_tick();}
    p=paint(true);assert(p.has("Occurrences:")&&!p.has("Analyzing"));
    const auto before=reads;tap(120,230);p=paint();assert(p.has("Max level")&&p.has("Max delta")&&p.area<240u*280u&&reads==before);tap(120,230);p=paint();assert(p.has("First:")&&p.has("Last:"));tap(120,230);assert(paint().has("Time span:"));tap(120,230);assert(paint().has("Ignored at start:"));
    assert(page.on_encoder(1));p=paint();assert(p.has("3/129")&&p.has("Ignored at start:"));assert(!paint().fills);
    assert(page.on_encoder(12));p=paint();assert(p.has("15/129"));assert(page.on_encoder(-12));p=paint();assert(p.has("3/129"));
    back();assert(paint(true).has("FOUND RECORDS"));back();assert(paint(true).has("ARCHIVE SEARCH"));back();assert(paint(true).has("ARCHIVE"));
    tap(210,260);tap(200,260);tap(60,260);assert(paint(true).has("PARTIAL / STOPPED"));back();back();assert(paint(true).has("ARCHIVE"));
    tap(30,260);tap(90,260);assert(page.on_encoder(4));assert(paint(true).has("5/129"));tap(210,260);assert(paint(true).has("THIS FILE"));tap(120,260);tap(200,260);p=finish();assert(p.has("1/1"));tap(90,260);assert(paint(true).has("1/129"));tap(150,260);assert(paint(true).has("1/129"));back();back();back();assert(paint(true).has("5/129"));
    tap(150,260);assert(paint(true).has("t(s)"));tap(150,260);assert(paint(true).has("~TIME"));
    back();back();tap(210,260);tap(120,260);tap(120,208);assert(paint(true).has("TOP 10 STRONGEST"));tap(200,260);for(unsigned i=0;i<20000;++i){page.search_tick();if(paint(true).has("DONE / VERIFIED FILES"))break;}assert(paint(true).has("TOP 10 STRONGEST")&&paint(true).has("DONE / VERIFIED FILES"));tap(90,260);assert(paint(true).has("TOP 10 MOST ACTIVE"));tap(90,260);assert(paint(true).has("TOP 10 MOST SESSIONS"));tap(150,260);p=finish();assert(p.has("FOUND RECORDS"));
    assert(!renames&&!deletes);std::cout<<"F4.3 UI PASS: partial/no-op redraw, bottom FIND, aligned headings, absolute TIME, analytics cycle, all search modes and restoration; no writes\n";
}

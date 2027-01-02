#include "neptun_ui_common.hpp"
#include "hlog_catalog.hpp"
#include "hlog_navigation.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <random>
#include <string>
#include <vector>
#ifdef HP03_M0_NAMESPACE_TEST
namespace neptun=ui::external_app::neptun_ui_lab::neptun;
#endif
using namespace neptun::ui_common;
using namespace neptun::hlog;
struct Entry {CatalogKey key;uint32_t payload;};
static unsigned checks=0;
#define CHECK(expr) do{++checks;assert(expr);}while(0)
static double lum(uint16_t v){
    auto linear=[](double c){return c<=0.04045?c/12.92:std::pow((c+0.055)/1.055,2.4);};
    // Match SDK r()/g()/b() quantization rather than assume full-bit expansion.
    return .2126*linear(((v>>8)&248)/255.0)+.7152*linear(((v>>3)&252)/255.0)+.0722*linear(((v<<3)&248)/255.0);
}
static double contrast(Ink ink){auto a=lum(ink.fg),b=lum(ink.bg);return (std::max(a,b)+.05)/(std::min(a,b)+.05);}
static Entry entry(unsigned i){Entry e{};std::snprintf(e.key.name,sizeof e.key.name,"HUNTER_%05u.nhj",i);e.key.rtc=(i%13!=0);e.key.date=20261201+i%15;e.key.time=100000+i%24;e.payload=i;return e;}
static void catalog_tests(){
    std::mt19937 rng(1956);
    for(unsigned n:{0u,1u,8u,9u,10u,45u,129u,1000u}){
        std::vector<Entry> src;for(unsigned i=0;i<n;++i)src.push_back(entry(i));
        if(n>10){std::strcpy(src[7].key.name,"HUNTER_renamed.nhj");} // timestamp stays intact
        std::shuffle(src.begin(),src.end(),rng);
        for(Sort sort:{Sort::newest,Sort::oldest}){
            auto expected=src;std::sort(expected.begin(),expected.end(),[&](const auto&a,const auto&b){return compare(a.key,b.key,sort)<0;});
            CatalogPage<Entry,9> page;
            auto scan=[&](Side side,const CatalogKey* anchor){page.begin(sort,side,anchor);for(const auto&e:src)CHECK(page.feed(e));CHECK(page.finish(true));CHECK(page.total()==n);};
            auto verify=[&](unsigned first,unsigned count){CHECK(page.first()==first);CHECK(page.count()==count);for(unsigned j=0;j<count;++j){CHECK(page.row(j).payload==expected[first+j].payload);}};
            scan(Side::all,nullptr);verify(0,std::min(9u,n));
            for(unsigned first=9;first<n;first+=9){CatalogKey anchor=page.row(page.count()-1).key;scan(Side::after,&anchor);verify(first,std::min(9u,n-first));}
            if(n){unsigned first=((n-1)/9)*9;while(first){CatalogKey anchor=page.row(0).key;scan(Side::before,&anchor);first-=9;verify(first,9);}}
            if(n){unsigned pos=n/2;CatalogKey anchor=expected[pos].key;scan(Side::at_or_after,&anchor);verify(pos,std::min(9u,n-pos));}
            CatalogKey missing{};std::strcpy(missing.name,"HUNTER_missing.nhj");page.begin(sort,Side::after,&missing);for(const auto&e:src)CHECK(page.feed(e));CHECK(!page.finish(true));CHECK(!page.count());
            page.begin(sort,Side::all);CHECK(!page.finish(false));CHECK(!page.total());
        }
    }
}
int main(){
    double min=100.0;for(auto fg:{dark::primary,dark::muted,dark::accent,dark::time,dark::success,dark::warning,dark::danger}){
        const auto c=contrast(row(false,fg));min=std::min(min,c);CHECK(c>=4.5);
        CHECK(row(true,fg).fg==dark::primary);CHECK(contrast(row(true,fg))>=4.5);
    }
    for(bool focused:{false,true})for(bool destructive:{false,true}){double c=contrast(button(focused,destructive));min=std::min(min,c);CHECK(c>=4.5);}
    CHECK(button(true,true).bg!=button(false,true).bg);CHECK(button(true).bg!=button(false).bg);
    std::cout<<"RGB565 minimum normal text/button contrast="<<min<<":1\n";
    char d[15];duration(d,0);CHECK(std::string(d)=="00:00:00.000");duration(d,4945071);CHECK(std::string(d)=="01:22:25.071");duration(d,UINT32_MAX);CHECK(std::string(d)=="1193:02:47.295");duration(d,UINT32_MAX,false);CHECK(std::string(d)=="1193:02:47");
    char c[22];counter(c,1,45);CHECK(std::string(c)=="1/45");counter(c,UINT32_MAX,UINT32_MAX);CHECK(std::string(c)=="4294967295/4294967295");
    for(uint32_t total:{0u,1u,9u,10u,45u,1369u,UINT32_MAX})for(unsigned track:{0u,1u,3u,144u,240u})for(uint32_t visible:{0u,1u,9u,11u,UINT32_MAX}){
        auto a=scroll_thumb(0,visible,total,track),b=scroll_thumb(UINT32_MAX,visible,total,track);CHECK(a.offset+a.length<=track);CHECK(b.offset+b.length<=track);if(total&&visible&&track){CHECK(a.offset==0);CHECK(b.offset+b.length==track);}}
    for(unsigned m=0;m<unsigned(Screen::count);++m){const auto s=Screen(m);const unsigned a=m==7?20:m==2?3:(m==0||m==3||m==9?1:0);CHECK(control_start(s)==a);for(bool hit:{false,true}){const unsigned b=m==5?1:m==8?0:m==6?4:m==0?4:m==2&&!hit?6:a+2;CHECK(control_max(s,hit)==b);}}
    for(unsigned n=0;n<15;++n){CHECK(filter_row(n)==n/3);CHECK(filter_col(n)==n%3);if(n%3!=2)CHECK(filter_bound(n)==1+2*(n/3)+n%3);}
    Navigation nav;CHECK(nav.current()==Screen::files);CHECK(!nav.back());CHECK(nav.enter(Screen::info));CHECK(nav.enter(Screen::records));CHECK(nav.enter(Screen::record_nav));CHECK(nav.back()&&nav.current()==Screen::records);CHECK(nav.enter(Screen::info));CHECK(nav.depth()==3);CHECK(nav.enter(Screen::history));CHECK(nav.back()&&nav.current()==Screen::info);CHECK(nav.back()&&nav.current()==Screen::records);CHECK(nav.back()&&nav.current()==Screen::files);CHECK(nav.enter(Screen::tools));CHECK(nav.enter(Screen::confirm));CHECK(nav.back()&&nav.current()==Screen::tools);nav.reset();CHECK(nav.current()==Screen::files);CHECK(!nav.enter(Screen::count));
    catalog_tests();std::cout<<"HLOG F3 COMMON HOST PASS: "<<checks<<" checks; catalog page="<<sizeof(CatalogPage<Entry,9>)<<" B (host sample row), navigation="<<sizeof(Navigation)<<" B\n";
}

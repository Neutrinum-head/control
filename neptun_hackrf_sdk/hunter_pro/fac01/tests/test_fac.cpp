// SPDX-License-Identifier: GPL-2.0-or-later
#define HP03_M0_NAMESPACE_TEST
#include "storage.hpp"
#include "hlog_browser.hpp"
#include "hlog_search_core.hpp"
#include <cassert>
#include <cstring>
using namespace ui::external_app::neptun_ui_lab;
namespace hp=ui::external_app::neptun_ui_lab::hunter_pro;
namespace sr=ui::external_app::neptun_ui_lab::neptun::search;
struct Source {
    std::string raw;
    unsigned frames()const{return unsigned(raw.size()/48);}
    bool read_at(unsigned n,hm::ArchiveFrame& f){
        if(n>=frames())return false;
        std::memcpy(f.bytes,raw.data()+48*n,48);return true;
    }
};
static Source generate(bool early){
    files.clear();
    files[u"/NEPTUN/HUNTER/PICKS/GHUNTER_20261211_000000_00.nhj"]="existing trash";
    hm::SharedArchiveStorage st;hp::p03::Settings s;hm::IgnoreList list;hm::ManualFilters mf;hm::ArchivePrefix prefix;
    assert(st.begin_session(s,prefix,list,0,mf,neptun_notification::Mode::off,4));
    if(!early){
        assert(st.stage_origin({20270101,10000},{20270101,10000}));
        fac::Edit edit;
        hp::p02::Observation e{};e.khz=97000;e.db10=-200;e.bg10=-900;e.bin=2047;
        assert(edit.request(e.khz,500,false)&&!edit.request(87000,0,false));
        for(unsigned i=0;i<4;++i){
            e.frame=i+1;e.session_ms=10*i;
            e.reserved=fac::classify(list,e.khz,i!=3);
            assert(st.stage(e,500));
            if(!i){assert(edit.apply(list));assert(edit.request(e.khz,500,true));}
            if(i==1)assert(edit.apply(list));
        }
    }
    assert(st.finish_quiescent(100,early?0:3,0,0,early?16:0));
    assert(files.count(u"/NEPTUN/HUNTER/LOG/HUNTER_20261211_000000_01.nhj"));
    files.erase(u"/NEPTUN/HUNTER/PICKS/GHUNTER_20261211_000000_00.nhj");
    assert(files.size()==3);return {files.begin()->second};
}
using FSIZE_t=uint32_t;
struct FILINFO {TCHAR fname[256]{};uint8_t fattrib=0;};
struct DIR {unsigned i=0;std::u16string path;};
constexpr BYTE FA_OPEN_ALWAYS=16,AM_DIR=16;
static FRESULT f_opendir(DIR* d,const TCHAR* name){d->path=std::u16string(name)+u"/";d->i=0;return FR_OK;}
static FRESULT f_readdir(DIR* d,FILINFO* info){
    unsigned i=0;info->fname[0]=0;
    const auto& dir=d->path;
    for(const auto& item:files){
        if(item.first.find(dir)!=0||i++!=d->i)continue;
        auto leaf=item.first.substr(dir.size());++d->i;
        std::copy(leaf.begin(),leaf.end(),info->fname);
        info->fname[leaf.size()]=0;break;
    }
    return FR_OK;
}
static FRESULT f_closedir(DIR*){return FR_OK;}
static inline FRESULT f_unlink(const TCHAR* path){
    const std::u16string p(path);
    assert(!p.find(u"/NEPTUN/HUNTER/TRASH/")||!p.find(u"/NEPTUN/HUNTER/PICKS/"));
    return files.erase(p)==1?FR_OK:FR_DISK_ERR;
}
static FRESULT open_mock(FIL* f,const TCHAR* name,BYTE mode){
    if(mode&FA_OPEN_ALWAYS)files.try_emplace(name);
    return f_open(f,name,mode);
}
#define f_open open_mock
#include "hlog_search.hpp"
#undef f_open
static void integrated_search(const Source& src){
    files.clear();
    const auto a=u"/NEPTUN/HUNTER/LOG/HUNTER_A.nhj";
    const auto b=u"/NEPTUN/HUNTER/LOG/HUNTER_B.nhj";
    files[a]=files[b]=src.raw;
    files[u"/NEPTUN/HUNTER/PICKS/0SCOPE"]="";
    uint32_t tag[3]={src.frames(),fac::fingerprint(fac::seed,reinterpret_cast<const uint8_t*>(src.raw.data()),src.raw.size()),0};
    tag[2]=hm::ArchiveEntry::crc(reinterpret_cast<const uint8_t*>(tag),8);
    files[u"/NEPTUN/HUNTER/PICKS/0HUNTER_A.nhj"]=files[u"/NEPTUN/HUNTER/PICKS/0HUNTER_B.nhj"]=std::string(reinterpret_cast<const char*>(tag),12);
    HlogSource card;
    fac::Entry check{};
    assert(card.tag("hunter_a.NHJ",check)&&check.flags==0);
    files[u"/NEPTUN/HUNTER/PICKS/1HUNTER_A.nhj"]=files.at(u"/NEPTUN/HUNTER/PICKS/0HUNTER_A.nhj");
    assert(!card.tag("HUNTER_A.nhj",check));
    files.erase(u"/NEPTUN/HUNTER/PICKS/1HUNTER_A.nhj");
    ArchiveSearch search;sr::Query q;
    assert(card.picks.begin(card)&&card.picks.toggle(card,"HUNTER_A.nhj"));
    for(bool live:{true,false})for(auto scope:{fac::Op::all,fac::Op::exclude,fac::Op::only}){
        q.scope=!live?sr::Scope::saved:scope==fac::Op::all?sr::Scope::all:scope==fac::Op::only?sr::Scope::only:sr::Scope::except;
        assert(card.picks.apply(card,scope));
        const unsigned n=scope==fac::Op::all?2:1;
        for(auto filter:{fac::Filter::all,fac::Filter::exclude,fac::Filter::only}){
            q.ignore=filter;
            for(bool rank:{false,true}){
                assert(search.begin(card,q,"",0,0,rank));
                for(unsigned j=0;search.running()&&j<100;++j)search.step(card,2);
                const auto hits=n*(filter==fac::Filter::all?4u:filter==fac::Filter::only?1u:2u);
                assert(search.state()==ArchiveSearch::State::done&&search.valid()==n);
                assert(search.quality().fifo==3*n&&search.quality().unknown==n);
                if(rank){
                    for(unsigned j=0;j<4;++j){
                        const auto& row=search.ranks().row(j,0);
                        assert(row.khz==97000&&row.hits==hits&&row.sessions==n);
                    }
                }else{
                    assert(search.pages().records()==hits&&search.pages().files()==n);
                    if(scope!=fac::Op::all)assert(!std::strcmp(search.pages().record(0).name,
                         scope==fac::Op::only?"HUNTER_A.nhj":"HUNTER_B.nhj"));
                }
            }
        }
    }
    // Detail navigation must retain all qualifiers, even after cache refill.
    q={};q.elapsed={10,20,true};
    assert(card.picks.apply(card,fac::Op::all));
    for(auto mode:{fac::Filter::all,fac::Filter::exclude,fac::Filter::only}){
        q.ignore=mode;
        assert(search.begin(card,q,""));
        while(search.running())search.step(card,1);
        assert(search.quality().unknown==0);
        const unsigned count=mode==fac::Filter::all?2:1;
        assert(search.pages().records()==count*2);
        const auto& hit=search.pages().record(count-1);
        assert(card.open(hit.name));
        hm::HlogCursor<HlogSource> detail;
        hm::AnalysisCache stats;
        assert(detail.open(card,hit.ordinal,&stats,mode,&q));
        assert(detail.info().observations==count&&detail.row().physical==hit.physical);
        assert(stats.find(97000)->count==count);
        assert(detail.move(card,false)==(count==2));
        assert(!detail.move(card,false)&&detail.valid());
        assert(detail.jump_edge(card,true)&&detail.row().physical==hit.physical);
        assert(card.close());
    }
    q.elapsed={30,30,true};
    assert(search.begin(card,q,""));
    while(search.running())search.step(card);
    assert(search.pages().records()==0&&search.quality().unknown==2);
    q.elapsed={};
    unsigned n=0;uint64_t bytes=0;
    assert(card.picks.batch(card,1,true,n,bytes)&&n==1&&!files.count(a)&&files.count(b));
    assert(card.picks.batch(card,2,true,n,bytes)&&n==0);
    assert(card.picks.toggle(card,"HUNTER_A.nhj",false,true));
    assert(card.picks.batch(card,2,true,n,bytes)&&n==1&&files[a]==src.raw);
    assert(card.picks.apply(card,fac::Op::all));files[a].back()^=1;
    assert(search.begin(card,q,""));while(search.running())search.step(card);
    assert(search.bad()==1&&search.valid()==1&&search.pages().records()==1);
    puts("PASS FAT integration: 36 file/IGNORE/search/TOP combinations, late CRC, MOVE/RESTORE");
}
#define HLOG_SRR_RASTER
#include "main.cpp"
static void archive_actions(const Source& src){
    files.clear();
    files[u"/NEPTUN/HUNTER/PICKS/0SCOPE"]="";
    const auto hash=fac::fingerprint(fac::seed,reinterpret_cast<const uint8_t*>(src.raw.data()),src.raw.size());
    uint32_t tag[3]={src.frames(),hash,0};
    tag[2]=hm::ArchiveEntry::crc(reinterpret_cast<const uint8_t*>(tag),8);
    for(char16_t c='A';c<='L';++c){
        const auto name=std::u16string(u"HUNTER_")+c+u".nhj";
        files[u"/NEPTUN/HUNTER/LOG/"+name]=src.raw;
        files[u"/NEPTUN/HUNTER/PICKS/0"+name]=std::string(reinterpret_cast<const char*>(tag),12);
    }
    HlogSource card;
    auto& set=card.picks;assert(set.begin(card));
    ArchiveCatalog cat;cat.list=1;
    auto load=[&](unsigned size){
        assert(cat.load(card,catalog::Sort::newest)&&cat.page().total()==size);
    };
    load(0);
    ArchiveSearch srch;sr::Query q;q.scope=sr::Scope::only;
    auto hits=[&](unsigned files){
        for(bool top:{false,true}){
            assert(srch.begin(card,q,"",0,0,top));
            for(unsigned i=0;i<1000&&srch.running();++i)srch.step(card,1);
            assert(srch.state()==ArchiveSearch::State::done&&srch.valid()==files);
            if(!top)assert(srch.pages().files()==files);
            else for(unsigned m=0;m<4;++m){
                assert(srch.ranks().size(m)==unsigned(files!=0));
                if(files)assert(srch.ranks().row(m,0).sessions==files);
            }
        }
    };
    hits(0);assert(set.apply(card,fac::Op::only));
    assert(set.mark_all(card,false));hits(12);
    q.scope=sr::Scope::saved;hits(0);
    q.scope=sr::Scope::except;hits(0);
    assert(set.toggle(card,"HUNTER_C.nhj"));hits(1);
    q.scope=sr::Scope::all;hits(12);
    load(11);assert(cat.page().count()==9);
    auto key=cat.page().row(8).key;
    assert(cat.load(card,catalog::Sort::newest,catalog::Side::after,&key));
    assert(cat.page().count()==2&&cat.page().first()==9);
    assert(!card.rename_log("HUNTER_A.nhj","HUNTER_B.nhj"));
    assert(card.rename_log("HUNTER_A.nhj","HUNTER_Z.nhj"));
    load(11);
    unsigned n=0;uint64_t bytes=0;
    auto run=[&](unsigned op,unsigned count){
        assert(set.batch(card,op,false,n,bytes)&&n==count&&bytes==count*src.raw.size());
        assert(set.confirm(card,op,n,bytes)&&n==count);
    };
    run(1,11);load(0);cat.list=2;load(11);
    assert(set.toggle(card,"HUNTER_Z.nhj",false,true));run(2,1);load(10);
    assert(files.at(u"/NEPTUN/HUNTER/LOG/HUNTER_Z.nhj")==src.raw);
    assert(set.toggle(card,"HUNTER_B.nhj",false,true));
    assert(set.batch(card,3,false,n,bytes)&&n==1);
    assert(set.toggle(card,"HUNTER_D.nhj",false,true));
    assert(!set.confirm(card,3,n,bytes));load(10);
    assert(set.toggle(card,"HUNTER_D.nhj",false,true));
    auto& raw=files.at(u"/NEPTUN/HUNTER/TRASH/HUNTER_B.nhj");
    raw.back()^=1;
    assert(set.batch(card,3,false,n,bytes)&&!set.confirm(card,3,n,bytes));
    raw.back()^=1;run(3,1);load(9);
    assert(!files.count(u"/NEPTUN/HUNTER/TRASH/HUNTER_B.nhj"));
    assert(set.mark_all(card,false,true));run(2,9);load(0);
    cat.list=0;load(11);
    assert(files.at(u"/NEPTUN/HUNTER/LOG/HUNTER_C.nhj")==src.raw);
    puts("PASS scopes, saved/live separation, paging, rename, cancel on drift, stale identity, selective purge and restore");
}
static void cursor_passports(){
    const auto a=generate(true);
    (void)generate(false);
    files[u"/NEPTUN/HUNTER/LOG/HUNTER_Z.nhj"]=a.raw;
    const auto hash=fac::fingerprint(fac::seed,reinterpret_cast<const uint8_t*>(a.raw.data()),a.raw.size());
    uint32_t tag[3]={a.frames(),hash,0};
    tag[2]=hm::ArchiveEntry::crc(reinterpret_cast<const uint8_t*>(tag),8);
    files[u"/NEPTUN/HUNTER/PICKS/0HUNTER_Z.nhj"]=std::string(reinterpret_cast<const char*>(tag),12);
    ui::NavigationView nav;Page page(nav);page.begin();
    ui::Painter prev;
    auto check=[&](const char* screen,unsigned marks){
        ui::Painter partial,full;partial.raster=prev.raster;page.paint(partial);
        page.invalidate();page.paint(full);assert(full.raster==partial.raster);prev.raster=full.raster;
        bool heading=false;
        unsigned count=0;
        std::string result;
        for(const auto& part:full.drawn){
            if(part.s==screen)heading=true;
            if(part.s=="+")++count;
            if(part.p.y()==208&&part.p.x()==72)result=part.s;
        }
        assert(heading&&count==marks);
        return result;
    };
    auto tap=[&](int x,int y){
        using T=ui::TouchEvent::Type;
        for(auto kind:{T::Start,T::End})assert(page.on_touch({{ui::Coord(x),ui::Coord(y)},kind}));
    };
    auto select=[&](){assert(page.on_key(ui::KeyEvent::Select));};
    auto verify=[&](const char* screen,unsigned n){
        const auto first=check(screen,n);
        page.on_encoder(1);const auto second=check(screen,n);
        assert((first=="         4"&&second=="         0")||(first=="         0"&&second=="         4"));
        page.on_encoder(-1);assert(check(screen,n)==first);
    };
    select();verify("ARCHIVE",1);
    page.on_encoder(1);select();tap(145,258);verify("TOOLS",2);
    select();check("TOOLS",1);
    tap(205,258);tap(25,182);verify("TOOLS",2);
    tap(205,258);tap(25,148);tap(180,258);tap(145,258);
    verify("TRASH",0);select();verify("TRASH",1);
    tap(84,258);verify("TRASH",2);
    tap(205,258);select();verify("TRASH",2);
    tap(205,258);tap(180,258);check("TRASH",0);
    assert(files.size()==1);
    puts("PASS two independent cursor passports in ARCHIVE / TOOLS / TRASH, MARK PAGE, ALL, default CANCEL and confirmed DEL");
}
static void raster_check(){
    (void)generate(false);
    ui::NavigationView nav;Page page(nav);page.begin();
    ui::Painter prev;
    unsigned frames=0;
    auto check=[&](const char* expect){
        ++frames;ui::Painter current;current.raster=prev.raster;
        page.paint(current);ui::Painter fresh;
        page.invalidate();page.paint(fresh);
        if(fresh.raster!=current.raster){printf("redraw differs on frame %u\n",frames);exit(1);}
        prev.raster=current.raster;
        for(auto& part:fresh.drawn)if(part.s==expect)return;
        printf("missing %s frame %u: ",expect,frames);
        for(auto& part:fresh.drawn)printf("%s|",part.s.c_str());
        puts("");exit(2);
    };
    auto tap=[&](int x,int y){
        using T=ui::TouchEvent::Type;for(auto kind:{T::Start,T::End})
            assert(page.on_touch({{ui::Coord(x),ui::Coord(y)},kind}));
    };
    check("ARCHIVE");tap(205,258);check("IGNORE: ALL");
    tap(205,258);tap(145,258);
    for(unsigned j=0;j<4;++j)page.search_tick();
    check("PARTIAL / RF LOSS");
    tap(205,258);check("RESULT QUALITY");check("UNKNOWN SKIPPED");check("FIFO");
    tap(205,258);check("FILES");
    tap(84,258);check("RECORDS");check("Background:");
    tap(84,258);check("FILES");
    tap(20,258);check("IGNORE: EXCLUDE");
    tap(82,258);check("IGNORE: ALL");
    tap(205,258);check("IGNORE: EXCLUDE");tap(205,258);check("IGNORE: ONLY");
    tap(205,258);check("IGNORE: ALL");tap(15,258);check("ARCHIVE");
    auto select=[&](){assert(page.on_key(ui::KeyEvent::Select));};
    select();check("+");select();check("ARCHIVE");select();
    tap(83,258);check("+");
    tap(205,258);check("ALL FILES");
    tap(15,22);check("THIS FILE");tap(15,22);check("PERIOD");
    tap(15,22);check("MARKED ONLY");tap(15,22);check("EXCEPT MARKED");
    tap(15,22);check("ALL FILES");tap(30,258);check("+");
    tap(145,258);check("TOOLS");check("+");
    tap(205,258);check("MARK ARCHIVE PAGE");tap(44,118);check("TOOLS");
    tap(205,258);check("ONLY");tap(44,215);check("NO NHJ FILES");
    tap(205,258);tap(44,196);check("+");
    tap(205,258);tap(44,150);check("MOVE MARKED TO TRASH?");
    tap(30,258);check("MORE");tap(44,150);tap(182,258);check("NO NHJ FILES");
    tap(145,258);check("TRASH");select();check("+");
    tap(205,258);check("IRREVERSIBLE");select();check("TRASH");
    tap(145,258);check("RESTORE FILES?");tap(190,258);check("NO NHJ FILES");
    tap(30,258);check("TOOLS");tap(30,258);check("ARCHIVE");
    tap(205,258);check("SAVED ONLY");
    tap(14,22);check("ALL FILES");tap(34,212);check("TOP 10 PEAK");tap(145,258);
    for(unsigned j=0;j<4;++j)page.search_tick();
    check("TOP 10 PEAK");check("Files");tap(84,258);check("TOP 10 FRAMES");
    tap(20,258);tap(20,258);check("ARCHIVE");
    tap(30,258);check("SCAN INFO / NHJ v4");tap(84,258);check("REC NAV");
    for(int i=0;i<4;++i){assert(page.on_encoder(i==3?-1:1));check("REC NAV");}
    printf("PASS %u HLOG touch and raster frames\n",frames);
}

// Independent ordinal and closed-form oracle, including tied ranks.
static void large_rank_matrix(){
    for(unsigned n:{0u,1u,48u,49u,96u,97u,4800u}){
        rk::Ranker rank;
        rank.reset();
        do{
            for(unsigned file=0;file<2;++file){
                for(unsigned i=n;i;--i){
                    if(file&&i%2)continue;
                    rank.add(97000+i,1,-700+int(i%5));
                    if(!file&&!(i%3))rank.add(97000+i,1,-900);
                    if(!file&&!(i%7))rank.add(97000+i,2,-850);
                }
                assert(rank.commit());
            }
        }while(rank.finish_pass());
        assert(rank.distinct()==n&&rank.pass()==(n?(n+47)/48:1));
        for(unsigned mode=0;mode<4;++mode){
            auto score=[mode](unsigned i){
                const unsigned files=1+!(i%2);
                return mode==0?i%5:mode==1?files+!(i%7):mode==2?files:files+!(i%7)+!(i%3);
            };
            assert(rank.size(mode)==(n<10?n:10));
            for(unsigned pos=0;pos<rank.size(mode);++pos){
                const auto& r=rank.row(mode,pos);
                const unsigned k=r.khz-97000;
                assert(k>=1&&k<=n&&r.sessions==1u+!(k%2)&&r.hits==r.sessions+!(k%7));
                assert(r.observations==r.hits+!(k%3)&&r.peak==int(k%5)-700);
                unsigned before=0;
                for(unsigned i=1;i<=n;++i)
                    before+=score(i)>score(k)||(score(i)==score(k)&&i<k);
                assert(before==pos);
            }
        }
    }
    puts("PASS four TOP-10 rankings, 0/1/48/49/96/97/4800 keys");
}
int main(){
    large_rank_matrix();
    fac::Quality quality{1,2,3,4,5,6,7,8,9,10,11};
    for(unsigned i=0;i<11;++i)assert(quality.metric(i)==i+1);
    quality.fifo=UINT64_MAX;assert(quality.metric(5)==UINT64_MAX);

    for(unsigned n:{0u,1u,64u,65u,128u,129u}){
        files.clear();
        hm::SharedArchiveStorage st;hm::Settings s;hm::ManualFilters mf;hm::ArchivePrefix prefix;
        hm::IgnoreList ig;
        for(unsigned i=0;i<n&&i<128;++i)assert(ig.toggle(98000+8*i,3));
        if(n>128){assert(!ig.toggle(100000,1));ig.count=129;assert(!st.begin_session(s,prefix,ig,0,mf,neptun_notification::Mode::off,4));continue;}
        for(unsigned i=0;i<n;++i){
            const auto k=98000+8*i;
            assert(fac::classify(ig,k+3,true)==2&&fac::classify(ig,k-3,true)==2);
            assert(fac::classify(ig,k+4,true)==1&&fac::classify(ig,k,false)==0);
        }
        assert(st.begin_session(s,prefix,ig,0,mf,neptun_notification::Mode::off,4));
        assert(st.finish_quiescent(0,0,0,0,16));
        Source src{files.begin()->second};
        hm::HlogCursor<Source> cursor;HlogPreview preview;
        assert(src.frames()==4+(n+3)/4&&preview.read(src)&&cursor.open(src));
        for(auto& c:src.raw){
            c^=1;assert(!cursor.open(src)&&!preview.read(src));c^=1;
        }
        for(unsigned i=0;i<src.frames();++i){
            Source cut{src.raw.substr(0,48*i)};
            assert(!cursor.open(cut)&&!preview.read(cut));
        }
        src.raw+=src.raw.substr(0,48);assert(!cursor.open(src)&&!preview.read(src));
    }
    puts("PASS Q02 early STOP 0/1/64/65/128, reject 129, 4128 corruptions and frame truncations");
    auto stop=generate(true);hm::HlogCursor<Source> cursor;HlogPreview preview;
    assert(stop.frames()==4&&preview.read(stop)&&cursor.open(stop)&&!cursor.info().observations);
    stop.raw[110]^=1;assert(!preview.read(stop)&&!cursor.open(stop));
    auto src=generate(false);assert(cursor.open(src)&&cursor.info().observations==4);
    fac::Quality q;q.commit(cursor.info().footer,1);assert(q.affected==1&&q.fifo==3);
    unsigned hits[3]={};
    for(unsigned i=0;i<4;++i){
        const auto& f=cursor.row().frame;
        sr::Sample sample{};sample.ignored=f.word(7)>>16;
        assert(sample.ignored==(i==3?0:i==1?2:1));
        for(unsigned k=0;k<3;++k){sr::Query query;query.ignore=fac::Filter(k);hits[k]+=sr::matches(query,sample);}
        if(i!=3)assert(cursor.move(src,true));
    }
    assert(hits[0]==4&&hits[1]==2&&hits[2]==1);
    hm::AnalysisCache stats;
    assert(cursor.open(src,0,&stats,fac::Filter::exclude)&&cursor.info().observations==2);
    assert(cursor.row().physical==4&&cursor.move(src,true)&&cursor.row().physical==6);
    assert(cursor.move(src,false)&&cursor.row().physical==4);
    assert(cursor.open(src,0,&stats,fac::Filter::only)&&cursor.info().observations==1);
    assert(cursor.row().physical==5&&stats.find(97000)->count==1);
    hp::p02::Observation o{};o.khz=10000;o.bin=2047;hm::ArchiveFrame f{};
    for(unsigned v:{0u,1u,2u,3u,4u,65535u}){
        o.reserved=v;assert(f.make_observation(1,o,0)==(v<3));
    }
    fac::Order order;assert(order.add(51,30)&&!order.add(42,40)&&!order.add(52,21));
    hm::ArchiveFrame anchor{};
    const uint32_t reversed[9]={20270101,120000,20270101,115959};
    anchor.seal(hm::ArchiveFrame::origin,3,reversed);
    assert(!validated_origin_key(anchor));
    rk::Ranker ranks;ranks.reset();
    ranks.add(100,1,-501);ranks.add(100,1,-500);ranks.add(101,1,-300);
    assert(ranks.commit()&&!ranks.finish_pass());
    assert(ranks.row(0,0).khz==101&&ranks.row(3,0).observations==2&&ranks.row(3,0).hits==1);
    integrated_search(src);
    archive_actions(src);
    cursor_passports();
    raster_check();
    puts("PASS NHJ4 early STOP, invalid CRC, historical IGNORE 4/2/1, loss and order");
}

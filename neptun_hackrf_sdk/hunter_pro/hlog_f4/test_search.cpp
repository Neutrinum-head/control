// Real NHJ v3 reader and existing F3 FatFs mock, including exact CRC/EOF.
#define main browser_test_entry
#include "test_browser.cpp"
#undef main
#include "hlog_search.hpp"
using namespace ui::external_app::neptun_ui_lab;
static void complete(ArchiveSearch& scan,HlogSource& src){unsigned calls=0;while(scan.running()){scan.step(src,7);assert(++calls<100000);}assert(!open_flag);}
int main(int argc,char** argv){
    assert(argc==3);std::ifstream in(argv[1],std::ios::binary);data.assign(std::istreambuf_iterator<char>(in),{});assert(!data.empty());
    const auto original=data;unsigned observations=0;for(unsigned i=0;i<data.size()/48;++i)if(uint8_t(data[i*48])==2)++observations;assert(observations==129);
    for(unsigned i=0;i<45;++i){
        entries.push_back({"HUNTER_test"+std::to_string(i)+".nhj"});
    }
    entries.push_back({"OTHER.nhj"});
    entries.push_back({"HUNTER_dir.nhj",true});
    entries.push_back({"HUNTER_../bad.nhj"});
    HlogSource src;ArchiveSearch scan;sr::Query q;assert(scan.begin(src,q,""));complete(scan,src);
    assert(scan.state()==ArchiveSearch::State::done&&scan.visited()==45&&scan.valid()==45&&scan.bad()==0&&scan.pages().files()==45&&scan.pages().records()==uint64_t(45)*observations);
    assert(scan.pages().record_used()==9&&scan.pages().file_used()==9&&scan.pages().record(0).ordinal==1);
    // Late page in a different file; no fixed cap at the viewport capacity.
    const uint64_t rank=uint64_t(44)*observations+125;assert(scan.begin(src,q,"",rank,40));complete(scan,src);
    assert(scan.pages().record_used()==4&&scan.pages().file_used()==5&&std::string(scan.pages().record(0).name)=="HUNTER_test44.nhj"&&scan.pages().record(0).ordinal==126);
    auto hit=scan.pages().record(0);assert(src.open(hit.name));HlogViewport<HlogSource> viewport;assert(viewport.open(src,hit.ordinal));assert(viewport.selected().physical==hit.physical&&!memcmp(viewport.selected().frame.bytes,hit.frame,48));assert(!viewport.open(src,130));assert(src.close());
    q.scope=sr::Scope::file;assert(sr::pair("10.100,10.200",3,0,7100000,q.freq));assert(sr::pair("-20,-20",1,INT32_MIN,INT32_MAX,q.level));assert(sr::pair("10,10",0,1,UINT32_MAX,q.width));assert(sr::pair("70,70",1,INT32_MIN,INT32_MAX,q.delta));assert(sr::pair("1.020,1.040",3,0,UINT32_MAX,q.elapsed));
    assert(sr::rtc_pair("20270101000000,20270101000000",q.rtc));std::strcpy(q.name,"TEST0");assert(scan.begin(src,q,"HUNTER_test0.nhj"));complete(scan,src);assert(scan.pages().records()==2&&scan.pages().files()==1&&scan.pages().record(0).ordinal==2&&scan.pages().record(1).ordinal==3);
    // Corruption in the footer must discard all previously tentative matches.
    data.back()^=1;assert(scan.begin(src,q,"HUNTER_test0.nhj"));complete(scan,src);assert(scan.bad()==1&&scan.valid()==0&&scan.pages().records()==0&&scan.pages().files()==0);data=original;
    data.resize(data.size()-48);assert(scan.begin(src,q,"HUNTER_test0.nhj"));complete(scan,src);assert(scan.bad()==1&&scan.pages().records()==0);data=original;
    q={};assert(scan.begin(src,q,""));while(scan.valid()==0){assert(scan.running());scan.step(src,1);}scan.step(src,40);scan.stop(src);assert(scan.state()==ArchiveSearch::State::stopped&&!open_flag&&scan.pages().records()==129&&scan.pages().files()==1);
    // Failures are not success, and a new query cannot publish stale pages.
    assert(scan.begin(src,q,""));fail_dir=true;complete(scan,src);fail_dir=false;assert(scan.state()==ArchiveSearch::State::error&&scan.pages().records()==0);
    q.scope=sr::Scope::file;assert(scan.begin(src,q,"HUNTER_test0.nhj"));short_read=true;complete(scan,src);short_read=false;assert(scan.bad()==1&&scan.pages().records()==0);
    std::ifstream empty(argv[2],std::ios::binary);data.assign(std::istreambuf_iterator<char>(empty),{});assert(scan.begin(src,q,"HUNTER_test0.nhj"));complete(scan,src);assert(scan.pages().files()==1&&scan.pages().records()==0&&scan.pages().file(0).first.ordinal==0);
    assert(sr::pair("0,100",3,0,7100000,q.freq));assert(scan.begin(src,q,"HUNTER_test0.nhj"));complete(scan,src);assert(scan.pages().files()==0&&scan.pages().records()==0);
    q={};q.scope=sr::Scope::period;assert(!scan.begin(src,q,""));assert(!renames&&!deletes);
    std::cout<<"F4 REAL NHJ SEARCH PASS: combined filters, 5805 records, arbitrary pages, exact reopen, CRC/EOF rollback, STOP, I/O, empty files, no writes\n";
}

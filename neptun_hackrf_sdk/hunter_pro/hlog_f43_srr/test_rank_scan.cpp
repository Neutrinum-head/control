#define main browser_test_entry
#include "test_browser.cpp"
#undef main
#include "hlog_search.hpp"
#include <map>
using namespace ui::external_app::neptun_ui_lab;
int main(int argc,char** argv){
    assert(argc==2);std::ifstream in(argv[1],std::ios::binary);data.assign(std::istreambuf_iterator<char>(in),{});assert(!data.empty());
    for(unsigned i=0;i<3;++i){entries.push_back({"HUNTER_test"+std::to_string(i)+".nhj"});}
    HlogSource src;ArchiveSearch scan;sr::Query q;std::map<uint32_t,rk::Result> ref;std::map<uint32_t,uint32_t> last;
    assert(src.open("HUNTER_test0.nhj"));hm::ArchiveReader reader;
    for(uint32_t i=0;i<src.frames();++i){hm::ArchiveFrame f;hunter_pro::p02::Observation o;uint32_t m;bool obs;assert(src.read_at(i,f)&&reader.consume(f,o,m,obs));if(!obs)continue;
        auto it=ref.find(o.khz);if(it==ref.end())it=ref.emplace(o.khz,rk::Result{0,o.khz,3,INT32_MIN}).first;
        if(!last.count(o.khz)||last[o.khz]!=o.frame)it->second.hits+=3;
        last[o.khz]=o.frame;it->second.peak=std::max(it->second.peak,o.db10);}
    assert(reader.complete()&&src.close());assert(scan.begin(src,q,"",0,0,true));unsigned steps=0;while(scan.running()){scan.step(src,7);assert(++steps<100000);}
    assert(scan.state()==ArchiveSearch::State::done&&scan.ranks().distinct()==ref.size());
    for(unsigned m=0;m<3;++m){std::vector<rk::Result> sorted;for(const auto& r:ref)sorted.push_back(r.second);std::sort(sorted.begin(),sorted.end(),[m](const auto& a,const auto& b){if(m==0&&a.peak!=b.peak)return a.peak>b.peak;if(m==1&&a.hits!=b.hits)return a.hits>b.hits;if(m==2&&a.sessions!=b.sessions)return a.sessions>b.sessions;return a.khz<b.khz;});
        assert(scan.ranks().size(m)==std::min<size_t>(10,sorted.size()));for(unsigned i=0;i<scan.ranks().size(m);++i){const auto& a=scan.ranks().row(m,i);const auto& b=sorted[i];assert(a.khz==b.khz&&a.hits==b.hits&&a.sessions==b.sessions&&a.peak==b.peak);}}
    q.freq={10100,10200,true};sr::Sample s{10100,0,1,0,0,0};assert(sr::matches(q,s));q.inverted=1;assert(!sr::matches(q,s));s.khz=10099;assert(sr::matches(q,s));s.khz=10200;assert(!sr::matches(q,s));s.khz=10201;assert(sr::matches(q,s));q.width={1,10,true};q.inverted|=4;s.bw=0;assert(!sr::matches(q,s));s.bw=11;assert(sr::matches(q,s));q.width.enabled=false;s.bw=0;assert(sr::matches(q,s));
    q={};assert(scan.begin(src,q,"",0,0,true));scan.step(src,5);scan.stop(src);assert(scan.state()==ArchiveSearch::State::stopped&&!open_flag);
    data.back()^=1;assert(scan.begin(src,q,"",0,0,true));while(scan.running())scan.step(src);assert(scan.state()==ArchiveSearch::State::done&&scan.bad()==3&&scan.ranks().distinct()==0);
    data.back()^=1;
    for(unsigned i=0;i<8;++i){assert(scan.begin(src,q,"",0,0,false));while(scan.running())scan.step(src,9);assert(scan.state()==ArchiveSearch::State::done&&scan.pages().files()==3);assert(scan.begin(src,q,"",0,0,true));while(scan.running())scan.step(src,9);assert(scan.state()==ArchiveSearch::State::done&&scan.ranks().distinct()==ref.size());}
    assert(!renames&&!deletes);std::cout<<"F4.3 rank scan / NOT / CRC / STOP PASS\n";
}

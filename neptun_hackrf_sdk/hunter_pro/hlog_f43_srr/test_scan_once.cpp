#define main browser_test_entry
#include "test_browser.cpp"
#undef main
#include "hlog_analysis.hpp"
using namespace ui::external_app::neptun_ui_lab;
int main(int argc,char** argv){
    assert(argc==2);std::ifstream in(argv[1],std::ios::binary);data.assign(std::istreambuf_iterator<char>(in),{});assert(!data.empty());entries.push_back({"HUNTER_test0.nhj"});
    HlogSource src;hm::HlogCursor<HlogSource> cursor;hm::AnalysisCache cache,ref;
    assert(src.open("HUNTER_test0.nhj"));unsigned before=reads;assert(cursor.open(src,0,&cache));const unsigned initial=reads-before;assert(initial<=((src.frames()+31)/32));
    hm::ArchiveReader reader;ref.reset();for(uint32_t i=0;i<src.frames();++i){hm::ArchiveFrame f;hunter_pro::p02::Observation o;uint32_t m;bool obs;assert(src.read_at(i,f)&&reader.consume(f,o,m,obs));if(obs)ref.add(o.khz,o.frame,o.session_ms,o.db10,o.bg10);else if((hm::ArchiveEntry::get(f.bytes)&255u)==hm::ArchiveFrame::ignores)for(unsigned j=0;j<f.word(0);++j)ref.ignore(f.word(1+2*j),f.word(2+2*j));}
    assert(reader.complete());for(uint32_t i=0;i<src.frames();++i){hm::ArchiveFrame f;assert(src.read_at(i,f));if((hm::ArchiveEntry::get(f.bytes)&255u)!=hm::ArchiveFrame::observation)continue;const auto k=f.word(0);const auto* a=cache.find(k);const auto* b=ref.find(k);assert(bool(a)==bool(b));if(a){assert(a->count==b->count&&a->frame==b->frame&&a->first==b->first&&a->last==b->last&&a->peak==b->peak&&a->delta==b->delta);assert(cache.rank(*a)==ref.rank(*b)&&cache.ignored(k)==ref.ignored(k));}}
    assert(src.close());data.back()^=1;assert(src.open("HUNTER_test0.nhj")&&!cursor.open(src,0,&cache)&&!cursor.valid());assert(src.close());std::cout<<"SRR initial-pass analytics PASS; SD reads="<<initial<<"\n";
}

#include "hlog_rank.hpp"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <map>
#include <random>
#include <vector>
#ifdef HP03_M0_NAMESPACE_TEST
namespace rank=ui::external_app::neptun_ui_lab::neptun::ranking;
#else
namespace rank=neptun::ranking;
#endif
struct Obs {uint32_t k,f;int32_t level;};
int main(){std::mt19937 rng(43);unsigned checks=0;for(unsigned trial=0;trial<40;++trial){
    std::vector<std::vector<Obs>> files(19);std::map<uint32_t,rank::Result> ref;
    for(unsigned j=0;j<files.size();++j){std::map<uint32_t,uint32_t> seen;for(unsigned f=0;f<120;++f)for(unsigned n=0;n<3;++n){const uint32_t k=rng()%(trial*17+1);const int32_t v=-int32_t(rng()%1000);files[j].push_back({k,f,v});if(j%5==0)continue;auto it=ref.find(k);if(it==ref.end())it=ref.emplace(k,rank::Result{0,k,0,INT32_MIN}).first;auto& r=it->second;if(!seen.count(k)){++r.sessions;++r.hits;}else if(seen[k]!=f)++r.hits;seen[k]=f;r.peak=std::max(r.peak,v);}}
    rank::Ranker r;r.reset();do{for(unsigned j=0;j<files.size();++j){for(auto o:files[j])r.add(o.k,o.f,o.level);if(j%5==0)r.discard();else assert(r.commit());}}while(r.finish_pass());assert(r.distinct()==ref.size());
    for(unsigned m=0;m<3;++m){std::vector<rank::Result> v;for(auto& x:ref)v.push_back(x.second);std::sort(v.begin(),v.end(),[m](auto a,auto b){if(m==0&&a.peak!=b.peak)return a.peak>b.peak;if(m==1&&a.hits!=b.hits)return a.hits>b.hits;if(m==2&&a.sessions!=b.sessions)return a.sessions>b.sessions;return a.khz<b.khz;});assert(r.size(m)==std::min<size_t>(10,v.size()));for(unsigned i=0;i<r.size(m);++i){const auto& a=r.row(m,i);auto b=v[i];assert(a.khz==b.khz&&a.hits==b.hits&&a.sessions==b.sessions&&a.peak==b.peak);++checks;}}
    }
    rank::Ranker r;r.reset();r.add(0,2,-100);r.add(0,1,-200);assert(!r.commit());r.discard();r.add(0,0,-50);assert(r.commit());assert(!r.finish_pass());assert(r.row(1,0).hits==1);
    r.reset();assert(!r.finish_pass()&&r.size(0)==0);
    std::printf("F4.3 exact ranking PASS: %u comparisons, sizeof(Ranker)=%zu\n",checks,sizeof(r));
}

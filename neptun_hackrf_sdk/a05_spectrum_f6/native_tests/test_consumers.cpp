#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>
#include "native_consumers.hpp"
#include "f176_host_oracle.hpp"
using namespace neptun_khz;
constexpr int64_t q11k=2048000;
static int64_t exact(const neptun_module::Grid& g,uint32_t k){neptun_module::Tile t{};assert(g.tile(k>>11,t));return g.bin(t,k&2047u);}
static unsigned oracle_col(int64_t f,uint32_t lo,uint32_t hi){const auto a=int64_t(lo)*q11k,b=int64_t(hi)*q11k;return f<a||f>=b?255u:unsigned((f-a)*205/(b-a));}
int main(){std::mt19937 rng(0x177a);uint64_t rows=0,comparisons=0,markers=0,adj=0,invalid=0,deltas=0;
 for(unsigned j=0;j<400;++j){
    unsigned n=256u<<(j%4),rate=1250000u<<(j%5),w=rate;uint32_t lo=rng()%6900000u,hi=lo+1+rng()%20000u;
    if(j%3==0){rate=20000000;w=10000000;hi=lo+20001u+rng()%150000u;}
    if(j%100==0){lo=0;hi=7100000;rate=20000000;w=10000000;}
    if(j%12==1){hi=7099999u;lo=hi-10;}
    if(hi-lo>20000&&w!=10000000u){w=10000000;rate=20000000;}
    else if(hi-lo<=20000&&hi-lo>w/1000u){hi=lo+w/1000u;}
    Grid g;neptun_module::Grid old;assert(g.configure(lo,hi,rate,n,w)&&old.configure_praline(lo,hi,rate,n,w));
    ArchiveRows ar;if(!ar.setup(g))continue;
    uint32_t vl=lo,vh=hi;if(j%3==1){vl=lo+rng()%(hi-lo);vh=vl+1+rng()%(hi-vl);}if(j%3==2){vl=0;vh=7100000;}
    SavedTrace t,a;assert(t.configure(g,vl,vh)&&a.configure(g,vl,vh));uint8_t expected[205];std::fill_n(expected,205,255);uint32_t keys[205]{};
    std::vector<uint8_t> data;std::vector<uint32_t> all_keys;std::vector<int64_t> all_freq;
    for(unsigned i=0;i<g.count;++i){Tile tile{};assert(g.tile(i,tile));uint8_t bins[2048];for(unsigned k=0;k<n;++k)bins[k]=j%5==0?80:uint8_t(rng()%81);
       if(i==0){uint8_t v=bins[n-1];bins[n-1]=81;assert(!t.project_tile(i,bins,n));bins[n-1]=v;++invalid;}
       assert(t.project_tile(i,bins,n));
       for(unsigned k=tile.first;k<tile.end;++k){uint32_t key=Grid::key(i,k);const auto f=exact(old,key);const auto p=position(g,key);
         assert(int64_t(p.whole)*q11k+int64_t(p.fraction)*1000==f);const unsigned x=oracle_col(f,vl,vh);
         assert(column_for_key(g,key,vl,vh)==x);uint32_t actual=0;assert(ar.locate(g,data.size(),actual)&&actual==key);
         if(x<205&&(expected[x]==255||bins[k]>expected[x])){expected[x]=bins[k];keys[x]=key;}
         if(!all_keys.empty()){assert(adjacent(g,all_keys.back(),key)==(f-all_freq.back()==old.step()));++adj;}
         all_keys.push_back(key);all_freq.push_back(f);data.push_back(bins[k]);++rows;
       }
    }
    assert(data.size()==ar.total);uint32_t invalid_key=0;assert(!ar.locate(g,ar.total,invalid_key));++invalid;
    for(unsigned i=0;i<20;++i){const uint32_t f=i==0?vl:i==1?vh:rng()%7100001u;assert(ar.lower(g,f)==unsigned(std::lower_bound(all_freq.begin(),all_freq.end(),int64_t(f)*q11k)-all_freq.begin()));}
    for(unsigned p=0;p<data.size();){unsigned run=std::min<unsigned>(data.size()-p,1+rng()%1280u);assert(ar.project(a,p,data.data()+p,run));p+=run;}
    auto compare=[&](){for(unsigned x=0;x<205;++x){assert(t.level[x]==expected[x]&&a.level[x]==expected[x]);if(expected[x]!=255)assert(t.key[x]==keys[x]&&a.key[x]==keys[x]);++comparisons;}};compare();
    uint8_t bad=81;assert(!ar.project(a,0,&bad,1)&&!ar.project(a,ar.total+1,&bad,0));compare();invalid+=2;
    Column col[205]{};for(unsigned x=0;x<205;++x)if(expected[x]!=255)col[x]={keys[x],1,expected[x],true};
    Peak rejected{};
    assert(marker_column(vl,vh,vh)==255u&&!marker_sample(g,col,vl,vh,vh,rejected));++invalid;
    assert(marker_column(vl,vl,vl)==255u&&!marker_sample(g,col,vl,vl,vl,rejected));++invalid;
    if(vl){assert(marker_column(vl,vh,vl-1u)==255u&&!marker_sample(g,col,vl,vh,vl-1u,rejected));++invalid;}
    for(unsigned m=0;m<200;++m){const uint32_t request=vl+rng()%(vh-vl);const unsigned x=oracle_col(int64_t(request)*q11k,vl,vh);assert(marker_column(vl,vh,request)==x);
       // The oracle returns 255 for an out-of-view coordinate. Fail before indexing.
       if(x>=columns)std::abort();
       bool found=false;unsigned expected_x=0;int64_t best=INT64_MAX;
       if(col[x].valid){found=true;expected_x=x;}else for(unsigned k=0;k<205;++k)if(col[k].valid){auto f=exact(old,col[k].key)-int64_t(request)*q11k;auto d=f<0?-f:f;if(d<=old.step()/2&&d<best){found=true;expected_x=k;best=d;}}
       Peak peak{};assert(marker_sample(g,col,vl,vh,request,peak)==found);if(found)assert(peak.column==expected_x&&peak.sample.key==col[expected_x].key);++markers;
       const unsigned ka=rng()%all_keys.size(),kb=rng()%all_keys.size();const int64_t d=all_freq[kb]-all_freq[ka];const int32_t want=int32_t(d<0?-((-d+q11k/2)/q11k):(d+q11k/2)/q11k);assert(delta_khz(g,all_keys[ka],all_keys[kb])==want);++deltas;
    }
 }
 std::printf("NATIVE32 CONSUMERS PASS: %llu rows, %llu column checks, %llu markers, %llu adjacency, %llu delta, %llu negative\n",(unsigned long long)rows,(unsigned long long)comparisons,(unsigned long long)markers,(unsigned long long)adj,(unsigned long long)deltas,(unsigned long long)invalid);
}

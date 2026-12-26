#include <cassert>
#include <cstdio>
#include <string>
#include <random>
#include <vector>
#include "native_csv.hpp"
using namespace neptun_khz;
int main(){std::mt19937 rng(0x177c);unsigned long long rows=0,tests=0,bytes=0,negative=0;
 for(unsigned j=0;j<100;++j){Channel c;c.start_khz=rng()%6900000u;c.stop_khz=c.start_khz+(j%2?10+rng()%19991u:20001+rng()%100000u);c.fft_shift=j%4;
   if(j==0){c.start_khz=0;c.stop_khz=7100000;}
   if(j==1){c.start_khz=0;c.stop_khz=10;c.fft_shift=3;}
   const uint32_t rate=neptun_config::sample_rate(c);Grid g;assert(csv_grid(g,c,rate,neptun_config::wide(c)));
   CsvWriter w;std::string data;auto sink=[&](const char* p,unsigned n){data.append(p,n);return true;};
   assert(w.begin(sink,c,rate));uint32_t lo=c.start_khz,hi=c.stop_khz;
   if(j%3==0){lo+=rng()%(hi-lo);hi=lo+1+rng()%(hi-lo);}
   SavedTrace want;assert(want.configure(g,lo,hi));std::vector<uint8_t> raw;
   for(unsigned i=0;i<g.count;++i){Tile t;assert(g.tile(i,t));uint8_t bins[2048];for(unsigned k=0;k<g.fft;++k)bins[k]=j%5==0?80:uint8_t(rng()%81);
       do{assert(w.append(sink,i,bins,g.fft,i+1,i+10,1+rng()%113u));}while(w.partial());
       assert(want.project_tile(i,bins,g.fft));raw.insert(raw.end(),bins+t.first,bins+t.end);
   }assert(w.finish(sink,true));
   SavedTrace actual;CsvDecoder r(actual);r.restart(lo,hi);std::vector<uint8_t> got;
   for(unsigned p=0;p<data.size();){uint8_t out[144];const unsigned n=std::min<unsigned>(data.size()-p,1+rng()%144u);assert(r.feed(data.data()+p,n,out,144));got.insert(got.end(),out,out+r.emitted());p+=n;}
   assert(r.finish()&&actual.valid&&neptun_config::same_settings(c,r.config())&&c.step_khz==r.config().step_khz&&got==raw&&r.included_rows()==raw.size());
   ArchiveRows ar;assert(ar.setup(g)&&ar.total==got.size());SavedTrace reproj;assert(reproj.configure(g,lo,hi)&&ar.project(reproj,0,got.data(),got.size()));
   for(unsigned x=0;x<205;++x){assert(actual.level[x]==want.level[x]&&reproj.level[x]==want.level[x]);if(want.level[x]!=255)assert(actual.key[x]==want.key[x]&&reproj.key[x]==want.key[x]);++tests;}
   rows+=raw.size();bytes+=data.size();
   // Reject old versions, corruption of nominal frequency, ordering,
   // truncated transactions, invalid level and unexpected trailing bytes.
   auto bad=[&](std::string s){r.restart();assert(!r.feed(s.data(),s.size())||!r.finish());assert(!actual.valid);++negative;};
   auto s=data;s[s.find(",8\r\n")+1]='7';bad(s);
   s=data;s.pop_back();bad(s);
   s=data;s+="X";bad(s);
   s=data;auto p=s.find(csv_columns);p=s.find('\n',p)+1;const auto comma=s.find(',',p);s.replace(p,comma-p,"99999");bad(s);
   s=data;p=s.find(csv_columns);p=s.find('\n',p)+1;p=s.find(',',s.find(',',p)+1)+1;auto end=s.find(',',p);s.replace(p,end-p,"9999999");bad(s);
   s=data;p=s.find("MODEL_READBACK,1");s[p+15]='0';bad(s);
   s=data;p=s.rfind("END,");s.replace(p+4,s.size()-p-4,"0\r\n");bad(s);
 }
 Channel c;CsvWriter w;std::string data;auto sink=[&](const char* p,unsigned n){data.append(p,n);return true;};uint8_t bins[2048]{};const unsigned n=neptun_config::fft_size(c);const auto rate=neptun_config::sample_rate(c);
 assert(w.begin(sink,c,rate)&&!w.finish(sink,true));++negative;
 assert(w.begin(sink,c,rate)&&w.append(sink,0,bins,n,1,0,10)&&!w.append(sink,0,bins,n,2,0,10));++negative;
 assert(w.begin(sink,c,rate)&&w.append(sink,0,bins,n,1,0)&&!w.finish(sink,false));++negative;
 std::printf("NATIVE32 CSV8 PASS: %llu included rows, %llu bytes, %llu column checks, %llu negative transactions\n",rows,bytes,tests,negative);
}

// Synthetic LCD logic only; fixed frame order, no hardware/acquisition.
#include "meter_render.hpp"
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <algorithm>
#include <vector>
#include <ctime>
namespace met=neptun_indicator::meter_render;
using met::Frame; using met::Span;
static Span g03_span(uint32_t next,uint32_t prev,bool full){
    if(full)return {0,60};
    const uint32_t diff=next^prev;
    if(diff>>8){
        if(!(diff&~0xff00u)){
            const unsigned a=uint8_t(next>>8),b=uint8_t(prev>>8);
            const unsigned lo=a<b?a:b,hi=a<b?b:a;
            if(hi<=60)return {lo<2?0:lo-2,hi};
        }
        return {0,60};
    }
    const unsigned a=uint8_t(next),b=uint8_t(prev);
    return a<b?Span{a,b}:Span{b,a};
}
static constexpr uint64_t bitprefix(unsigned n){return (uint64_t(1)<<n)-1;}
static constexpr uint64_t fullmask=bitprefix(60);
struct Bits{uint64_t peak,lit,dim;};
static Bits oracle(unsigned c,unsigned p,bool available){
    assert(c<=60&&p<=60);
    const uint64_t peak=bitprefix(p)^bitprefix(p<2?0:p-2);
    const uint64_t lit=available?(bitprefix(c)&~peak):0;
    return {peak,lit,available?(fullmask&~(peak|lit)):0};
}
static uint32_t word(unsigned c,unsigned p,unsigned guard,bool available){
    return c|(p<<8)|(unsigned(available)<<16)|(guard<<24);
}
static uint64_t exact_valid_pairs(){
    uint64_t checks=0;
    for(bool available:{false,true}){
        std::array<Bits,61*61> m{};
        for(unsigned c=0;c<=60;++c)for(unsigned p=0;p<=60;++p)
            m[c*61+p]=oracle(c,p,available);
        for(unsigned a=0;a<=60;++a)for(unsigned b=0;b<=60;++b)
        for(unsigned p=0;p<=60;++p)for(unsigned q=0;q<=60;++q){
            const auto x=word(a,p,0,available),y=word(b,q,0,available);
            const auto old=g03_span(x,y,false),now=met::peak_span(x,y,false);
            assert(now.first<=now.last&&now.last<=60);
            assert(now.last-now.first<=old.last-old.first);
            const auto u=m[a*61+p],v=m[b*61+q];
            const uint64_t expected=(u.peak^v.peak)|(u.lit^v.lit)|(u.dim^v.dim);
            const uint64_t covered=bitprefix(now.last)^bitprefix(now.first);
            assert(!(expected&~covered));++checks;
        }
    }
    return checks;
}
static uint32_t rnd(){static uint32_t s=0xC001D00D;s^=s<<13;s^=s>>17;s^=s<<5;return s;}
static unsigned independent_pixel(uint32_t x,unsigned k){
    const unsigned g=x>>24,p=uint8_t(x>>8);
    if(g>=1&&g<=60&&k+1==g)return 4;
    if(p>=1&&p<=60&&(k+1==p||k+2==p))return 3;
    return (x&0x10000u)?(k<uint8_t(x)?2:1):0;
}
static uint64_t check_ordered_pixels(){
    uint64_t checks=0;
    for(unsigned i=0;i<350000;++i){
        const auto g=i%3?uint8_t(rnd()):uint8_t(i%61);
        const bool avail=(rnd()&1)!=0;
        const auto a=word(rnd()%61,i%2?rnd()%61:rnd()%256,g,avail);
        const auto b=word(rnd()%61,i%2?rnd()%61:rnd()%256,
            i%5?g:uint8_t(rnd()),i%7?avail:(rnd()&1)!=0);
        const bool full=i%257==0;
        const auto old=g03_span(a,b,full),now=met::peak_span(a,b,full);
        assert(now.first<=now.last&&now.last<=60);
        assert(now.last-now.first<=old.last-old.first);
        for(unsigned k=0;k<60;++k){
            const bool expected=full||independent_pixel(a,k)!=independent_pixel(b,k);
            const bool before=k>=old.first&&k<old.last&&(full||met::pixel_word(a,k)!=met::pixel_word(b,k));
            const bool after=k>=now.first&&k<now.last&&(full||met::pixel_word(a,k)!=met::pixel_word(b,k));
            assert(expected==before&&before==after);++checks;
        }
    }
    return checks;
}
struct Counts {
    uint64_t frames{},cells{},pixel_calls{},fills{},texts{},clear{};
};
struct Event {unsigned row,subrow,k,color;std::array<char,8> text{};bool operator==(const Event&e)const{
    return row==e.row&&subrow==e.subrow&&k==e.k&&color==e.color&&text==e.text;
}};
template<bool Candidate,bool Trace>
static void draw(unsigned index,const Frame& a,const Frame& b,bool full,Counts& c,std::vector<Event>* trace,uint64_t& digest){
    // Mirror the unchanged production paint entry body: no real Painter/SDK
    // calls; the compare includes exact order and payload for the mocked calls.
    if(!full&&met::equal(a,b))return;
    ++c.frames;
    if(full){++c.clear;if constexpr(Trace)trace->push_back({index,2,0,0,{}});}
    for(unsigned j=0;j<2;++j){
        const auto next=met::row_word(a,j),prev=met::row_word(b,j);
        Span s;
        if constexpr(Candidate)s=met::peak_span(next,prev,full);
        else s=g03_span(next,prev,full);
        for(unsigned k=s.first;k<s.last;++k){
            ++c.cells;++c.pixel_calls;
            const unsigned st=met::pixel_word(next,k);
            bool change=full;
            if(!full){++c.pixel_calls;change=st!=met::pixel_word(prev,k);}
            if(change){
                ++c.fills;digest=digest*33u+index*137u+j*61u+k+st;
                if constexpr(Trace)trace->push_back({index,j,k,st,{}});
            }
        }
        if(full||met::text_changed(a,b,j)){
            ++c.texts;
            char s[8];met::text(a,j,s);
            for(auto ch:s)digest=digest*33u+uint8_t(ch);
            if constexpr(Trace){Event event{index,j,60,a.rails?2u:a.available?1u:0u,{}};std::memcpy(event.text.data(),s,8);trace->push_back(event);}
        }
    }
}
static Frame frame(unsigned i){
    Frame f{};f.available=true;f.count[0]=uint8_t(20+i);f.count[1]=uint8_t(30+i);
    f.peaks=uint16_t((25+i)|((35+i)<<8));f.db[0]=int16_t(-400+i);f.db[1]=int16_t(-200+i);f.guard=52;return f;
}
enum Kind { Stable,TextOnly,CountOnly,PeakOnly,Both,AllFull,OnlyFirst,OverlayChanged };
static constexpr const char* names[]={"stable","text","count","peak","count+peak","full","one-dirty","overlay"};
static Frame updated(Frame f,Kind k){
    if(k==TextOnly){++f.db[0];++f.db[1];}
    if(k==CountOnly||k==Both||k==OnlyFirst){++f.count[0];++f.count[1];++f.db[0];++f.db[1];}
    if(k==PeakOnly||k==Both||k==OnlyFirst)f.peaks=uint16_t(f.peaks+0x0101);
    if(k==OverlayChanged)f.guard=37;
    return f;
}
static void demos(){
    std::printf("mock active rows,case,paint old/new,visits old/new,pixel calls old/new,fills old/new,texts old/new\n");
    for(unsigned n:{1u,2u,4u,6u})
        for(Kind k:{Stable,TextOnly,CountOnly,PeakOnly,Both,AllFull,OnlyFirst,OverlayChanged}){
            Counts a{},b{};std::vector<Event> x,y;uint64_t dx=0,dy=0;
            for(unsigned i=0;i<6;++i){
                // Six visible slots; only n populated mock rows. Inactive
                // slots stay stable; all six paint in a full parent redraw.
                const auto before=i<n?frame(i):Frame{};
                const auto after=i<n&&(k!=OnlyFirst||i==0)?updated(before,k):before;
                draw<false,true>(i,after,before,k==AllFull,a,&x,dx);
                draw<true,true>(i,after,before,k==AllFull,b,&y,dy);
            }
            assert(dx==dy&&x==y&&a.frames==b.frames&&a.fills==b.fills&&a.texts==b.texts&&a.clear==b.clear);
            assert(b.cells<=a.cells&&b.pixel_calls<=a.pixel_calls);
            std::printf("%u,%s,%llu/%llu,%llu/%llu,%llu/%llu,%llu/%llu,%llu/%llu\n",n,names[k],
                (unsigned long long)a.frames,(unsigned long long)b.frames,
                (unsigned long long)a.cells,(unsigned long long)b.cells,
                (unsigned long long)a.pixel_calls,(unsigned long long)b.pixel_calls,
                (unsigned long long)a.fills,(unsigned long long)b.fills,
                (unsigned long long)a.texts,(unsigned long long)b.texts);
        }
}
struct Pair {Frame a,b;bool full;};
static volatile uint64_t sink;
static uint64_t cpu_ns(){timespec t{};assert(!clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t));return uint64_t(t.tv_sec)*1000000000u+uint64_t(t.tv_nsec);}
template<bool Candidate>
static uint64_t bench(const std::vector<Pair>& seq,unsigned n){
    uint64_t digest=0;Counts c{};
    const auto start=cpu_ns();
    for(unsigned rep=0;rep<12;++rep)for(size_t i=0;i<seq.size();++i){
        const auto& p=seq[i];draw<Candidate,false>(unsigned(i%n),p.a,p.b,p.full,c,nullptr,digest);
    }
    const auto duration=cpu_ns()-start;
    sink=digest+c.fills+c.pixel_calls;
    return duration;
}
static void host_timing(){
    for(unsigned n:{1u,2u,4u,6u}){
        std::vector<Pair> seq;
        for(unsigned t=0;t<5000;++t)for(unsigned i=0;i<n;++i){
            auto b=frame(i);
            b.count[0]=uint8_t(5+rnd()%40);b.count[1]=uint8_t(5+rnd()%40);
            b.peaks=uint16_t((b.count[0]+5u)|((b.count[1]+5u)<<8));
            auto a=updated(b,Both);
            seq.push_back({a,b,false});
        }
        (void)bench<false>(seq,n);(void)bench<true>(seq,n);
        std::array<uint64_t,7> old{},now{};
        for(unsigned trial=0;trial<7;++trial){
            if(trial%2){now[trial]=bench<true>(seq,n);old[trial]=bench<false>(seq,n);}
            else {old[trial]=bench<false>(seq,n);now[trial]=bench<true>(seq,n);}
        }
        std::sort(old.begin(),old.end());std::sort(now.begin(),now.end());
        std::printf("HOST_THREAD_CPU_NS median/mock batch rows=%u frames=%zu old=%llu new=%llu range_old=%llu..%llu range_new=%llu..%llu (not device time)\n",n,12*seq.size(),
            (unsigned long long)old[3],(unsigned long long)now[3],
            (unsigned long long)old.front(),(unsigned long long)old.back(),
            (unsigned long long)now.front(),(unsigned long long)now.back());
    }
}
int main(int argc,char**){
    const auto pairs=exact_valid_pairs();
    const auto pixels=check_ordered_pixels();
    std::printf("MOCK_UI_EXACT_VALID_PAIRS %llu; MOCK_ORDERED_PIXEL_DECISIONS %llu\n",(unsigned long long)pairs,(unsigned long long)pixels);
    demos();
    if(argc>1)host_timing();
}

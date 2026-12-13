#include "f12_native_codec.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace neptun::f12;
using namespace neptun::f12::native;
static Features fixture(uint32_t seq){
    FeatureTransaction t;Context c{seq,4000000,100,600,10};const uint16_t n=seq&1?398:2034;
    assert(t.begin({seq,c,0,n},false));for(unsigned i=0;i<n;++i)assert(t.push((i%31)<7?1000:0));
    assert(t.finish({seq,seq,true,true,true,true}));Features f;assert(t.read(seq,seq,f));return f;
}
static void exact(const Features& a,const Features& b){Frame x,y;assert(make_frame(a,x)&&make_frame(b,y));assert(!std::memcmp(&x,&y,sizeof x));}
int main(){
    Mailbox m{};Producer p(m);Consumer c(m);assert(p.initialize(true));unsigned count=0,gaps=0;
    for(uint32_t s=1;s<=2048;++s){assert(p.begin(s,s,true));if(s%7==0){assert(p.discard(true));assert(m.frame.descriptor[0]==0);++gaps;continue;}auto f=fixture(s);Frame frame;assert(make_frame(f,frame)&&p.publish(frame,true));Features out;
        assert(c.collect(s,s,true,[&](const Frame& r){return decode_frame(r,s,f.scope.context,f.scope.count,out);}));exact(f,out);assert(acknowledged(m,s));++count;}
    assert(p.close(true));assert(!m.frame.descriptor[0]&&!m.ack_sequence);
    const auto f=fixture(1);Frame frame;assert(make_frame(f,frame));unsigned bit=0,negative=0;
    for(unsigned k=0;k<frame_bytes*8;++k){Mailbox a{};Producer b(a);Consumer r(a);assert(b.initialize(true)&&b.begin(1,1,true)&&b.publish(frame,true));auto* raw=reinterpret_cast<uint8_t*>(&a.frame);raw[k/8]^=uint8_t(1u<<(k%8));Features out{};assert(!r.collect(1,1,true,[&](const Frame& z){return decode_frame(z,1,f.scope.context,f.scope.count,out);}));assert(r.faulted()&&!a.ack_sequence&&!b.begin(2,2,true));++bit;}
    // Fresh isolated fixtures for explicit lifecycle failures.
    auto fresh=[&](auto fn){Mailbox a{};Producer b(a);Consumer r(a);assert(b.initialize(true));fn(a,b,r);++negative;};
    fresh([&](auto&,auto& b,auto&){assert(!b.begin(1,1,false));assert(b.state()==ProducerState::Fault);});
    fresh([&](auto&,auto& b,auto&){assert(b.begin(1,1,true));assert(!b.publish(frame,false));});
    fresh([&](auto&,auto& b,auto&){assert(b.begin(1,1,true)&&b.publish(frame,true));assert(!b.begin(2,2,true));});
    fresh([&](auto&,auto& b,auto&){assert(b.begin(1,1,true)&&b.publish(frame,true));assert(!b.close(true));});
    fresh([&](auto& a,auto& b,auto&){assert(b.begin(1,1,true)&&b.publish(frame,true));a.ack_sequence=1;assert(!b.begin(2,2,true));});
    fresh([&](auto& a,auto& b,auto&){assert(b.begin(1,1,true)&&b.publish(frame,true));a.ack_complement=~1u;assert(!b.begin(2,2,true));});
    fresh([&](auto& a,auto& b,auto& r){assert(b.begin(1,1,true)&&b.publish(frame,true));assert(!r.collect(1,1,false,[](auto&){return true;}));assert(!a.ack_sequence);});
    fresh([&](auto& a,auto& b,auto& r){assert(b.begin(1,1,true)&&b.publish(frame,true));assert(!r.collect(2,1,true,[](auto&){return true;}));assert(!a.ack_sequence);});
    fresh([&](auto& a,auto& b,auto& r){assert(b.begin(1,1,true)&&b.publish(frame,true));assert(!r.collect(1,2,true,[](auto&){return true;}));assert(!a.ack_sequence);});
    fresh([&](auto& a,auto& b,auto& r){assert(b.begin(1,1,true)&&b.publish(frame,true));Features o{};assert(!r.collect(1,1,true,[&](auto& z){return decode_frame(z,1,f.scope.context,2034,o);}));assert(!a.ack_sequence);});
    fresh([&](auto&,auto& b,auto& r){assert(b.begin(1,1,true)&&b.publish(frame,true));assert(r.collect(1,1,true,[](auto&){return true;}));assert(!r.collect(1,1,true,[](auto&){return true;}));});
    fresh([&](auto&,auto& b,auto&){assert(b.begin(1,1,true)&&b.discard(true));assert(!b.begin(1,1,true));});
    fresh([&](auto&,auto& b,auto&){assert(b.begin(1,2,true)&&b.discard(true));assert(!b.begin(2,1,true));});
    fresh([&](auto&,auto& b,auto&){assert(!b.initialize(true));});
    fresh([&](auto&,auto& b,auto&){assert(b.begin(1,1,true));assert(!b.close(true));});
    std::printf("NATIVE_MAILBOX_HOST_PASS accepted=%u gaps=%u bit_mutations=%u negative=%u frame=%zu mailbox=%zu producer=%zu consumer=%zu\n",count,gaps,bit,negative,sizeof(Frame),sizeof(Mailbox),sizeof(Producer),sizeof(Consumer));
}

// SPDX-License-Identifier: GPL-2.0-or-later
#include "f12_stream_core.hpp"
#include "f12_stream_wire.hpp"
#include <cassert>
#include <cstdio>
#include <cmath>
#include <vector>
using namespace neptun::f12;
int main(){
    unsigned checks=0;auto ck=[&](bool x){assert(x);++checks;};
    for(uint32_t p=0;p<=32768u;++p)ck(stream::envelope(p)==uint16_t(std::floor(std::sqrt(double(p)*256.0)+0.5)));
    for(uint32_t start:{0u,123u,UINT32_MAX-2u}){
        stream::Cursor c;c.start(start);auto old=c.read();
        for(unsigned i=1;i<=1024;++i){c.irq((i+1u)&3u,start+i);auto a=c.read();ck(!a.fault&&a.serial==i&&!a.gap);ck(stream::copy_admitted(a,a,a.next,a.next,1,true));ck(!stream::copy_admitted(a,a,a.next,a.next,2,true));ck(!stream::copy_admitted(a,a,a.next,a.next^1u,0,true));ck(stream::adjacent(old,a)==(i!=1));old=a;}
        for(unsigned i=0;i<4u;++i){
            stream::Observation a{12,3,start,i,false},b{11,3,start-1u,(i+3u)&3u,false};
            ck(stream::pending(a,b,10).serial==11);
            ck(stream::pending(a,b,11).serial==12);
            ck(((b.next+2u)&3u)!=((a.next+3u)&3u));
            auto bad=b;bad.gap++;ck(stream::pending(a,bad,10).serial==12);
            bad=b;bad.next=i;ck(stream::pending(a,bad,10).serial==12);
            bad=b;bad.tick-=2u;ck(stream::pending(a,bad,10).serial==12);
            bad=b;bad.fault=true;ck(stream::pending(a,bad,10).serial==12);
            ck(!stream::copy_admitted(b,a,b.next,a.next,0,true));
        }
        c.irq((old.next+1)&3u,old.tick+2);ck(c.read().gap==1&&!stream::adjacent(old,c.read()));
        c.irq(8,start);ck(c.read().fault);
    }
    stream::Core s;audio::CausalPcm oracle;ck(s.start(1,true,true));
    uint64_t first=0;uint32_t seq=0;std::vector<int16_t> expected;size_t read=0;
    int16_t out[32];Context c{1,4000000u,0,max_envelope,0};
    for(unsigned block=0;block<256;++block){
        auto input=[&](unsigned i){return stream::Iq{int8_t(10+(first+i)%90),int8_t(2+(first+i)%17)};};
        BlockKey k{++seq,c,first,uint16_t(stream::chunk_count)};ck(oracle.begin(k,block!=0));
        for(unsigned i=0;i<k.count;++i){auto x=input(i);ck(oracle.push(stream::envelope(uint32_t(int(x.i)*x.i+int(x.q)*x.q))));}
        ck(oracle.finish({seq,1,true,true,true,true}));unsigned n=0;const auto* pcm=oracle.read(seq,1,n);ck(pcm);expected.insert(expected.end(),pcm,pcm+n);
        s.request_snapshot();ck(s.process(k.count,block!=0,true,input)==stream::Core::Result::Valid);
        const auto* f=s.latest();ck(f&&f->scope.count==k.count&&f->sequence==seq);
        uint32_t sum=0;uint64_t sum2=0;for(unsigned i=0;i<k.count;++i){auto x=input(i);auto a=stream::envelope(uint32_t(int(x.i)*x.i+int(x.q)*x.q));sum+=a;sum2+=uint64_t(a)*a;}
        Components m;ck(project_moments(k.count,sum,sum2,m));ck(m.dc_q8==f->components.dc_q8&&m.ac_q8==f->components.ac_q8);
        stream_wire::Report r;r.state=stream_wire::State::Running;r.session=1;r.sequence=f->sequence;r.feature=*f;r.blocks=s.blocks();r.peak=s.peak();native::Frame frame;ck(stream_wire::encode(r,frame));stream_wire::Report copy;ck(stream_wire::decode(frame,1,copy));ck(copy.sequence==seq&&copy.feature.components.dc_q8==m.dc_q8);
        if(block==0){for(unsigned i=0;i<sizeof(frame)*8;++i){native::Frame bad=frame;reinterpret_cast<uint8_t*>(&bad)[i/8]^=uint8_t(1u<<(i%8));ck(!stream_wire::decode(bad,1,copy));}}
        while(s.pcm().pending()>=32){ck(s.pcm().take(out,32,true)==audio::PcmBlocks::Read::Audio);for(auto v:out)ck(read<expected.size()&&v==expected[read++]);}
        first+=k.count;
    }
    ck(read+s.pcm().pending()==expected.size());ck(s.gap());ck(!s.latest()&&s.pcm().pending()==0);
    ck(s.process(128,false,true,[](unsigned){return stream::Iq{127,0};})==stream::Core::Result::Gap);ck(s.clips()==1&&!s.latest());ck(s.stop(true,true));
    // Exact PCM starvation reproducer: a gap after every DMA block
    // produces valid DSP chunks but cannot accumulate one 32-frame block.
    for(unsigned period:{1u,2u,256u}){
        stream::Core q;ck(q.start(1,true,true));unsigned played=0;
        for(unsigned b=0;b<256u;++b){
            if(b&&b%period==0)ck(q.gap());
            for(unsigned half=0;half<2u;++half){
                ck(q.process(stream::chunk_count,half||b%period,true,[](unsigned k){return stream::Iq{int8_t(10+k%90),int8_t(2+k%17)};})==stream::Core::Result::Valid);
                while(q.pcm().pending()>=32u){ck(q.pcm().take(out,32,true)==audio::PcmBlocks::Read::Audio);++played;}
            }
        }
        ck(q.blocks()==512u);ck(period==1u?played==0:played>0);ck(q.stop(true,true));
    }
    // Every diagnostic combination is transported intact. Faults are never
    // valid Running/Stopped reports; RetiredFault still cannot carry data
    // or any failed retirement proof.
    for(unsigned flags=0;flags<256;++flags){
        for(auto state:{stream_wire::State::Running,stream_wire::State::Stopped,stream_wire::State::Fault,stream_wire::State::RetiredFault}){
            stream_wire::Report report;report.session=19;report.state=state;report.faults=uint8_t(flags);
            native::Frame frame;stream_wire::Report copy;
            const bool retired=state==stream_wire::State::RetiredFault;
            const bool allowed=((state==stream_wire::State::Fault||retired)==(flags!=0))&&
                (!retired||!(flags&(stream_wire::RxRetire|stream_wire::AudioRetire)));
            ck(stream_wire::encode(report,frame)==allowed);
            if(!allowed)continue;
            ck(stream_wire::decode(frame,19,copy));ck(copy.faults==flags&&copy.state==state);
            ck(!stream_wire::decode(frame,20,copy));
            for(uint8_t version:{uint8_t(1),uint8_t(2)}){
                auto old=frame;old.descriptor[2]=version;old.payload[2]=version;
                ipc::put32(old.descriptor+12,ipc::digest(old.payload,native::body_bytes));
                ipc::put32(old.descriptor+20,ipc::digest(old.descriptor,20));ck(!stream_wire::decode(old,19,copy));
            }
            if(retired){report.sequence=1;ck(!stream_wire::encode(report,frame));report.sequence=0;}
            if(flags==stream_wire::CoreService&&(state==stream_wire::State::Fault||retired)){
                for(unsigned i=0;i<sizeof(frame)*8;++i){auto bad=frame;reinterpret_cast<uint8_t*>(&bad)[i/8]^=uint8_t(1u<<(i%8));ck(!stream_wire::decode(bad,19,copy));}
            }
        }
    }
    std::printf("F12_CONTINUOUS_CORE_HOST_PASS checks=%u core_bytes=%zu; actual DMA/clock not tested\n",checks,sizeof(stream::Core));
}

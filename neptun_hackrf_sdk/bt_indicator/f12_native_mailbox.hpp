// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>
#include <stddef.h>
// Finite, serialized laboratory result transport. No RF/DMA control.
// M4 is sole frame writer; M0 is sole ACK writer during its read lease.
// The dispatcher must establish actual quiescence and exclude overlap.
namespace neptun { namespace f12 { namespace native {
constexpr unsigned frame_bytes=264, desc_bytes=24, body_bytes=240;
struct Frame { uint8_t descriptor[desc_bytes]; uint8_t payload[body_bytes]; };
struct alignas(8) Mailbox { Frame frame; uint32_t ack_complement; uint32_t ack_sequence; };
static_assert(sizeof(Frame)==264 && sizeof(Mailbox)==272 && alignof(Mailbox)==8,"wire and placement");
static_assert(offsetof(Mailbox,ack_sequence)==268,"aligned ACK commit");
inline void barrier(){
#if defined(__arm__) || defined(__thumb__)
    asm volatile("dmb sy" ::: "memory");
#else
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#endif
}
inline uint32_t get32(const uint8_t* p){return uint32_t(p[0])|uint32_t(p[1])<<8|uint32_t(p[2])<<16|uint32_t(p[3])<<24;}
inline bool identity(const Frame& f,uint32_t seq,uint32_t epoch){
    const auto* d=f.descriptor;
    return seq&&epoch&&d[0]=='F'&&d[1]=='D'&&d[2]==1&&!d[3]&&get32(d+4)==seq&&get32(d+8)==epoch&&get32(d+16)==~seq;
}
// Accesses to the shared slot are volatile and ordered. This is not a
// general concurrent queue; no read/write overlap is allowed by contract.
inline void invalidate(volatile Mailbox& m){m.frame.descriptor[0]=0;barrier();}
inline void clear_ack(volatile Mailbox& m){m.ack_sequence=0;barrier();m.ack_complement=0;barrier();}
inline bool acknowledged(const volatile Mailbox& m,uint32_t seq){
    if(!seq||m.ack_sequence!=seq)return false;
    barrier();const bool ok=m.ack_complement==~seq;barrier();return ok&&m.ack_sequence==seq;
}
inline void commit(volatile Mailbox& m,const Frame& f){
    for(unsigned i=0;i<body_bytes;++i)m.frame.payload[i]=f.payload[i];
    for(unsigned i=1;i<desc_bytes;++i)m.frame.descriptor[i]=f.descriptor[i];
    barrier();m.frame.descriptor[0]=f.descriptor[0];barrier();
}
// Scratch is caller-private and is NOT valid on rejection. Do not expose it.
inline bool snapshot_scratch(const volatile Mailbox& m,uint32_t seq,uint32_t epoch,Frame& scratch){
    if(m.frame.descriptor[0]!='F')return false;
    barrier();
    for(unsigned i=0;i<desc_bytes;++i)scratch.descriptor[i]=m.frame.descriptor[i];
    for(unsigned i=0;i<body_bytes;++i)scratch.payload[i]=m.frame.payload[i];
    barrier();
    for(unsigned i=0;i<desc_bytes;++i)if(m.frame.descriptor[i]!=scratch.descriptor[i])return false;
    return identity(scratch,seq,epoch);
}
// Retain the original non-mutating-on-failure interface for external callers.
inline bool snapshot(const volatile Mailbox& m,uint32_t seq,uint32_t epoch,Frame& f){
    Frame tmp;
    if(!snapshot_scratch(m,seq,epoch,tmp))return false;
    f=tmp;return true;
}
enum class ProducerState:uint8_t { Cold, Idle, Prepared, Outstanding, Fault };
class Producer {
    volatile Mailbox& m_;uint32_t seq_=0,epoch_=0;ProducerState state_=ProducerState::Cold;
public:
    explicit Producer(volatile Mailbox& m):m_(m){}
    Producer(const Producer&)=delete;Producer& operator=(const Producer&)=delete;
    ProducerState state()const{return state_;}
    void fault(){state_=ProducerState::Fault;} // no writes with uncertain ownership
    bool initialize(bool cold_exclusive){
        if(state_!=ProducerState::Cold||!cold_exclusive){fault();return false;}
        invalidate(m_);clear_ack(m_);state_=ProducerState::Idle;return true;
    }
    bool begin(uint32_t seq,uint32_t epoch,bool owner_and_transport_quiet){
        if(state_==ProducerState::Fault)return false;
        if(!owner_and_transport_quiet){fault();return false;}
        if((state_!=ProducerState::Idle&&state_!=ProducerState::Outstanding)||!seq||seq<=seq_||!epoch||epoch<epoch_){fault();return false;}
        if(state_==ProducerState::Outstanding&&!acknowledged(m_,seq_)){fault();return false;}
        invalidate(m_);clear_ack(m_);seq_=seq;epoch_=epoch;state_=ProducerState::Prepared;return true;
    }
    // Caller also verifies codec semantics before passing this record.
    bool publish(const Frame& f,bool complete_immutable_owned){
        if(state_!=ProducerState::Prepared||!complete_immutable_owned||!identity(f,seq_,epoch_)){fault();return false;}
        commit(m_,f);state_=ProducerState::Outstanding;return true;
    }
    bool discard(bool owned_quiet){
        if(state_!=ProducerState::Prepared||!owned_quiet){fault();return false;}
        // begin() already invalidated the previous record; no ACK for a gap.
        state_=ProducerState::Idle;return true;
    }
    bool close(bool externally_quiet){
        if(!externally_quiet||(state_!=ProducerState::Idle&&state_!=ProducerState::Outstanding)||
           (state_==ProducerState::Outstanding&&!acknowledged(m_,seq_))){fault();return false;}
        invalidate(m_);clear_ack(m_);state_=ProducerState::Idle;return true;
    }
};
// Consumer validates and copies the result into PRIVATE storage before ACK.
// Codec failure or uncertain ownership is sticky. No ACK on invalid data.
class Consumer {
    volatile Mailbox& m_;uint32_t last_=0;bool fault_=false;
public:
    explicit Consumer(volatile Mailbox& m):m_(m){}
    Consumer(const Consumer&)=delete;Consumer& operator=(const Consumer&)=delete;
    bool faulted()const{return fault_;}
    template<class ValidateAndCopy>
    bool collect(uint32_t seq,uint32_t epoch,bool legacy_complete_and_quiet,ValidateAndCopy accept){
        if(fault_)return false;
        if(!legacy_complete_and_quiet||!seq||seq<=last_||m_.ack_sequence||m_.ack_complement){fault_=true;return false;}
        Frame f;
        if(!snapshot_scratch(m_,seq,epoch,f)||!accept(f)){fault_=true;return false;}
        // The caller's callback has returned; it may not retain shared data.
        barrier();m_.ack_complement=~seq;barrier();m_.ack_sequence=seq;barrier();last_=seq;return true;
    }
};
}}}

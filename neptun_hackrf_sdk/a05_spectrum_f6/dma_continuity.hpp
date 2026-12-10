// SPDX-License-Identifier: GPL-2.0-or-later
// Portable verification model for the pinned Mayhem four-descriptor RX ring.
// NOT a hardware driver. All inputs must be obtained from coherent hardware
// snapshots by the serialized adapter; IRQ counts alone do not prove continuity.
#pragma once
#include <cstdint>
namespace neptun_f11 {
class DmaContinuity {
public:
    static constexpr unsigned slots=4;
    struct Snapshot {
        uint32_t tick; // free-running qualified hardware clock, modulo 2^32
        unsigned next; // index of hardware next LLI, not current descriptor
        bool tc, error, enabled, source_ok;
    };
    struct Ticket {uint32_t epoch{},seq{};unsigned slot{};};
    // maximum interval must be established from measured/proven timing:
    // no full ring can pass within it, including DMA FIFO and IRQ latency.
    // A zero/unsafe timing contract must not be used by the target adapter.
    bool begin(uint32_t epoch,Snapshot arm,uint32_t max_gap){
        if(active_||fault_||!epoch||epoch<=epoch_||!max_gap||max_gap>=0x80000000u||
           arm.next!=1||arm.tc||arm.error||!arm.enabled||!arm.source_ok)return false;
        epoch_=epoch;gap_=max_gap;last_tick_=arm.tick;next_=arm.next;
        produced_=consumed_=0;active_=true;return true;
    }
    bool observe_irq(Snapshot s){
        if(!active_||!healthy(s)||!s.tc||!elapsed_ok(s.tick,last_tick_)||
           s.next!=((next_+1u)&3u)||produced_==UINT32_MAX)return fail();
        ++produced_;next_=s.next;last_tick_=s.tick;
        // With four buffers, four outstanding completed blocks means the
        // oldest is already being overwritten by the active descriptor.
        if(produced_-consumed_>=slots)return fail();
        return true;
    }
    // Before and after copy: actual hardware pointer, raw TC/error pending,
    // enabled and source integrity, plus ISR producer state. Adapter must
    // serialize each snapshot with the ISR (not lock during the whole copy).
    bool claim(Snapshot s,Ticket& out){
        if(!active_||copying_||!stable(s))return fail();
        if(consumed_==produced_)return false;
        out={epoch_,consumed_+1u,unsigned(consumed_&3u)};
        copy_seq_=produced_;copy_tick_=s.tick;copying_=true;return true;
    }
    bool commit_copy(Snapshot s,Ticket t){
        if(!active_||!copying_||t.epoch!=epoch_||t.seq!=consumed_+1u||
           t.slot!=(consumed_&3u)||!stable(s)||produced_!=copy_seq_||
           !elapsed_ok(s.tick,copy_tick_))return fail();
        ++consumed_;copying_=false;return true;
    }
    // Invalidate any frame on uncertainty. Physical release is a separate
    // CORE Lifecycle proof; this method does not grant permission to stop,
    // retune, release buffers, or clear an ownership fault.
    void invalidate(){fail();}
    bool faulted()const{return fault_;}
    uint32_t produced()const{return produced_;}
    uint32_t consumed()const{return consumed_;}
private:
    bool healthy(Snapshot s)const{return s.next<slots&&!s.error&&s.enabled&&s.source_ok;}
    bool elapsed_ok(uint32_t now,uint32_t prior)const{return now-prior<=gap_;}
    bool stable(Snapshot s)const{return healthy(s)&&!s.tc&&s.next==next_&&elapsed_ok(s.tick,last_tick_);}
    bool fail(){active_=false;copying_=false;fault_=true;return false;}
    uint32_t epoch_{},gap_{},last_tick_{},produced_{},consumed_{},copy_seq_{},copy_tick_{};
    unsigned next_{};bool active_{},copying_{},fault_{};
};
}

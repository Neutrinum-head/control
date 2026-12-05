// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <limits>
namespace neptun_indicator::session_gate {
// Portable lab resource ownership policy. Reports are supplied by the real
// serialized owner; the policy does not measure hardware or assert readiness.
enum Resource:uint8_t { Image=1, Transport=2, Audio=4 };
constexpr uint8_t all_resources=Image|Transport|Audio;
enum class State:uint8_t { Idle, Starting, Ready, Stopping, Fault };
struct Report {
    uint64_t epoch;
    uint8_t acquired;
    uint8_t ready;
    uint8_t quiet;
    uint8_t retired;
};
class Gate {
public:
    State state() const{return state_;}
    uint64_t epoch() const{return epoch_;}
    uint8_t requested() const{return requested_;}
    bool editable() const{return state_==State::Idle;}
    bool usable() const{return state_==State::Ready;}
    bool begin(uint8_t resources){
        if(!editable()||!resources||(resources&~all_resources)||
           (resources&(Image|Transport))!=(Image|Transport)||
           epoch_==std::numeric_limits<uint64_t>::max())return false;
        ++epoch_;requested_=resources;acquired_=ready_=quiet_=retired_=0;
        state_=State::Starting;return true;
    }
    bool observe(Report r){
        if(state_==State::Idle||r.epoch!=epoch_)return false;
        if(((r.acquired|r.ready|r.quiet|r.retired)&~requested_)||
           (r.ready&~r.acquired)||(r.retired&~r.quiet)||
           (r.ready&r.retired)||(acquired_&~r.acquired)||(retired_&~r.retired)){
            state_=State::Fault;return false;
        }
        if(state_==State::Starting||state_==State::Ready){
            if(r.retired||(ready_&~r.ready)){
                state_=State::Fault;return false;
            }
            acquired_=r.acquired;ready_=r.ready;quiet_=r.quiet;retired_=0;
            if(ready_==requested_)state_=State::Ready;
            return true;
        }
        // Only retirement plus physical quiet, for every requested resource,
        // including those never acquired, authorizes closing the session.
        // Once stop begins, readiness cannot restart the session.
        acquired_=r.acquired;ready_=r.ready;quiet_=r.quiet;retired_=r.retired;
        return true;
    }
    bool stop(){
        if(state_!=State::Starting&&state_!=State::Ready)return false;
        state_=State::Stopping;quiet_=retired_=0;return true;
    }
    bool fault(){
        if(state_==State::Idle)return false;
        state_=State::Fault;quiet_=retired_=0;return true;
    }
    bool close(){
        if(state_!=State::Stopping&&state_!=State::Fault)return false;
        if(ready_||quiet_!=requested_||retired_!=requested_)return false;
        requested_=acquired_=ready_=quiet_=retired_=0;state_=State::Idle;return true;
    }
private:
    uint64_t epoch_{};
    uint8_t requested_{},acquired_{},ready_{},quiet_{},retired_{};
    State state_{State::Idle};
};
}

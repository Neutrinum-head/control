// SPDX-License-Identifier: GPL-2.0-or-later
#include "audio_service.hpp"
#include <cassert>
#include <cstdio>
using namespace neptun_indicator::audio_service;
struct Mock{
    unsigned calls{};bool ok=true;
    bool begin(){++calls;return ok;}
    bool tone(uint32_t hz,uint32_t rate){assert(valid_tone(hz,rate));++calls;return ok;}
    bool silence(){++calls;return ok;}
    bool stop(){++calls;return ok;}
    bool release(){++calls;return ok;}
};
int main(){
    Mock b;Service<Mock> s(b);
    const Lease yes{true,true,true,true},no{};
    assert(s.begin(no,24000)==Result::Rejected&&b.calls==0);
    assert(s.begin(yes,1)==Result::Rejected&&b.calls==0);
    assert(s.tone(yes,440)==Result::Rejected&&b.calls==0);
    assert(s.begin(yes,24000)==Result::Ok&&s.state()==State::Silent);
    assert(s.tone(yes,0)==Result::Rejected&&s.tone(yes,12000)==Result::Rejected);
    assert(s.tone(no,440)==Result::Rejected&&b.calls==1);
    assert(s.tone(yes,440)==Result::Ok&&s.state()==State::Tone);
    assert(s.silence(yes)==Result::Ok&&s.state()==State::Silent);
    assert(s.release(yes,true)==Result::Rejected);
    assert(s.stop(yes)==Result::Ok&&s.state()==State::Stopping);
    assert(s.release(yes,false)==Result::Rejected&&b.calls==4);
    assert(s.tone(yes,440)==Result::Rejected);
    assert(s.release(yes,true)==Result::Ok&&s.state()==State::Idle&&s.rate()==0&&b.calls==5);
    assert(s.begin(yes,48000)==Result::Ok);
    b.ok=false;assert(s.tone(yes,440)==Result::HardwareFault&&s.state()==State::Fault);
    assert(s.begin(yes,24000)==Result::Rejected);
    b.ok=true;assert(s.stop(yes)==Result::Ok);
    assert(s.release(yes,true)==Result::Ok);
    std::puts("A08_AUDIO_SERVICE_HOST_PASS MOCK_ONLY");
}

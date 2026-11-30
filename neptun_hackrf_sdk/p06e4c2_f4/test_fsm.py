#!/usr/bin/env python3
"""Compile and test the exact FSM extracted from the production translation unit."""
import pathlib,subprocess,tempfile
source=pathlib.Path(__file__).with_name("main.cpp").read_text()
assert source.count("// FSM_BEGIN")==source.count("// FSM_END")==1
fsm=source.split("// FSM_BEGIN",1)[1].split("// FSM_END",1)[0]
harness=r'''
#include <cassert>
#include <cstring>
#include <cstdio>
#include <cstdint>
#include <initializer_list>
int main(){
    using S=LabState;using E=LabEvent;using A=LabAction;
    // Rows: Cold Armed Cancelled Blocked Wait Live Error Stopped.
    // Columns: Start Stop SampleValid SampleInvalid Timeout ModeChanged.
    const S expected[8][6]={
      {S::Armed,S::Cold,S::Cold,S::Cold,S::Cold,S::Cold},
      {S::Wait,S::Cancelled,S::Armed,S::Armed,S::Armed,S::Armed},
      {S::Armed,S::Cancelled,S::Cancelled,S::Cancelled,S::Cancelled,S::Cancelled},
      {S::Blocked,S::Blocked,S::Blocked,S::Blocked,S::Blocked,S::Blocked},
      {S::Wait,S::Stopped,S::Live,S::Wait,S::Error,S::Error},
      {S::Live,S::Stopped,S::Live,S::Error,S::Error,S::Error},
      {S::Error,S::Error,S::Error,S::Error,S::Error,S::Error},
      {S::Stopped,S::Stopped,S::Stopped,S::Stopped,S::Stopped,S::Stopped}
    };
    const char* labels[]={"F4 COLD BOOT ONLY","F4 ARMED","F4 ARM CANCELLED","F4 POWER CYCLE FIRST",
       "F4 WAIT SAMPLE","F4 SAMPLE OK","F4 TELEMETRY ERROR","F4 STOPPED"};
    const char* notes[]={"START TO ARM","START CONFIRM / STOP CANCEL","START TO ARM AGAIN","EXIT THEN POWER OFF/ON",
       "WAIT UP TO 5 SEC","STOP OR EXIT","START NEXT / POWER OFF","EXIT THEN POWER OFF/ON"};
    unsigned tests=0;
    assert(std::strcmp(state_text(static_cast<S>(99)),"F4 STATE ERROR")==0);++tests;
    assert(std::strcmp(state_note(static_cast<S>(99)),"POWER OFF")==0);++tests;
    for(int s=0;s<8;++s){
      assert(std::strcmp(state_text(static_cast<S>(s)),labels[s])==0);
      assert(std::strcmp(state_note(static_cast<S>(s)),notes[s])==0);
      assert(std::strlen(state_note(static_cast<S>(s)))<=29);
      ++tests;
      for(int e=0;e<6;++e)for(int busy=0;busy<2;++busy){
        auto t=transition(static_cast<S>(s),static_cast<E>(e),busy);
        auto want=expected[s][e];
        auto act=A::None;
        if(e==0 && busy && s<=2)want=S::Blocked;
        if(e==0 && !busy && s==1)act=A::Launch;
        if(e==1 && s>=4 && s<=5)act=A::Shutdown;
        assert(t.state==want && t.action==act);
        ++tests;
      }
    }
    // Full cancel/rearm/start/stop/restart rejection sequence.
    S s=S::Cold;unsigned launches=0,stops=0;
    const E events[]={E::Start,E::Stop,E::Start,E::Start,E::SampleValid,E::Start,E::Stop,E::Stop,E::Start};
    const S states[]={S::Armed,S::Cancelled,S::Armed,S::Wait,S::Live,S::Live,S::Stopped,S::Stopped,S::Stopped};
    for(unsigned i=0;i<9;++i){
      auto t=transition(s,events[i]);s=t.state;
      launches+=t.action==A::Launch;stops+=t.action==A::Shutdown;
      assert(s==states[i]);++tests;
    }
    assert(launches==1 && stops==1);++tests;

    // Exact production classifier: all combinations of the five F3 validity predicates.
    for(unsigned mask=0;mask<32;++mask){
      RawSample raw{(mask&4)?UINT32_MAX:125296u,(mask&8)?65535u:960u,
                    (mask&16)?255u:0u,(mask&2)?0u:1u,(mask&1)?0u:1u,0};
      assert(invalid_mask(raw)==mask);++tests;
      for(auto phase:{S::Wait,S::Live})for(bool expired:{false,true}){
        auto d=decide(phase,raw,expired);
        auto reason=Failure::None;auto ev=E::SampleValid;
        if(mask&1){reason=Failure::Mode;ev=E::ModeChanged;}
        else if(mask){
          if(phase==S::Wait&&expired){reason=Failure::Timeout;ev=E::Timeout;}
          else{ev=E::SampleInvalid;if(phase==S::Live)reason=Failure::Invalid;}
        }
        assert(d.mask==mask && d.reason==reason && d.event==ev);++tests;
        auto tr=transition(phase,d.event);
        assert((tr.state==S::Error)==(reason!=Failure::None));++tests;
      }
    }
    RawSample good{125296,960,0,1,1,0},bad{UINT32_MAX,65535,255,0,1,65};
    Diagnostic rec{};
    rec.observe(S::Wait,bad,1,decide(S::Wait,bad,false));
    assert(rec.good_count==0&&rec.reason==Failure::None);++tests;
    rec.observe(S::Wait,good,1000,decide(S::Wait,good,false));
    rec.observe(S::Live,good,1250,decide(S::Live,good,false));
    assert(rec.good_count==2&&rec.good_tick==1250);++tests;
    rec.observe(S::Live,bad,1500,decide(S::Live,bad,false));
    assert(rec.reason==Failure::Invalid&&rec.mask==30&&rec.phase==5&&rec.bad_tick==1500);++tests;
    assert(rec.bad.core==UINT32_MAX&&rec.bad.words==65535&&rec.bad.cpu==255&&rec.bad.panic==65);++tests;
    rec.observe(S::Live,good,1750,decide(S::Live,good,false));
    rec.observe(S::Live,bad,2000,decide(S::Live,bad,false));
    assert(rec.good_count==2&&rec.good_tick==1250&&rec.bad_tick==1500&&rec.good.core==125296);++tests;
    Diagnostic timeout{};
    timeout.observe(S::Wait,bad,5000,decide(S::Wait,bad,true));
    assert(timeout.reason==Failure::Timeout&&timeout.good_count==0&&timeout.phase==4);++tests;
    RawSample zero{0,1024,100,1,1,0};
    assert(invalid_mask(zero)==4);++tests;
    RawSample edge{125320,1024,100,1,1,0};
    assert(invalid_mask(edge)==0);++tests;
    edge.core=125321;
    assert(invalid_mask(edge)==4);++tests;
    edge.core=1;
    assert(invalid_mask(edge)==0);++tests;
    for(const auto& page:diag_text){
      assert(std::strlen(page.title)<=29);++tests;
      for(const auto& label:page.labels){assert(std::strlen(label)<=19);++tests;}
    }
    std::printf("FSM + DIAGNOSTIC HOST PASS: %u checks\n",tests);
}
'''
with tempfile.TemporaryDirectory(prefix="neptun-fsm-") as d:
    p=pathlib.Path(d)/"test.cpp"
    p.write_text("#include <cstdint>\n"+fsm+harness)
    exe=pathlib.Path(d)/"test"
    subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror",str(p),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)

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
      {S::Error,S::Stopped,S::Error,S::Error,S::Error,S::Error},
      {S::Stopped,S::Stopped,S::Stopped,S::Stopped,S::Stopped,S::Stopped}
    };
    const char* labels[]={"F3 COLD BOOT ONLY","F3 ARMED","F3 ARM CANCELLED","F3 POWER CYCLE FIRST",
       "F3 WAIT SAMPLE","F3 SAMPLE OK","F3 TELEMETRY ERROR","F3 STOPPED"};
    const char* notes[]={"START TO ARM","START CONFIRM / STOP CANCEL","START TO ARM AGAIN","EXIT THEN POWER OFF/ON",
       "WAIT UP TO 5 SEC","STOP OR EXIT","POWER OFF - END TEST","EXIT THEN POWER OFF/ON"};
    unsigned tests=0;
    assert(std::strcmp(state_text(static_cast<S>(99)),"F3 STATE ERROR")==0);++tests;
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
        if(e==1 && s>=4 && s<=6)act=A::Shutdown;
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
    std::printf("FSM HOST PASS: %u checks\n",tests);
}
'''
with tempfile.TemporaryDirectory(prefix="neptun-fsm-") as d:
    p=pathlib.Path(d)/"test.cpp"
    p.write_text(fsm+harness)
    exe=pathlib.Path(d)/"test"
    subprocess.run(["g++","-std=c++17","-Wall","-Wextra","-Werror",str(p),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)

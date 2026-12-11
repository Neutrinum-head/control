// SPDX-License-Identifier: GPL-2.0-or-later
#include "model.hpp"
#include <cassert>
#include <iostream>
#include <limits>
using namespace neptun_hunter;
int main() {
    const Context learn{1,9,1}, run{2,9,1};
    const SettingsKey key{9,11};
    Sample baseline{{learn,{6000000000ULL,6010000000ULL,true},10,
                      6001000000ULL,-60000,Unit::Dbfs,Calibration::Uncalibrated,Quality::Complete},key,false};
    Sample current=baseline;
    current.observation.context=run;
    current.observation.capture_tick=20;
    Sample storage[2]{};
    Reference ref(storage,2);
    assert(ref.compare(current,run,key,20,0,1000)==Change::Unknown);
    assert(ref.commit(&baseline,1,learn,key,10,0,1));
    assert(ref.count()==1 && ref.revision()==1);
    assert(ref.compare(current,run,key,20,0,1000)==Change::Quiet);
    current.present=true;
    assert(ref.compare(current,run,key,20,0,1000)==Change::New);
    assert(ref.compare(current,run,key,21,0,1000)==Change::NotObserved);
    assert(ref.compare(current,run,{9,12},20,0,1000)==Change::Incompatible);
    assert(!ref.commit(&current,1,run,key,21,0,2));
    assert(ref.revision()==1);
    assert(ref.compare(current,run,key,20,0,1000)==Change::New);
    assert(!ref.commit(&baseline,1,learn,key,10,0,1));
    baseline.present=true;
    assert(ref.commit(&baseline,1,learn,key,10,0,2));
    assert(ref.compare(current,run,key,20,0,1000)==Change::Known);
    current.observation.level_millidb+=1000;
    assert(ref.compare(current,run,key,20,0,1000)==Change::Known);
    ++current.observation.level_millidb;
    assert(ref.compare(current,run,key,20,0,1000)==Change::Changed);
    current.present=false;
    assert(ref.compare(current,run,key,20,0,1000)==Change::Inactive);
    current.observation.quality=Quality::NoData;
    assert(ref.compare(current,run,key,20,0,1000)==Change::NotObserved);
    current.observation.quality=Quality::Complete;
    current.observation.coverage.qualified=false;
    assert(ref.compare(current,run,key,20,0,1000)==Change::NotObserved);
    current.observation.coverage.qualified=true;
    --current.observation.coverage.lo_hz;
    assert(ref.compare(current,run,key,20,0,1000)==Change::Unknown);
    ++current.observation.coverage.lo_hz;
    current.observation.unit=Unit::Dbm;
    current.observation.calibration=Calibration::Qualified;
    assert(ref.compare(current,run,key,20,0,1000)==Change::Incompatible);
    Sample duplicate[2]{baseline,baseline};
    assert(!ref.commit(duplicate,2,learn,key,10,0,3));
    assert(ref.revision()==2);
    assert(!ref.commit(duplicate,3,learn,key,10,0,3));
    baseline.observation.level_millidb=std::numeric_limits<int32_t>::min();
    assert(ref.commit(&baseline,1,learn,key,10,0,3));
    current=baseline; current.observation.context=run;current.observation.capture_tick=20;
    current.observation.level_millidb=std::numeric_limits<int32_t>::max();
    assert(ref.compare(current,run,key,20,0,UINT32_MAX-1)==Change::Changed);
    assert(ref.compare(current,run,key,20,0,UINT32_MAX)==Change::Known);
    HistoryEntry log[1]{};
    History history(log,1);
    assert(history.append({current.observation,Change::Known,ref.revision()}));
    assert(!history.append({current.observation,Change::New,ref.revision()}));
    assert(history.at(0)->change==Change::Known && history.at(1)==nullptr);
    history.clear(); assert(history.size()==0 && history.capacity()==1);
    Session session;
    assert(!session.start_ack(run,true));
    assert(session.request_start(learn));
    assert(!session.live(learn));
    assert(!session.start_ack(run,true));
    assert(session.start_ack(learn,true) && session.live(learn));
    assert(session.request_stop() && !session.live(learn));
    assert(!session.stop_ack(learn,false) && session.state()==RunState::Fault);
    assert(!session.recover(false));
    assert(session.recover(true));
    assert(!session.request_start(learn));
    assert(session.request_start(run));
    assert(session.request_stop());
    assert(session.stop_ack(run,true));
    ScanGrid grid;
    assert(grid.configure(100000,6000000000LL,7100000000LL,20000000,256,10000000));
    ScanTile first{}, last{};
    assert(grid.tile(0,first) && grid.tile(grid.count()-1,last));
    assert(first.low_hz==100000 && last.high_hz==6000000000LL);
    assert(last.center_hz>4294967296LL);
    std::cout<<"HUNTER_OFFLINE_MODEL_PASS sizeof(Sample)="<<sizeof(Sample)
             <<" sizeof(HistoryEntry)="<<sizeof(HistoryEntry)<<"\n";
}

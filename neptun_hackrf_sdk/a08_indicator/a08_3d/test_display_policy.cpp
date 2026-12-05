// SPDX-License-Identifier: GPL-2.0-or-later
#include "display_policy.hpp"
#include <cstdlib>
#include <iostream>
#include <limits>
namespace p=neptun_indicator::policy;
static unsigned checks=0;
static void check(bool b,const char* name){++checks;if(!b){std::cerr<<"FAIL "<<name<<" "<<checks<<"\n";std::exit(1);}}
static bool near(double a,double b){return std::abs(a-b)<1e-8;}
static p::Observation obs(double power=100,double activity=0,double sec=0.1){
    return {1,sec,power,activity,true,true,true,false};
}
static void background(){
    p::AutoBackground a;const p::Response r{2,0.5};
    auto o=obs();check(!a.level(o).valid,"unlearned");
    check(a.update(o,r)&&near(a.power(),100),"initial");
    o.power=200;o.qualified_background=false;
    check(!a.update(o,r)&&near(a.power(),100),"unqualified freeze");
    check(near(a.level(o).db,10*std::log10(2.0)),"relative");
    o.qualified_background=true;o.seconds=2;
    check(a.update(o,r)&&near(a.power(),200-100*std::exp(-1.0)),"rise");
    double old=a.power();o.power=50;o.seconds=0.5;
    check(a.update(o,r)&&near(a.power(),50+(old-50)*std::exp(-1.0)),"fall");
    old=a.power();o.rail_hit=true;check(!a.update(o,r)&&!a.level(o).valid&&near(a.power(),old),"rail");
    o.rail_hit=false;o.generation=2;check(!a.update(o,r)&&!a.level(o).valid,"generation");
    a.reset();check(a.update(o,r)&&near(a.power(),50),"explicit reset");
    o.power=0;check(!a.update(o,r)&&!a.level(o).valid,"zero");
    o.power=std::numeric_limits<double>::quiet_NaN();check(!a.update(o,r),"NaN");
}
static void frozen(){
    p::FrozenReference f;const p::CompareConfig c{6,1};
    auto o=obs();check(!f.freeze()&&!f.compare(o,c).valid,"empty");
    check(f.learn(o),"first");
    o.power=200;o.seconds=0.3;check(f.learn(o)&&near(f.power(),175),"duration weighted");
    check(f.freeze()&&f.frozen(),"freeze");
    o.power=175*4;check(!f.learn(o)&&near(f.power(),175),"frozen baseline");
    check(f.compare(o,c).outside,"positive step");
    o.power=175*std::pow(10.0,0.55);check(f.compare(o,c).outside,"hysteresis");
    o.contiguous=false;check(!f.compare(o,c).outside,"gap clears history");
    o.contiguous=true;o.power=175/4;check(f.compare(o,c).outside,"negative step");
    o.power=175;check(!f.compare(o,c).outside,"release");
    o.power=700;check(f.compare(o,c).outside,"new step");
    f.missing();o.power=175*std::pow(10.0,0.55);
    check(!f.compare(o,c).outside,"missing clears history");
    o.generation=2;check(!f.compare(o,c).valid&&near(f.power(),175),"generation frozen");
    f.reset();check(f.learn(o)&&f.freeze(),"relearn");
    o.valid=false;check(!f.compare(o,c).valid,"invalid");
    o.valid=true;o.rail_hit=true;check(!f.compare(o,c).valid,"rail");
    check(!f.compare(o,{1,1}).valid,"invalid comparator");
}
static void peak(){
    p::DisplayPeak p;const p::PeakConfig c{0.05,0.1};
    auto o=obs(100,10,0.01);
    check(p.update(o,c)&&near(p.value().value,10),"initial");
    o.activity=0;o.seconds=0.03;
    check(p.update(o,c)&&near(p.value().value,10)&&near(p.value().remaining,0.02),"hold");
    check(p.update(o,c)&&near(p.value().remaining,0)&&near(p.value().value,10*std::exp(-0.1)),"partial hold");
    o.seconds=0.1;check(p.update(o,c)&&near(p.value().value,10*std::exp(-1.1)),"release");
    o.activity=20;check(p.update(o,c)&&near(p.value().value,20)&&near(p.value().remaining,0.05),"new peak");
    o.activity=1;o.contiguous=false;check(p.update(o,c)&&near(p.value().value,1),"gap reset");
    o.contiguous=true;o.generation=2;o.activity=0.5;check(p.update(o,c)&&near(p.value().value,0.5),"generation reset");
    check(!p.update(o,{-1,0.1})&&near(p.value().value,0.5),"invalid config atomic");
    o.valid=false;check(!p.update(o,c)&&!p.value().valid,"invalid observation");
    o.valid=true;check(p.update(o,c),"resume");p.missing();check(!p.value().valid,"missing");
}
int main(){background();frozen();peak();std::cout<<"NEPTUN_A08_3D_HOST_PASS checks="<<checks<<" SYNTHETIC_ONLY\n";}

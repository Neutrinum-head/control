// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "adaptive_noise.hpp"
#include "band_plan.hpp"
#include "gain_step.hpp"
#include <cstddef>
#include <cstring>
#include <type_traits>
namespace neptun_indicator::rf_observation {
// This key describes the actual RF/DSP configuration, not the preferred one.
struct Context {
    uint64_t center{};
    uint32_t rate{},width{},response_id{};
    int16_t enbw_db10{};
    uint8_t lna{},vga{},amp{},dc{};
};
inline bool valid(const Context& c){
    return c.center<=band_plan::max_hz&&(c.rate==5000000||c.rate==10000000||c.rate==20000000)&&
        c.width&&c.width<=c.rate/2&&c.response_id&&c.enbw_db10>=0&&c.enbw_db10<=900&&
        c.lna<=40&&c.lna%8==0&&c.vga<=62&&c.vga%2==0&&c.amp<=1&&c.dc<=2;
}
// Only named fields, never tail padding. The contiguous prefix is
// verified for the actual target ABI before selecting the compact path.
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
static_assert(std::is_standard_layout<Context>::value&&
    offsetof(Context,center)==0&&offsetof(Context,rate)==8&&
    offsetof(Context,width)==12&&offsetof(Context,response_id)==16&&
    offsetof(Context,enbw_db10)==20&&offsetof(Context,lna)==22&&
    offsetof(Context,vga)==23&&offsetof(Context,amp)==24&&
    offsetof(Context,dc)==25,"exact RF context fields");
#endif
#if defined(__ARM_ARCH_6M__)
__attribute__((noipa))
#endif
inline bool same(const Context& a,const Context& b){
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    return std::memcmp(&a,&b,26)==0;
#else
    return a.center==b.center&&a.rate==b.rate&&a.width==b.width&&a.response_id==b.response_id&&
        a.enbw_db10==b.enbw_db10&&a.lna==b.lna&&a.vga==b.vga&&a.amp==b.amp&&a.dc==b.dc;
#endif
}
// Source is a typed immutable array, not a raw strided pointer.
// Both existing Context arrays and the native PlanPoint records use the
// same validation and snapshot path; no temporary Context[] allocation.
inline const Context& plan_context(const Context& c){return c;}
template<class T> inline const Context& plan_context(const T& p){
    static_assert(std::is_same<decltype(p.context),Context>::value,"typed RF context member");
    return p.context;
}
inline bool disjoint_bytes(const void* a,size_t an,const void* b,size_t bn){
    if(!a||!b||!an||!bn)return false;
    const auto x=reinterpret_cast<uintptr_t>(a),y=reinterpret_cast<uintptr_t>(b);
    return x<=y?y-x>=an:x-y>=bn;
}
struct Observation {
    Context context;
    uint64_t epoch{},sequence{};
    uint16_t rails{};
    bool fresh{};
};
inline bool usable(const Observation& o){return o.fresh&&o.epoch&&o.sequence&&!o.rails&&valid(o.context);}
inline bool same_capture(const Observation& a,const Observation& b){
    return usable(a)&&usable(b)&&a.epoch==b.epoch&&a.sequence==b.sequence&&same(a.context,b.context);
}
struct Calibration {
    Context context;
    int16_t density_db10{};
    bool terminated{},complete{};
};
inline bool matches(const Calibration& c,const Observation& o){
    return c.terminated&&c.complete&&adaptive_noise::density_valid(c.density_db10)&&usable(o)&&same(c.context,o.context);
}
// A measured gain difference is admissible only for matching geometry,
// response, RF amp and offset policy; LNA/VGA may differ. This is not
// derived from the terminated noise level or nominal amplifier gain.
struct GainTransfer {
    Context from,to;
    int16_t measured_delta_db10{};
    bool qualified{};
};
inline bool apply(const GainTransfer& g,const Observation& before,const Observation& after,int16_t db,int16_t& corrected){
    if(!g.qualified||!usable(before)||!usable(after)||!same(g.from,before.context)||!same(g.to,after.context)||
       before.epoch!=after.epoch||before.sequence>=after.sequence||db<-1600||db>31)return false;
    const auto& a=g.from;const auto& b=g.to;
    if(a.center!=b.center||a.rate!=b.rate||a.width!=b.width||a.response_id!=b.response_id||
       a.enbw_db10!=b.enbw_db10||a.amp!=b.amp||a.dc!=b.dc||
       g.measured_delta_db10<-1020||g.measured_delta_db10>1020)return false;
    corrected=int16_t(int(db)-g.measured_delta_db10);return true;
}
inline bool relative(const Observation& signal,const Observation& reference,adaptive_noise::Estimate floor,int16_t total,int16_t& out){
    return same_capture(signal,reference)&&adaptive_noise::excess(floor,total,signal.context.enbw_db10,out);
}
// One observation, distinct reference planes. Terminated receiver noise
// is NOT environmental noise. Neither difference is a signal-only SNR.
struct NoiseFrame {
    Observation observation{};
    adaptive_noise::Estimate density{adaptive_noise::Status::Invalid,adaptive_noise::unavailable};
    int16_t total_db10{adaptive_noise::unavailable};
    bool background_qualified{}; // independent qualification, not side agreement alone
};
struct NoiseResult {
    int16_t receiver_excess{adaptive_noise::unavailable};
    int16_t environmental_excess{adaptive_noise::unavailable};
    bool receiver_valid{},environment_valid{};
};
inline bool density_ready(const NoiseFrame& f){
    return usable(f.observation)&&f.density.status==adaptive_noise::Status::Ready&&
        adaptive_noise::density_valid(f.density.density);
}
inline NoiseResult evaluate(const NoiseFrame& f,const Calibration* terminated){
    NoiseResult out{};
    if(!usable(f.observation))return out;
    const auto enbw=f.observation.context.enbw_db10;
    if(terminated&&matches(*terminated,f.observation))
        out.receiver_valid=adaptive_noise::excess({adaptive_noise::Status::Ready,terminated->density_db10},
            f.total_db10,enbw,out.receiver_excess);
    if(f.background_qualified&&density_ready(f))
        out.environment_valid=adaptive_noise::excess(f.density,f.total_db10,enbw,out.environmental_excess);
    return out;
}
// Global session model: snapshot the plan into the caller-owned staging
// records before accepting observations. The input plan can then be
// reused by its owner; the active calibration table must remain separate.
// No profile ID or per-channel calibration. Only complete runs export.
// No automatic claim of termination, passband or response qualification.
class GlobalSession {
public:
    static constexpr unsigned required=32;
    enum class Result:uint8_t {Rejected,Accepted,ContextComplete,Complete,Unstable};
    bool begin(const Context* plan,Calibration* staged,unsigned count,
               uint64_t epoch,bool confirmed_50ohm,unsigned max_spread_db10){
        return begin_from(plan,staged,count,epoch,confirmed_50ohm,max_spread_db10);
    }
    template<class T>
    bool begin_from(const T* plan,Calibration* staged,unsigned count,
                    uint64_t epoch,bool confirmed_50ohm,unsigned max_spread_db10){
        cancel();
        if(!plan||!staged||!count||!epoch||!confirmed_50ohm||
           !max_spread_db10||max_spread_db10>300)return false;
        if(count>SIZE_MAX/sizeof(T)||count>SIZE_MAX/sizeof(Calibration))return false;
        if(!disjoint_bytes(plan,size_t(count)*sizeof(T),staged,size_t(count)*sizeof(Calibration)))return false;
        // Validate the complete plan before modifying any staged bytes.
        for(unsigned i=0;i<count;++i){
            const auto& c=plan_context(plan[i]);
            if(!valid(c))return false;
            for(unsigned j=0;j<i;++j)if(same(c,plan_context(plan[j])))return false;
        }
        staged_=staged;count_=count;epoch_=epoch;spread_=max_spread_db10;
        for(unsigned i=0;i<count_;++i)staged_[i]={plan_context(plan[i]),0,false,false};
        return true;
    }
    void cancel(){staged_=nullptr;count_=index_=used_=spread_=0;epoch_=sequence_=0;boundary_=false;}
    // A new physical image epoch may start only after completing one
    // context and retiring its exclusive RX owner. No replay across epochs.
    bool rebind(uint64_t epoch,bool owner_idle){
        if(!owner_idle||!active()||!boundary_||epoch<=epoch_)return false;
        epoch_=epoch;sequence_=0;boundary_=false;return true;
    }
    bool active()const{return staged_&&index_<count_;}
    bool ready()const{return staged_&&index_==count_;}
    unsigned completed()const{return index_;}
    unsigned samples()const{return used_;}
    const Context* next()const{return active()?&staged_[index_].context:nullptr;}
    Result observe(const NoiseFrame& f){
        if(!active()||f.observation.epoch!=epoch_||f.observation.sequence<=sequence_)return Result::Rejected;
        // Never reuse a rejected generation/sequence as a fresh frame.
        sequence_=f.observation.sequence;boundary_=false;
        if(!density_ready(f)||!same(f.observation.context,staged_[index_].context)){
            used_=0;return Result::Rejected;
        }
        const int16_t x=f.density.density;
        unsigned j=used_++;
        while(j&&values_[j-1]>x){values_[j]=values_[j-1];--j;}
        values_[j]=x;
        if(unsigned(int(values_[used_-1])-values_[0])>spread_){
            used_=0;return Result::Unstable;
        }
        if(used_<required)return Result::Accepted;
        // Median in the measured log-density domain, not an arithmetic
        // mean of linear power. A robust representative reference only.
        const int16_t mid=int16_t((int(values_[required/2-1])+values_[required/2])/2);
        auto& result=staged_[index_];
        result.density_db10=mid;result.terminated=result.complete=true;
        used_=0;++index_;boundary_=active();
        return ready()?Result::Complete:Result::ContextComplete;
    }
    // The caller must persist a full checked table transactionally before
    // publishing it as the active calibration. No partial export.
    const Calibration* complete_table(unsigned& count)const{
        count=ready()?count_:0;return ready()?staged_:nullptr;
    }
private:
    Calibration* staged_{};
    unsigned count_{},index_{},used_{},spread_{};
    uint64_t epoch_{},sequence_{};
    bool boundary_{};
    int16_t values_[required]{};
};
inline const Calibration* find(const Calibration* table,unsigned count,const Observation& o){
    if(!table)return nullptr;
    for(unsigned i=0;i<count;++i)if(matches(table[i],o))return table+i;
    return nullptr;
}
}

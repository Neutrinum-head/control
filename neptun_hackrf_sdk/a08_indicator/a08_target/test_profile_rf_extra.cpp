#include "profile_editor.hpp"
#include "menu_routes.hpp"
#include <cassert>
#include <cstdio>
#include <climits>
#include <cstring>
namespace pe=neptun_indicator::profiles;
namespace mr=neptun_indicator::menu_routes;
namespace ns {
struct General {
    uint8_t lna{16},vga{16},amp{},rate{},dc{},average{};
    uint16_t settle_ms{20},external_att_tenths{};
    uint8_t reference{},bank{},volume{50};
#if defined(__ARM_ARCH_6M__)
    struct DefaultTag {};
    constexpr explicit General(DefaultTag) {}
    __attribute__((noipa)) General();
#endif
};

}
struct RfScalar {
    uint8_t channel_offset,global_offset;
    uint8_t step,count;
};
static_assert(offsetof(pe::Entry,rf.average)<=UINT8_MAX&&offsetof(ns::General,average)<=UINT8_MAX,"compact RF descriptor offsets");
static_assert(std::is_standard_layout<pe::Entry>::value&&std::is_standard_layout<ns::General>::value,"RF descriptor offsets");
__attribute__((section(".rodata.ui.external_app.neptun_indicator.rf_scalars"),used))
static constexpr RfScalar rf_scalars[]={
    {offsetof(pe::Entry,lna),offsetof(ns::General,lna),8,6},
    {offsetof(pe::Entry,vga),offsetof(ns::General,vga),2,32},
    {0,0,1,1}, // amp is handled as a typed boolean
    {offsetof(pe::Entry,rf.rate),offsetof(ns::General,rate),1,3},
    {offsetof(pe::Entry,rf.dc),offsetof(ns::General,dc),2,2},
    {offsetof(pe::Entry,rf.average),offsetof(ns::General,average),1,4}
};
__attribute__((section(".rodata.ui.external_app.neptun_indicator.rf_labels"),used))
static constexpr char rf_labels[]=
    "LNA dB\0"
    "VGA dB\0"
    "RF AMP\0"
    "MAX MS/s\0"
    "APP DC OFFSET\0"
    "SETTLE ms\0"
    "\0"
    "\0"
    "\0"
    "\0"
    "AVG MAX\0"
    "BAND FIT\0"
    "AVG LO dB\0"
    "AVG HI dB\0"
    "ACT LO dB\0"
    "ACT HI dB\0"
    "TONE SQUELCH\0"
    "SOUND\0"
    "MEAN I x2048\0"
    "MEAN Q x2048\0"
    "RMS2 x2048\0"
    "MAX IQ2\0"
    "RAILS/2048\0"
    "BAND dBFS\0"
    "\0"
    "\0"
    "\0"
    "\0"
    "\0"
    "\0"
    "CAL STATUS\0"
    "\0"
    "\0"
    "\0"
    "\0"
    "\0"
    "CH NO\0"
    "CH NAME\0"
    "START Hz\0"
    "STOP Hz\0"
    "MODE\0"
    "CHANNEL\0"
    "EXT ATT dB\0"
    "CAL REF\0"
    "VOLUME\0"
    "LEVEL UNITS\0"
    "VERSION\0"
    "RF DEFAULTS >\0"
    "GENERAL >\0"
    "SCALE >\0"
    "DIAG RF >\0"
    "\0"
    "CAL >\0"
    "CHANNEL >\0"
    "PROFILE >\0"
    "DSP >\0"
    "RF/DSP >\0"
    "ISS/WAIT ms\0"
    "COL/AUD ms\0"
    "GAP/SET ms\0"
    "CAP/DSP ms\0"
    "LAST Fs Hz\0"
    "REC RX/SH\0"
    "DIAG TIME >\0";
__attribute__((section(".rodata.ui.external_app.neptun_indicator.rf_label_offsets"),used))
static constexpr uint16_t rf_label_offsets[]={0,56,115,200,218,253,326,387};
static_assert(sizeof(rf_labels)==475&&sizeof(rf_label_offsets)==16,"label pool compact index");
// Independent compact 64-entry offsets are compile-time only. Prove
// every label offset including all empty slots and invalid fallbacks.
constexpr bool label_offsets_match(){
    constexpr uint16_t previous[]={0,7,14,21,30,44,54,55,56,57,58,66,75,85,95,105,115,128,134,147,160,171,179,190,200,201,202,203,204,205,206,217,218,219,220,221,222,228,236,245,253,258,266,277,285,292,304,312,326,336,344,354,355,361,371,381,387,396,408,419,430,441,452,462};
    for(unsigned i=0;i<64;++i)
        if(mr::label_at(rf_labels,rf_label_offsets,i)!=rf_labels+previous[i])return false;
    return mr::label_at(rf_labels,rf_label_offsets,64)==rf_labels+previous[35]&&
           mr::label_at(rf_labels,rf_label_offsets,UINT32_MAX)==rf_labels+previous[35];
}
static_assert(label_offsets_match(),"all 64 RF label routes preserved");

struct Harness {
  pe::Editor& e; size_t index_; bool settings_; ns::General general_;
  pe::Entry& item(){return e.draft()->entries[index_];}
    __attribute__((noipa)) unsigned rf_value(unsigned n,int delta){
        if(n==2){
            const bool on=settings_?general_.amp!=0:item().amp;
            if(delta){if(settings_)general_.amp=uint8_t(!on);else item().amp=!on;}
            return delta?!on:on;
        }
        if(n==5){
            auto& v=settings_?general_.settle_ms:item().settle_ms;
            if(delta)v=uint16_t(5*mr::bounded(v/5,delta,1,40));
            return v;
        }
        const unsigned k=n==10?5:n;
        if(k>=6)return 0;
        const auto& field=rf_scalars[k];
        auto* p=settings_?reinterpret_cast<uint8_t*>(&general_)+field.global_offset:
            reinterpret_cast<uint8_t*>(&item())+field.channel_offset;
        // The legacy AUTO (0) and OFF (1) encodings remain readable.
        // A deliberate edit cycles only between NORMAL (0) and OFFSET (2).
        if(n==4)delta&=1;
        if(delta)*p=uint8_t(field.step*mr::wrap(*p/field.step,delta,field.count));
        return *p;
    }

};
int main(){
  assert(std::strcmp(mr::label_at(rf_labels,rf_label_offsets,55),"DSP >")==0);
  pe::Entry a[6]{},b[6]{};
  pe::Profile p{}; p.name.assign("PROFILE");p.generation=5;p.revision=1;p.entries=a;p.count=p.capacity=6;
  for(unsigned j=0;j<6;++j){a[j].name.assign("LAB");a[j].settings.profile_generation=5;a[j].settings.id=j+1;a[j].settings.range={100000000,101000000};a[j].settings.max_age_us=1000000;}
  pe::Editor e;
  const auto ok=pe::Result::Ok;
  unsigned checks=0;
  for(unsigned j=0;j<6;++j){
     assert(e.begin(p,b,6,0,7000000000LL)==ok);
     Harness h{e,j,false,{}};
     const auto dc=mr::route(false,0,4),settle=mr::route(false,0,5);
     assert(mr::editable(dc)&&mr::field(dc)==4);
     assert(mr::editable(settle)&&mr::field(settle)==5);
     for(unsigned v=0;v<3;++v)for(int d:{INT_MIN,-3,-2,-1,0,1,2,3,INT_MAX}){
       b[j].rf.dc=uint8_t(v);
       const unsigned expected=(d&1)?(v==2?0:2):v;
       assert(h.rf_value(mr::field(dc),d)==expected);
       assert(h.general_.dc==0);++checks;
     }
     for(unsigned v=5;v<=200;v+=5)for(int d:{INT_MIN,-40,-1,0,1,40,INT_MAX}){
       b[j].settle_ms=uint16_t(v);
       long long next=static_cast<long long>(v/5)+d;
       unsigned expected=5u*(next<1?1:next>40?40:static_cast<unsigned>(next));
       assert(h.rf_value(mr::field(settle),d)==expected);
       assert(h.general_.settle_ms==20);++checks;
     }
     for(unsigned k=0;k<6;++k)if(k!=j){assert(b[k].rf.dc==a[k].rf.dc&&b[k].settle_ms==a[k].settle_ms);++checks;}
     b[j].rf.dc=2;b[j].settle_ms=35;
     assert(a[j].rf.dc==0&&a[j].settle_ms==20);
     assert(e.commit(p,false)==pe::Result::Running);
     assert(a[j].rf.dc==0&&a[j].settle_ms==20);
     e.cancel();assert(a[j].rf.dc==0&&a[j].settle_ms==20);
     assert(e.begin(p,b,6,0,7000000000LL)==ok);
     Harness confirmed{e,j,false,{}};
     assert(confirmed.rf_value(4,1)==2&&confirmed.rf_value(5,3)==35);
     assert(e.commit(p,true)==ok);
     assert(a[j].rf.dc==2&&a[j].settle_ms==35);checks+=6;
  }
  assert(e.begin(p,b,6,0,7000000000LL)==ok);
  Harness h{e,0,true,{}};
  assert(h.rf_value(mr::field(mr::route(true,0,4)),1)==2);
  assert(h.rf_value(mr::field(mr::route(true,0,5)),5)==45);
  for(unsigned j=0;j<6;++j)assert(b[j].rf.dc==2&&b[j].settle_ms==35);
  e.cancel();
  printf("PROFILE_RF_ISOLATION_PASS checks=%u six_channels=6 defaults_separate=1 apply_cancel=1 label_oracle=64\n",checks);
}

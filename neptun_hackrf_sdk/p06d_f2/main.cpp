// SPDX-License-Identifier: GPL-2.0-or-later
// P06D-F2: sampled M0 balance; bounded, cooperative heap tests.
#include "ui.hpp"
#include "ui_widget.hpp"
#include "ui_navigation.hpp"
#include "external_app.hpp"
#include "event_m0.hpp"
#include "ch.h"

namespace ui::external_app::neptun_ui_lab {
static_assert(CH_KERNEL_MAJOR == 2 && CH_KERNEL_MINOR == 6 && CH_KERNEL_PATCH == 8);
static_assert(CH_USE_HEAP && CH_USE_MEMCORE && !CH_USE_MALLOC_HEAP);
static_assert(sizeof(union heap_header)==8 && MEM_ALIGN_SIZE==8);
static_assert(CH_FREQUENCY==1000 && sizeof(systime_t)==4);
constexpr size_t reserve=16384, header=8, max_request=8192;
constexpr size_t max2(size_t a,size_t b){return a>b?a:b;}
struct Sample {
    size_t core,heap,fragments;
    size_t total() const {return core+heap;}
    size_t balance() const {return total()+header*fragments;}
    size_t lower() const {return max2(core>=header?core-header:0,fragments?heap/fragments:0);}
    size_t upper() const {return max2(core>=header?core-header:0,heap);}
};
constexpr bool permit(size_t total,size_t lower,size_t n){
    return n && n<=max_request && n%8==0 && total>=reserve+n+header && lower>=n;
}
static_assert(permit(28704,20296,8192));
static_assert(!permit(24576,20296,8192));
static_assert(!permit(28704,4096,8192));
static_assert(!permit(28704,20296,12288));
class AdvancedView final : public View {
public:
    explicit AdvancedView(NavigationView& nav);
    AdvancedView(const AdvancedView&)=delete;
    AdvancedView& operator=(const AdvancedView&)=delete;
    ~AdvancedView() override {running_=false; release_all();}
    std::string title() const override {return "MEM P06D-F2";}
    void focus() override {base_button.focus();}
    void on_show() override {View::on_show(); visible_=true;}
    void on_hide() override {visible_=false; if(running_){running_=false; status.set("STOP / HIDDEN");} View::on_hide();}
private:
    Sample read();
    Sample measure();
    void render(Text& row,size_t n);
    void signed_render(int32_t n);
    void refresh();
    void baseline();
    void manual(size_t n);
    bool acquire(unsigned i,size_t n);
    void release(unsigned i);
    void release_all();
    void free_manual();
    void start(size_t n);
    void stop();
    void frame();
    size_t owned() const {return lengths_[0]+lengths_[1]+lengths_[2];}
    void error(){if(errors_<999999)++errors_;}
    uint8_t* blocks_[3]{};
    size_t lengths_[3]{};
    bool visible_{false},running_{false},based_{false};
    size_t baseline_{0},minimum_{0},cycles_{0},target_{0},errors_{0};
    uint32_t last_refresh_{0};
    Text l0{{4,2,152,16},"CORE FREE"};
    Text v0{{168,2,68,16},"-------"};
    Text l1{{4,18,152,16},"HEAP FREE"};
    Text v1{{168,18,68,16},"-------"};
    Text l2{{4,34,152,16},"TOTAL FREE"};
    Text v2{{168,34,68,16},"-------"};
    Text l3{{4,50,152,16},"FRAGMENTS"};
    Text v3{{168,50,68,16},"-------"};
    Text l4{{4,66,152,16},"BAL FREE"};
    Text v4{{168,66,68,16},"-------"};
    Text l5{{4,82,152,16},"DELTA BAL"};
    Text v5{{168,82,68,16},"-------"};
    Text l6{{4,98,152,16},"MIN FREE"};
    Text v6{{168,98,68,16},"-------"};
    Text l7{{4,114,152,16},"BLOCK >= EST"};
    Text v7{{168,114,68,16},"-------"};
    Text l8{{4,130,152,16},"BLOCK <= EST"};
    Text v8{{168,130,68,16},"-------"};
    Text l9{{4,146,152,16},"OWN BYTES"};
    Text v9{{168,146,68,16},"-------"};
    Text l10{{4,162,152,16},"CYCLES"};
    Text v10{{168,162,68,16},"-------"};
    Text l11{{4,178,152,16},"ERRORS"};
    Text v11{{168,178,68,16},"-------"};
    Text status{{4,196,232,16},"PRESS BASE / F2"};
    Button b2{{4,216,74,26},"2K"};
    Button b4{{82,216,74,26},"4K"};
    Button b8{{160,216,74,26},"8K"};
    Button free_button{{4,244,74,26},"FREE"};
    Button b100{{82,244,74,26},"100 CY"};
    Button b1000{{160,244,74,26},"1000 CY"};
    Button base_button{{4,272,74,26},"BASE"};
    Button stop_button{{82,272,74,26},"STOP"};
    Button exit_button{{160,272,74,26},"EXIT"};
    MessageHandlerRegistration frame_handler{
        Message::ID::DisplayFrameSync,[this](const Message* const){frame();}
    };
};
AdvancedView::AdvancedView(NavigationView& nav) {
    add_children({&l0,&v0,&l1,&v1,&l2,&v2,&l3,&v3,&l4,&v4,&l5,&v5,&l6,&v6,&l7,&v7,&l8,&v8,&l9,&v9,&l10,&v10,&l11,&v11,&status,&b2,&b4,&b8,&free_button,&b100,&b1000,&base_button,&stop_button,&exit_button});
    b2.on_select=[this](Button&){manual(2048);};
    b4.on_select=[this](Button&){manual(4096);};
    b8.on_select=[this](Button&){manual(8192);};
    free_button.on_select=[this](Button&){free_manual();};
    b100.on_select=[this](Button&){start(100);};
    b1000.on_select=[this](Button&){start(1000);};
    base_button.on_select=[this](Button&){baseline();};
    stop_button.on_select=[this](Button&){stop();};
    exit_button.on_select=[&nav](Button&){nav.pop();};
}
Sample AdvancedView::read(){
    Sample s{};
    s.core=chCoreStatus();
    s.fragments=chHeapStatus(nullptr,&s.heap);
    return s;
}
Sample AdvancedView::measure(){
    auto s=read();
    if(based_ && s.total()<minimum_)minimum_=s.total();
    return s;
}
void AdvancedView::render(Text& row,size_t n){
    if(n>999999)n=999999;
    char d[6];
    for(int i=5;i>=0;--i){d[i]=static_cast<char>('0'+n%10);n/=10;}
    row.set(std::string_view{d,sizeof(d)});
}
void AdvancedView::signed_render(int32_t n){
    char d[7];
    d[0]=n<0?'-':'+';
    size_t v=static_cast<size_t>(n<0?-n:n);
    if(v>999999)v=999999;
    for(int i=6;i>0;--i){d[i]=static_cast<char>('0'+v%10);v/=10;}
    v5.set(std::string_view{d,sizeof(d)});
}
void AdvancedView::refresh(){
    auto s=measure();
    render(v0,s.core);render(v1,s.heap);render(v2,s.total());render(v3,s.fragments);
    render(v4,s.balance());
    if(based_){signed_render(static_cast<int32_t>(s.balance())-static_cast<int32_t>(baseline_));render(v6,minimum_);}
    else {v5.set("-------");v6.set("------");}
    render(v7,s.lower());render(v8,s.upper());render(v9,owned());render(v10,cycles_);render(v11,errors_);
}
void AdvancedView::baseline(){
    if(running_||owned()){status.set("STOP / FREE FIRST");return;}
    auto s=read();based_=true;baseline_=s.balance();minimum_=s.total();cycles_=0;
    status.set("BASE OK");refresh();
}
bool AdvancedView::acquire(unsigned i,size_t n){
    auto s=measure();
    if(blocks_[i]||!permit(s.total(),s.lower(),n)){status.set("RESERVE GUARD");return false;}
    auto p=static_cast<uint8_t*>(chHeapAlloc(nullptr,n));
    if(!p){error();status.set("ALLOC FAILED");return false;}
    blocks_[i]=p;lengths_[i]=n;
    for(size_t j=0;j<n;++j)p[j]=static_cast<uint8_t>((j^(j>>8)^i*53u)^0xa5u);
    if(measure().total()<reserve){status.set("RESERVE GUARD");return false;}
    return true;
}
void AdvancedView::release(unsigned i){
    auto p=blocks_[i];
    if(!p)return;
    for(size_t j=0;j<lengths_[i];++j){
        if(p[j]!=static_cast<uint8_t>((j^(j>>8)^i*53u)^0xa5u)){error();break;}
    }
    blocks_[i]=nullptr;lengths_[i]=0;chHeapFree(p);
}
void AdvancedView::release_all(){for(unsigned i=3;i>0;--i)release(i-1);}
void AdvancedView::manual(size_t n){
    if(running_||owned()){status.set("STOP / FREE FIRST");return;}
    if(!based_){status.set("PRESS BASE");return;}
    if(errors_){status.set("ERROR / EXIT FIRST");return;}
    if(acquire(0,n))status.set("ALLOC OK");
    else release_all();
    refresh();
}
void AdvancedView::free_manual(){
    if(running_){status.set("STOP FIRST");return;}
    auto e=errors_;release_all();status.set(e==errors_?"ALL FREE":"DATA ERROR");refresh();
}
void AdvancedView::start(size_t n){
    if(running_||owned()){status.set("STOP / FREE FIRST");return;}
    if(!based_){status.set("PRESS BASE");return;}
    if(errors_){status.set("ERROR / EXIT FIRST");return;}
    target_=n;cycles_=0;running_=true;status.set(n==100?"RUN 100":"RUN 1000");refresh();
}
void AdvancedView::stop(){
    if(running_){running_=false;status.set("STOPPED");}
    refresh();
}
void AdvancedView::frame(){
    if(!visible_)return;
    if(running_){
        // One complete bounded cycle per UI frame; no buffers survive the callback.
        auto e=errors_;
        bool ok=acquire(0,256)&&acquire(1,512)&&acquire(2,1024);
        if(ok)release(1);
        release_all();
        measure();
        if(errors_!=e){running_=false;status.set("DATA / ALLOC ERROR");}
        else if(!ok){running_=false;}
        else if(++cycles_>=target_){running_=false;status.set("CYCLES DONE");}
        if(!running_){refresh();return;}
    }
    const uint32_t now=chTimeNow();
    if(now-last_refresh_>=250u){last_refresh_=now;refresh();}
}
void initialize_app(NavigationView& nav){nav.push<AdvancedView>();}
}
extern "C" {
__attribute__((section(".external_app.app_neptun_ui_lab.application_information"),used))
application_information_t _application_information_neptun_ui_lab = {
    (uint8_t*)0, ui::external_app::neptun_ui_lab::initialize_app,
    CURRENT_HEADER_VERSION, VERSION_MD5, "NEPTUN P06D-F2",
    {0,0,0,0,0,0,0,0,0xF0,0x0F,0x10,0x08,0x10,0x08,0x10,0x08,
     0x10,0x08,0x10,0x08,0xF0,0x0F,0,0,0,0,0,0,0,0,0,0},
    ui::Color::cyan().v, app_location_t::UTILITIES,-1,{0,0,0,0},0
};
}

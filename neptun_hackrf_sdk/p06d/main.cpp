// SPDX-License-Identifier: GPL-2.0-or-later
// NEPTUN P06D: bounded default-heap diagnostics, no private allocator access.
#include "ui.hpp"
#include "ui_widget.hpp"
#include "ui_navigation.hpp"
#include "external_app.hpp"
#include "ch.h"

namespace ui::external_app::neptun_ui_lab {
static_assert(CH_KERNEL_MAJOR == 2 && CH_KERNEL_MINOR == 6 && CH_KERNEL_PATCH == 8);
static_assert(CH_USE_HEAP && CH_USE_MEMCORE && !CH_USE_MALLOC_HEAP);
static_assert(sizeof(union heap_header) == 8 && MEM_ALIGN_SIZE == 8);
constexpr size_t reserve = 16 * 1024;
constexpr size_t header = sizeof(union heap_header);
constexpr size_t cap = 999999;
constexpr size_t sizes[3] = {256,512,1024};
constexpr size_t core_payload(size_t n) { return n >= header ? n - header : 0; }
constexpr size_t max2(size_t a, size_t b) { return a > b ? a : b; }
constexpr size_t lower(size_t c,size_t h,size_t f) {
    return max2(core_payload(c),f ? h/f : 0);
}
constexpr size_t upper(size_t c,size_t h) { return max2(core_payload(c),h); }
constexpr bool permit(size_t c,size_t h,size_t f,size_t n) {
    return n && n <= 1024 && c+h >= reserve+n+header && lower(c,h,f)>=n;
}
static_assert(sizes[0]+sizes[1]+sizes[2]+3*header <= 2048);
static_assert(!permit(0,16000,1,256));
static_assert(!permit(0,18000,100,256));
static_assert(permit(20000,0,0,1024));

struct Sample { size_t core, heap, fragments; };
class MemoryLabView final : public View {
public:
    explicit MemoryLabView(NavigationView& nav);
    ~MemoryLabView() override { release_all(); }
    std::string title() const override { return "MEMORY P06D"; }
    void focus() override { sample_button.focus(); }
private:
    Sample read();
    void refresh();
    void render(Text& row,size_t n);
    bool allocate();
    void release(unsigned i);
    void release_all();
    void cycle();
    size_t owned() const;
    void error() { if (errors_ < cap) ++errors_; }
    uint8_t* blocks_[3]{};
    size_t cycles_{0}, errors_{0};
    Text heading{{8,2,224,16},"M0 HEAP / BOUNDS"};
    Text l0{{8,20,144,16},"CORE FREE"};
    Text v0{{176,20,56,16},"000000"};
    Text l1{{8,38,144,16},"HEAP FREE"};
    Text v1{{176,38,56,16},"000000"};
    Text l2{{8,56,144,16},"TOTAL FREE"};
    Text v2{{176,56,56,16},"000000"};
    Text l3{{8,74,144,16},"FRAGMENTS"};
    Text v3{{176,74,56,16},"000000"};
    Text l4{{8,92,144,16},"BLOCK >= EST"};
    Text v4{{176,92,56,16},"000000"};
    Text l5{{8,110,144,16},"BLOCK <= EST"};
    Text v5{{176,110,56,16},"000000"};
    Text l6{{8,128,144,16},"OWN BYTES"};
    Text v6{{176,128,56,16},"000000"};
    Text l7{{8,146,144,16},"CYCLES"};
    Text v7{{176,146,56,16},"000000"};
    Text l8{{8,164,144,16},"ERRORS"};
    Text v8{{176,164,56,16},"000000"};
    Text status{{8,182,224,16},"READY / P06D"};
    Button alloc_button{{8,202,108,26},"ALLOC"};
    Button mid_button{{124,202,108,26},"FREE MID"};
    Button free_button{{8,232,108,26},"FREE ALL"};
    Button cycle_button{{124,232,108,26},"CYCLE"};
    Button sample_button{{8,262,108,26},"SAMPLE"};
    Button exit_button{{124,262,108,26},"EXIT"};
};
MemoryLabView::MemoryLabView(NavigationView& nav) {
    add_children({&heading,&l0,&v0,&l1,&v1,&l2,&v2,&l3,&v3,&l4,&v4,&l5,&v5,
        &l6,&v6,&l7,&v7,&l8,&v8,&status,&alloc_button,&mid_button,&free_button,&cycle_button,&sample_button,&exit_button});
    alloc_button.on_select=[this](Button&) { if (allocate()) status.set("ALLOC OK"); refresh(); };
    mid_button.on_select=[this](Button&) {
        if(blocks_[1]) { auto e=errors_; release(1); status.set(e==errors_?"MID FREE":"DATA ERROR"); }
        else status.set("MID EMPTY");
        refresh();
    };
    free_button.on_select=[this](Button&) { auto e=errors_; release_all(); status.set(e==errors_?"ALL FREE":"DATA ERROR"); refresh(); };
    cycle_button.on_select=[this](Button&) { cycle(); refresh(); };
    sample_button.on_select=[this](Button&) { status.set("SAMPLE / P06D"); refresh(); };
    exit_button.on_select=[&nav](Button&) { nav.pop(); };
    refresh();
}
Sample MemoryLabView::read() {
    Sample s{};
    s.core=chCoreStatus();
    s.fragments=chHeapStatus(nullptr,&s.heap);
    return s;
}
size_t MemoryLabView::owned() const {
    size_t sum=0;
    for(unsigned i=0;i<3;++i) if(blocks_[i]) sum+=sizes[i];
    return sum;
}
void MemoryLabView::render(Text& row,size_t n) {
    if(n>cap) n=cap;
    char digits[6];
    for(int i=5;i>=0;--i) { digits[i]=static_cast<char>('0'+n%10); n/=10; }
    row.set(std::string_view{digits,sizeof(digits)});
}
void MemoryLabView::refresh() {
    const auto s=read();
    render(v0,s.core); render(v1,s.heap); render(v2,s.core+s.heap); render(v3,s.fragments);
    render(v4,lower(s.core,s.heap,s.fragments)); render(v5,upper(s.core,s.heap));
    render(v6,owned()); render(v7,cycles_); render(v8,errors_);
}
bool MemoryLabView::allocate() {
    if(owned()) { status.set("FREE FIRST"); return false; }
    for(unsigned i=0;i<3;++i) {
        const auto s=read();
        if(!permit(s.core,s.heap,s.fragments,sizes[i])) {
            release_all(); status.set("RESERVE GUARD"); return false;
        }
        blocks_[i]=static_cast<uint8_t*>(chHeapAlloc(nullptr,sizes[i]));
        if(!blocks_[i]) {
            error(); release_all(); status.set("ALLOC FAILED"); return false;
        }
        for(size_t j=0;j<sizes[i];++j) blocks_[i][j]=static_cast<uint8_t>((j+i*53u)^0xa5u);
    }
    return true;
}
void MemoryLabView::release(unsigned i) {
    auto* p=blocks_[i];
    if(!p) return;
    for(size_t j=0;j<sizes[i];++j) {
        if(p[j]!=static_cast<uint8_t>((j+i*53u)^0xa5u)) { error(); break; }
    }
    blocks_[i]=nullptr;
    chHeapFree(p);
}
void MemoryLabView::release_all() {
    for(unsigned i=3;i>0;--i) release(i-1);
}
void MemoryLabView::cycle() {
    if(owned()) { status.set("FREE FIRST"); return; }
    const auto before=errors_;
    if(!allocate()) return;
    release(1); release_all();
    if(errors_==before) { if(cycles_<cap) ++cycles_; status.set("CYCLE OK"); }
    else status.set("DATA ERROR");
}
void initialize_app(NavigationView& nav) { nav.push<MemoryLabView>(); }
}
extern "C" {
__attribute__((section(".external_app.app_neptun_ui_lab.application_information"),used))
application_information_t _application_information_neptun_ui_lab = {
    (uint8_t*)0, ui::external_app::neptun_ui_lab::initialize_app,
    CURRENT_HEADER_VERSION, VERSION_MD5, "NEPTUN P06D",
    {0,0,0,0,0,0,0,0,0xF0,0x0F,0x10,0x08,0x10,0x08,0x10,0x08,
     0x10,0x08,0x10,0x08,0xF0,0x0F,0,0,0,0,0,0,0,0,0,0},
    ui::Color::cyan().v, app_location_t::UTILITIES,-1,{0,0,0,0},0
};
}

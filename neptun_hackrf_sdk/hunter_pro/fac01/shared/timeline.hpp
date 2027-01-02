// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <cstring>
#include <cstddef>
#if defined(LPC43XX_M0) || defined(HP03_M0_NAMESPACE_TEST)
namespace ui::external_app::neptun_ui_lab::fac {
#else
namespace fac {
#endif
struct Order {
    uint32_t last_frame=0,last_ms=0;
    bool add(uint32_t frame,uint32_t ms){
        if(frame<last_frame||ms<last_ms)return false;
        last_frame=frame;last_ms=ms;return true;
    }
};
struct Quality {
    // Hot progress counters first. A scan can visit at most UINT32_MAX files.
    uint32_t visited=0,valid=0,bad=0,skipped=0;
    uint64_t scanned=0,fifo=0,store=0,detector=0,unknown=0;
    uint32_t affected=0,stopped=0;
    // Read one counter per line without an 88-byte UI snapshot on the stack.
    uint64_t metric(unsigned i)const{
        const auto* p=reinterpret_cast<const unsigned char*>(this);
        uint64_t value=0;
        if(i>=4&&i<=8)std::memcpy(&value,p+16+(i-4)*8,8);
        else if(i<11){uint32_t n;std::memcpy(&n,p+(i<4?i:i+5)*4,4);value=n;}
        return value;
    }
    template<class Frame> void commit(const Frame& end,uint32_t unresolved){
        unknown+=unresolved;
        fifo+=end.word(2);store+=end.word(3);detector+=end.word(4);
        affected+=bool(end.word(2)|end.word(3)|end.word(4));
        stopped+=end.word(5)!=0;
    }
};
static_assert(offsetof(Quality,scanned)==16&&offsetof(Quality,affected)==56&&sizeof(Quality)==64,"metrics layout");
}

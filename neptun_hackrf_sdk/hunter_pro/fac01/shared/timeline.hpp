// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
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
    uint64_t fifo=0,store=0,detector=0,unknown=0;
    uint32_t affected=0,stopped=0;
    template<class Frame> void commit(const Frame& end,uint32_t unresolved){
        unknown+=unresolved;
        fifo+=end.word(2);store+=end.word(3);detector+=end.word(4);
        affected+=bool(end.word(2)|end.word(3)|end.word(4));
        stopped+=end.word(5)!=0;
    }
};
}

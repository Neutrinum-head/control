#!/usr/bin/env python3
"""G10B changes only local UI constructor emission, duplicated checks and version."""
from pathlib import Path
import sys,hashlib,re
t=Path(__file__).resolve().parent
if sys.argv[1]=="--sdk":
    p=Path(sys.argv[2])/"firmware/common/ui_widget.hpp"
    raw=p.read_bytes()
    assert hashlib.sha256(raw).hexdigest()=="410d43dca7c9d3b72a632f9f85da90d14411fe06f54a2661e9b347728f78f8e8"
    s=raw.decode()
    assert len(re.findall(r"^    View\(",s,re.M))==2
    assert "    View() {\n    }" in s
    assert "    View(Rect parent_rect) {\n        set_parent_rect(parent_rect);\n    }" in s
    print("G10B_PINNED_SDK_VIEW_CTORS_PASS")
else:
    base=Path(sys.argv[1])/"neptun_hackrf_sdk/a08_indicator/a08_target"
    old=(base/"native_root.cpp").read_text();new=(t/"native_root.cpp").read_text()
    a=new.index("#if !defined(NEPTUN_RF_CAL_ROLE)\n// The pinned SDK defines View()")
    z=new.index("#include \"ui_navigation.hpp\"",a)
    expected="""#if !defined(NEPTUN_RF_CAL_ROLE)
// The pinned SDK defines View() and View(Rect) inline. With two flat
// app screens GCC otherwise emits a weak SDK constructor in an unowned
// .text section. Force its actual body into the app-owned call sites.
// This source-local attribute changes neither SDK files nor the ABI.
#if defined(__UI_WIDGET_H__) || defined(View)
#error "INDICATOR View constructor annotation must guard the first SDK include"
#endif
#define View(...) __attribute__((always_inline)) View(__VA_ARGS__)
#include "ui_widget.hpp"
#undef View
#else
#include "ui_widget.hpp"
#endif
"""
    assert new[a:z]==expected and new[:a]+'#include "ui_widget.hpp"\n'+new[z:]==old
    old=(base/"relative_zero.hpp").read_text();new=(t/"relative_zero.hpp").read_text()
    expected=old.replace("    uint8_t count(int16_t level)const{","""#if defined(__ARM_ARCH_6M__)
    __attribute__((noipa))
#endif
    uint8_t count(int16_t level)const{""").replace("        if(!valid(row)||!scale[0].prepare","""        // prepare() calls the original zero_two() which independently
        // rejects each non-finite code. Do not repeat those two tests.
        // A failed preparation does not arm the display or alter row.
        if((row.flags&7)!=7||row.primary_count>60||row.secondary_count>60||!scale[0].prepare""")
    assert new==expected
    old=(base/"rf_menu.hpp").read_text();new=(t/"rf_menu.hpp").read_text()
    assert new==old.replace('text=n==45?"dBFS / RAW":"G10";','text=n==45?"dBFS / RAW":"G10B";')
    # No change to placement/import gate, scope rules, renderer or CORE.
    for f in ("root_preflight.py","pro_p2_package.py","pro_p3_qualify.py","meter_render.hpp","native_view.cpp","native_view.hpp","scale_calibration.hpp","auto_range.hpp"):
        assert (t/f).read_bytes()==(base/f).read_bytes(),f
    print("G10B_EXACT_UI_ONLY_SOURCE_SCOPE_PASS")

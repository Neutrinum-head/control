#!/usr/bin/env python3
"""Extract only the actual unchanged interface entry bodies for a host mock."""
from pathlib import Path
import sys
root=Path(__file__).resolve().parent
out=Path(sys.argv[1]);out.mkdir(parents=True,exist_ok=True)
def part(s,a,b):
    i=s.index(a);j=s.index(b,i);return s[i:j]
button=(root/'local_button.cpp').read_text()
view=(root/'native_view.cpp').read_text()
header=(root/'native_view.hpp').read_text()
menu=(root/'rf_menu.hpp').read_text()
(out/'g05_button.inc').write_text(part(button,'__attribute__((noipa)) void LocalButton::set_text(const char* s)','__attribute__((noipa)) bool LocalButton::invoke()'))
(out/'g05_meter.inc').write_text(part(view,'#if !defined(NEPTUN_RF_CAL_ROLE)\n__attribute__((section(".rodata.ui.external_app.neptun_indicator.meter_colors")','}\n#endif\n#if defined(NEPTUN_RF_CAL_ROLE) || defined(NEPTUN_INDICATOR_VIEW_METHODS)'))
(out/'g05_label.inc').write_text(part(view,'static void label(','namespace met='))
(out/'g05_prefix.inc').write_text(part(header,'inline __attribute__((noipa)) void bank_prefix','enum class Command'))
(out/'g05_profile.inc').write_text(part(view,'void NativeView::set_profile(', '#if !defined(NEPTUN_RF_CAL_ROLE)\n__attribute__((noipa)) void NativeView::Row::set_initialized'))
(out/'g05_metadata.inc').write_text(part(view,'__attribute__((noipa)) void NativeView::Row::set_initialized','\n#endif\n}'))
a=menu.index('        if(n==5){',menu.index('unsigned rf_value('))
b=menu.index('        const unsigned k=',a)
(out/'g05_settle.inc').write_text(menu[a:b])
assert 'button.set_tinted_text(i==0?"START":i==1?"PROFILE":"SET",LocalButton::Yellow);' in view
print("G05_ACTUAL_UI_ENTRY_BODIES_EXTRACTED")

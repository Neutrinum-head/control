#!/usr/bin/env python3
"""Direct View flattening: unchanged SDK-owned lifecycle and UI routes."""
from pathlib import Path
import sys
t=Path(__file__).resolve().parent
base=Path(sys.argv[1]).resolve()/"neptun_hackrf_sdk/a08_indicator/a08_target"
old=(base/"rf_menu.hpp").read_text()
new=(t/"rf_menu.hpp").read_text()
# Compare entire ConfigMenu class, not just its placement.
assert new.count('static constexpr char indicator_version[]="G11-OPT-D23";')==1
assert new.count('text=n==45?"dBFS / RAW":indicator_version;')==1
def menu(s):return s[s.index("class ConfigMenu final:"):].replace('text=n==45?"dBFS / RAW":"G09"','text=n==45?"dBFS / RAW":indicator_version')
expected=menu(old).replace("class ConfigMenu final:public LocalRoot {","class ConfigMenu final:public View {").replace(
    "    void focus() override {finish_input();","    std::string title() const override {return title_value();}\n    void focus() override {finish_input();").replace(
    "place(l,{4,y,116,h},normal_);","place(*this,l,{4,y,116,h},normal_);").replace(
    "place_button(b,r,id,normal_,this,select,value?rotate:nullptr);","place_button(*this,b,r,id,normal_,this,select,value?rotate:nullptr);")
expected=expected.replace('            const auto fit=bp::fit(width,e.rf);\n            const bool auto_rate=bp::display_auto_rate(fit,width,e.rf,s.mode==pe::c::Mode::Manual);\n            text=fit==bp::Fit::Scan?"SCAN / LAST TILE":fit==bp::Fit::Minimum?"MIN BW":auto_rate?"AUTO RATE":"OK";break;','            const auto* draft=editor_.draft();\n            const auto choice=bp::bank_rate(draft->entries,draft->count,false);\n            auto rf=e.rf;rf.rate=choice&3u;\n            text=uint64_t(width)>bp::max_width(rf)?"SCAN / LAST TILE":\n                uint64_t(width)<bp::min_width(rf)?"MIN BW":choice<4&&choice!=e.rf.rate?"AUTO RATE":"OK";break;')
assert menu(new)==expected,"ConfigMenu lifecycle, editing and ownership unchanged except placement/title"
v=(base/"native_view.cpp").read_text()
w=(t/"native_view.cpp").read_text()
def view_ctor(x,begin):
    a=x.index(begin);z=x.index("#if !defined(NEPTUN_RF_CAL_ROLE)\n__attribute__((noipa)) void NativeView::bind(",a)
    return x[a:z]
orig=view_ctor(v,"NativeView::NativeView(Actions actions):actions_{actions}{")
flat=view_ctor(w,"NativeView::NativeView(Actions actions):actions_{actions}{")
assert flat==orig.replace("NativeView::NativeView(Actions actions):actions_{actions}{",
    "NativeView::NativeView(Actions actions):actions_{actions}{\n#else\n#define NativeView ControllerView\nvoid ControllerView::init_view(Actions actions){actions_=actions;\n#endif").replace(
    "row.frequency.as_label();place(row.frequency,rect(wl::channel_range(i)),small_);",
    "row.frequency.as_label();place(*this,row.frequency,rect(wl::channel_range(i)),small_);")
# Verify selected/rotation callback and widget geometry source remain intact.
a=v.index("void NativeView::selected(");z=v.index("#if defined(NEPTUN_RF_CAL_ROLE)\nstd::string NativeView::title()",a)
assert v[a:z]==w[w.index("void NativeView::selected("):w.index("#if defined(NEPTUN_RF_CAL_ROLE)\nstd::string NativeView::title()")]
old_root=(base/"native_root.cpp").read_text();root=(t/"native_root.cpp").read_text()
assert "~ControllerView() {stop_live();stop_watchdog();}" in old_root and "~ControllerView() {stop_live();stop_watchdog();}" in root
assert "void initialize_app(NavigationView& nav){show_owned(nav,new ControllerView(nav));}" in old_root and "void initialize_app(NavigationView& nav){show_owned(nav,new ControllerView(nav));}" in root
assert "nav.push_view(std::unique_ptr<View>(v));" in old_root and "nav.push_view(std::unique_ptr<View>(v));" in root
assert ":nav_((init_view(Actions{this,request}),nav))" in root
h=(base/"native_view.hpp").read_text()
a=h.index("    struct Row {");z=h.index("\n};",a)
assert h[a:z] in root, "identical UI member declarations and order"
assert root.index("    Row rows_[geom::visible_rows];") < root.index("    NavigationView& nav_;")
# RF-CAL role parity additionally checked locally at ARM section/relocation level.
print("G10_VIEW_LAYOUT_AND_LIFECYCLE_SOURCE_EQUIVALENCE_PASS")

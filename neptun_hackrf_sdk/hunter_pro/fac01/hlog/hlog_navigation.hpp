// SPDX-License-Identifier: GPL-2.0-or-later
// Pure navigation state: returning to a previous screen retains its external selection.
#pragma once
#include <cstdint>
#if defined(LPC43XX_M0) || defined(HP03_M0_NAMESPACE_TEST)
namespace ui::external_app::neptun_ui_lab::neptun::hlog {
#else
namespace neptun::hlog {
#endif
enum class Screen:uint8_t { files,info,records,history,tools,confirm,record_nav,search,search_run,search_results,count };
// Compact screen rules; valid Screen values are guaranteed by Navigation.
static_assert(unsigned(Screen::files)==0&&unsigned(Screen::info)==1&&unsigned(Screen::records)==2&&unsigned(Screen::history)==3&&unsigned(Screen::tools)==4&&unsigned(Screen::confirm)==5&&unsigned(Screen::record_nav)==6&&unsigned(Screen::search)==7&&unsigned(Screen::search_run)==8&&unsigned(Screen::search_results)==9&&unsigned(Screen::count)==10,"screen descriptor layout");
constexpr unsigned control_start(Screen s){
    return s==Screen::search?20u:(0x080002c1u>>(3u*unsigned(s)))&7u;
}
constexpr unsigned control_max(Screen s,bool hit){
    return s==Screen::tools?12u:s==Screen::search?23u:s==Screen::records&&hit?5u:(0x2010a794u>>(3u*unsigned(s)))&7u;
}
// UI filter field minus one is bounded to 0..14 by the caller.
constexpr unsigned filter_row(unsigned n){return (n*11u)>>5;}
constexpr unsigned filter_col(unsigned n){return n-3u*filter_row(n);}
constexpr unsigned filter_bound(unsigned n){return 1u+n-filter_row(n);}
class Navigation {
public:
    Screen current()const{return active_;}
    bool enter(Screen next) {
        if(next>=Screen::count)return false;
        if(next==current())return true;
        if(next==Screen::files){reset();return true;}
        // Keep the most recent occurrence of each distinct screen. This preserves
        // immediate BACK even when INFO is opened again from RECORDS.
        for(unsigned i=1;i<depth_;++i)if(path_[i]==next){
            for(unsigned j=i+1;j<depth_;++j)path_[j-1]=path_[j];
            --depth_;break;
        }
        if(depth_==capacity)return false;
        path_[depth_++]=active_=next;return true;
    }
    bool back(){if(depth_<=1)return false;--depth_;active_=path_[depth_-1];return true;}
    void reset(){depth_=1;path_[0]=active_=Screen::files;}
    unsigned depth()const{return depth_;}
private:
    static constexpr unsigned capacity=static_cast<unsigned>(Screen::count);
    unsigned depth_=1;Screen active_=Screen::files;
    Screen path_[capacity]{Screen::files};
};
}

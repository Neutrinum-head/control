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
class Navigation {
public:
    Screen current()const{return path_[depth_-1];}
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
        path_[depth_++]=next;return true;
    }
    bool back(){if(depth_<=1)return false;--depth_;return true;}
    void reset(){depth_=1;path_[0]=Screen::files;}
    unsigned depth()const{return depth_;}
private:
    static constexpr unsigned capacity=static_cast<unsigned>(Screen::count);
    Screen path_[capacity]{Screen::files};unsigned depth_=1;
};
}

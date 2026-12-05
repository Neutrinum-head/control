// SPDX-License-Identifier: GPL-2.0-or-later
#include "draft_input.hpp"
#include <cassert>
#include <cstdio>
#include <climits>
using namespace neptun_indicator::draft_input;
int main(){
    std::string s="123";size_t c=1;
    assert(insert(s,c,4,'9')&&s=="1923"&&c==2);
    assert(!insert(s,c,4,'0')&&s=="1923"&&c==2);
    assert(erase(s,c)&&s=="123"&&c==1);
    c=move(c,s.size(),INT32_MIN);assert(c==0&&!erase(s,c));
    c=move(c,s.size(),INT32_MAX);assert(c==3);
    assert(erase(s,c)&&s=="12"&&c==2);
    assert(!insert(s,c,31,'\n'));
    c=move(99,s.size(),-1);assert(c==1);
    assert(insert(s,c,31,'A')&&s=="1A2"&&c==2);
    std::puts("A08_DRAFT_INPUT_HOST_PASS");
}

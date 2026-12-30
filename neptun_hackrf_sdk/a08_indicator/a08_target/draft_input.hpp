// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>
#include <cstdint>
#include <cstddef>
namespace neptun_indicator::draft_input {
inline size_t move(size_t cursor,size_t length,int32_t delta){
    if(cursor>length)cursor=length;
    if(delta>=0){
        const size_t n=static_cast<uint32_t>(delta);
        return n>length-cursor?length:cursor+n;
    }
    const size_t n=static_cast<uint32_t>(-int64_t(delta));
    return n>cursor?0:cursor-n;
}
inline bool insert(std::string& s,size_t& cursor,size_t cap,char ch){
    if(cursor>s.size()||s.size()>=cap||ch<' '||ch>'~')return false;
    s.push_back(ch);
    for(size_t i=s.size()-1;i>cursor;--i)s[i]=s[i-1];
    s[cursor++]=ch;
    return true;
}
inline bool erase(std::string& s,size_t& cursor){
    if(!cursor||cursor>s.size())return false;
    --cursor;
    for(size_t i=cursor;i+1<s.size();++i)s[i]=s[i+1];
    s.pop_back();return true;
}
}

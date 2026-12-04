// SPDX-License-Identifier: GPL-2.0-or-later
#include "local_format.hpp"
#include <cstring>
#include <cstdlib>
#include <cstdio>
int main(){
    for(int i=-32768;i<=32767;++i){
        char out[8];
        const auto code=static_cast<neptun_indicator::presentation::Db10>(i);
        neptun_indicator::local_format::decimal(code,out);
        auto reference=neptun_indicator::numeric::format(code);
        if(std::memcmp(out,reference.data,sizeof out))return EXIT_FAILURE;
    }
    std::puts("A08_LOCAL_FORMAT_HOST_PASS 65536");
}

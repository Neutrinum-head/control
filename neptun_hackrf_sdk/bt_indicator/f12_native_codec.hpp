// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "f12_native_mailbox.hpp"
#include "f12_ipc_payload.hpp"
namespace neptun::f12::native {
// Fixed-size references preserve wire extent without intermediate arrays.
inline bool make_frame(const Features& f,Frame& out){
    if(!ipc::encode_bytes(f,out.payload))return false;
    ipc::describe_bytes(out.payload,f.sequence,f.scope.context.epoch,out.descriptor);
    return true;
}
inline bool decode_frame(const Frame& f,uint32_t seq,const Context& c,unsigned expected_count,Features& out){
    // Verify the record before using the count. The decoder only commits its
    // private result after semantic validation; rejection leaves out unchanged.
    if(!ipc::verify_bytes(f.descriptor,f.payload,seq,c.epoch)||
       ipc::get16(f.payload+12)!=expected_count)return false;
    return ipc::decode_bytes(f.payload,seq,c,out);
}
}

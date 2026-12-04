// SPDX-License-Identifier: GPL-2.0-or-later
#include "mayhem_ipc_adapter.hpp"
bool core_native_submit(neptun_ipc::NativeClient& c,const neptun_ipc::IndicatorRequest& r){return c.submit(r);}
bool core_native_collect(neptun_ipc::NativeClient& c,neptun_ipc::IndicatorResult& r,neptun_ipc::Status& s){return c.collect(r,s);}

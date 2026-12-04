// SPDX-License-Identifier: GPL-2.0-or-later
// Compile-only qualification of the existing laboratory capture bridge.
// Not registered as an app or invoked by CI. No IPC or audio integration.
#include "../a08_live/lab_capture.hpp"
namespace lc=neptun_indicator::lab_capture;
namespace bm=neptun_indicator::bounded;
lc::Status qualify_existing_bridge(bool owned,bm::Block& out){
    return lc::acquire<bm::Path::FloatCorrected>(owned,out);
}

// SPDX-License-Identifier: GPL-2.0-or-later
#include "event_m4.hpp"
#include "baseband_processor.hpp"
#include <memory>
class NeptunMemoryProcessor final : public BasebandProcessor {
public:
    void execute(const buffer_c8_t&) override {}
};
int main(){
    EventDispatcher dispatcher{std::make_unique<NeptunMemoryProcessor>()};
    dispatcher.run();
    return 0;
}

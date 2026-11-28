/*
 * NEPTUN MULTIBAND A02 for PortaPack Mayhem n_261104
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "ui.hpp"
#include "ui_neptun_mb.hpp"
#include "ui_navigation.hpp"
#include "external_app.hpp"

namespace ui::external_app::neptun_mb {
void initialize_app(ui::NavigationView& nav) {
    nav.push<NeptunMultibandView>();
}
}  // namespace ui::external_app::neptun_mb

extern "C" {
__attribute__((section(".external_app.app_neptun_mb.application_information"), used))
application_information_t _application_information_neptun_mb = {
    /* .memory_location = */ (uint8_t*)0x00000000,
    /* .externalAppEntry = */ ui::external_app::neptun_mb::initialize_app,
    /* .header_version = */ CURRENT_HEADER_VERSION,
    /* .app_version = */ VERSION_MD5,
    /* .app_name = */ "NEPTUN MB A02F2",
    /* .bitmap_data = */ {
        0xF8, 0x01, 0xFC, 0x03, 0x0E, 0x07, 0x07, 0x0E,
        0xF3, 0x0C, 0x9F, 0x0F, 0x9F, 0x0F, 0xF3, 0x0C,
        0x07, 0x0E, 0x0E, 0x07, 0xFC, 0x1F, 0xF8, 0x3D,
        0x00, 0x7C, 0x00, 0xF8, 0x00, 0xF0, 0x00, 0x60,
    },
    /* .icon_color = */ ui::Color::green().v,
    /* .menu_location = */ app_location_t::RX,
    /* .desired_menu_position = */ -1,
    /* .m4_app_tag = PSAN */ {'P', 'S', 'A', 'N'},
    /* .m4_app_offset = */ 0x00000000,
};
}  // extern "C"

// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Same source-local namespace pattern as SPECTRUM. Include all standard
// dependencies globally before including the existing portable model.
#include <cstdint>
#include <cstddef>
#include <cmath>
#include <limits>
#include <algorithm>
#include <string>
#include <string_view>
namespace ui::external_app::neptun_indicator {
#include "../a08_5/layout.hpp"
#include "widget_layout.hpp"
#include "../a08_5/presentation_adapter.hpp"
#include "profile_editor.hpp"
#include "profile_text.hpp"
#include "draft_input.hpp"
#include "local_format.hpp"
#include "meter_render.hpp"
#include "visual_peak.hpp"
#include "menu_routes.hpp"
#include "channel_readout.hpp"
}

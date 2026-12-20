/*
 * Common FPS for PS5
 * Copyright (C) 2026 porhe911
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include "pbz-paths.h"

namespace common_fps {

/* One short, process-scoped diagnostic record; removed before injection. */
inline constexpr const char* kShellUiStagePath =
    PBZ_LOG_DIR "/startup.stage";

} // namespace common_fps

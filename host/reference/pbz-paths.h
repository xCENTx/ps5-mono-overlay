#pragma once
#define NF_FRAMEWORKS_DIR "/data/NightFyre Frameworks"
#define PBZ_DATA_DIR NF_FRAMEWORKS_DIR "/ps5-mono-overlay"
// A different mailbox cannot safely assume a previous resident image is gone.
#define PBZ_LEGACY_RUNTIME_DIR "/data/NightFyreOverlay-v1/runtime"
#define PBZ_LOG_DIR PBZ_DATA_DIR "/logs"
#define PBZ_RUNTIME_DIR PBZ_DATA_DIR "/runtime"
#define PBZ_ASSET_DIR PBZ_DATA_DIR "/assets"
#define PBZ_MENU_LOG PBZ_LOG_DIR "/menu.log"
#define PBZ_STOP_FILE PBZ_RUNTIME_DIR "/stop"

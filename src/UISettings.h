#pragma once
#include <cstdint>

/// Grid size mode for the display
enum class GridSize : uint8_t { Small = 0, Medium = 1, Large = 2, Count = 3 };

/// Icon rendering mode for grid tiles
enum class GridIconMode : uint8_t {
  RetroAvatar = 0,
  RetroAvatarWithMac = 1,
  LargeIconWithMac = 2,
  Count = 3
};

/// Persistent UI settings structure
struct UISettingsData {
  GridSize size = GridSize::Medium;
  GridIconMode icon_mode = GridIconMode::LargeIconWithMac;
  bool muted = false;
};

/// Loads /pt_uisettings.json into `out`. Returns false (and leaves `out` at defaults)
/// if the file is missing/empty/unparseable or its version is newer than supported.
/// Missing individual fields keep their defaults. Never throws, never blocks boot.
bool LoadUISettings(UISettingsData& out);

/// Writes /pt_uisettings.json (raw print, no ArduinoJson on the write path).
/// Returns true on success, false on file open failure.
bool SaveUISettings(const UISettingsData& in);

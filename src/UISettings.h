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

/// Scan/UI refresh cadence
enum class RefreshRate : uint8_t { RealTime = 0, Sec5, Sec10, Count };

/// Minimum RSSI (signal strength) filter threshold
enum class RssiThreshold : uint8_t { Off = 0, Near, Mid, Far, Count };

// Exactly one category per device (see UIDraw::CategoryOf). Values are bit
// positions in UISettingsData::type_filter_mask.
enum class DeviceCategory : uint8_t {
  Routers = 0, WifiDevices, BleDevices, BleTrackers, SmartGlasses, Flock, Count
};
constexpr uint8_t kAllCategoriesMask = (1u << (int)DeviceCategory::Count) - 1; // 0x3F

/// Persistent UI settings structure
struct UISettingsData {
  GridSize size = GridSize::Medium;
  GridIconMode icon_mode = GridIconMode::LargeIconWithMac;
  bool muted = false;
  uint8_t       type_filter_mask = kAllCategoriesMask;
  bool          hide_ignored     = false;
  RefreshRate   refresh          = RefreshRate::RealTime;
  RssiThreshold rssi_threshold   = RssiThreshold::Off;
};

/// Loads /pt_uisettings.json into `out`. Returns false (and does not modify `out`)
/// if the file is missing/empty/unparseable or its version is newer than supported.
/// Missing individual fields keep their defaults. Never throws, never blocks boot.
bool LoadUISettings(UISettingsData& out);

/// Writes /pt_uisettings.json (raw print, no ArduinoJson on the write path).
/// Returns true on success, false on file open failure.
bool SaveUISettings(const UISettingsData& in);

uint32_t    RefreshRateMs(RefreshRate r);          // 0 / 5000 / 10000
int         RssiThresholdDbm(RssiThreshold t);     // -127 (Off: never filters) / -65 / -80 / -90
const char* RefreshRateLabel(RefreshRate r);       // "RT" / "5s" / "10s"
const char* RssiThresholdLabel(RssiThreshold t);   // "OFF" / "NEAR" / "MID" / "FAR"
const char* DeviceCategoryLabel(DeviceCategory c); // "ROUTERS/APS","WIFI DEV","BLE DEV","TRACKERS","GLASSES","FLOCK"

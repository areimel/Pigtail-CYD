#include "UISettings.h"
#include <Arduino.h>
#include <SPIFFS.h>
#include <ArduinoJson.h>
#include <cstring>

static constexpr const char* PATH_UISETTINGS_JSON = "/pt_uisettings.json";

// String representations for enum values
static constexpr const char* GRID_SIZE_NAMES[] = {"small", "medium", "large"};
static constexpr const char* GRID_ICON_MODE_NAMES[] = {
    "retro_avatar", "retro_avatar_with_mac", "large_icon_with_mac"};
static constexpr const char* REFRESH_RATE_NAMES[] = {"realtime", "5s", "10s"};
static constexpr const char* RSSI_THRESHOLD_NAMES[] = {"off", "near", "mid", "far"};

/// Convert GridSize enum to string
static const char* GridSizeToString(GridSize s)
{
  const int idx = static_cast<int>(s);
  if (idx >= 0 && idx < static_cast<int>(GridSize::Count)) {
    return GRID_SIZE_NAMES[idx];
  }
  return GRID_SIZE_NAMES[static_cast<int>(GridSize::Medium)];
}

/// Convert GridIconMode enum to string
static const char* GridIconModeToString(GridIconMode m)
{
  const int idx = static_cast<int>(m);
  if (idx >= 0 && idx < static_cast<int>(GridIconMode::Count)) {
    return GRID_ICON_MODE_NAMES[idx];
  }
  return GRID_ICON_MODE_NAMES[static_cast<int>(GridIconMode::LargeIconWithMac)];
}

/// Parse GridSize from string (case-sensitive)
static GridSize ParseGridSize(const char* str)
{
  if (!str) return GridSize::Medium;
  for (int i = 0; i < static_cast<int>(GridSize::Count); ++i) {
    if (strcmp(str, GRID_SIZE_NAMES[i]) == 0) {
      return static_cast<GridSize>(i);
    }
  }
  return GridSize::Medium; // default on unknown
}

/// Parse GridIconMode from string (case-sensitive)
static GridIconMode ParseGridIconMode(const char* str)
{
  if (!str) return GridIconMode::LargeIconWithMac;
  for (int i = 0; i < static_cast<int>(GridIconMode::Count); ++i) {
    if (strcmp(str, GRID_ICON_MODE_NAMES[i]) == 0) {
      return static_cast<GridIconMode>(i);
    }
  }
  return GridIconMode::LargeIconWithMac; // default on unknown
}

/// Convert RefreshRate enum to string
static const char* RefreshRateToString(RefreshRate r)
{
  const int idx = static_cast<int>(r);
  if (idx >= 0 && idx < static_cast<int>(RefreshRate::Count)) {
    return REFRESH_RATE_NAMES[idx];
  }
  return REFRESH_RATE_NAMES[static_cast<int>(RefreshRate::RealTime)];
}

/// Parse RefreshRate from string (case-sensitive)
static RefreshRate ParseRefreshRate(const char* str)
{
  if (!str) return RefreshRate::RealTime;
  for (int i = 0; i < static_cast<int>(RefreshRate::Count); ++i) {
    if (strcmp(str, REFRESH_RATE_NAMES[i]) == 0) {
      return static_cast<RefreshRate>(i);
    }
  }
  return RefreshRate::RealTime; // default on unknown
}

/// Convert RssiThreshold enum to string
static const char* RssiThresholdToString(RssiThreshold t)
{
  const int idx = static_cast<int>(t);
  if (idx >= 0 && idx < static_cast<int>(RssiThreshold::Count)) {
    return RSSI_THRESHOLD_NAMES[idx];
  }
  return RSSI_THRESHOLD_NAMES[static_cast<int>(RssiThreshold::Off)];
}

/// Parse RssiThreshold from string (case-sensitive)
static RssiThreshold ParseRssiThreshold(const char* str)
{
  if (!str) return RssiThreshold::Off;
  for (int i = 0; i < static_cast<int>(RssiThreshold::Count); ++i) {
    if (strcmp(str, RSSI_THRESHOLD_NAMES[i]) == 0) {
      return static_cast<RssiThreshold>(i);
    }
  }
  return RssiThreshold::Off; // default on unknown
}

bool LoadUISettings(UISettingsData& out)
{
  fs::FS& fs = SPIFFS;

  File f = fs.open(PATH_UISETTINGS_JSON, FILE_READ);
  if (!f) {
    Serial.printf("[uisettings] no file: %s\n", PATH_UISETTINGS_JSON);
    return false;
  }

  if (f.size() == 0) {
    Serial.printf("[uisettings] file is empty: %s\n", PATH_UISETTINGS_JSON);
    f.close();
    return false;
  }

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, f);
  f.close();

  if (err) {
    Serial.printf("[uisettings] JSON parse failed: %s\n", err.c_str());
    return false;
  }

  // Check version; fail if newer than supported
  int version = doc["version"].is<int>() ? doc["version"].as<int>() : 1;
  if (version > 1) {
    Serial.printf("[uisettings] version %d > 1 not supported\n", version);
    return false;
  }

  // Read optional fields, keeping defaults if absent
  if (doc["grid_size"].is<const char*>()) {
    out.size = ParseGridSize(doc["grid_size"].as<const char*>());
  }

  if (doc["icon_mode"].is<const char*>()) {
    out.icon_mode = ParseGridIconMode(doc["icon_mode"].as<const char*>());
  }

  if (doc["muted"].is<bool>()) {
    out.muted = doc["muted"].as<bool>();
  }

  if (doc["type_filter"].is<int>()) {
    out.type_filter_mask = doc["type_filter"].as<int>() & kAllCategoriesMask;
  }

  if (doc["hide_ignored"].is<bool>()) {
    out.hide_ignored = doc["hide_ignored"].as<bool>();
  }

  if (doc["refresh"].is<const char*>()) {
    out.refresh = ParseRefreshRate(doc["refresh"].as<const char*>());
  }

  if (doc["rssi_threshold"].is<const char*>()) {
    out.rssi_threshold = ParseRssiThreshold(doc["rssi_threshold"].as<const char*>());
  }

  Serial.printf(
      "[uisettings] loaded: size=%s icon_mode=%s muted=%d type_filter=0x%02X "
      "hide_ignored=%d refresh=%s rssi_threshold=%s\n",
      GridSizeToString(out.size), GridIconModeToString(out.icon_mode), out.muted ? 1 : 0,
      (unsigned)out.type_filter_mask, out.hide_ignored ? 1 : 0, RefreshRateToString(out.refresh),
      RssiThresholdToString(out.rssi_threshold));

  return true;
}

bool SaveUISettings(const UISettingsData& in)
{
  fs::FS& fs = SPIFFS;

  File f = fs.open(PATH_UISETTINGS_JSON, FILE_WRITE);
  if (!f) {
    Serial.printf("[uisettings] open failed: %s\n", PATH_UISETTINGS_JSON);
    return false;
  }

  f.printf("{\"version\":1,\"grid_size\":\"%s\",\"icon_mode\":\"%s\",\"muted\":%s"
           ",\"type_filter\":%u,\"hide_ignored\":%s,\"refresh\":\"%s\",\"rssi_threshold\":\"%s\"}",
           GridSizeToString(in.size), GridIconModeToString(in.icon_mode),
           in.muted ? "true" : "false", (unsigned)in.type_filter_mask,
           in.hide_ignored ? "true" : "false", RefreshRateToString(in.refresh),
           RssiThresholdToString(in.rssi_threshold));

  f.close();

  Serial.printf("[uisettings] wrote %s\n", PATH_UISETTINGS_JSON);
  return true;
}

uint32_t RefreshRateMs(RefreshRate r)
{
  switch (r) {
    case RefreshRate::Sec5:  return 5000;
    case RefreshRate::Sec10: return 10000;
    case RefreshRate::RealTime:
    default:                 return 0;
  }
}

int RssiThresholdDbm(RssiThreshold t)
{
  // -65 / -80 deliberately mirror RSSI_NEAR_DBM / RSSI_MID_DBM
  // (file-static constants in DeviceTracker.cpp:32-33).
  switch (t) {
    case RssiThreshold::Near: return -65;
    case RssiThreshold::Mid:  return -80;
    case RssiThreshold::Far:  return -90;
    case RssiThreshold::Off:
    default:                  return -127; // never filters
  }
}

const char* RefreshRateLabel(RefreshRate r)
{
  switch (r) {
    case RefreshRate::Sec5:  return "5s";
    case RefreshRate::Sec10: return "10s";
    case RefreshRate::RealTime:
    default:                 return "RT";
  }
}

const char* RssiThresholdLabel(RssiThreshold t)
{
  switch (t) {
    case RssiThreshold::Near: return "NEAR";
    case RssiThreshold::Mid:  return "MID";
    case RssiThreshold::Far:  return "FAR";
    case RssiThreshold::Off:
    default:                  return "OFF";
  }
}

const char* DeviceCategoryLabel(DeviceCategory c)
{
  switch (c) {
    case DeviceCategory::Routers:      return "ROUTERS/APS";
    case DeviceCategory::WifiDevices:  return "WIFI DEV";
    case DeviceCategory::BleDevices:   return "BLE DEV";
    case DeviceCategory::BleTrackers:  return "TRACKERS";
    case DeviceCategory::SmartGlasses: return "GLASSES";
    case DeviceCategory::Flock:        return "FLOCK";
    default:                           return "BLE DEV";
  }
}

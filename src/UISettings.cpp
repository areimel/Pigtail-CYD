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

  Serial.printf("[uisettings] loaded: size=%s icon_mode=%s muted=%d\n",
                GridSizeToString(out.size), GridIconModeToString(out.icon_mode),
                out.muted ? 1 : 0);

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

  f.printf("{\"version\":1,\"grid_size\":\"%s\",\"icon_mode\":\"%s\",\"muted\":%s}",
           GridSizeToString(in.size), GridIconModeToString(in.icon_mode),
           in.muted ? "true" : "false");

  f.close();

  Serial.printf("[uisettings] wrote %s\n", PATH_UISETTINGS_JSON);
  return true;
}

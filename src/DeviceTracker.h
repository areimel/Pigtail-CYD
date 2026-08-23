#pragma once
#include <Arduino.h>
#include <NimBLEDevice.h>
#include "BleTracker.h"
#include "Track.h"

class DeviceTracker {
public:
  bool begin(); // starts Wi-Fi sniffer + BLE scan + internal tasks

  void initBleScan();
  void stopBleScan();
  void restartBleScan();
  void initBleTracker();
  void initWifiSniffer();

  // Build a sorted snapshot into out[]; returns count.
  int buildSnapshot(EntityView* out, int maxOut);
  void updateEntity(const EntityView* in);

  // Accessors for UI/status
  uint32_t segmentId() const { return _segment_id; }
  uint32_t moveSegments() const { return _move_segments; }
  uint32_t lastEnvTickS() const { return _last_env_tick_s; }

  // Telemetry: stack high-water mark (bytes) for the internal dt_proc/dt_hop tasks.
  // Returns false if the tasks haven't been created yet (i.e. before begin()).
  static bool taskStackHighWater(size_t& proc, size_t& hop);

  void reset();
  bool readWatchlist();
  bool writeWatchlist();
  bool readIgnorelist();
  bool writeIgnorelist();
  void clearWatchlist();
  void clearIgnorelist();

  // Bulk-ignore every entity in items[] (the UI's current filtered snapshot),
  // skipping entities flagged Watching. Sets EntityFlags::Ignoring on the live
  // track/anchor and adds the MAC to the ignore table. One writeIgnorelist()
  // at the end (outside locks). Returns the count newly ignored, or -1 if the
  // ignore table filled up (partial adds are kept and persisted).
  int ignoreVisible(const EntityView* items, int count);

private:
  NimBLEScan* _bleScan;

  // internal state is in the .cpp
  uint32_t _segment_id = 1;
  uint32_t _move_segments = 0;
  uint32_t _last_env_tick_s = 0;
};

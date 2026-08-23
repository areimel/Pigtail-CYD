#include "DeviceTracker.h"
#include "BleTracker.h"
#include "BleGlasses.h"
#include "BleFlock.h"
#include "Track.h"

#include <ArduinoJson.h>
#include <FS.h>
#include <SPIFFS.h>
#include "esp_wifi.h"

#include <NimBLEDevice.h>
#include "MacPrefixes.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

#include <algorithm>
#include <math.h>
#include <string.h>

// ----------------------------- Tuning -----------------------------

static constexpr int WINDOW_SEC     = 10;
static constexpr int ENV_WINDOW_SEC = 30;

static constexpr int TRACK_IDLE_SEC_WIFI = 15 * 60;
static constexpr int TRACK_IDLE_SEC_BLE  = 20 * 60;
static constexpr int ANCHOR_IDLE_SEC     = 10 * 60;

static constexpr int RSSI_NEAR_DBM = -65;
static constexpr int RSSI_MID_DBM  = -80;

static constexpr float T_CAP_MIN    = 30.0f;
static constexpr float RSSI_DEV_CAP = 10.0f;

static constexpr float CROWD_LO = 5.0f;
static constexpr float CROWD_HI = 40.0f;

static constexpr float FP_SIMILARITY_MIN = 0.50f;

// Wi-Fi hopping
static constexpr uint8_t WIFI_CH_MIN = 1;
static constexpr uint8_t WIFI_CH_MAX = 11;
static constexpr int     HOP_MS      = 250;

static constexpr const char* PATH_WATCHLIST_JSON = "/pt_watchlist.json";

static constexpr const char* PATH_IGNORELIST_JSON = "/pt_ignorelist.json";

static uint8_t mac_temp[6]{};
static uint8_t ssid_temp[32]{};
static char mac_temp_str[18]{};

// ----------------------------- Time helpers -----------------------------

static inline uint64_t now_us() { return (uint64_t)esp_timer_get_time(); }
static inline uint32_t now_s()  { return (uint32_t)(now_us() / 1000000ULL); }
static inline float clamp01(float x) { return x < 0 ? 0 : (x > 1 ? 1 : x); }

static inline int rssi_bucket(int rssi_dbm) {
  if (rssi_dbm >= RSSI_NEAR_DBM) return 2;
  if (rssi_dbm >= RSSI_MID_DBM)  return 1;
  return 0;
}

static inline void extract_ssid_ie(
  const uint8_t* payload, int len, int ie_start,
  uint8_t out_ssid[32], uint8_t* out_len)
{
  *out_len = 0;
  if (!payload || len <= ie_start) return;

  int i = ie_start;
  while (i + 2 <= len) {
    uint8_t id = payload[i + 0];
    uint8_t l  = payload[i + 1];
    i += 2;

    if (i + l > len) break; // malformed IE list

    if (id == 0) { // SSID
      uint8_t ncopy = (uint8_t)std::min<int>(l, 32);
      if (ncopy) memcpy(out_ssid, payload + i, ncopy);
      *out_len = ncopy; // 0 means hidden
      return;
    }

    i += l;
  }
}

static bool macToString(const uint8_t mac[6], char out[18]) {
  int n = snprintf(out, 18, "%02X:%02X:%02X:%02X:%02X:%02X",
                   mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  return n == 17;
}

static int hexNibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
  if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
  return -1;
}

// Parses "AA:BB:CC:DD:EE:FF" (also tolerates '-' separators if you want)
static bool parseMac(const char* s, uint8_t out[6]) {
  if (!s) return false;
  for (int i = 0; i < 6; ++i) {
    int hi = hexNibble(s[i * 3 + 0]);
    int lo = hexNibble(s[i * 3 + 1]);
    if (hi < 0 || lo < 0) return false;
    out[i] = (uint8_t)((hi << 4) | lo);
    if (i < 5) {
      char sep = s[i * 3 + 2];
      if (sep != ':' && sep != '-') return false;
    }
  }
  return true;
}

static bool parseKind(const char* s, EntityKind& out) {
  if (!s) return false;
  if (strcmp(s, "WifiAp") == 0)     { out = EntityKind::WifiAp; return true; }
  if (strcmp(s, "WifiClient") == 0) { out = EntityKind::WifiClient; return true; }
  if (strcmp(s, "BleAdv") == 0)     { out = EntityKind::BleAdv; return true; }
  return false;
}

// ----------------------------- Model -----------------------------

static Track  g_tracks[MAX_TRACKS];
static Anchor g_anchors[MAX_ANCHORS];

// Widened to uint32_t (I1): Track::index/Anchor::index are still uint16_t, but the
// allocation counter itself no longer wraps at 65536 the way it did as a uint16_t --
// with the counter this wide, an actual wrap requires ~4 billion allocations, which is
// not reachable in a device's runtime. updateEntity() additionally matches on the MAC
// (not index alone) as defense in depth against any residual index collision.
static uint32_t g_next_index = 1;

// env segmentation
static EnvFingerprint g_last_fp{};
static uint32_t g_last_env_tick_s = 0;
static uint32_t g_segment_id = 1;
static uint32_t g_move_segments = 0;

// crowd estimator
static uint32_t g_current_window = 0;
static uint32_t g_window_unique_hits = 0;

// concurrency guard
static portMUX_TYPE g_lock = portMUX_INITIALIZER_UNLOCKED;

// ----------------------------- Observations -----------------------------

enum class ObsKind : uint8_t {
  WifiProbeReq = 1,
  WifiApBeacon = 2,
  WifiApProbeResp = 3,
  BleAdv = 4,
};

struct Observation {
  ObsKind  kind;
  int8_t   rssi_dbm;
  uint8_t  addr[6];
  uint8_t  ssid[32];
  uint8_t  ssid_len;
  uint32_t ts_s;

  TrackerType           tracker_type = TrackerType::Unknown;
  GoogleFmnManufacturer tracker_google_mfr = GoogleFmnManufacturer::Unknown;
  SamsungTrackerSubtype tracker_samsung_subtype = SamsungTrackerSubtype::Unknown;
  uint8_t               tracker_confidence = 0;

  GlassesType           glasses_type = GlassesType::Unknown;
  uint8_t               glasses_confidence = 0;

  FlockType             flock_type = FlockType::Unknown;
  uint8_t               flock_confidence = 0;
};

static QueueHandle_t g_obs_q = nullptr;
static BleTracker* g_bleTracker = nullptr;
static BleGlasses* g_bleGlasses = nullptr;
static BleFlock*   g_bleFlock   = nullptr;

// ----------------------------- Ignorelist (persistent in-memory) -----------------------------

static constexpr int MAX_IGNORES = 256; // tune as needed

struct IgnoreEntry {
  bool    in_use = false;
  uint8_t addr[6]{};
};

static IgnoreEntry g_ignores[MAX_IGNORES];

static inline void ignore_clear_unlocked() {
  for (int i = 0; i < MAX_IGNORES; ++i) g_ignores[i] = IgnoreEntry{};
}

static inline bool ignore_contains_unlocked(const uint8_t mac[6]) {
  for (int i = 0; i < MAX_IGNORES; ++i) {
    if (g_ignores[i].in_use && memcmp(g_ignores[i].addr, mac, 6) == 0) return true;
  }
  return false;
}

static inline bool ignore_add_unlocked(const uint8_t mac[6]) {
  // Already present?
  for (int i = 0; i < MAX_IGNORES; ++i) {
    if (g_ignores[i].in_use && memcmp(g_ignores[i].addr, mac, 6) == 0) return true;
  }
  // Find free slot
  for (int i = 0; i < MAX_IGNORES; ++i) {
    if (!g_ignores[i].in_use) {
      g_ignores[i].in_use = true;
      memcpy(g_ignores[i].addr, mac, 6);
      return true;
    }
  }
  return false; // full
}

static inline void ignore_remove_unlocked(const uint8_t mac[6]) {
  for (int i = 0; i < MAX_IGNORES; ++i) {
    if (g_ignores[i].in_use && memcmp(g_ignores[i].addr, mac, 6) == 0) {
      g_ignores[i] = IgnoreEntry{};
      return;
    }
  }
}

// Ensure current live entities reflect ignore table
static inline void ignore_apply_to_entities_unlocked() {
  for (int i = 0; i < MAX_TRACKS; ++i) {
    if (!g_tracks[i].in_use) continue;
    if (ignore_contains_unlocked(g_tracks[i].addr)) SetFlag(g_tracks[i].flags, EntityFlags::Ignoring);
    else ClearFlag(g_tracks[i].flags, EntityFlags::Ignoring);
  }
  for (int i = 0; i < MAX_ANCHORS; ++i) {
    if (!g_anchors[i].in_use) continue;
    if (ignore_contains_unlocked(g_anchors[i].addr)) SetFlag(g_anchors[i].flags, EntityFlags::Ignoring);
    else ClearFlag(g_anchors[i].flags, EntityFlags::Ignoring);
  }
}

// Allocates the next entity index, skipping 0 (0 is not a valid index) if the counter
// itself ever wraps. See the g_next_index comment above for why that's effectively
// unreachable in practice.
static inline uint16_t next_index() {
  uint32_t idx = g_next_index++;
  if (g_next_index == 0) g_next_index = 1;
  return (uint16_t)idx;
}

// ----------------------------- Helpers -----------------------------

// C1: shared slot-initialisation, used by BOTH the fresh-allocation and the
// LRU-eviction paths in find_or_alloc_track()/find_or_alloc_anchor(), so a device
// reoccupying an evicted slot re-applies the persistent ignore table exactly like a
// brand-new allocation does. Previously only the fresh-allocation path did this --
// an evicted-and-reallocated slot silently lost its Ignoring flag until the next
// explicit ignore_apply_to_entities_unlocked() call.
static inline void init_track_slot_unlocked(Track& t, TrackKind kind, const uint8_t addr[6], uint32_t ts_s) {
  t = Track{};
  t.in_use = true;
  t.kind = kind;
  memcpy(t.addr, addr, 6);
  t.vendor = GetVendor(addr);
  t.flags = EntityFlags::None;
  if (ignore_contains_unlocked(addr))
    t.flags |= EntityFlags::Ignoring;
  t.index = next_index();
  t.first_seen_s = ts_s;
  t.last_seen_s  = ts_s;
  t.last_segment_id = g_segment_id;
  t.env_hits = 1;
}

static inline void init_anchor_slot_unlocked(Anchor& a, const uint8_t addr[6], uint32_t ts_s) {
  a = Anchor{};
  a.in_use = true;
  memcpy(a.addr, addr, 6);
  a.vendor = GetVendor(addr);
  a.flags = EntityFlags::None;
  if (ignore_contains_unlocked(addr))
    a.flags |= EntityFlags::Ignoring;
  a.index = next_index();
  a.last_seen_s = ts_s;
  a.last_rssi = -100;
}

static float score_track(const Track& t, float stationary_ratio) {
  float T_min = (float)(t.last_seen_s - t.first_seen_s) / 60.0f;
  float P = 30.0f * clamp01(log1pf(T_min) / log1pf(T_CAP_MIN));

  float f_near = (t.seen_windows > 0) ? ((float)t.near_windows / (float)t.seen_windows) : 0.0f;
  float stability = clamp01(1.0f - (t.ema_abs_dev / RSSI_DEV_CAP));
  float R = 25.0f * clamp01(0.7f * f_near + 0.3f * stability);

  float move_segments = (float)std::max<uint32_t>(1, g_move_segments);
  float coverage = (float)t.env_hits / move_segments;
  float M = 35.0f * clamp01(coverage);

  float crowd_norm = clamp01((t.crowd_ema - CROWD_LO) / (CROWD_HI - CROWD_LO));
  float C = -25.0f * crowd_norm;

  float I = -20.0f * clamp01(stationary_ratio);

  float S = P + R + M + C + I;
  if (S < 0) S = 0;
  if (S > 100) S = 100;
  return S;
}

static Track* find_or_alloc_track(TrackKind kind, const uint8_t addr[6], uint32_t ts_s) {

  for (int i = 0; i < MAX_TRACKS; i++) {
    if (g_tracks[i].in_use && g_tracks[i].kind == kind && memcmp(g_tracks[i].addr, addr, 6) == 0) return &g_tracks[i];
  }
  for (int i = 0; i < MAX_TRACKS; i++) {
    if (!g_tracks[i].in_use) {
      Track& t = g_tracks[i];
      init_track_slot_unlocked(t, kind, addr, ts_s);
      return &t;
    }
  }
  // evict oldest (but never watched)
  int ev = -1;
  uint32_t oldest = UINT32_MAX;

  for (int i = 0; i < MAX_TRACKS; i++) {
    if (!g_tracks[i].in_use) continue;
    if (HasFlag(g_tracks[i].flags, EntityFlags::Watching)) continue;

    if (g_tracks[i].last_seen_s < oldest) { oldest = g_tracks[i].last_seen_s; ev = i; }
  }

  if (ev < 0) return nullptr;

  Track& t = g_tracks[ev];
  init_track_slot_unlocked(t, kind, addr, ts_s);
  return &t;
}

static Anchor* find_or_alloc_anchor(const uint8_t bssid[6], uint32_t ts_s) {

  for (int i = 0; i < MAX_ANCHORS; i++) {
    if (g_anchors[i].in_use && memcmp(g_anchors[i].addr, bssid, 6) == 0) return &g_anchors[i];
  }
  for (int i = 0; i < MAX_ANCHORS; i++) {
    if (!g_anchors[i].in_use) {
      Anchor& a = g_anchors[i];
      init_anchor_slot_unlocked(a, bssid, ts_s);
      return &a;
    }
  }
  // evict oldest (but never watched)
  int ev = -1;
  uint32_t oldest = UINT32_MAX;

  for (int i = 0; i < MAX_ANCHORS; i++) {
    if (!g_anchors[i].in_use) continue;
    if (HasFlag(g_anchors[i].flags, EntityFlags::Watching)) continue;

    if (g_anchors[i].last_seen_s < oldest) { oldest = g_anchors[i].last_seen_s; ev = i; }
  }

  if (ev < 0) return nullptr;

  Anchor& a = g_anchors[ev];
  init_anchor_slot_unlocked(a, bssid, ts_s);
  return &a;
}

static void update_track_from_obs(Track& t, int rssi_dbm, uint32_t ts_s) {
  t.last_seen_s = ts_s;

  uint32_t window = ts_s / (uint32_t)WINDOW_SEC;
  if (t.last_window != window) {
    t.last_window = window;
    t.seen_windows++;
    if (rssi_dbm >= RSSI_NEAR_DBM) t.near_windows++;

    float alpha = 0.1f;
    t.crowd_ema = (1.0f - alpha) * t.crowd_ema + alpha * (float)g_window_unique_hits;
  }

  float alpha = 0.2f;
  float prev = t.ema_rssi;
  t.ema_rssi = (1.0f - alpha) * t.ema_rssi + alpha * (float)rssi_dbm;

  float dev = fabsf((float)rssi_dbm - prev);
  float beta = 0.2f;
  t.ema_abs_dev = (1.0f - beta) * t.ema_abs_dev + beta * dev;

  if (t.last_segment_id != g_segment_id) {
    t.last_segment_id = g_segment_id;
    t.env_hits++;
  }
}

static EnvFingerprint build_fingerprint(uint32_t ts_s) {
  struct Tmp { uint8_t addr[6]; int rssi; };
  static Tmp tmp[MAX_ANCHORS];
  int n = 0;

  for (int i = 0; i < MAX_ANCHORS; i++) {
    if (!g_anchors[i].in_use) continue;
    if (ts_s - g_anchors[i].last_seen_s > 60) continue;
    Tmp _tmp;
    memcpy(_tmp.addr, g_anchors[i].addr, 6);
    _tmp.rssi = g_anchors[i].last_rssi;
    tmp[n++] = _tmp;
    if (n >= MAX_ANCHORS) break;
  }

  std::sort(tmp, tmp + n, [](const Tmp& a, const Tmp& b) { return a.rssi > b.rssi; });

  EnvFingerprint fp{};
  fp.count = std::min(n, FP_TOP_N);
  for (int i = 0; i < fp.count; i++) {
    memcpy(fp.items[i].addr, tmp[i].addr, 6);
    fp.items[i].bucket = (uint8_t)rssi_bucket(tmp[i].rssi);
  }
  return fp;
}

static float fp_similarity(const EnvFingerprint& a, const EnvFingerprint& b) {
  int uni = 0, inter = 0;
  float bonus = 0.0f;

  auto find_bucket = [](const EnvFingerprint& fp, const uint8_t addr[6], uint8_t& out)->bool {
    for (int i = 0; i < fp.count; i++) if (memcmp(fp.items[i].addr, addr, 6) == 0) { out = fp.items[i].bucket; return true; }
    return false;
  };

  uni += a.count;
  for (int j = 0; j < b.count; j++) {
    bool found = false;
    for (int i = 0; i < a.count; i++) if (memcmp(a.items[i].addr, b.items[j].addr, 6) == 0) { found = true; break; }
    if (!found) uni++;
  }
  if (uni == 0) return 1.0f;

  for (int i = 0; i < a.count; i++) {
    uint8_t bb = 0;
    if (find_bucket(b, a.items[i].addr, bb)) {
      inter++;
      if (bb == a.items[i].bucket) bonus += 0.25f;
    }
  }

  float j = (float)inter / (float)uni;
  return clamp01(j + (bonus / (float)uni));
}

static void maybe_advance_segment(uint32_t ts_s) {
  // AP fingerprint segmentation
  if (g_last_env_tick_s == 0) {
    g_last_env_tick_s = ts_s;
    g_last_fp = build_fingerprint(ts_s);
    return;
  }
  if (ts_s - g_last_env_tick_s < (uint32_t)ENV_WINDOW_SEC) return;
  g_last_env_tick_s = ts_s;

  EnvFingerprint fp = build_fingerprint(ts_s);
  float sim = fp_similarity(fp, g_last_fp);

  if (sim < FP_SIMILARITY_MIN) {
    g_segment_id++;
    g_move_segments++;
  }
  g_last_fp = fp;
}

static void expire_tables(uint32_t ts_s) {
  portENTER_CRITICAL(&g_lock);

  for (int i = 0; i < MAX_TRACKS; i++) {
    if (!g_tracks[i].in_use) continue;

    if (HasFlag(g_tracks[i].flags, EntityFlags::Watching))
      continue; // watched persists

    uint32_t idle = ts_s - g_tracks[i].last_seen_s;
    uint32_t limit = (g_tracks[i].kind == TrackKind::WifiClient) ? TRACK_IDLE_SEC_WIFI : TRACK_IDLE_SEC_BLE;
    if (idle > limit) g_tracks[i].in_use = false;
  }

  for (int i = 0; i < MAX_ANCHORS; i++) {
    if (!g_anchors[i].in_use) continue;

    if (HasFlag(g_anchors[i].flags, EntityFlags::Watching))
      continue; // watched persists

    if (ts_s - g_anchors[i].last_seen_s > (uint32_t)ANCHOR_IDLE_SEC)
      g_anchors[i].in_use = false;
  }

  portEXIT_CRITICAL(&g_lock);
}

static void process_observation(const Observation& obs) {
  uint32_t window = obs.ts_s / (uint32_t)WINDOW_SEC;
  if (g_current_window != window) {
    g_current_window = window;
    g_window_unique_hits = 0;
  }
  g_window_unique_hits++;

  portENTER_CRITICAL(&g_lock);

    switch (obs.kind) {
    case ObsKind::WifiProbeReq: {
      Track* t = find_or_alloc_track(TrackKind::WifiClient, obs.addr, obs.ts_s);
      if (!t) break;
      update_track_from_obs(*t, obs.rssi_dbm, obs.ts_s);
    } break;

    case ObsKind::BleAdv: {
      Track* t = find_or_alloc_track(TrackKind::BleAdv, obs.addr, obs.ts_s);
      if (!t) break;
      update_track_from_obs(*t, obs.rssi_dbm, obs.ts_s);

      // NEW: apply tracker results without clobbering known values with Unknown
      if (obs.tracker_type != TrackerType::Unknown) {
        t->tracker_type = obs.tracker_type;

        // Optional vendor inference
        if (t->vendor == Vendor::Unknown) {
          t->vendor = BleTracker::GetVendorFromTrackerType(obs.tracker_type);
        }
      }
      if (obs.tracker_google_mfr != GoogleFmnManufacturer::Unknown)
        t->tracker_google_mfr = obs.tracker_google_mfr;

      if (obs.tracker_samsung_subtype != SamsungTrackerSubtype::Unknown)
        t->tracker_samsung_subtype = obs.tracker_samsung_subtype;

      t->tracker_confidence = max(t->tracker_confidence, obs.tracker_confidence);

      // Apply glasses results without clobbering known values with Unknown
      if (obs.glasses_type != GlassesType::Unknown) {
        t->glasses_type = obs.glasses_type;

        if (t->vendor == Vendor::Unknown) {
          t->vendor = BleGlasses::GetVendorFromGlassesType(obs.glasses_type);
        }
      }
      t->glasses_confidence = max(t->glasses_confidence, obs.glasses_confidence);

      // Apply flock results. Vendor inference here matters extra: BLE addrs
      // arrive in NimBLE little-endian order so the MAC-prefix GetVendor()
      // path in find_or_alloc_track won't match the canonical OUI for BLE.
      // Inspect() handles the byte order correctly, so we can still tag the
      // vendor when any BLE signal hits.
      if (obs.flock_type != FlockType::Unknown) {
        t->flock_type = obs.flock_type;

        if (t->vendor == Vendor::Unknown) {
          t->vendor = BleFlock::GetVendorFromFlockType(obs.flock_type);
        }
      }
      t->flock_confidence = max(t->flock_confidence, obs.flock_confidence);
    } break;

    case ObsKind::WifiApBeacon:
    case ObsKind::WifiApProbeResp: {
      Anchor* a = find_or_alloc_anchor(obs.addr, obs.ts_s);
      if (!a) break;
      a->last_seen_s = obs.ts_s;
      a->last_rssi   = obs.rssi_dbm;

      if (obs.ssid_len > 0) {
        uint8_t ncopy = (uint8_t)std::min<size_t>(obs.ssid_len, sizeof(a->ssid));
        a->ssid_len = ncopy;
        if (ncopy) memcpy(a->ssid, obs.ssid, ncopy);
      }
    } break;
  }

  portEXIT_CRITICAL(&g_lock);
}

// ----------------------------- Wi-Fi promisc parsing -----------------------------

struct __attribute__((packed)) ieee80211_hdr {
  uint16_t fc;
  uint16_t dur;
  uint8_t  addr1[6];
  uint8_t  addr2[6];
  uint8_t  addr3[6];
  uint16_t sc;
};

static inline uint8_t fc_type(uint16_t fc)    { return (fc >> 2) & 0x3; }
static inline uint8_t fc_subtype(uint16_t fc) { return (fc >> 4) & 0xF; }

static void IRAM_ATTR wifi_promisc_cb(void* buf, wifi_promiscuous_pkt_type_t type) {
  if (type != WIFI_PKT_MGMT) return;

  const wifi_promiscuous_pkt_t* ppkt = (wifi_promiscuous_pkt_t*)buf;
  const uint8_t* payload = ppkt->payload;
  const int len = ppkt->rx_ctrl.sig_len;

  if (len < 24) return;

  uint16_t fc = payload[0] | (payload[1] << 8);
  if (fc_type(fc) != 0) return;

  const uint8_t st = fc_subtype(fc);

  Observation obs{};
  obs.ts_s = now_s();
  obs.rssi_dbm = (int8_t)ppkt->rx_ctrl.rssi;

  const ieee80211_hdr* h = (const ieee80211_hdr*)payload;

  if (st == 8 || st == 5) {
    // beacon or probe response:
    // 24-byte header + 12-byte fixed params = 36
    const int ie_start = 36;
    if (len <= ie_start) return;

    obs.kind = (st == 8) ? ObsKind::WifiApBeacon : ObsKind::WifiApProbeResp;
    memcpy(obs.addr, h->addr3, 6); // BSSID

    extract_ssid_ie(payload, len, ie_start, obs.ssid, &obs.ssid_len);

    xQueueSendFromISR(g_obs_q, &obs, nullptr);
  }
  else if (st == 4) {
    // probe request: client SA in addr2; IEs begin immediately after header (24)
    obs.kind = ObsKind::WifiProbeReq;
    memcpy(obs.addr, h->addr2, 6);

    // OPTIONAL: extract probed SSID(s) (often SSID IE is present, may be empty or wildcard)
    const int ie_start = 24;
    if (len > ie_start) {
      extract_ssid_ie(payload, len, ie_start, obs.ssid, &obs.ssid_len);
    }

    xQueueSendFromISR(g_obs_q, &obs, nullptr);
  }
}

// ----------------------------- BLE scanning -----------------------------

class ScanCB : public NimBLEScanCallbacks {
public:
  void onResult(const NimBLEAdvertisedDevice* dev) override {
    Observation obs{};
    obs.kind = ObsKind::BleAdv;
    obs.ts_s = now_s();
    obs.rssi_dbm = (int8_t)dev->getRSSI();

    // NimBLE stores ble_addr_t.val in little-endian (val[0]=LSB, val[5]=OUI MSB).
    // The rest of the pipeline — GetVendor(), IsMacRandomized(), macToString(),
    // watchlist JSON — assumes canonical big-endian (addr[0]=OUI MSB), matching
    // how the 802.11 paths fill obs.addr. Reverse on entry so BLE addresses live
    // in canonical order everywhere downstream.
    NimBLEAddress a = dev->getAddress();
    const ble_addr_t* addr_ptr = a.getBase();
    std::reverse_copy(addr_ptr->val, addr_ptr->val + 6, obs.addr);

    const std::vector<uint8_t>& p = dev->getPayload();
    BleTracker::GetName(p.data(), p.size(), obs.ssid, &obs.ssid_len);

    if (g_bleTracker) {
      const TrackerInfo info = g_bleTracker->Inspect(*dev, obs.ssid, obs.ssid_len);
      obs.tracker_type = info.type;
      obs.tracker_google_mfr = info.google_mfr;
      obs.tracker_samsung_subtype = info.samsung_subtype;
      obs.tracker_confidence = info.confidence;
    }

    if (g_bleGlasses) {
      const GlassesInfo ginfo = g_bleGlasses->Inspect(*dev, obs.ssid, obs.ssid_len);
      obs.glasses_type = ginfo.type;
      obs.glasses_confidence = ginfo.confidence;
    }

    if (g_bleFlock) {
      const FlockInfo finfo = g_bleFlock->Inspect(*dev, obs.ssid, obs.ssid_len);
      obs.flock_type = finfo.type;
      obs.flock_confidence = finfo.confidence;
    }

    xQueueSend(g_obs_q, &obs, 0);
  }
};

// ----------------------------- Tasks -----------------------------

static void processing_task(void*) {
  Observation obs;
  while (true) {
    if (xQueueReceive(g_obs_q, &obs, pdMS_TO_TICKS(250)) == pdTRUE) {
      process_observation(obs);
    }
    uint32_t ts_s = now_s();
    maybe_advance_segment(ts_s);
    expire_tables(ts_s);
  }
}

static void wifi_hop_task(void*) {
  uint8_t ch = WIFI_CH_MIN;
  while (true) {
    esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);
    ch++;
    if (ch > WIFI_CH_MAX) ch = WIFI_CH_MIN;
    vTaskDelay(pdMS_TO_TICKS(HOP_MS));
  }
}

// Logs esp_err_t results loudly on failure so a broken Wi-Fi init is never silent
// (previously esp_wifi_init() could exhaust heap allocating RX buffers, log an IDF-level
// error, and the code would carry on as if nothing happened -- the sniffer was then
// silently dead for the rest of the session).
// M15: `tolerate`, when set, is an additional esp_err_t treated as success -- e.g.
// ESP_ERR_INVALID_STATE ("already created/initialized") for calls like
// esp_event_loop_create_default() that are harmless to call redundantly.
static inline bool CheckEspErr(const char* what, esp_err_t err, esp_err_t tolerate = ESP_OK) {
  if (err == ESP_OK) {
    Serial.printf("[wifi-init] %s ok\n", what);
    return true;
  }
  if (tolerate != ESP_OK && err == tolerate) {
    Serial.printf("[wifi-init] %s: %s (0x%x) -- already done, treating as ok\n",
                  what, esp_err_to_name(err), (unsigned)err);
    return true;
  }
  Serial.printf("[wifi-init] %s FAILED: %s (0x%x)\n", what, esp_err_to_name(err), (unsigned)err);
  return false;
}

void DeviceTracker::initWifiSniffer() {
  // Promiscuous RX-only capture needs no TCP/IP stack: no lwIP, no netif, no DHCP/IP
  // assignment ever happens on this device. Dropping esp_netif_init() and
  // esp_netif_create_default_wifi_sta() removes the lwIP tcpip task (its stack + internal
  // pools) from the heap entirely. esp_event_loop_create_default() is kept: esp_wifi_init()
  // registers WIFI_EVENT handlers against the default event loop and needs it to exist.
  // NOTE: if a future hardware run shows esp_wifi_start() failing without a netif
  // (step 1's logging will make this loud), revert this and restore both calls above
  // esp_wifi_init().
  CheckEspErr("esp_event_loop_create_default", esp_event_loop_create_default(), ESP_ERR_INVALID_STATE);
  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  // Promiscuous RX-only sniffer: no association, no TX traffic, no AMPDU/AMSDU
  // aggregation needed. Trim buffer counts to cut static/heap Wi-Fi driver RAM.
  // round2 step6: tried lower still (static 3, dynamic 6). esp_wifi.h documents an
  // explicit minimum only for mgmt_sbuf_num ("minimum value is 6"); static_rx_buf_num/
  // dynamic_rx_buf_num carry no documented minimum in the installed esp_wifi.h, and this
  // machine has no local ESP-IDF Kconfig source to check the Kconfig-declared range either
  // (Arduino-ESP32 ships only the prebuilt driver + generated sdkconfig headers). These are
  // plain struct-field assignments, not Kconfig-validated at compile time, so this will
  // build regardless; whether the (closed-source) driver accepts or clamps/rejects it can
  // only be confirmed at runtime. Step 1's CheckEspErr("esp_wifi_init", ...) will log
  // loudly if esp_wifi_init() fails -- revert to static=4/dynamic=8 if the next hardware
  // flash shows that failure.
  cfg.static_rx_buf_num = 3;
  cfg.dynamic_rx_buf_num = 6;
  cfg.tx_buf_type = 1;
  cfg.dynamic_tx_buf_num = 8;
  cfg.static_tx_buf_num = 0;
  cfg.ampdu_rx_enable = 0;
  cfg.ampdu_tx_enable = 0;
  cfg.amsdu_tx_enable = 0;
  cfg.nvs_enable = 0;
  cfg.rx_ba_win = 0;
  const bool wifi_init_ok = CheckEspErr("esp_wifi_init", esp_wifi_init(&cfg));

  // 2. Start Wi-Fi (Required before scanning or promiscuous mode)
  CheckEspErr("esp_wifi_set_mode", esp_wifi_set_mode(WIFI_MODE_STA));
  const bool wifi_start_ok = CheckEspErr("esp_wifi_start", esp_wifi_start());

  // 4. Configure Sniffer Settings
  //esp_wifi_set_ps(WIFI_PS_NONE); // Can't do this with BLE active
  wifi_promiscuous_filter_t filter = { .filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT };
  CheckEspErr("esp_wifi_set_promiscuous_filter", esp_wifi_set_promiscuous_filter(&filter));
  CheckEspErr("esp_wifi_set_promiscuous_rx_cb", esp_wifi_set_promiscuous_rx_cb(&wifi_promisc_cb));

  // 5. Enable Promiscuous Mode
  // If the scan is async, promiscuous mode may interfere with the scan's ability 
  // to hop channels automatically. It is often safer to enable this AFTER 
  // the scan completes in your event handler.
  CheckEspErr("esp_wifi_set_promiscuous", esp_wifi_set_promiscuous(true));
  CheckEspErr("esp_wifi_set_channel", esp_wifi_set_channel(1, WIFI_SECOND_CHAN_NONE));

  if (!wifi_init_ok || !wifi_start_ok) {
    Serial.println("[wifi-init] *** Wi-Fi sniffer did NOT initialize cleanly -- promiscuous capture is likely dead ***");
  }

  Serial.println("Wi-Fi scan started and sniffer initialized");
}

void DeviceTracker::initBleScan() {
  // Shrink the NimBLE controller's advertisement duplicate-filter cache from its
  // default of 100 entries to 20 (min allowed is 10); this sizes
  // bt_cfg.normal_adv_size / ble_ll_rsp_dup_list_count / ble_ll_adv_dup_list_count
  // and the VHCI dup-cache, saving controller RAM. Independent of
  // _bleScan->setDuplicateFilter(false) below, which is a separate host-side
  // app-level filter we intentionally leave off. Must be called before init().
  NimBLEDevice::setScanDuplicateCacheSize(20);
  if (!NimBLEDevice::init("")) {
    Serial.println("[ble-init] NimBLEDevice::init FAILED");
  }
  // M1: setPower(int8_t dbm, ...) takes a raw dBm value, not an esp_power_level_t enum --
  // passing ESP_PWR_LVL_P9 (enum value 7) here would silently ask for 7 dBm instead of the
  // intended +9 dBm. setPowerLevel() takes the enum directly.
  NimBLEDevice::setPowerLevel(ESP_PWR_LVL_P9);

  _bleScan = NimBLEDevice::getScan();
  _bleScan->setScanCallbacks(new ScanCB(), false);
  _bleScan->setActiveScan(true);
  _bleScan->setInterval(45);
  _bleScan->setWindow(15);
  _bleScan->setMaxResults(0);
  _bleScan->setDuplicateFilter(false);
  if (!_bleScan->start(0, false, false)) {
    Serial.println("[ble-init] NimBLEScan::start FAILED -- BLE scanning is likely dead");
  }

  Serial.println("BLE sniffer started");
}

void DeviceTracker::stopBleScan() {
  if (_bleScan) {
    _bleScan->stop();
    NimBLEDevice::deinit(true);
    _bleScan = nullptr;
    Serial.println("BLE sniffer stopped");
  }
}

void DeviceTracker::restartBleScan() {
  stopBleScan();
  initBleScan();
}

void DeviceTracker::initBleTracker()
{
  g_bleTracker = new BleTracker();
  g_bleGlasses = new BleGlasses();
  g_bleFlock   = new BleFlock();
}

static constexpr int OBS_Q_LEN = 64;

// Keep Observation as-is for now (we’ll slim it later if needed).
static StaticQueue_t g_obs_q_struct;
static uint8_t g_obs_q_storage[OBS_Q_LEN * sizeof(Observation)];

static void init_obs_queue() {
  g_obs_q = xQueueCreateStatic(
      OBS_Q_LEN,
      sizeof(Observation),
      g_obs_q_storage,
      &g_obs_q_struct
  );
}

static StaticTask_t g_proc_tcb;
static StackType_t  g_proc_stack[3072 / sizeof(StackType_t)]; // hiwater ~760 B used (round2 telemetry): 8192->3072, keeps >=2 KB margin

static StaticTask_t g_hop_tcb;
static StackType_t  g_hop_stack[2048 / sizeof(StackType_t)];  // hiwater ~684 B used (round2 telemetry): 4096->2048, keeps >=1.3 KB margin

// Handles for stack high-water-mark telemetry (see DeviceTracker::taskStackHighWater).
static TaskHandle_t g_proc_task_handle = nullptr;
static TaskHandle_t g_hop_task_handle  = nullptr;

static void start_tasks() {
  g_proc_task_handle = xTaskCreateStaticPinnedToCore(processing_task, "dt_proc",
      (uint32_t)(sizeof(g_proc_stack)/sizeof(g_proc_stack[0])),
      nullptr, 10, g_proc_stack, &g_proc_tcb, 0);

  g_hop_task_handle = xTaskCreateStaticPinnedToCore(wifi_hop_task, "dt_hop",
      (uint32_t)(sizeof(g_hop_stack)/sizeof(g_hop_stack[0])),
      nullptr, 6, g_hop_stack, &g_hop_tcb, 0);
}


// ----------------------------- DeviceTracker API -----------------------------

bool DeviceTracker::begin() {
  Serial.println("DeviceTracker starting...");

  init_obs_queue();
  if (!g_obs_q) return false;

  initWifiSniffer();
  initBleScan();
  initBleTracker();

  readIgnorelist();
  readWatchlist();

  start_tasks();

  // expose segment stats
  _segment_id = g_segment_id;
  _move_segments = g_move_segments;
  _last_env_tick_s = g_last_env_tick_s;
  return true;
}

// Telemetry accessor: current stack high-water mark (in bytes remaining unused, i.e.
// the FreeRTOS "worst case free" figure) for the two statically-created DeviceTracker
// tasks. Returns false (leaving proc/hop untouched) if a task hasn't been created yet.
bool DeviceTracker::taskStackHighWater(size_t& proc, size_t& hop) {
  if (!g_proc_task_handle || !g_hop_task_handle) return false;
  proc = (size_t)uxTaskGetStackHighWaterMark(g_proc_task_handle) * sizeof(StackType_t);
  hop  = (size_t)uxTaskGetStackHighWaterMark(g_hop_task_handle)  * sizeof(StackType_t);
  return true;
}

int DeviceTracker::buildSnapshot(EntityView* out, int maxOut) {
  int n = 0;
  uint32_t ts = now_s();

  // Stationary-ratio heuristic (moved in from main.cpp): if the environment
  // segmentation hasn't advanced recently, the user is likely stationary.
  const uint32_t last_env = g_last_env_tick_s;
  const uint32_t dt = (last_env > 0) ? (ts - last_env) : 0;
  const float stationary_ratio = dt >= 120 ? 1.0f : (float)dt / 120.0f;

  portENTER_CRITICAL(&g_lock);

  // tracks
  for (int i = 0; i < MAX_TRACKS && n < maxOut; i++) {
    if (!g_tracks[i].in_use) continue;
    const Track& t = g_tracks[i];

    EntityView e{};
    e.kind = (t.kind == TrackKind::WifiClient) ? EntityKind::WifiClient : EntityKind::BleAdv;
    e.index = t.index;
    memcpy(e.addr, t.addr, 6);
    e.vendor = t.vendor;
    e.flags = t.flags;
    e.rssi = (int)lroundf(t.ema_rssi);
    e.age_s = (t.last_seen_s - t.first_seen_s);
    e.last_seen_s = t.last_seen_s;
    e.env_hits = t.env_hits;
    e.seen_windows = t.seen_windows;
    e.near_windows = t.near_windows;
    e.crowd = t.crowd_ema;
    e.score = score_track(t, stationary_ratio);
    e.tracker_type = t.tracker_type;
    e.tracker_google_mfr = t.tracker_google_mfr;
    e.tracker_samsung_subtype = t.tracker_samsung_subtype;
    e.tracker_confidence = t.tracker_confidence;
    e.glasses_type = t.glasses_type;
    e.glasses_confidence = t.glasses_confidence;
    e.flock_type = t.flock_type;
    e.flock_confidence = t.flock_confidence;

    out[n++] = e;
  }

  portEXIT_CRITICAL(&g_lock);

  // I6: deliberate release/re-acquire between the tracks and anchors loops (rather than
  // one critical section spanning both) so the ISR-fed observation queue -- and any other
  // context waiting on g_lock -- isn't starved for the whole snapshot. Cosmetic side effect:
  // the tracks and anchors loops may observe two slightly different instants of state.
  portENTER_CRITICAL(&g_lock);

  // anchors (APs): showable, but not “suspicious” by default
  for (int i = 0; i < MAX_ANCHORS && n < maxOut; i++) {
    if (!g_anchors[i].in_use) continue;
    const Anchor& a = g_anchors[i];

    EntityView e{};
    e.kind = EntityKind::WifiAp;
    e.index = a.index;
    memcpy(e.addr, a.addr, 6);
    e.vendor = a.vendor;
    e.flags = a.flags;
    e.ssid_len = std::min<uint8_t>(a.ssid_len, sizeof(e.ssid) - 1);
    if (e.ssid_len) memcpy(e.ssid, a.ssid, e.ssid_len);
    e.ssid[e.ssid_len] = '\0';
    e.rssi = a.last_rssi;
    e.age_s = (ts - a.last_seen_s);
    e.last_seen_s = a.last_seen_s;

    e.score = 0.0f;           // anchors not “suspicious” by default
    e.tracker_type = TrackerType::Unknown;
    e.tracker_google_mfr = GoogleFmnManufacturer::Unknown;
    e.tracker_samsung_subtype = SamsungTrackerSubtype::Unknown;
    e.tracker_confidence = 0;

    e.flags = a.flags;

    out[n++] = e;
  }

  portEXIT_CRITICAL(&g_lock);

  std::sort(out, out + n, [](const EntityView& a, const EntityView& b) {
    bool a_watched = HasFlag(a.flags, EntityFlags::Watching);
    bool b_watched = HasFlag(b.flags, EntityFlags::Watching);
    bool a_ignored = HasFlag(a.flags, EntityFlags::Ignoring);
    bool b_ignored = HasFlag(b.flags, EntityFlags::Ignoring);

    if (a_watched != b_watched) return a_watched > b_watched;
    if (a_ignored != b_ignored) return a_ignored < b_ignored;
    if (a.score != b.score) return a.score > b.score;
    if (a.rssi != b.rssi) return a.rssi > b.rssi;
    return a.index < b.index;
  });

  _segment_id = g_segment_id;
  _move_segments = g_move_segments;
  _last_env_tick_s = g_last_env_tick_s;

  return n;
}

void DeviceTracker::updateEntity(const EntityView* in)
{
  portENTER_CRITICAL(&g_lock);

  if (in->kind == EntityKind::WifiAp)
  {
    for (int i = 0; i < MAX_ANCHORS; ++i) {
      if (!g_anchors[i].in_use) continue;
      // I1: match on index AND MAC, not index alone -- g_next_index (uint32_t) truncates
      // into a uint16_t Track/Anchor::index, so after enough allocations an index value
      // can theoretically be reused by an unrelated entity; the MAC check makes that a
      // guaranteed no-op instead of silently flipping flags on the wrong device.
      if (g_anchors[i].index != in->index) continue;
      if (memcmp(g_anchors[i].addr, in->addr, 6) != 0) continue;

      if (HasFlag(in->flags, EntityFlags::Watching))
        SetFlag(g_anchors[i].flags, EntityFlags::Watching);
      else
        ClearFlag(g_anchors[i].flags, EntityFlags::Watching);
      
      if (HasFlag(in->flags, EntityFlags::Ignoring))
        SetFlag(g_anchors[i].flags, EntityFlags::Ignoring);
      else
        ClearFlag(g_anchors[i].flags, EntityFlags::Ignoring);

      if (HasFlag(in->flags, EntityFlags::Ignoring))
        ignore_add_unlocked(g_anchors[i].addr);
      else
        ignore_remove_unlocked(g_anchors[i].addr);

      portEXIT_CRITICAL(&g_lock);
      return;
    }
  }
  else
  {
    for (int i = 0; i < MAX_TRACKS; ++i) {
      if (!g_tracks[i].in_use) continue;
      // I1: match on index AND MAC -- see the anchor loop above for why.
      if (g_tracks[i].index != in->index) continue;
      if (memcmp(g_tracks[i].addr, in->addr, 6) != 0) continue;

      if (HasFlag(in->flags, EntityFlags::Watching))
        SetFlag(g_tracks[i].flags, EntityFlags::Watching);
      else
        ClearFlag(g_tracks[i].flags, EntityFlags::Watching);
      
      if (HasFlag(in->flags, EntityFlags::Ignoring))
        SetFlag(g_tracks[i].flags, EntityFlags::Ignoring);
      else
        ClearFlag(g_tracks[i].flags, EntityFlags::Ignoring);

      if (HasFlag(in->flags, EntityFlags::Ignoring))
        ignore_add_unlocked(g_tracks[i].addr);
      else
        ignore_remove_unlocked(g_tracks[i].addr);

      portEXIT_CRITICAL(&g_lock);
      return;
    }
  }

  portEXIT_CRITICAL(&g_lock);
}

void DeviceTracker::reset()
{
  // Clear pending observations so we don't immediately repopulate from old data.
  // NOTE: This may race with ISR producers; if you see issues, consider gating producers
  // with a global "paused" flag checked before xQueueSend*.
  if (g_obs_q) {
    xQueueReset(g_obs_q);
  }

  portENTER_CRITICAL(&g_lock);

  // 1) Clear non-watched tracks/anchors in-place (O(1) extra memory)
  for (int i = 0; i < MAX_TRACKS; ++i) {
    if (!g_tracks[i].in_use) continue;

    if (HasFlag(g_tracks[i].flags, EntityFlags::Watching)) {
      // Leave watched tracks untouched
      continue;
    }

    // Fully clear the slot
    g_tracks[i] = Track{};
  }

  for (int i = 0; i < MAX_ANCHORS; ++i) {
    if (!g_anchors[i].in_use) continue;

    if (HasFlag(g_anchors[i].flags, EntityFlags::Watching)) {
      // Leave watched anchors untouched
      continue;
    }

    g_anchors[i] = Anchor{};
  }

  // 2) Recompute g_next_index so we don't collide with preserved watched entities.
  //    (Preserves stable indices for watched entities.)
  uint16_t maxIdx = 0;
  for (int i = 0; i < MAX_TRACKS; ++i) {
    if (g_tracks[i].in_use) maxIdx = std::max<uint16_t>(maxIdx, g_tracks[i].index);
  }
  for (int i = 0; i < MAX_ANCHORS; ++i) {
    if (g_anchors[i].in_use) maxIdx = std::max<uint16_t>(maxIdx, g_anchors[i].index);
  }
  g_next_index = (uint32_t)maxIdx + 1;
  if (g_next_index == 0) g_next_index = 1; // paranoia if maxIdx was 0xFFFF

  // 3) Reset env segmentation / movement stats (as before)
  g_last_fp = EnvFingerprint{};
  g_last_env_tick_s = 0;
  g_segment_id = 1;
  g_move_segments = 0;

  // 4) Reset crowd window (as before)
  g_current_window = 0;
  g_window_unique_hits = 0;

  portEXIT_CRITICAL(&g_lock);

  // Expose reset stats
  _segment_id = g_segment_id;
  _move_segments = g_move_segments;
  _last_env_tick_s = g_last_env_tick_s;
}

bool DeviceTracker::readWatchlist()
{
  fs::FS& fs = SPIFFS;

  File f = fs.open(PATH_WATCHLIST_JSON, FILE_READ);
  if (!f) {
    Serial.printf("[watchlist] no file: %s\n", PATH_WATCHLIST_JSON);
    return false;
  }

  if (f.size() == 0) {
    Serial.printf("[watchlist] file is empty: %s\n", PATH_WATCHLIST_JSON);
    f.close();
    return false;
  }

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, f);
  f.close();

  if (err) {
    Serial.printf("[watchlist] JSON parse failed: %s\n", err.c_str());
    return false;
  }

  JsonArray items = doc["items"].as<JsonArray>();
  if (items.isNull()) {
    Serial.println("[watchlist] missing 'items'");
    return false;
  }

  // v3 introduced canonical BLE MAC storage. Files at v2 or below have BleAdv
  // MACs in reversed (NimBLE little-endian) order — flip them on the way in
  // so they match live observations from this build forward.
  const int fileVersion = doc["version"].is<int>() ? doc["version"].as<int>() : 1;
  const bool reverseBleMacs = (fileVersion < 3);

  const uint32_t ts = now_s();

  uint32_t applied = 0;
  uint32_t skipped = 0;

  portENTER_CRITICAL(&g_lock);

  for (JsonVariant v : items) {
    JsonObject it = v.as<JsonObject>();
    if (it.isNull()) { skipped++; continue; }

    const char* kindStr = it["kind"].as<const char*>();
    const char* macStr  = it["mac"].as<const char*>();

    EntityKind ek;

    if (!kindStr || !macStr || !parseKind(kindStr, ek) || !parseMac(macStr, mac_temp)) {
      skipped++;
      continue;
    }

    if (reverseBleMacs && ek == EntityKind::BleAdv) {
      std::reverse(mac_temp, mac_temp + 6);
    }

    if (ek == EntityKind::WifiAp) {
      Anchor* a = nullptr;

      for (int i = 0; i < MAX_ANCHORS; ++i) {
        if (g_anchors[i].in_use && memcmp(g_anchors[i].addr, mac_temp, 6) == 0) { a = &g_anchors[i]; break; }
      }

      if (!a) {
        for (int i = 0; i < MAX_ANCHORS; ++i) {
          if (!g_anchors[i].in_use) {
            Anchor& na = g_anchors[i];
            na = Anchor{};
            na.in_use = true;
            memcpy(na.addr, mac_temp, 6);
            na.vendor = GetVendor(mac_temp);
            na.flags  = EntityFlags::None;
            na.index  = next_index();
            na.last_seen_s = ts;
            na.last_rssi   = -95;
            a = &na;
            break;
          }
        }
      }

      if (!a) { skipped++; continue; }

      a->flags |= EntityFlags::Watching;

      if (it["ssid"].is<const char*>()) {
        const char* ss = it["ssid"];
        size_t n = std::min<size_t>(strlen(ss), sizeof(a->ssid));
        a->ssid_len = (uint8_t)n;
        if (n) memcpy(a->ssid, ss, n);
      }

      applied++;
    }
    else {
      TrackKind tk = (ek == EntityKind::BleAdv) ? TrackKind::BleAdv : TrackKind::WifiClient;
      Track* t = nullptr;

      for (int i = 0; i < MAX_TRACKS; ++i) {
        if (g_tracks[i].in_use && g_tracks[i].kind == tk && memcmp(g_tracks[i].addr, mac_temp, 6) == 0) { t = &g_tracks[i]; break; }
      }

      if (!t) {
        for (int i = 0; i < MAX_TRACKS; ++i) {
          if (!g_tracks[i].in_use) {
            Track& nt = g_tracks[i];
            nt = Track{};
            nt.in_use = true;
            nt.kind   = tk;
            memcpy(nt.addr, mac_temp, 6);
            nt.vendor = GetVendor(mac_temp);
            nt.flags  = EntityFlags::None;
            nt.index  = next_index();
            nt.first_seen_s = ts;
            nt.last_seen_s  = ts;
            nt.ema_rssi     = -95.0f;
            t = &nt;
            break;
          }
        }
      }

      if (!t) { skipped++; continue; }

      // ---- Restore tracker fields (optional) ----
      // Keep each independent; you can choose to "sanitize" later if desired.
      if (it["tracker_type"].is<const char*>()) {
        TrackerType tt{};
        if (BleTracker::ParseTrackerType(it["tracker_type"].as<const char*>(), tt)) {
          t->tracker_type = tt;
        }
      }

      if (it["tracker_google_mfr"].is<const char*>()) {
        GoogleFmnManufacturer gm{};
        if (BleTracker::ParseGoogleMfr(it["tracker_google_mfr"].as<const char*>(), gm)) {
          t->tracker_google_mfr = gm;
        }
      }

      if (it["tracker_samsung_subtype"].is<const char*>()) {
        SamsungTrackerSubtype ss{};
        if (BleTracker::ParseSamsungSubtype(it["tracker_samsung_subtype"].as<const char*>(), ss)) {
          t->tracker_samsung_subtype = ss;
        }
      }

      if (it["tracker_confidence"].is<uint8_t>()) {
        t->tracker_confidence = it["tracker_confidence"].as<uint8_t>();
      }

      if (it["glasses_type"].is<const char*>()) {
        GlassesType gt{};
        if (BleGlasses::ParseGlassesType(it["glasses_type"].as<const char*>(), gt)) {
          t->glasses_type = gt;
        }
      }

      if (it["glasses_confidence"].is<uint8_t>()) {
        t->glasses_confidence = it["glasses_confidence"].as<uint8_t>();
      }

      if (it["flock_type"].is<const char*>()) {
        FlockType ft{};
        if (BleFlock::ParseFlockType(it["flock_type"].as<const char*>(), ft)) {
          t->flock_type = ft;
        }
      }

      if (it["flock_confidence"].is<uint8_t>()) {
        t->flock_confidence = it["flock_confidence"].as<uint8_t>();
      }

      t->flags |= EntityFlags::Watching;
      applied++;
    }
  }

  // Fix next index
  uint16_t maxIdx = 0;
  for (int i = 0; i < MAX_TRACKS; ++i)  if (g_tracks[i].in_use)  maxIdx = std::max<uint16_t>(maxIdx, g_tracks[i].index);
  for (int i = 0; i < MAX_ANCHORS; ++i) if (g_anchors[i].in_use) maxIdx = std::max<uint16_t>(maxIdx, g_anchors[i].index);
  g_next_index = (uint32_t)maxIdx + 1;
  if (g_next_index == 0) g_next_index = 1;

  portEXIT_CRITICAL(&g_lock);

  Serial.printf("[watchlist] json=%u applied=%u skipped=%u\n",
                (unsigned)items.size(), (unsigned)applied, (unsigned)skipped);

  return applied > 0;
}

bool DeviceTracker::writeWatchlist()
{
  fs::FS& fs = SPIFFS;

  auto printJsonEscaped = [](Print& p, const uint8_t* s, size_t n) {
    for (size_t i = 0; i < n; ++i) {
      unsigned char c = s[i];
      switch (c) {
        case '\\': p.print("\\\\"); break;
        case '\"': p.print("\\\""); break;
        case '\n': p.print("\\n"); break;
        case '\r': p.print("\\r"); break;
        case '\t': p.print("\\t"); break;
        default:
          if (c < 0x20) { /* drop */ }
          else p.print((char)c);
          break;
      }
    }
  };

  File f = fs.open(PATH_WATCHLIST_JSON, FILE_WRITE);
  if (!f) {
    Serial.printf("[watchlist] open failed: %s\n", PATH_WATCHLIST_JSON);
    return false;
  }

  // v3: BLE MACs are stored canonical (addr[0]=OUI MSB) to match WiFi.
  // v2 and earlier wrote them in NimBLE little-endian order; readWatchlist
  // detects version < 3 and byte-reverses BleAdv entries on load.
  f.print("{\"version\":3,\"items\":[");
  bool first = true;

  // ---------- Anchors ----------
  for (int i = 0; i < MAX_ANCHORS; ++i) {
    bool in_use = false;
    bool watching = false;
    uint8_t ssid_len = 0;

    portENTER_CRITICAL(&g_lock);
    if (g_anchors[i].in_use) {
      in_use = true;
      watching = HasFlag(g_anchors[i].flags, EntityFlags::Watching);
      if (watching) {
        memcpy(mac_temp, g_anchors[i].addr, 6);

        ssid_len = std::min<uint8_t>(g_anchors[i].ssid_len, (uint8_t)sizeof(ssid_temp));
        if (ssid_len) memcpy(ssid_temp, g_anchors[i].ssid, ssid_len);
      }
    }
    portEXIT_CRITICAL(&g_lock);

    if (!in_use || !watching) continue;

    if (!macToString(mac_temp, mac_temp_str)) continue;

    if (!first) f.print(",");
    first = false;

    f.print("{\"kind\":\"WifiAp\",\"mac\":\"");
    f.print(mac_temp_str);
    f.print("\"");

    if (ssid_len > 0) {
      f.print(",\"ssid\":\"");
      printJsonEscaped(f, ssid_temp, ssid_len);
      f.print("\"");
    }

    f.print("}");
  }

  // ---------- Tracks ----------
  for (int i = 0; i < MAX_TRACKS; ++i) {
    bool in_use = false;
    bool watching = false;
    TrackKind tk{};

    TrackerType tt = TrackerType::Unknown;
    GoogleFmnManufacturer gm = GoogleFmnManufacturer::Unknown;
    SamsungTrackerSubtype ss = SamsungTrackerSubtype::Unknown;
    uint8_t tc = 0;
    GlassesType gt = GlassesType::Unknown;
    uint8_t gc = 0;
    FlockType ft = FlockType::Unknown;
    uint8_t fc = 0;

    portENTER_CRITICAL(&g_lock);
    if (g_tracks[i].in_use) {
      in_use = true;
      watching = HasFlag(g_tracks[i].flags, EntityFlags::Watching);
      if (watching) {
        tk = g_tracks[i].kind;
        memcpy(mac_temp, g_tracks[i].addr, 6);

        tt = g_tracks[i].tracker_type;
        gm = g_tracks[i].tracker_google_mfr;
        ss = g_tracks[i].tracker_samsung_subtype;
        tc = g_tracks[i].tracker_confidence;
        gt = g_tracks[i].glasses_type;
        gc = g_tracks[i].glasses_confidence;
        ft = g_tracks[i].flock_type;
        fc = g_tracks[i].flock_confidence;
      }
    }
    portEXIT_CRITICAL(&g_lock);

    if (!in_use || !watching) continue;

    if (!macToString(mac_temp, mac_temp_str)) continue;

    if (!first) f.print(",");
    first = false;

    const char* kindStr = (tk == TrackKind::BleAdv) ? "BleAdv" : "WifiClient";

    f.print("{\"kind\":\"");
    f.print(kindStr);
    f.print("\",\"mac\":\"");
    f.print(mac_temp_str);
    f.print("\"");

    // ---- tracker fields ----
    if (tt != TrackerType::Unknown) {
      f.print(",\"tracker_type\":\"");
      f.print(BleTracker::TrackerTypeName(tt));
      f.print("\"");
    }
    if (gm != GoogleFmnManufacturer::Unknown) {
      f.print(",\"tracker_google_mfr\":\"");
      f.print(BleTracker::GoogleMfrName(gm));
      f.print("\"");
    }
    if (ss != SamsungTrackerSubtype::Unknown) {
      f.print(",\"tracker_samsung_subtype\":\"");
      f.print(BleTracker::SamsungSubtypeName(ss));
      f.print("\"");
    }
    if (tc != 0) {
      f.print(",\"tracker_confidence\":");
      f.print((unsigned)tc);
    }

    // ---- glasses fields ----
    if (gt != GlassesType::Unknown) {
      f.print(",\"glasses_type\":\"");
      f.print(BleGlasses::GlassesTypeName(gt));
      f.print("\"");
    }
    if (gc != 0) {
      f.print(",\"glasses_confidence\":");
      f.print((unsigned)gc);
    }

    // ---- flock fields ----
    if (ft != FlockType::Unknown) {
      f.print(",\"flock_type\":\"");
      f.print(BleFlock::FlockTypeName(ft));
      f.print("\"");
    }
    if (fc != 0) {
      f.print(",\"flock_confidence\":");
      f.print((unsigned)fc);
    }

    f.print("}");
  }

  f.print("]}");
  f.close();

  Serial.printf("[watchlist] wrote %s\n", PATH_WATCHLIST_JSON);
  return true;
}

bool DeviceTracker::readIgnorelist()
{
  fs::FS& fs = SPIFFS;

  File f = fs.open(PATH_IGNORELIST_JSON, FILE_READ);
  if (!f) {
    Serial.printf("[ignorelist] no file: %s\n", PATH_IGNORELIST_JSON);
    return false;
  }

  if (f.size() == 0) {
    Serial.printf("[ignorelist] file is empty: %s\n", PATH_IGNORELIST_JSON);
    f.close();
    return false;
  }

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, f);
  f.close();

  if (err) {
    Serial.printf("[ignorelist] JSON parse failed: %s\n", err.c_str());
    return false;
  }

  JsonArray items = doc["items"].as<JsonArray>();
  if (items.isNull()) {
    Serial.println("[ignorelist] missing 'items'");
    return false;
  }

  uint32_t loaded  = 0;
  uint32_t skipped = 0;

  portENTER_CRITICAL(&g_lock);

  ignore_clear_unlocked();

  for (JsonVariant v : items) {
    JsonObject it = v.as<JsonObject>();
    if (it.isNull()) { skipped++; continue; }

    const char* macStr = it["mac"].as<const char*>();

    if (!macStr || !parseMac(macStr, mac_temp)) {
      skipped++;
      continue;
    }

    if (ignore_add_unlocked(mac_temp)) loaded++;
    else skipped++; // table full
  }

  // Ensure current live entities reflect ignore list
  ignore_apply_to_entities_unlocked();

  portEXIT_CRITICAL(&g_lock);

  Serial.printf("[ignorelist] json=%u loaded=%u skipped=%u\n",
                (unsigned)items.size(), (unsigned)loaded, (unsigned)skipped);

  return loaded > 0;
}

bool DeviceTracker::writeIgnorelist()
{
  fs::FS& fs = SPIFFS;

  File f = fs.open(PATH_IGNORELIST_JSON, FILE_WRITE);
  if (!f) {
    Serial.printf("[ignorelist] open failed: %s\n", PATH_IGNORELIST_JSON);
    return false;
  }

  f.print("{\"version\":1,\"items\":[");

  bool first = true;

  for (int i = 0; i < MAX_IGNORES; ++i) {
    bool in_use = false;

    // Snapshot one entry under lock (NO file I/O while locked)
    portENTER_CRITICAL(&g_lock);
    if (g_ignores[i].in_use) {
      in_use = true;
      memcpy(mac_temp, g_ignores[i].addr, 6);
    }
    portEXIT_CRITICAL(&g_lock);

    if (!in_use) continue;

    if (!macToString(mac_temp, mac_temp_str)) continue;

    if (!first) f.print(",");
    first = false;

    f.print("{\"mac\":\"");
    f.print(mac_temp_str);
    f.print("\"}");
  }

  f.print("]}");
  f.close();

  Serial.printf("[ignorelist] wrote %s\n", PATH_IGNORELIST_JSON);
  return true;
}

void DeviceTracker::clearWatchlist()
{
  portENTER_CRITICAL(&g_lock);

  for (int i = 0; i < MAX_TRACKS; ++i) {
    if (g_tracks[i].in_use)
      ClearFlag(g_tracks[i].flags, EntityFlags::Watching);
  }
  for (int i = 0; i < MAX_ANCHORS; ++i) {
    if (g_anchors[i].in_use)
      ClearFlag(g_anchors[i].flags, EntityFlags::Watching);
  }

  portEXIT_CRITICAL(&g_lock);

  writeWatchlist();
  Serial.println("[watchlist] cleared");
}

void DeviceTracker::clearIgnorelist()
{
  portENTER_CRITICAL(&g_lock);

  ignore_clear_unlocked();

  for (int i = 0; i < MAX_TRACKS; ++i) {
    if (g_tracks[i].in_use)
      ClearFlag(g_tracks[i].flags, EntityFlags::Ignoring);
  }
  for (int i = 0; i < MAX_ANCHORS; ++i) {
    if (g_anchors[i].in_use)
      ClearFlag(g_anchors[i].flags, EntityFlags::Ignoring);
  }

  portEXIT_CRITICAL(&g_lock);

  writeIgnorelist();
  Serial.println("[ignorelist] cleared");
}

int DeviceTracker::ignoreVisible(const EntityView* items, int count)
{
  int  added = 0;
  bool table_full = false;

  for (int idx = 0; idx < count; ++idx) {
    const EntityView& in = items[idx];

    // The user is deliberately tracking watched entities; Watch/Ignore are
    // mutually exclusive elsewhere (UIGrid::toggleEntityFlag). Check the
    // view's flags here (cheap, avoids taking the lock for an obvious skip);
    // the live struct's flags are re-checked below under the lock.
    if (HasFlag(in.flags, EntityFlags::Watching)) continue;

    // Rule 1: one bounded critical section per item, not one spanning the
    // whole snapshot -- see buildSnapshot's I6 comment for why long lock
    // holds starve the ISR-fed observation queue.
    portENTER_CRITICAL(&g_lock);

    if (in.kind == EntityKind::WifiAp)
    {
      for (int i = 0; i < MAX_ANCHORS; ++i) {
        if (!g_anchors[i].in_use) continue;
        // I1: match on index AND MAC, not index alone -- see updateEntity for why.
        if (g_anchors[i].index != in.index) continue;
        if (memcmp(g_anchors[i].addr, in.addr, 6) != 0) continue;

        if (HasFlag(g_anchors[i].flags, EntityFlags::Watching)) break; // watched: skip
        if (HasFlag(g_anchors[i].flags, EntityFlags::Ignoring)) break; // already ignoring

        if (ignore_add_unlocked(g_anchors[i].addr)) {
          SetFlag(g_anchors[i].flags, EntityFlags::Ignoring);
          added++;
        } else {
          table_full = true;
        }
        break;
      }
    }
    else
    {
      for (int i = 0; i < MAX_TRACKS; ++i) {
        if (!g_tracks[i].in_use) continue;
        // I1: match on index AND MAC -- see updateEntity for why.
        if (g_tracks[i].index != in.index) continue;
        if (memcmp(g_tracks[i].addr, in.addr, 6) != 0) continue;

        if (HasFlag(g_tracks[i].flags, EntityFlags::Watching)) break; // watched: skip
        if (HasFlag(g_tracks[i].flags, EntityFlags::Ignoring)) break; // already ignoring

        if (ignore_add_unlocked(g_tracks[i].addr)) {
          SetFlag(g_tracks[i].flags, EntityFlags::Ignoring);
          added++;
        } else {
          table_full = true;
        }
        break;
      }
    }

    portEXIT_CRITICAL(&g_lock);

    // Rule 5: stop iterating once the ignore table is full; partial adds made
    // so far are kept and persisted below.
    if (table_full) break;
  }

  // Single writeIgnorelist() outside any lock, after all mutations are done.
  writeIgnorelist();

  if (table_full) {
    Serial.printf("[ignorelist] ignoreVisible: table full, added %d before stopping\n", added);
    return -1;
  }

  Serial.printf("[ignorelist] ignoreVisible: added %d\n", added);
  return added;
}

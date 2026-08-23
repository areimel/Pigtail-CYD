# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project

Pigtail is firmware that passively observes nearby Wi-Fi and BLE activity, tracks how long devices linger,
scores them, and renders them on a small display using icons, colors, and retro avatars. It also classifies
BLE trackers (AirTag/SmartTag/Tile), smart glasses (Meta Ray-Ban, Snap, EssilorLuxottica), and Flock Safety
surveillance hardware. This **CYD port** replaces the original M5Stack Cardputer's keyboard with a touch
interface and drops GPS, while preserving the core sensing, classification, and UI features. See `README.md`
for the user-facing feature list and touch controls.

## Project status: porting to the Cheap Yellow Display (CYD)

This repo is **Pigtail-CYD**, a clean fork that retargets Pigtail from the M5Stack Cardputer to the
**Cheap Yellow Display "ESP32-2432S028R"** (original ESP32-WROOM, 320×240 SPI TFT, XPT2046 resistive
touch, no PSRAM, no native USB). Phases 0–5 are complete and hardware-verified (2026-08-23); Phase 6
(CI, release polish) remains. Key planning docs and references:
- `PLAN.md` — phased build checklist (Phases 0–6) with per-phase success criteria.
- `docs/PRD.md` — requirements & Cardputer→CYD parity matrix
- `docs/devices/CYD-ESP32-2432S028R.md` — target hardware reference (pinout, quirks, RAM budget)
- `docs/devices/M5Cardputer.md` — original device reference (historical)
- `src/BoardConfig.h` — single source of truth for CYD pins/dimensions (`board::tft`, `board::touch`,
  `board::SPEAKER`, `board::LDR`, `board::BOOT_BTN`, …). Put every hardware constant here; never scatter pin numbers elsewhere.

**Decisions already made (don't re-litigate):** CYD-only, no multi-board HAL; M5Cardputer removed
entirely; input is touch (tap = select/open, on-screen action bar, long-press = destructive actions);
GPS dropped — movement segmentation uses `EnvFingerprint` only; display via **LovyanGFX** with
touch configured as a panel inside the same `LGFX_Device`.

**Porting constraints that shape every change:**
- **RAM is the central risk.** No PSRAM. Measured on hardware (2026-08-23): boot free heap before
  Wi-Fi/BLE init (after the 38,400 B sprite is allocated) is 120.5 KB; after Wi-Fi+BLE init, free
  40.3 KB / largest free block 38.9 KB / min-ever-seen 34.7 KB. Steady state over a 12-minute soak
  (n≈144 devices): free 35–38 KB flat, largest 32.7–34.8 KB, no leak. Build: static RAM 92,212 B
  (28.1% of 327,680), flash 1,324,849 B (50.5% of 2,621,440). The existing **4bpp indexed sprite**
  (38,400 B at 320×240) is the key enabler — do not switch to a 16-bit framebuffer. The sprite is
  allocated in `g_ui.begin()` **before** `g_tracker.begin()` brings up Wi-Fi/BLE, so it lands on an
  unfragmented heap — preserve that initialization order. Use `PrintHeapTelemetry()` in `main.cpp`
  to measure; tune `MAX_TRACKS`/`MAX_ANCHORS`/UI `_items[]` if thin. See "RAM tuning in place" below
  for the specific trims already applied — don't revert them casually.
- **Display driver lottery:** the same board ships with ILI9341 *or* ST7789. Default is ST7789 with
  invert **OFF** (`CYD_INVERT=0`, verified correct on hardware 2026-08-23); a board that shows a
  white/blank background instead of the splash colors needs `-DCYD_INVERT=1`. Override to
  ILI9341/BGR via flags `-DCYD_PANEL_ILI9341`, `-DCYD_BGR=0|1`, `-DCYD_ROT_OFFSET=0..3`.
- **Touch is independent of display SPI:** TFT uses HSPI (14/13/12), while XPT2046 touch uses its own pins
  (CLK 25 / MOSI 32 / MISO 39 / CS 33 / IRQ 36) on VSPI; no contention. `display::readTouch()` (in
  `Display.cpp`) is the only entry point that reads it — don't call the LGFX touch API directly
  elsewhere.
- Target reuses unchanged: `DeviceTracker`, `Track.h`, the `Ble*` classifiers, `MacPrefixes.h`,
  icons/logo/colors, `RetroAvatar`, `MarkovNameGenerator`, `DeterministicRng`. Replace: display,
  input, audio (LEDC tone on GPIO26), SD pins, board env/partitions. Remove: `GNSSModule`, battery
  indicator, all `M5.`/`M5Cardputer` calls.
- **RAM tuning in place — don't revert casually.** These trims were made deliberately to fit no-PSRAM
  RAM and are covered by the measurements above:
  - `esp_netif`/lwIP are never initialized — the Wi-Fi sniffer is RX-only (promiscuous capture), so
    no IP stack is needed.
  - Wi-Fi init buffers: `static_rx_buf_num=3`, `dynamic_rx_buf_num=6`, no AMPDU/AMSDU, NVS disabled
    (`cfg.nvs_enable=0`).
  - NimBLE PERIPHERAL/BROADCASTER/CENTRAL roles are compiled out
    (`CONFIG_BT_NIMBLE_ROLE_*_DISABLED`) — OBSERVER only; active scanning still works.
  - `NimBLEDevice::setScanDuplicateCacheSize(20)` (down from the default 100).
  - `SET_LOOP_TASK_STACK_SIZE(5120)` for the Arduino loop task.
  - DeviceTracker's own FreeRTOS tasks use small static stacks: `dt_proc` 3072 B, `dt_hop` 2048 B.
  - `MarkovNameGenerator`'s used-name ring buffer (`kUsedCap = 24`) and its non-owning
    `_sampleList` pointer (samples referenced, not copied).

## Build / Flash

PlatformIO project targeting the CYD with env `[env:cyd]` (ESP32-WROOM, 4 MB flash, 4 MB partition table).
A companion `[env:cyd-bringup]` builds a minimal touch-dot sketch for display/touch validation without
waiting for the main build.

```bash
pio run -e cyd                        # build for CYD
pio run -e cyd -t upload              # build + flash over USB (CH340/CP2102 UART bridge)
pio device monitor -b 115200          # serial console (serial over the CH340/CP2102 USB-UART bridge)
pio run -e cyd-bringup                # build minimal bringup sketch (splash + touch dots)
```

**Libraries:** `lovyan03/LovyanGFX@^1.2.0`, `h2zero/NimBLE-Arduino@^2.3.7`, `bblanchon/ArduinoJson@^7.4.2`.

**Flags preserved:** `-std=gnu++2a`, `-Os`, `-Wall`, NimBLE internal-mem allocation
(`CONFIG_BT_NIMBLE_MEM_ALLOC_MODE_INTERNAL=1`). Drop `-Wl,-zmuldefs` and USB-CDC flags (CYD uses
CH340/CP2102 UART bridge, no native USB). Bootloader lives at offset 0x1000; if flashing manually,
use `esptool.py write_flash 0x1000 <binary>` or hold BOOT when `pio run -t upload` stalls.

**Bring-up tools:** `-DPIGTAIL_HEAP_TELEMETRY` (set in `[env:cyd]`) gates the periodic 10 s heap
telemetry line in `main.cpp`'s `loop()` — drop it to silence steady-state noise once RAM headroom
is no longer under active review. `-DCYD_TOUCH_DEBUG` plus the `[env:cyd-bringup]` env build a
standalone splash + touch-dot sketch (`src/bringup/main_bringup.cpp`) for validating panel
polarity/color-order/rotation and touch axis mapping in isolation from the full firmware.

There is no test suite. CI (`.github/workflows/pio-cardputer.yml`, still the Cardputer workflow until
Phase 6) only builds, merges a bootable binary with `esptool merge_bin`, and attaches it to a GitHub
release. CI extracts the release version from the `#define VERSION "x.y.z"` line in `src/main.cpp`, so
**bump `VERSION` in `src/main.cpp` when cutting a release** — the git tag must match.

`src/MacPrefixes.h` (8500+ lines) is generated — do not hand-edit. Regenerate with
`scripts/generate_mac_file.py`, which parses an nmap MAC-prefix dump into a binary-searchable
`GetVendor(mac)` table and a `Vendor` enum.

## Architecture

The whole app is `setup()`/`loop()` in `src/main.cpp` driving two singletons: `g_tracker` (`DeviceTracker`)
for sensing and `g_ui` (`UIGrid`) for rendering. `loop()` polls touch and calls `g_ui.update()` on a
~15 Hz frame budget (`UI_FRAME_MS = 66`); all scanning happens off-thread.

**Producer/consumer split (the key design).** `DeviceTracker` (`src/DeviceTracker.cpp`, ~1650 lines,
most of the logic lives here) runs sensing in FreeRTOS tasks and ISR-context callbacks that push
lightweight `Observation` structs onto a statically allocated queue (`g_obs_q`). A `processing_task`
drains the queue and mutates the shared state arrays. Sources:
- **Wi-Fi**: promiscuous-mode RX callback (`esp_wifi_set_promiscuous_rx_cb`) + a channel-hop task.
- **BLE**: NimBLE scan with a `ScanCB : NimBLEScanCallbacks` whose `onResult` enqueues advertisements.

Shared state is held in file-static arrays in `DeviceTracker.cpp`, guarded by a `portMUX_TYPE g_lock`
spinlock — **take the lock around any access to these from a different context**:
- `g_tracks[MAX_TRACKS=96]` — Wi-Fi clients + BLE devices (`Track` in `Track.h`).
- `g_anchors[MAX_ANCHORS=48]` — Wi-Fi APs (`Anchor`).

Both caps are environment-density-sensitive: in a crowded environment they can fill up, and LRU
eviction of the oldest non-watched slot then resets that device's dwell history. Because names and
avatars are deterministically derived from the MAC (`DeterministicRng`), a re-observed device still
looks/names the same after eviction — only its accumulated score/window history is lost.

The UI never touches these arrays directly. `UIGrid` calls `buildSnapshot()` to copy a sorted array of
`EntityView` (the UI-facing, lock-free view struct) into its own buffer each frame. `buildSnapshot()`
also computes `stationary_ratio` (used by scoring) internally now, and deliberately releases and
re-acquires `g_lock` between its tracks loop and its anchors loop so the ISR-fed observation queue
isn't starved across a full scan; the two loops may then observe two slightly different instants of
state (cosmetic).

**Scoring & segmentation.** Time is bucketed into windows (`WINDOW_SEC=10`, `ENV_WINDOW_SEC=30`). A
device seen consistently across windows scores higher. "Segments" model the user moving through space:
the segment id advances when the AP-fingerprint (`EnvFingerprint`, built from `g_anchors`) changes
enough. GPS is not used. Coverage = a track's `env_hits` / `move_segments` feeds the suspicion score.

**Classification** is split into stateless inspectors that run on each advertisement and write results
back onto the `Track`:
- `BleTracker` (`BleTracker.cpp`) — find-my trackers, via Apple mfg data, Google/Samsung service UUIDs, and name heuristics.
- `BleGlasses` (`BleGlasses.cpp`) — smart glasses by company ID + name.
- `BleFlock` (`BleFlock.cpp`) — Flock hardware; priority order is mfg ID `0x09C8` (XUNTONG) → Raven service UUIDs `0x3100`–`0x3500` → name → OUI `B4:1E:52`.

These enums + the `Track`/`Anchor`/`EntityView` structs all live in `src/Track.h` — the shared data-model header.

**Persistence.** Watchlist/ignorelist/UI settings are JSON on **SPIFFS** (`/pt_watchlist.json`, `/pt_ignorelist.json`,
`/pt_uisettings.json`) so tags and preferences survive reboots. The watchlist file has a version field — MAC byte
order changed between formats (`readWatchlist` handles the legacy NimBLE little-endian layout), so preserve that
compatibility when touching serialization. UI settings (`/pt_uisettings.json`) stores grid size, icon mode, mute
flag, device type filter mask, hide-ignored flag, refresh rate, and RSSI threshold, all with a version field for
forward compatibility (old files load with defaults matching pre-filter behavior). KML export is not supported in this port.

## UI rendering

`UIGrid` (`src/UIGrid.cpp`) renders everything into one off-screen `LGFX_Sprite` (an `Indexed4bppImage`,
4bpp/16-color) then pushes it, to avoid flicker. Layout: a user-selectable grid size (Small 8×5 / Medium 4×3 /
Large 3×2) rendered as cards with dark-blue fill, grey borders, and black gutters; a 32 px bottom action bar
of 8 × 40 px buttons (`MODE │ SIZE │ WATCH │ IGNORE │ SET │ RESET │ < │ >`). Selected cards show a 2 px yellow ring;
watched devices get a red border; ignored devices are dimmed (Medium/Large; Small shows the ignore badge). Badges (watch/ignore/tracker/glasses/Flock) appear
consistently across all sizes. Three interaction modes (Grid view, Detail overlay, and full-screen Settings). Selection is "locked" to a
device id/kind across list reshuffles (`syncSelectionToId`) so the cursor doesn't jump when the sorted snapshot
changes underneath. Touch input routes via `handleTouch()`: tap a card → opens detail; tap content area → close
detail; bar buttons act on the selected entity or trigger Settings. Long-press detection (2 s visual progress outline) on WATCH / IGNORE
/ RESET buttons for destructive actions; release before 2 s for normal tap. **New files:** `src/UISettings.{h,cpp}`
(settings + `GridSize`/`GridIconMode` enums), `src/UISettingsScreen.{h,cpp}` (stateless settings-screen geometry + rendering),
`src/GridLayout.h` (constexpr geometry tables, the single source of truth for grid dimensions), `src/UIDraw.{h,cpp}` (stateless sprite helpers: clipped text, bars, scaled 1bpp
icon blit, avatar, card frame/rings, badges, formatting), `src/UICard.{h,cpp}` (Medium/Large card renderer).
`UIGrid` dispatches Small to the existing `Icon::DrawIcon` 32×32 composition and Medium/Large to `UICard::DrawDeviceCard`.
Display is driven by a global `LGFX lcd` object initialized in `Display.cpp` (ST7789 with invert OFF by default —
verified on hardware; `-DCYD_INVERT=1` is the override for boards that show a white background — plus
compile-time ILI9341/BGR flags). Touch is read exclusively via `display::readTouch()` (hardcoded XPT2046
calibration in `BoardConfig.h`) — that's the only entry point, don't call the LGFX touch API directly
elsewhere.

Visual assets are compiled-in C arrays (they live in flash, not RAM): vendor icons are 1-bit 16x16
(`Icons.h`, rendered by `Icon`/`FontRenderer`), the splash logo is 4bpp (`Logo.h`), palettes are in
`Colors.h` (which now includes `<LovyanGFX.hpp>` instead of M5 headers). `RetroAvatar.cpp` deterministically
generates a unique avatar per device, and `MarkovNameGenerator` + `Names.h` generate a stable human-readable
name — both seeded from the MAC via `DeterministicRng` so a device always looks/names the same. Audio uses
Arduino-ESP32 inline `tone(gpio, freq, ms)` via LEDC (GPIO26, non-blocking); calls respect `_muted` flag.

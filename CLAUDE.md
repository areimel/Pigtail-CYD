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
touch, no PSRAM, no native USB). The port is now feature-complete through Phase 4 and ready for hardware
integration (Phases 5–6). Key planning docs and references:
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
- **RAM is the central risk.** ~290 KB free heap after Wi-Fi, no PSRAM. Wi-Fi (~50 KB) + NimBLE
  (~30–40 KB) + state arrays (~80–100 KB) + framebuffer must coexist. The existing **4bpp indexed
  sprite** (~38.4 KB at 320×240) is the key enabler — do not switch to a 16-bit framebuffer. The sprite
  is allocated in `g_ui.begin()` **before** `g_tracker.begin()` brings up Wi-Fi/BLE, so it lands on
  an unfragmented heap — preserve that initialization order. Use `PrintHeapTelemetry()` in `main.cpp`
  to measure; tune `MAX_TRACKS`/`MAX_ANCHORS`/UI `_items[]` if thin.
- **Display driver lottery:** the same board ships with ILI9341 *or* ST7789. Default is ST7789 with
  invert ON (`-DCYD_INVERT=1`); override to ILI9341/BGR/invert-off via flags `-DCYD_PANEL_ILI9341`,
  `-DCYD_BGR=0|1`, `-DCYD_INVERT=0|1`, `-DCYD_ROT_OFFSET=0..3`.
- **Touch is independent of display SPI:** TFT uses HSPI (14/13/12), while XPT2046 touch uses its own pins
  (CLK 25 / MOSI 32 / MISO 39 / CS 33 / IRQ 36) on VSPI; no contention.
- Target reuses unchanged: `DeviceTracker`, `Track.h`, the `Ble*` classifiers, `MacPrefixes.h`,
  icons/logo/colors, `RetroAvatar`, `MarkovNameGenerator`, `DeterministicRng`. Replace: display,
  input, audio (LEDC tone on GPIO26), SD pins, board env/partitions. Remove: `GNSSModule`, battery
  indicator, all `M5.`/`M5Cardputer` calls.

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

**Flags preserved:** `-std=gnu++2a`, `-Os`, NimBLE internal-mem allocation
(`CONFIG_BT_NIMBLE_MEM_ALLOC_MODE_INTERNAL=1`). Drop `-Wl,-zmuldefs` and USB-CDC flags (CYD uses
CH340/CP2102 UART bridge, no native USB). Bootloader lives at offset 0x1000; if flashing manually,
use `esptool.py write_flash 0x1000 <binary>` or hold BOOT when `pio run -t upload` stalls.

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

**Producer/consumer split (the key design).** `DeviceTracker` (`src/DeviceTracker.cpp`, ~2100 lines,
most of the logic lives here) runs sensing in FreeRTOS tasks and ISR-context callbacks that push
lightweight `Observation` structs onto a statically allocated queue (`g_obs_q`). A `processing_task`
drains the queue and mutates the shared state arrays. Sources:
- **Wi-Fi**: promiscuous-mode RX callback (`esp_wifi_set_promiscuous_rx_cb`) + a channel-hop task.
- **BLE**: NimBLE scan with a `ScanCB : NimBLEScanCallbacks` whose `onResult` enqueues advertisements.

Shared state is held in file-static arrays in `DeviceTracker.cpp`, guarded by a `portMUX_TYPE g_lock`
spinlock — **take the lock around any access to these from a different context**:
- `g_tracks[MAX_TRACKS=128]` — Wi-Fi clients + BLE devices (`Track` in `Track.h`).
- `g_anchors[MAX_ANCHORS=64]` — Wi-Fi APs (`Anchor`).

The UI never touches these arrays directly. `UIGrid` calls `buildSnapshot()` to copy a sorted array of
`EntityView` (the UI-facing, lock-free view struct) into its own buffer each frame.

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

**Persistence.** Watchlist/ignorelist are JSON on **SPIFFS** (`/pt_watchlist.json`, `/pt_ignorelist.json`)
so tags survive reboots. The watchlist file has a version field — MAC byte order changed between formats
(`readWatchlist` handles the legacy NimBLE little-endian layout), so preserve that compatibility when
touching serialization. KML export is not supported in this port.

## UI rendering

`UIGrid` (`src/UIGrid.cpp`) renders everything into one off-screen `LGFX_Sprite` (an `Indexed4bppImage`,
4bpp/16-color) then pushes it, to avoid flicker. Layout: a 320×240 landscape grid of 9 cols × 6 rows
(32 px tiles, 288×192 px grid) + a 32 px bottom action bar (`MODE │ WATCH │ IGNORE │ MUTE │ RESET │ < │ >`).
Two interaction modes (Grid view and Detail overlay). Selection is "locked" to a device id/kind across
list reshuffles (`syncSelectionToId`) so the cursor doesn't jump when the sorted snapshot changes underneath
it. Touch input routes via `handleTouch()`: tap a tile → opens detail; tap content area → close detail;
bar buttons act on the selected entity. Long-press detection (2 s visual progress outline) on WATCH / IGNORE
/ RESET buttons to clear watchlist / ignorelist / trigger reset; release before 2 s for normal tap. Display
is driven by a global `LGFX lcd` object initialized in `Display.cpp` (ST7789 + invert-on by default, with
compile-time ILI9341/BGR/invert-off flags). Touch is read via `lcd.getTouch()` (hardcoded XPT2046 calibration
in `BoardConfig.h`).

Visual assets are compiled-in C arrays (they live in flash, not RAM): vendor icons are 1-bit 16x16
(`Icons.h`, rendered by `Icon`/`FontRenderer`), the splash logo is 4bpp (`Logo.h`), palettes are in
`Colors.h` (which now includes `<LovyanGFX.hpp>` instead of M5 headers). `RetroAvatar.cpp` deterministically
generates a unique avatar per device, and `MarkovNameGenerator` + `Names.h` generate a stable human-readable
name — both seeded from the MAC via `DeterministicRng` so a device always looks/names the same. Audio uses
Arduino-ESP32 inline `tone(gpio, freq, ms)` via LEDC (GPIO26, non-blocking); calls respect `_muted` flag.

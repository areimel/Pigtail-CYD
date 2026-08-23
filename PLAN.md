# Pigtail-CYD — Build Plan

Living checklist for porting **Pigtail** (M5Stack Cardputer, ESP32-S3) to the **Cheap Yellow
Display ESP32-2432S028R** (original ESP32-WROOM). See `docs/PRD.md` for requirements and
`docs/devices/CYD-ESP32-2432S028R.md` for the hardware reference.

## Decisions
- **Board:** ESP32-2432S028R only (no multi-board HAL).
- **Strategy:** clean CYD-only fork — remove M5Cardputer entirely; central pins in `src/BoardConfig.h`.
- **Input:** touchscreen — tap to select/open detail + on-screen action bar; long-press for destructive actions.
- **GPS:** dropped — movement segmentation via Wi-Fi AP fingerprint (`EnvFingerprint`).

## What ports as-is vs. changes
- **Reuse unchanged:** `DeviceTracker`, `Track.h`, `BleTracker/BleGlasses/BleFlock`, `MacPrefixes.h`,
  `Icons/Icon/Logo/Colors`, `RetroAvatar`, `MarkovNameGenerator/Names`, `DeterministicRng`,
  Wi-Fi promiscuous + NimBLE scan core.
- **Replace:** display device, input, audio, SD pins, board env / partitions.
- **Remove:** `GNSSModule`, battery indicator, all `M5Cardputer`/`M5.` calls.

---

## Phase 0 — Documentation & scaffolding
- [x] `docs/devices/M5Cardputer.md` — original device reference
- [x] `docs/devices/CYD-ESP32-2432S028R.md` — target device reference
- [x] `docs/PRD.md` — product requirements
- [x] `PLAN.md` — this file
- [x] `src/BoardConfig.h` — central pins/dimensions (DRY single source of truth)
- [x] Update `CLAUDE.md` to describe the CYD target
- **Success:** docs reviewed; `BoardConfig.h` compiles when included.

## Phase 1 — Build system & display bring-up
- [x] Rewrite `platformio.ini`: `board = esp32dev`, `mcu = esp32`, 4 MB flash, `flash_mode = dio`,
      115200 monitor. Drop USB-CDC / M5 StampS3 flags. Drop `-Wl,-zmuldefs` (no override needed).
      Keep NimBLE internal-mem, `-std=gnu++2a`, `-Os`.
- [x] `lib_deps`: remove `m5stack/M5Cardputer` + `mikalhart/TinyGPSPlus`; add `lovyan03/LovyanGFX@^1.2.0`,
      `h2zero/NimBLE-Arduino@^2.3.7`, `bblanchon/ArduinoJson@^7.4.2`.
- [x] Add `partitions-4mb.csv` (nvs + otadata + app0 ~2.5 MB + SPIFFS ~1.4 MB + coredump); confirm binary fits.
- [x] `src/Display.h/.cpp`: `class LGFX : public lgfx::LGFX_Device` for ESP32-2432S028R
      (ST7789 + invert OFF default; `-DCYD_INVERT=1` override for boards that show a white
      background; ILI9341/BGR via compile flags). XPT2046 touch in same device. Global `LGFX lcd;`.
- [x] Port `drawSplashScreen()` + strip M5 init from `setup()`.
- [x] Flash over USB (document CH340 driver); bootloader at 0x1000 for esptool merge.
- **Success:** CYD boots, splash + version render with correct colors/orientation; serial at 115200.
  **Hardware-verified 2026-08-23.**

## Phase 2 — UI rendering port (320×240)
- [x] Point `UIGrid` at global `lcd`; remove `#include <M5Cardputer.h>` from `UIGrid.h`.
      Replace with `#include <LovyanGFX.hpp>`.
- [x] Resize sprite to 320×240 4bpp (~38 KB); reflow grid to 9 cols × 6 rows of 32 px tiles (288×192).
      Add 32 px bottom action bar: `MODE │ WATCH │ IGNORE │ MUTE │ RESET │ < │ >`.
- [x] Keep selection-lock (`syncSelectionToId`) + detail view (full-screen overlay).
- [x] Remove battery indicator (`updateBatteryIfDue`/`drawBatteryIndicator`, `M5.Power`).
- **Success:** grid + detail render at 320×240 with action bar; no M5 symbols remain in UI code.
  **Hardware-verified 2026-08-23** (grid 9×6, Detail, tap→Detail, tap→back).

## Phase 3 — Sensing core on WROOM + RAM validation
- [x] Build `DeviceTracker` unchanged; verify Wi-Fi promiscuous + NimBLE coexist on WROOM.
- [x] Remove GPS usage from `main.cpp` (`gnss_begin`/`snapshot`/`setGpsFix`); delete `GNSSModule.h/.cpp`.
      Reduce `MAX_TRACKS` → 96, `MAX_ANCHORS` → 48 (expose in `Track.h`; environment-density-sensitive
      — LRU eviction when full resets a device's dwell history, but names/avatars are MAC-seeded so
      identity survives).
- [x] Measure free heap with Wi-Fi+BLE+sprite live (`PrintHeapTelemetry`); tune display mode if tight.
- [x] **Measured (2026-08-23):** static RAM 92,212 B (28.1% of 327,680), flash 1,324,849 B (50.5% of
      2,621,440). Boot free heap before Wi-Fi/BLE (after the 38,400 B sprite): 120.5 KB. After
      Wi-Fi+BLE init: free 40.3 KB, largest 38.9 KB, min-ever 34.7 KB. Steady state (12-minute soak,
      n≈144 devices): free 35–38 KB flat, largest 32.7–34.8 KB, no leak. Stacks: `dt_proc` 3072 B
      (≥2.3 KB free), `dt_hop` 2048 B (≥1.3 KB free), `loopTask` 5120 B (3.0 KB free incl. non-empty
      watchlist parse).
- **Success:** real devices populate the grid; stable free-heap headroom at or above measured value.
  **Hardware-verified 2026-08-23:** Wi-Fi APs/clients + BLE devices both appear.

## Phase 4 — Touch input & on-screen controls
- [x] Read touch via `display::readTouch()`; hardcoded XPT2046 calibration in `BoardConfig.h` (no
      persisted config).
- [x] Replace `handleKeyboard`/`pollLongPress` with `handleTouch()` routing to action methods.
      Touch model: tap a tile → opens detail; tap content area → back to grid; bar buttons act on current entity.
- [x] Long-press detection: visual outline for 2 s on WATCH / IGNORE / RESET buttons → clears watchlist
      / ignorelist / triggers reset if held to completion; release before 2 s = normal tap.
      RESET short-tap = no-op (no accidental reset).
- [x] Action bar buttons (WATCH / IGNORE / MUTE / RESET) + paging (`<` / `>` for grid rows).
      Remove keyboard shortcuts, keyboard check from `main.cpp`.
- **Success:** all former controls reachable by touch; no accidental presses on short taps.
  **Hardware-verified 2026-08-23:** MODE, WATCH/IGNORE (JSON files written), 2 s long-press clears.

## Phase 5 — Persistence & audio
- [x] SPIFFS watchlist/ignorelist read/write incl. legacy MAC byte-order compatibility (`readWatchlist`).
      **Hardware-verified 2026-08-23:** watchlist/ignorelist persist across hard reset (json=2 applied=2).
- [x] Audio: `tone(gpio_speaker, freq_hz, ms)` via Arduino-ESP32 LEDC (GPIO26) to replace
      `M5Cardputer.Speaker.tone()`. Non-blocking; respect `_muted` flag. Implemented via Arduino
      `tone()`; compiles, but unverified audibly — no speaker attached during hardware bring-up.
- [ ] (Optional) RGB LED status on GPIO as availability allows.
- [ ] (Optional) LDR auto-dim on backlight PWM if present on hardware variant.
- **Success:** watchlist survives reboot; UI tones play or are cleanly stubbed; LED/LDR optional.

## Dropped features (by design for CYD)
- **GPS (GNSS):** No coordinate acquisition, no GPS-based movement segmentation. Segmentation uses
  Wi-Fi AP fingerprint change only.
- **KML export:** Removed entirely (watchlist JSON persists on SPIFFS).
- **SD card:** No external storage integration. SPIFFS-only persistence.
- **Battery / fuel gauge:** CYD has no battery management IC; no battery indicator UI.

---

## Phase 6 — Polish, RAM tuning, CI & release
- [ ] Finalize ILI9341/ST7789 + BGR/invert handling; document variant selection + calibration flags.
- [ ] Backlight PWM brightness; optional LDR auto-dim.
- [ ] CI workflow (fork of `pio-cardputer.yml`) building the CYD env + `esptool merge_bin` + release attach;
      keep `VERSION` extraction working from `src/main.cpp`.
- [x] README rewrite: Controls (touch table), Hardware (ESP32-2432S028R, 320×240, 9×6 grid = 54 tiles),
      Flashing (CH340 driver, `pio run -e cyd -t upload`, 0x1000 bootloader offset).
- **Success:** CI produces a flashable merged binary; README accurate; hardware smoke test passes.

---

## End-to-end verification
1. `pio run -e cyd` builds clean; binary fits 4 MB partition table.
2. `pio run -e cyd -t upload` flashes over USB (CH340 driver installed); bootloader at 0x1000.
3. `pio device monitor -b 115200`: splash correct; free-heap telemetry healthy.
4. Walk near known devices → appear, score, classify (tracker/glasses/Flock if available).
5. Touch: tap tile to open detail, tap content area to close, bar buttons for watch/ignore/mute/reset,
   long-press (2 s) on bar buttons to trigger destructive actions (clear watchlist/ignorelist/reset).
   Paging via `<` / `>` buttons to scroll grid.
6. Reboot → watchlist/ignorelist persist on SPIFFS.
7. CI attaches a merged, flashable binary matching `VERSION` in `src/main.cpp`.

## Follow-ups from final review

Deliberately left out of the final-review fix wave (WS-F); tracked here instead of fixed:
- **I3** — `readWatchlist()` holds `g_lock` across JSON iteration. Benign today: it runs before
  `start_tasks()`, so nothing else can be contending for the lock yet; revisit if that ordering ever changes.
- **I4** — CI workflow rewrite (still `pio-cardputer.yml`); tracked as Phase 6 CI work above.
- **M3** — NimBLE host-task stack has no high-water-mark telemetry yet; needed before
  `CONFIG_BT_NIMBLE_HOST_TASK_STACK_SIZE` can be safely shrunk from the pinned default.
- **M8** — touch-target size tuning (see PROJECT_TODO.md).
- **M10** — Markov name regeneration happens per-frame rather than being cached; first lever to pull
  if heap ever fragments under sustained use.
- **M13** — `otadata` partition is reserved for future OTA support, currently unused.
- **M14** — `MAX_IGNORES=256` left unchanged; revisit only if ignorelist growth becomes a real concern.
- **RX buffer 3/6 A/B** — the Wi-Fi `static_rx_buf_num=3` / `dynamic_rx_buf_num=6` trim (see
  CLAUDE.md's "RAM tuning in place") hasn't been A/B'd against a higher setting for capture-rate impact.

User-tracked feature ideas (from PROJECT_TODO.md, not reproduced verbatim here — see that file):
settings menu, larger card-style tiles, a grid-size option, a refresh-rate option, a distance
threshold, and a "whitelist all" action.

## Risks
- **RAM on no-PSRAM WROOM** — central risk; 4bpp sprite mitigates; Phase 3 measures & tunes.
- **Display driver lottery (ILI9341 vs ST7789)** — compile-time switch + BGR/invert handling.

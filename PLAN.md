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
- [ ] Rewrite `platformio.ini`: `board = esp32dev`, `mcu = esp32`, 4 MB flash, `flash_mode = dio`,
      115200 monitor. Drop USB-CDC / M5 StampS3 flags. Drop `-Wl,-zmuldefs` (no override needed).
      Keep NimBLE internal-mem, `-std=gnu++2a`, `-Os`.
- [ ] `lib_deps`: remove `m5stack/M5Cardputer` + `mikalhart/TinyGPSPlus`; add `lovyan03/LovyanGFX@^1.2.0`,
      `h2zero/NimBLE-Arduino@^2.3.7`, `bblanchon/ArduinoJson@^7.4.2`.
- [ ] Add `partitions-4mb.csv` (nvs + otadata + app0 ~2.5 MB + SPIFFS ~1.4 MB + coredump); confirm binary fits.
- [ ] `src/Display.h/.cpp`: `class LGFX : public lgfx::LGFX_Device` for ESP32-2432S028R
      (ST7789 + invert ON default via `-DCYD_INVERT=1`; ILI9341/BGR/invert-off via compile flags).
      XPT2046 touch in same device. Global `LGFX lcd;`.
- [ ] Port `drawSplashScreen()` + strip M5 init from `setup()`.
- [ ] Flash over USB (document CH340 driver); bootloader at 0x1000 for esptool merge.
- **Success:** CYD boots, splash + version render with correct colors/orientation; serial at 115200.

## Phase 2 — UI rendering port (320×240)
- [ ] Point `UIGrid` at global `lcd`; remove `#include <M5Cardputer.h>` from `UIGrid.h`.
      Replace with `#include <LovyanGFX.hpp>`.
- [ ] Resize sprite to 320×240 4bpp (~38 KB); reflow grid to 9 cols × 6 rows of 32 px tiles (288×192).
      Add 32 px bottom action bar: `MODE │ WATCH │ IGNORE │ MUTE │ RESET │ < │ >`.
- [ ] Keep selection-lock (`syncSelectionToId`) + detail view (full-screen overlay).
- [ ] Remove battery indicator (`updateBatteryIfDue`/`drawBatteryIndicator`, `M5.Power`).
- **Success:** grid + detail render at 320×240 with action bar; no M5 symbols remain in UI code.

## Phase 3 — Sensing core on WROOM + RAM validation
- [ ] Build `DeviceTracker` unchanged; verify Wi-Fi promiscuous + NimBLE coexist on WROOM.
- [ ] Remove GPS usage from `main.cpp` (`gnss_begin`/`snapshot`/`setGpsFix`); delete `GNSSModule.h/.cpp`.
      Reduce `MAX_TRACKS` → 128, `MAX_ANCHORS` → 64 (expose in `Track.h`).
- [ ] Measure free heap with Wi-Fi+BLE+sprite live (`PrintHeapTelemetry`); tune display mode if tight.
- [ ] **Measured:** free heap = ___ KB, largest block = ___ KB.
- **Success:** real devices populate the grid; stable free-heap headroom at or above measured value.

## Phase 4 — Touch input & on-screen controls
- [ ] Read touch via `lcd.getTouch()`; hardcoded XPT2046 calibration in `BoardConfig.h` (no persisted config).
- [ ] Replace `handleKeyboard`/`pollLongPress` with `handleTouch()` routing to action methods.
      Touch model: tap a tile → opens detail; tap content area → back to grid; bar buttons act on current entity.
- [ ] Long-press detection: visual outline for 2 s on WATCH / IGNORE / RESET buttons → clears watchlist
      / ignorelist / triggers reset if held to completion; release before 2 s = normal tap.
      RESET short-tap = no-op (no accidental reset).
- [ ] Action bar buttons (WATCH / IGNORE / MUTE / RESET) + paging (`<` / `>` for grid rows).
      Remove keyboard shortcuts, keyboard check from `main.cpp`.
- **Success:** all former controls reachable by touch; no accidental presses on short taps.

## Phase 5 — Persistence & audio
- [ ] SPIFFS watchlist/ignorelist read/write incl. legacy MAC byte-order compatibility (`readWatchlist`).
- [ ] Audio: `tone(gpio_speaker, freq_hz, ms)` via Arduino-ESP32 LEDC (GPIO26) to replace
      `M5Cardputer.Speaker.tone()`. Non-blocking; respect `_muted` flag.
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
- [ ] README rewrite: Controls (touch table), Hardware (ESP32-2432S028R, 320×240, 9×6 grid = 54 tiles),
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

## Risks
- **RAM on no-PSRAM WROOM** — central risk; 4bpp sprite mitigates; Phase 3 measures & tunes.
- **Display driver lottery (ILI9341 vs ST7789)** — compile-time switch + BGR/invert handling.

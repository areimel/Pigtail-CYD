![](images/PigtailLogo.png)

Pigtail is a tiny [Chasing Your Tail](https://github.com/ArgeliusLabs/Chasing-Your-Tail-NG) (CYT) proximity monitor for ESP32 that visualizes nearby wireless activity using icons, color, and retro-style avatars.

It passively observes **Wi-Fi** and **BLE** presence, tracks *how long* devices linger, and ranks them with a simple "suspicion / interest" score. Because MAC addresses are hard to mentally compare (hex bytes separated by `:` or `-`), Pigtail uses **distinct icons**, **consistent colors**, and **unique retro avatars** to help you recognize patterns over time at a glance.

---

## Why "Pigtail"?

This started as a [Chasing Your Tail](https://github.com/ArgeliusLabs/Chasing-Your-Tail-NG) (CYT) app-something that runs on an ESP32 and gives you a lightweight sense of what's around you. The name **Pigtail** is a nod to that idea, plus the small, portable nature of the device.

To add a personal spin, Pigtail integrates **RetroAvatars** (originally by Richard Phipps) with enhancements such as additional color support. RetroAvatars has always felt like it deserved a "real" project where the visuals matter-this was the perfect fit.

---

## What it does

Pigtail watches for:

- **Wi-Fi client activity** (e.g., probe requests)
- **Wi-Fi access points** (AP beacons / presence)
- **BLE advertisements** (nearby BLE devices)

It then:
- Tracks devices over time
- Estimates proximity trends using signal strength (**RSSI**)
- Detects **BLE trackers** (AirTag, SmartTag, Tile, etc.), **smart glasses** (Meta Ray-Ban, Snap Spectacles, EssilorLuxottica), and **Flock Safety surveillance infrastructure** (cameras, Raven gear)
- Assigns a score (0-100) based on how long and how consistently a device appears, plus some environment/crowd heuristics
- Presents everything in a touch-driven UI on a **320×240** display with a user-selectable grid size: **Small** (8×5, 40 tiles), **Medium** (4×3, 12 tiles, default), or **Large** (3×2, 6 tiles), rendered as cards with vendor icons and retro avatars

---

## Important note on privacy

Pigtail is designed to be **observational** and **non-identifying**:

- It does **not** attempt to identify individuals.
- Modern phones often use **MAC randomization / anti-tracking** techniques. That means the same physical device may appear under different addresses over time.
- What you typically get is "a device signature that seems to hang around" rather than a stable identity.

Use this responsibly and comply with local laws and venue policies. This project is intended for learning, visualization, and personal experimentation.

---

## Screenshots

![](images/pigtail_00.gif)

![](images/pigtail_00.png)

![](images/pigtail_01.png)

![](images/pigtail_02.png)

![](images/pigtail_03.png)

![](images/pigtail_04.png)

---

## Controls (Touch)

Interaction is entirely touch-driven on a resistive XPT2046 screen:

| Action | Gesture |
|---|---|
| Select / open detail | Tap a card in the grid |
| Close detail | Tap the content area (outside the action bar) |
| Watch device | Tap **WATCH** button in action bar (device gets red border) |
| Ignore device | Tap **IGNORE** button in action bar (device is dimmed) |
| Open Settings | Tap **SET** button in action bar; tap again to close and return to grid |
| Cycle grid size | Tap **SIZE** button in action bar (cycles Small → Medium → Large) |
| Cycle card icon mode | Tap **MODE** button (toggles RetroAvatar ↔ vendor/type icon as card hero) |
| Scroll grid up/down | Tap **`<`** or **`>`** buttons to page by a full page of the current size |
| Trigger device reset | Hold **RESET** button for 2 seconds (visual progress outline; release before 2 s = no-op) |
| Clear watchlist | Hold **WATCH** button for 2 seconds (confirmation tone; dual-tone beep plays) |
| Clear ignorelist | Hold **IGNORE** button for 2 seconds (confirmation tone; dual-tone beep plays) |

**Bottom action bar:** 32 px fixed bar at the bottom with 8 labeled 40 px-wide buttons: `MODE │ SIZE │ WATCH │ IGNORE │ SET │ RESET │ < │ >`.
**Grid:** User-selectable size (Small/Medium/Large) displayed as cards with dark-blue fill, grey borders, and black gutters. Watched devices get a red border; ignored devices are dimmed (Medium/Large; Small shows the ignore badge). Every card shows badges (watch/ignore/tracker/glasses/Flock).
**Selection lock:** the UI remembers your selection across list reshuffles, so your cursor doesn't jump
when new devices appear or the list is re-sorted.

### Grid sizes

Tap the **SIZE** button to cycle between three grid layouts, each optimized for different use cases:

| Size | Grid | Visible per page | Card (px) | Contents |
|---|---|---|---|---|
| **Small** | 8 × 5 | 40 | 34 × 34 | Mode-dependent (MODE button): RetroAvatar + name, or vertical RSSI/score bars + RetroAvatar/vendor icon + badges + MAC |
| **Medium** (default) | 4 × 3 | 12 | 76 × 62 | Hero (RetroAvatar or vendor icon), retro name, badge row, horizontal RSSI + score bars, type |
| **Large** | 3 × 2 | 6 | 102 × 94 | Everything in Medium + RSSI in dBm, score, age (time observed; for APs, time since last seen), seen-window count, compact MAC |

---

## UI overview

### Grid view (main view)
The main screen displays your tracked entities on a 320×240 display in a user-selectable grid layout (Small/Medium/Large, see table above), with a 32 px bottom action bar. Each card represents one tracked entity (Wi-Fi client, BLE device, or AP). Cards are rendered as dark-blue tiles with grey borders and 2 px black gutters. The grid is scrollable page-by-page using the `<` and `>` buttons in the action bar.

**Key design goal:** cards are visually distinct and scannable at a glance. Watched devices show a red border; ignored devices are dimmed (Medium/Large; Small shows the ignore badge). Badges (watch/ignore/tracker/glasses/Flock) appear consistently across all sizes.

#### Grid icon modes
Tap the **MODE** button on the action bar to toggle the card hero between:

- **RetroAvatar mode** (unique avatar emphasized)
- **Vendor/type icon mode** (entity type emphasized)

In Small size, **MODE** cycles through the three classic tile styles (RetroAvatar / RetroAvatar+MAC / LargeIcon+MAC).

#### Visual indicators
**RSSI bars:** signal strength shown as horizontal bars in Medium/Large, vertical bars in Small, normalized `0.0-1.0`.
**Score bars:** secondary indicator (e.g., suspicion score normalized `0.0-1.0`).
**Badges:** watch (eye), ignore (warning), tracker (package), glasses (eyes), Flock (camera icon) appear on every card size.

#### Colors and quick recognition
Entity types use consistent accent colors so you can differentiate categories instantly. A typical mapping is:

- **BLE**: Blue
- **BLE tracker**: Yellow
- **Smart glasses**: Pink
- **Wi-Fi client**: Green
- **Wi-Fi AP**: Orange

(These mappings are easy to adjust in code if you prefer different colors.)

---

### Detail view
Selecting an entity opens a detail screen with the same card chrome (dark-blue fill, grey border) and a larger 48 px hero (RetroAvatar or vendor icon) displayed at the top-right. The detail view displays the following in the body (when applicable):

- SSID (Wi-Fi AP only)
- Vendor
- Tracker type (with Google/Samsung sub-type if applicable)
- Glasses type
- Flock type
- MAC address (with `[R]` indicator when randomized)
- RSSI (in dBm)
- Score (0–100)
- Status-icon stack (watch/ignore, tracker, glasses, Flock) at bottom-right

Detail has no prev/next stepping between entities — tap the content area to return to the grid and pick another device.

---

### Settings menu
Tap the **SET** button on the action bar to open the Settings screen — a third full-screen view alongside Grid and Detail. The Settings menu provides controls for filtering, display tuning, and device management:

- **Device type filter:** Six checkboxes to show/hide Routers/APs, Wi-Fi devices, BLE devices, BLE trackers, Smart glasses, and Flock surveillance hardware. Hidden categories are removed from the grid entirely.
- **Hide ignored devices:** Toggle to completely remove ignored devices from the grid (default off, preserving the classic dim-and-sink behavior).
- **Refresh rate:** Cycler controlling visual update frequency (RT / 5s / 10s). Slows only the *visual* data refresh (snapshot/sort) so the grid stops reshuffling under your finger; touch response and internal Wi-Fi/BLE sensing are unchanged. Any user action (watch/ignore/reset/settings change) refreshes immediately.
- **RSSI limit:** Cycler to hide weak signals (OFF / NEAR −65 dBm / MID −80 dBm / FAR −90 dBm). Devices weaker than the cutoff are hidden.
- **Whitelist nearby (hold 2 s):** Action row that bulk-adds every currently visible (post-filter) device to the ignore list, useful for whitelisting your own/friends' devices. Skips devices already in the watch list. Long-press with the usual 2 s red progress affordance; confirm tones on success, low error tone if the 256-entry ignore table fills.
- **Sound toggle:** Checkbox to mute/unmute the device's audio feedback.

**Note:** Watched devices always bypass all filters and remain visible regardless of settings.

---

## Trackers

The tracker pipeline has detection and persistence for common BLE "find-my" style devices (e.g., AirTag/Find My, Google Find Hub accessories, and Samsung SmartThings variants).

Trackers it will attempt to identify:

- **Apple AirPods**
- **Apple AirTag**
- **Apple Find My**
- **Chipolo**
- **Google Find Hub**: PebbleBee, Chipolo, Eufy, Motorola, Jio, Rolling Square
- **PebbleBee**
- **SmartThings Find**
- **SmartThings Tracker**: SmartTag 1, SmartTag+, SmartTag 2, Solum SmartTag
- **Tile**

---

## Smart Glasses

Pigtail can detect nearby smart glasses using BLE manufacturer data (company IDs) and device name heuristics. Detected glasses are shown with a **pink glasses icon** in both the grid and detail views.

Glasses it will attempt to identify:

- **Meta Ray-Ban** (company IDs 0x01AB, 0x058E; device name contains "rayban" / "ray-ban" / "ray ban")
- **EssilorLuxottica** (company ID 0x0D53)
- **Snap Spectacles** (company ID 0x03C2)

Glasses detection results are persisted alongside tracker data in the watchlist, so watched glasses survive reboots.

---

## Flock Surveillance Detection

Pigtail can identify nearby **Flock Safety** surveillance hardware (fixed cameras and Raven gear) via BLE advertisements. Detected Flock devices are shown with a **green Flock icon** in the grid (via the vendor mapping) and surface a `Flock: <type>` line plus a side badge in the detail view.

Signals it will check, in priority order:

- **Manufacturer ID `0x09C8`** (XUNTONG, supplies Flock's BLE radios — the strongest single signal). When this hits, the subtype is promoted to `Raven` if a Raven service UUID is also advertised.
- **Raven proprietary service UUIDs** (`0x3100`, `0x3200`, `0x3300`, `0x3400`, `0x3500` — sit above the Bluetooth SIG assigned range and uniquely tag Raven firmware)
- **Device name** containing `"raven"` or `"flock"`
- **OUI prefix `B4:1E:52`** as a fallback when no payload hint matches

Detection results are persisted alongside tracker / glasses data in the watchlist and survive reboots.

Credits for the underlying research:
- **[colonelpanichacks/flock-you](https://github.com/colonelpanichacks/flock-you)** — main BLE/Wi-Fi Flock detector ecosystem
- **[wgreenberg/flock-you](https://github.com/wgreenberg/flock-you)** — discovered the `0x09C8` (XUNTONG) BLE manufacturer ID signature
- **[GainSec](https://github.com/GainSec)** — Raven BLE service UUID dataset (`raven_configurations.json`)

---

## Watchlist

![](images/watchlist_00.png)

Pigtail includes a **watchlist** feature to help you keep specific devices pinned and easy to monitor across scans and restarts. While viewing a device (in either the grid or detail view), tap the **WATCH** button to toggle the device’s `Watching` flag. When enabled, the UI displays a **red eye** icon on that device’s tile (and in the detail view) to make it immediately obvious that the device is being tracked.

Watchlisted devices are **persisted to flash memory**, so your selections survive reboots and power cycles without needing to re-tag devices each time. In addition, watchlisted entries are automatically **sorted to the front of the list**, ensuring the devices you care about remain visible even as new BLE/Wi-Fi targets appear and the list grows.

To **clear the entire watchlist**, hold the **WATCH** button on the action bar for 2 seconds. A descending two-tone sound confirms the action. Similarly, hold the **IGNORE** button for 2 seconds to **clear the entire ignorelist**.

**UI settings persistence:** Grid size, icon mode (RetroAvatar / vendor icon), mute state, device type filter, hide-ignored flag, refresh rate, and RSSI threshold persist across reboots in `/pt_uisettings.json` on SPIFFS, so your layout and preferences are restored when the device restarts.

## How it works (high level)

Pigtail collects "observations" from wireless scanning sources and feeds them into a lightweight tracker:

- **Wi-Fi (promiscuous mgmt frames):**
  - Looks at management frames to observe client/AP presence.
- **Wi-Fi (scan results, optional depending on build):**
  - Can also use active scan results to discover APs and RSSI.
- **BLE (NimBLE scan):**
  - Captures BLE advertisement events with RSSI.

Entities are tracked in time windows:
- A device that appears consistently across windows becomes "more interesting"
- A device that appears briefly and vanishes is deprioritized

This is intentionally heuristic-based, because the goal is a *useful visualization* rather than a perfect classifier.

---

## Vendor icons

Vendor icons are stored as **monochrome (1-bit) 16×16** bitmaps to keep the UI fast and memory-efficient. You can use a tool like [LCD Image Converter](https://lcd-image-converter.riuson.com) to generate the **byte array data** for these icons, which can then be compiled directly into the firmware.

Vendor detection is driven by MAC OUI prefixes generated by **`generate_mac_file.py`**, which scans the upstream [nmap-mac-prefixes](https://raw.githubusercontent.com/nmap/nmap/master/nmap-mac-prefixes) database and produces a compact **`src/MacPrefixes.h`** header. At runtime, this mapping lets the tracker identify the vendor from the device MAC prefix and display the matching vendor icon automatically.

---

## Hardware

Designed for:
- **ESP32-2432S028R** (Cheap Yellow Display / CYD)
  - **Microcontroller:** ESP32-WROOM (original, no PSRAM)
  - **Display:** 320×240 ST7789 or ILI9341 SPI TFT (HSPI: GPIO 14/13/12)
  - **Touch:** XPT2046 resistive touchscreen (separate VSPI: CLK 25 / MOSI 32 / MISO 39 / CS 33 / IRQ 36)
  - **Serial:** CH340/CP2102 USB-UART bridge (no native USB)
  - **GPIO26:** Optional audio output (LEDC PWM tone)
  - **Partitions:** 4 MB flash (nvs + otadata + app ~2.5 MB + SPIFFS ~1.4 MB)

---

## Flashing

Pigtail-CYD requires **PlatformIO**:

```bash
pio run -e cyd -t upload        # Build and flash via USB
pio device monitor -b 115200     # Open serial monitor
```

**Prerequisites:**
- **CH340 driver** installed (most CYD boards use this USB-UART bridge; search "CH340 driver" for your OS if `pio device list` doesn't show `/dev/ttyUSB*` or `/dev/COM*`).
- Bootloader is at offset **0x1000** for the 4 MB partition table; `pio run -t upload` handles this automatically.
  For manual flashing of merged binaries: `esptool --chip esp32 write_flash 0x1000 <binary.bin>`.
- If upload stalls, hold **BOOT** (or BOOT0) on the board while powering on / during upload.

**Bring-up sketch:** `pio run -e cyd-bringup -t upload` flashes a minimal standalone splash +
touch-dot sketch instead of the full firmware, useful for confirming panel polarity/color-order/
rotation and touch axis mapping on a new board before building the real thing. Add
`-DCYD_TOUCH_DEBUG` to log raw + mapped touch coordinates over serial while testing calibration.

---

## Roadmap ideas

Planned future improvements may include:
- More refined scoring heuristics / profiles
- Better handling of randomized addresses (pattern grouping experiments)
- Additional views (filters, grouping, timeline, history)
- "Focus" mode to gather intel on selected device
- Activate tracker sound to locate it
- WiGLE API integration for SSID geolocation
- Device search / filtering
- More hardware support

---

## Credits

- [benbaker76](https://github.com/benbaker76) - Author & Maintainer
- [miyaoka](https://github.com/miyaoka) - Author of original [RetroAvatars](http://wa.zozuar.org/code.php?c=lX5A)
- [Henrique Sebastião](https://github.com/henriquesebastiao/) - Author of original `generate_mac_file.py`
- [nishad2m8](https://github.com/nishad2m8) - Author of original `GNSSModule` class
- [LucidDion](https://github.com/LucidDion) - Author of original `MarkovNameGenerator` class

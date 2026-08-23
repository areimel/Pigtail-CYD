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
- Presents everything in a touch-driven UI on a **320×240** display as a **9×6 grid** (54 tiles) with vendor icons and retro avatars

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
| Select / open detail | Tap a tile in the grid |
| Close detail | Tap the content area (outside the action bar) |
| Watch device | Tap **WATCH** button in action bar (device shows red eye icon) |
| Ignore device | Tap **IGNORE** button in action bar (device shows warning icon) |
| Toggle sound | Tap **MUTE** button in action bar |
| Scroll grid up/down | Tap **`<`** or **`>`** buttons to page by a full screen (6 rows) |
| Cycle grid icon mode | Tap **MODE** button (toggles large icon / RetroAvatar / compact modes) |
| Trigger device reset | Hold **RESET** button for 2 seconds (visual progress outline; release before 2 s = no-op) |
| Clear watchlist | Hold **WATCH** button for 2 seconds (confirmation tone; dual-tone beep plays) |
| Clear ignorelist | Hold **IGNORE** button for 2 seconds (confirmation tone; dual-tone beep plays) |

**Bottom action bar:** 32 px fixed bar at the bottom with labeled buttons for the actions above.
**Grid:** 9 columns × 6 rows of 32 px tiles (288×192 px), displayed as vendor icon + color/avatar depending
on grid mode. Tap any tile to open detail view for that device.
**Selection lock:** the UI remembers your selection across list reshuffles, so your cursor doesn't jump
when new devices appear or the list is re-sorted.

---

## UI overview

### Grid view (main view)
The main screen is a **9×6 grid** (54 slots) on a 320×240 display, with a 32 px bottom action bar. Each visible slot represents one tracked entity (Wi-Fi client, BLE device, or AP). The grid is scrollable by rows using the `<` and `>` buttons in the action bar.

**Key design goal:** the grid does *not* draw text over icons. Icons are rendered cleanly so you can compare devices quickly at a glance.

#### Grid icon modes
Tap the **MODE** button on the action bar to cycle grid icon rendering modes (exact modes may vary by build, but typically include):

- **Large icon mode** (entity type emphasized)
- **RetroAvatar mode** (unique avatar emphasized)
- **Modes with small glyphs / MAC hints** (compact metadata without clutter)

Bars/indicators:
- **Bar 1** is driven by RSSI as a normalized value `0.0-1.0` (stronger signal → higher bar)
- **Bar 2** may be used for secondary metrics (e.g., score normalized to `0.0-1.0`)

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
Selecting an entity opens a detail screen with:

- A small type icon (top-left)
- A generated "retro" name (top row, larger text)
- Text details below:
  - MAC address
  - RSSI
  - Score
- A large retro avatar for the selected entity on the right, reinforcing recognition even when the MAC changes or is hard to remember.

Detail has no prev/next stepping between entities — tap the content area to return to the grid and pick another device.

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

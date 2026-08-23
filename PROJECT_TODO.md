
## Features
- Settings Menu, with the following options:
  - Device Type Filter - menu screen with checkboxes of different device types. Phones, bluetooth devices, laptops/computers, wifi routers, etc.
  - "Whitelist all nearby devices" button that whitelists all currently nearby devices in bulk. Used for whitelisting personal devices and/or devices of friends.
  - Refresh rate - sometimes the grid UI's refresh rate is too fast, and it's difficult to tap the right device profile. I want the device's internal functions to keep the same refresh rate - but I want to set up 3 options of the visual UI's refresh rate, to make things easier for users. Set up options for whatever the real-time refresh rate is, a 5s refresh rate, and a 10s refresh rate.
  - Distance Threshold - only display devices within a certain distance, estimated via connection strength/rssi/etc.

---

UI Update: CYD Device Optimizations & Better UX

The UI works well and is a good recreation of the original UI from the Cardputer device setup, but for our new Cheap Yellow Display setup, the device profiles on the grid UI are too small, and are difficult to read or tap on. I want to increase the size of the device preview elements that get shown in the grid UI, and increase the icon, font sizes, etc. along with them to fit correctly. I'd also like to display more device data upfront in the preview card. I want to make the UI more usable for this new CYD form factor.

Style/Aesthetic: I want to give the grid preview elements more of a "card" aesthethic. Give each card element a thin border, and add a small amount of margin/padding between each card, to better differentiate them.

Additional Improvement: Add a "grid size" option, to choose/cycle between small/medium/large device preview elements.
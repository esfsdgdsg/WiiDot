# WiiDot

**A closed-source fork of Godot 4.9-dev with native Nintendo Wii support.** Build 2D and 3D games in a modern visual editor and export straight to real Wii hardware.

---

## Overview

WiiDot compiles the **Godot 4.9-dev** runtime and GDScript VM natively for the Nintendo Wii's PowerPC CPU using `devkitPPC` and `libogc`, paired with a custom **GX rendering backend** and built-in editor export tools.

---

## Key Features

- **Native PowerPC Execution:** Runs real GDScript and Godot scenes directly on Wii hardware or Dolphin—no C++ or legacy SDKs required.
- **Movement & 2D UI:** Tested with basic player/object movement, 2D UI overlays, and simple lit geometry.
- **Wiimote + WASD/Mouse Mapping:** Maps Nunchuk sticks and D-Pads to `WASD` and the Wiimote IR pointer to mouse input, alongside a dedicated `WiiMote` API.
- **Built-In Wii Export Preset:** Export `boot.dol` and Homebrew Channel `meta.xml` directly from **Project → Export → Nintendo Wii**, with options for compression and SD card `game.pck` offloading when crossing the 24 MB `MEM1` limit.

---

## Quick Start

### 1. Download
Grab the latest **WiiDot Editor + Export Templates** `.zip` from the **Releases** tab.

### 2. Export Your Project
1. Open your project in **WiiDot**.
2. Navigate to **Project → Export → Nintendo Wii (Runnable)**.
3. Export `boot.dol` (and `game.pck` if SD card offloading is enabled).

### 3. Run on Wii or Dolphin
- **Real Wii:** Copy `boot.dol`, `meta.xml`, and `game.pck` (if enabled) into `sd:/apps/wiidot/` and launch via the **Homebrew Channel**.
- **Dolphin Emulator:** Open `boot.dol` directly in Dolphin.

---

## Current Status & Limitations

> [!WARNING]
> **WiiDot is an early Alpha release.** So far, testing has only covered basic engine booting, movement, and 2D UI.
Source code coming soon — currently cleaning up the codebase before making the repo public. Binaries are available in Releases for now.
### Known Limits
- **Memory Limits:** Standalone `.dol` files must stay under **24 MB (`MEM1`)**. Enable **SD Card `game.pck` Offloading** in the export settings for larger projects to utilize the **64 MB (`MEM2`)** pool.
- **Mostly Untested:** Most Godot subsystems—including complex 3D scenes, skeletal animations, custom shaders, audio edge cases, and heavy physics—have not been tested yet and may be incomplete or unsupported.

---

## License

- **WiiDot:** Copyright © 2026 WiiDev87. All rights reserved. Distributed as closed-source binaries. You retain full ownership of any games you create with WiiDot.
- **Godot Engine:** Based on Godot Engine (`4.9-dev`), licensed under the MIT License (Copyright © 2014-present Godot Engine contributors, Copyright © 2007-2014 Juan Linietsky, Ariel Manzur).

<div align="center">
  <img width="80" height="80" alt="WiiDot Logo" src="https://github.com/user-attachments/assets/609f321e-7c35-4519-b683-455cead0a708" />
  <h1>WiiDot</h1>
  <p><strong>A custom fork of Godot 4.9-dev with native Nintendo Wii support.</strong><br>Build 2D and 3D games in a modern visual editor and export straight to real Wii hardware or Dolphin Emulator.</p>
  <img width="800" height="450" alt="cool" src="https://github.com/user-attachments/assets/0f4fdd42-c8e1-446d-ad28-088d9fa7af40" />
</div>

---

## Overview

WiiDot compiles the **Godot 4.9-dev** runtime and GDScript VM natively for the Nintendo Wii's PowerPC 750 CPU using `devkitPPC` and `libogc`, paired with a custom **Modern TEV (Wii GX)** rendering backend and built-in editor export tools. End users do **not** need `devkitPPC` installed to export games.

---

## Key Features

- **Native PowerPC Execution:** Runs real GDScript, multiple scenes, and 2D/3D Godot Physics directly on Wii hardware or Dolphin. No C++ or legacy SDKs required.
- **Modern TEV (Wii GX) Renderer:** Supports lit 3D meshes, imported `.glb` models with auto-mipmapped textures, 2D sprites, triangulated `Polygon2D`, `CPUParticles2D/3D`, and FreeType `.ttf`/`.otf` fonts.
- **WiiMote & GameCube API:** Dedicated `WiiMote` singleton (`Engine.get_singleton("WiiMote")`) for IR pointer, custom pointer textures, smoothing, motion, Nunchuk, Classic Controller, Rumble, GameCube controllers (Ports 0–3), and live FPS/MEM1/MEM2 Debug HUD plus built-in IR + `A` button support for Godot UI (`Button`, `CheckBox`, `Slider`).
- **Built-In Wii Export Preset:** Export standalone `boot.dol` and Homebrew Channel `meta.xml` directly from **Project → Export → Nintendo Wii**, with automatic 24 MB memory warnings and SD card `game.pck` offloading.

---

## Quick Start

### 1. Download
Grab the latest **WiiDot Editor + Export Templates** `.zip` from the **Releases** tab and extract it.

### 2. Export Your Project
1. Launch `WiiDot.exe` and open or create your project (select **Modern TEV** as the renderer).
2. Navigate to **Project → Export → Add... → Nintendo Wii (Runnable)**.
3. Click **Export Project...** and save as `boot.dol` (and `game.pck` if SD card offloading is enabled).

### 3. Run on Wii or Dolphin
- **Real Wii:** Copy `boot.dol`, and `game.pck` (if offloading is enabled) into `sd:/apps/wiidot/` and launch via the **Homebrew Channel**.
- **Dolphin Emulator:** Open `boot.dol` directly in Dolphin.

---

## Current Status & Limitations

> [!WARNING]
> **WiiDot is an early Alpha release.**

### Known Limits
- **Memory Limits:** The compiled engine runtime runs in the Wii's **24 MB (`MEM1`)** pool, while embedded `game.pck` data is loaded into **64 MB (`MEM2`)**. For projects larger than **24 MB**, uncheck **Packaging → Embed Pck In Dol** (`packaging/embed_pck_in_dol`) to offload `game.pck` to the Wii SD card.
- **Early Alpha:** Advanced Godot subsystems such as custom desktop GLSL screen shaders, skeletal animations, complex audio edge cases, and heavy 3D scenes are still untested or limited on Wii hardware.

---

## License

- **WiiDot:** Copyright © 2026 WiiDev87. All rights reserved. You retain full ownership of any games you create with WiiDot.
- **Godot Engine:** Based on Godot Engine (`4.9-dev`), licensed under the MIT License (Copyright © 2014-present Godot Engine contributors, Copyright © 2007-2014 Juan Linietsky, Ariel Manzur).

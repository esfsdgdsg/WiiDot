<div align="center">

  <img width="80" height="80" alt="WiiDot Logo" src="https://github.com/user-attachments/assets/609f321e-7c35-4519-b683-455cead0a708" />

  <h1>WiiDot</h1>

  <p><strong>A modified version of Godot 4.9-dev which adds native support for Nintendo Wiis.</strong><br>Create 2D and 3D games and export directly to both real Nintendo Wii consoles and the Dolphin Emulator.</p>

  <img width="800" height="450" alt="cool" src="https://github.com/user-attachments/assets/0f4fdd42-c8e1-446d-ad28-088d9fa7af40" />

</div>

---

## Overview

WiiDot compiles **Godot’s 4.9-dev** runtime together with its GDScript virtual machine specifically for the Nintendo Wii’s PowerPC 750 processor using `devkitPPC` and `libogc`. Users do **not** require `devkitPPC` to be installed to enable game exports.

---

## Features

- Runs genuine GDScript code, and multiple Godot scenes (alongside 2D and 3D Godot Physics) directly on Nintendo Wii devices and Dolphin Emulator — no C++ or old-style SDKs needed.
- Supports advanced 3D models (loaded as `.glb` files) with auto-generated mip-maps, 2D sprites, `Polygon2D` shapes, `CPUParticles2D` and `CPUParticles3D`, along with FreeType TrueType/OpenType (`.ttf` / `.otf`) fonts — all rendered using a bespoke **Modern TEV (Wii GX)** graphics system.
- Specialised `WiiMote` class (accessible via `Engine.get_singleton("WiiMote")`) providing access to IR pointing, customisable pointing images, motion detection, Nunchuk and Classic Controller functionality, rumble effects, and GameCube controllers (ports 0–3). Also provides real-time Display (FPS) and `MEM1`/`MEM2` debug overlay information, plus built-in support for using Godot’s `Button`, `CheckBox`, and `Slider` controls using both the WiiMote’s IR and `A` buttons.
- Export directly to a self-contained `boot.dol` file (and optionally to a `game.pck` file for transfer to a Wii SD card) using the built-in Nintendo Wii export option (**Project → Export → Nintendo Wii**).

---

## Getting Started

### 1. Download
Download the latest **WiiDot Editor and Export Templates** `.zip` file from the **Releases** section and unzip these files.

### 2. Export
1. Start up `WiiDot.exe`, then open or create a new project (choosing **Modern TEV** as the graphics system to use).
2. Select **Project → Export → Add… → Nintendo Wii (Runnable)**.
3. Finally, click on **Export Project…** to save your exported game as `boot.dol`. If SD card transfer has been selected, `game.pck` will also be generated.

### 3. Play
- **To play on a real Nintendo Wii:** Copy both `boot.dol` (and `game.pck`, if SD card transfer has been selected) to the `sd:/apps/wiidot/` directory, then start up the **Homebrew Channel** to play your exported game.
- **To play using Dolphin Emulator:** Simply open `boot.dol` in Dolphin.

---

## Status & Restrictions

> [!WARNING]
> **WiiDot is currently at Early Alpha stage.**

### Restrictions
- **Memory:** The WiiDot compiled engine executes within the **24 MB (`MEM1`)** memory area of the Nintendo Wii. Embedded game data (contained within `game.pck`) is loaded into the **64 MB (`MEM2`)** area. To free up space on the Nintendo Wii (for games exceeding **24 MB** in size), disable the option **Packaging → Embed Pck In Dol** (`packaging/embed_pck_in_dol`) to transfer `game.pck` to a Wii SD card for storage.
- **Early Alpha:** More sophisticated Godot features including custom PC GLSL screen graphics, bone animation, and complex audio functionality — along with intensive 3D content — have yet to be fully tested and/or are restricted when running on Nintendo Wii devices.

---

## License

- **WiiDot:** Copyright © 2026 WiiDev87 – All Rights Reserved. You maintain ownership of any games that you develop using WiiDot.
- **Godot Engine:** Based on Godot Engine (`4.9-dev`), licensed under the MIT license (Copyright © 2014–present Godot Engine contributors; Copyright © 2007–2014 Juan Linietsky, Ariel Manzur).

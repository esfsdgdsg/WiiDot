<img width="360" height="28" alt="gemini-svg" src="https://github.com/user-attachments/assets/bdddc7d9-52d6-43a5-a6b3-3f3b4e55a770" /><div align="center">

  <img width="80" height="80" alt="watermark-removed-743553680-609f321e-7c35-4519-b683-455cead0a708" src="https://github.com/user-attachments/assets/b7155957-a27e-453e-bb78-9498a73b1846" />

  <h1>WiiDot</h1>

  <p><strong>A modified version of Godot 4.9-dev which adds native support for Nintendo Wiis.</strong><br>Create 2D and 3D games and export directly to both real Nintendo Wii consoles and the Dolphin Emulator.</p>

  <img width="800" height="450" alt="cool" src="https://github.com/user-attachments/assets/0f4fdd42-c8e1-446d-ad28-088d9fa7af40" />

</div>

---

## Overview

WiiDot compiles **Godot’s 4.9-dev** runtime together with its GDScript virtual machine specifically for the Nintendo Wii’s PowerPC 750 processor using `devkitPPC` and `libogc`. Users do **not** require `devkitPPC` to be installed to enable game exports.

---

## Features

- Runs GDScript code, and multiple Godot scenes (alongside 2D and 3D Godot Physics) directly on Nintendo Wii devices and Dolphin Emulator  no C++ or old-style SDKs needed.
- Supports 3D models (loaded as `.glb` files) with auto-generated mip-maps, 2D sprites, `Polygon2D` shapes, `CPUParticles2D` and `CPUParticles3D`, along with FreeType TrueType/OpenType (`.ttf` / `.otf`) fonts all rendered using a **Modern TEV (Wii GX)** graphics system.
- `WiiMote` class (accessible via `Engine.get_singleton("WiiMote")`) providing access to IR pointing, customisable cursor images, accelerometer, Nunchuk and Classic Controller functionality, rumble effects, and GameCube controllers (ports 0–3). Also provides real-time Display (FPS) and `MEM1`/`MEM2` debug overlay information, plus built-in support for using Godot’s `Button`, `CheckBox`, and `Slider` controls using both the WiiMote’s IR and `A` buttons.
- Export directly to a self-contained `boot.dol` file (and optionally to a `game.pck` file for transfer to a Wii SD card) using the built-in Nintendo Wii export option (**Project → Export → Nintendo Wii**).

---

## Getting Started

### 1. Download
Download the latest **WiiDot Editor and Export Templates** `.zip` file from the **Releases** section and unzip these files.

### 2. Export
1. Start up `WiiDot.exe`, then open or create a new project (choosing **Modern TEV** as the graphics system to use).
2. Select **Project → Export → Add… → Nintendo Wii (Runnable)**.
3. Finally, click on **Export Project…** to save your exported game as `boot.dol`. If SD card offloading has been selected, `game.pck` will also be in the folder.

### 3. Play
- **To play on a real Nintendo Wii:** Copy both `boot.dol` (and `game.pck`, if SD card transfer has been selected) to the `sd:/apps/wiidot/` directory, then start up the **Homebrew Channel** to play your exported game.
- **To play using Dolphin Emulator:** Simply open `boot.dol` in Dolphin.

---

## Status & Restrictions

> [!WARNING]
> **WiiDot is currently at Early Alpha stage.**

### Restrictions
- **Memory:** The WiiDot compiled engine executes within the **24 MB (`MEM1`)** memory area of the Nintendo Wii. Embedded game data (contained within `game.pck`) is loaded into the **64 MB (`MEM2`)** area. To free up space on the Nintendo Wii (for games exceeding **24 MB** in size), disable the option **Packaging → Embed Pck In Dol** (`packaging/embed_pck_in_dol`) to transfer `game.pck` to a Wii SD card for storage.
- **Early Alpha:** More complex Godot features including custom PC GLSL screen graphics, skeletal animation, and complex audio functionality along with intensive 3D content have yet to be fully tested and/or are unusable when running on Nintendo Wii devices.

---

### Progress
![Upl<svg width="360" height="28" viewBox="0 0 360 28" xmlns="http://www.w3.org/2000/svg">
  <rect width="360" height="28" rx="14" fill="#1f2328" />
  <rect x="3" y="3" width="230" height="22" rx="11" fill="#ffffff" />
  <text x="180" y="18.5" font-family="-apple-system, BlinkMacSystemFont, &#39;Segoe UI&#39;, Helvetica, Arial, sans-serif" font-size="12" font-weight="700" fill="#1f2328" text-anchor="middle">65%</text>
</svg>oading gemini-svg.svg…]()

- **Limited / Missing:** Custom 3D shaders, real-time shadows, normal maps, and post-process bloom/LUTs.
- **Implemented:** Most other core engine features are already in place.


## License

WiiDot is built on [Godot Engine](https://github.com/godotengine/godot) 4.9-dev,
licensed under the MIT License (Copyright © 2014–present Godot Engine
contributors; Copyright © 2007–2014 Juan Linietsky, Ariel Manzur). Godot's
original copyright notice is preserved in `COPYRIGHT.txt` and its license text
in `LICENSE.txt`.

WiiDot's own additions — the `platform/wii` backend, the Wii export pipeline,
and the WiiMote singleton — are released under the same MIT License
(Copyright © 2026 WiiDev87).

You own every game you make with WiiDot, and you can ship it commercially with
no attribution requirement, no royalties, and no strings.

The WiiDot name and logo are reserved; forks should use a different name.

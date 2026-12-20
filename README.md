


  <img width="80" height="80" alt="watermark-removed-743553680-609f321e-7c35-4519-b683-455cead0a708" src="https://github.com/user-attachments/assets/b7155957-a27e-453e-bb78-9498a73b1846" />

  <h1>WiiDot</h1>

  <p><strong>A modified version of Godot 4.9-dev which adds native support for Nintendo Wiis.</strong><br>Create 2D and 3D games and export directly to both real Nintendo Wii consoles and the Dolphin Emulator.</p>

  <img width="800" height="450" alt="cool" src="https://github.com/user-attachments/assets/0f4fdd42-c8e1-446d-ad28-088d9fa7af40" />

</div>

---

## Overview

WiiDot compiles **Godot’s 4.9-dev** runtime together with its GDScript virtual machine specifically for the Nintendo Wii’s PowerPC 750 processor using devkitPPC and libogc. Users do **not** need devkitPPC to be installed to enable game exports.

---

## Features

- Runs GDScript code and multiple Godot scenes directly on Nintendo Wii devices and Dolphin Emulator
- Supports 3D models (loaded as glb files) along with fonts all rendered using a **Modern TEV** graphics system.
- WiiMote class (accessible via `Engine.get_singleton("WiiMote")`) providing access to IR pointing, accelerometer, MotionPlus gyro, Nunchuk, Classic Controller, GameCube controllers, rumble, Wiimote speaker, disc slot LED, SD/USB save data, system info, and Modern TEV display controls — see the full [WiiDot API Reference](docs/WII_API.md).
- Export directly to a self-contained boot.dol file (and optionally to a game.pck file for transfer to a Wii SD card) using the built-in Nintendo Wii export option (**Project → Export → Nintendo Wii**).

---

## Getting Started

### 1. Download
Download the latest **WiiDot Editor and Export Templates** .zip file from the **Releases** section and unzip these files.

### 2. Export
1. Start up WiiDot.exe (or the .appimage if using linux.) then open or create a new project
2. Select **Project → Export → Add… → Nintendo Wii**.
3. Finally, click on **Export Project…** to save your exported game as boot.dol. If SD card offloading has been selected, game.pck will also be in the folder.

### 3. Play
- **To play on a real Nintendo Wii:** Copy boot.dol to the sd:/apps/wiidot/ directory (And put game.pck into the main root folder of the usb. Which techincally only allows for one game per usb... but ill change that.) then start up the Homebrew Channel to play your exported game.
- **To play using Dolphin Emulator:** Simply drag and drop boot.dol in Dolphin.

---

## Status & Restrictions

> [!WARNING]
> **WiiDot is currently at Early Alpha stage.**

### Restrictions
- **Memory:** The WiiDot compiled engine executes within the **24 MB (`MEM1`)** memory area of the Nintendo Wii. Embedded game data (contained within `game.pck`) is loaded into the **64 MB (`MEM2`)** area. To free up space on the Nintendo Wii (for games exceeding **24 MB** in size), disable the option **Packaging → Embed Pck In Dol** (`packaging/embed_pck_in_dol`) to transfer `game.pck` to a Wii SD card for storage.
- **Early Alpha:** More complex Godot features including custom PC GLSL screen graphics, complex audio functionality along with intensive 3D content have yet to be fully tested and/or are unusable when running on Nintendo Wii devices.

---

### Progress
<img width="400" height="32" alt="gemini-svg (1)" src="https://github.com/user-attachments/assets/980b7ef9-d584-461b-86b5-94487cc145e3" />

- **Limited / Missing:** post-process bloom/LUTs.
- **Implemented:** Most other core engine features are already in place.
- **Whats coming next?:** WiiU support by v0.5 if things go well.

## License

WiiDot is built on [Godot Engine](https://github.com/godotengine/godot) 4.9-dev,
licensed under the MIT License (Copyright © 2014–present Godot Engine
contributors; Copyright © 2007–2014 Juan Linietsky, Ariel Manzur). Godot's
original copyright notice is preserved in `COPYRIGHT.txt` and its license text
in `LICENSE.txt`.

WiiDot's own additions  the `platform/wii` backend, the Wii export pipeline,
and the WiiMote singleton — are released under the same MIT License
(Copyright © 2026 WiiDev87).

You own every game you make with WiiDot, and you can ship it commercially with
no attribution requirement, no royalties, and no strings.

The WiiDot name and logo are reserved; forks should use a different name.

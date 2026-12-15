<div align="center">

  <img width="96" height="96" alt="WiiDot Logo" src="https://github.com/user-attachments/assets/609f321e-7c35-4519-b683-455cead0a708" />

  <h1>WiiDot</h1>

  <p>
    <strong>A custom fork of Godot 4.9-dev with native Nintendo Wii support.</strong><br>
    Build 2D and 3D games in a modern visual editor and export straight to real Wii hardware or Dolphin Emulator.
  </p>

  <p>
    <img src="https://img.shields.io/badge/Godot-4.9--dev-478CBF?style=for-the-badge&logo=godotengine&logoColor=white" alt="Godot 4.9-dev" />
    <img src="https://img.shields.io/badge/Platform-Nintendo%20Wii-009AC7?style=for-the-badge&logo=nintendo&logoColor=white" alt="Nintendo Wii" />
    <img src="https://img.shields.io/badge/CPU-PowerPC%20750-E60012?style=for-the-badge" alt="PowerPC 750" />
    <img src="https://img.shields.io/badge/Renderer-Modern%20TEV%20(Wii%20GX)-7C3AED?style=for-the-badge" alt="Modern TEV" />
    <img src="https://img.shields.io/badge/Status-Early%20Alpha-F59E0B?style=for-the-badge" alt="Early Alpha" />
  </p>

  <p>
    <a href="#-overview">Overview</a> •
    <a href="#-feature-matrix">Features</a> •
    <a href="#-wiimote--gamecube-api">WiiMote API</a> •
    <a href="#-quick-start">Quick Start</a> •
    <a href="#-hardware--memory-architecture">Memory Map</a> •
    <a href="#-status--limitations">Limitations</a>
  </p>

  <br>

  <img width="800" height="450" alt="WiiDot Preview" src="https://github.com/user-attachments/assets/0f4fdd42-c8e1-446d-ad28-088d9fa7af40" />

</div>

---

## 🎮 Overview

**WiiDot** compiles the **Godot 4.9-dev** runtime and GDScript VM natively for the Nintendo Wii's **PowerPC 750** CPU using `devkitPPC` and `libogc`, paired with a custom **Modern TEV (Wii GX)** rendering backend and one-click editor export tools.

> [!NOTE]
> **Zero SDK setup required for game devs.** End users do **not** need `devkitPPC` or `libogc` installed to build and export Wii games.

```mermaid
flowchart LR
    A["🎨 WiiDot Editor<br/>(Godot 4.9-dev)"] --> B["⚙️ Modern TEV<br/>(Wii GX Backend)"]
    B --> C["📦 Built-In Export<br/>boot.dol + meta.xml + game.pck"]
    C --> D["🕹️ Real Nintendo Wii<br/>(Homebrew Channel)"]
    C --> E["🐬 Dolphin Emulator<br/>(Direct .dol Launch)"]

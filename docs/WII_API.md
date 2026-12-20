# WiiDot API Reference (`WiiMote` Singleton)

Access the Wii hardware singleton from any GDScript:

```gdscript
var wii = Engine.get_singleton("WiiMote")
```

All functions are safe to call in the desktop editor (they return sensible defaults when not running on Wii hardware).

---

## 1. Wiimote Connection & Status

| Method | Returns | Description |
|---|---|---|
| `is_controller_connected(channel = 0)` | `bool` | Returns `true` if Wiimote `channel` (`0..3`) is connected. |
| `get_connected_count()` | `int` | Number of currently connected Wiimotes (`0..4`). |
| `get_battery_level(channel = 0)` | `float` | Battery level from `0.0` (empty) to `1.0` (full). |
| `get_extension_type(channel = 0)` | `int` | Attached extension (`EXT_NONE`, `EXT_NUNCHUK`, `EXT_CLASSIC`, `EXT_MOTIONPLUS`). |
| `set_wiimote_timeout(seconds)` | `void` | Sets Wiimote idle auto-sleep timeout in seconds. |
| `disconnect_wiimote(channel)` | `void` | Disconnects the Wiimote on `channel` (`0..3`). |

---

## 2. Wiimote Buttons & D-Pad

| Method | Returns | Description |
|---|---|---|
| `is_button_pressed(channel, button)` | `bool` | `true` while button is held. |
| `is_button_just_pressed(channel, button)` | `bool` | `true` on the frame button was pressed. |
| `is_button_just_released(channel, button)` | `bool` | `true` on the frame button was released. |
| `is_any_button_just_pressed(channel = 0)` | `bool` | `true` if any button on Wiimote `channel` was pressed this frame (great for "Press Any Button" screens). |
| `is_home_pressed()` | `bool` | `true` if HOME was just pressed on any connected Wiimote or Classic Controller. |
| `get_dpad_vector(channel = 0, sideways = false)` | `Vector2` | Normalized D-Pad direction vector. Set `sideways = true` for NES-style horizontal Wiimote grip. |

**Button Constants:**
`BUTTON_A`, `BUTTON_B`, `BUTTON_1`, `BUTTON_2`, `BUTTON_PLUS`, `BUTTON_MINUS`, `BUTTON_HOME`, `BUTTON_UP`, `BUTTON_DOWN`, `BUTTON_LEFT`, `BUTTON_RIGHT`, `NUNCHUK_Z`, `NUNCHUK_C`

```gdscript
var move = wii.get_dpad_vector(0, true) # horizontal grip
if wii.is_button_just_pressed(0, WiiMote.BUTTON_2):
    jump()
```

---

## 3. IR Pointer (Sensor Bar)

| Method | Returns | Description |
|---|---|---|
| `is_ir_valid(channel = 0)` | `bool` | `true` when the Wiimote sees the sensor bar. |
| `get_ir_position(channel = 0)` | `Vector2` | Raw IR pointer position in screen pixels. |
| `get_smoothed_ir_position(channel = 0)` | `Vector2` | Smoothed IR pointer position. |
| `get_ir_normalized(channel = 0)` | `Vector2` | Normalized pointer position in `0.0..1.0`. |
| `get_ir_angle(channel = 0)` | `float` | Roll angle of the pointer in degrees. |
| `get_ir_distance(channel = 0)` | `float` | Estimated distance to the sensor bar in meters. |
| `get_ir_dots(channel = 0)` | `Array` | Raw visible IR LED positions (`Array[Vector2]`). |
| `set_ir_resolution(channel, width, height)` | `void` | Sets IR virtual resolution for `channel`. |

### IR Cursor Customization
| Method | Returns | Description |
|---|---|---|
| `set_ir_cursor_visible(visible)` | `void` | Show/hide the built-in IR cursor overlay. |
| `is_ir_cursor_visible()` | `bool` | Whether the built-in IR cursor is visible. |
| `set_ir_cursor_texture(texture, hotspot = Vector2())` | `void` | Use a custom `Texture2D` as the IR pointer cursor. |
| `clear_ir_cursor_texture()` | `void` | Revert to the default crosshair cursor. |
| `get_ir_cursor_texture()` | `Resource` | Returns the current cursor texture. |
| `get_ir_cursor_hotspot()` | `Vector2` | Returns the cursor hotspot offset. |
| `set_ir_cursor_color(color)` / `get_ir_cursor_color()` | `void` / `Color` | Tint color of the IR cursor. |
| `set_ir_cursor_size(size)` / `get_ir_cursor_size()` | `void` / `float` | Size of the IR cursor. |
| `set_ir_cursor_smoothing(smoothing)` / `get_ir_cursor_smoothing()` | `void` / `float` | Smoothing factor (`0.0..1.0`). |

---

## 4. Motion, Accelerometer & MotionPlus Gyro

| Method | Returns | Description |
|---|---|---|
| `get_acceleration(channel = 0)` | `Vector3` | Filtered acceleration vector (G-forces). |
| `get_raw_acceleration(channel = 0)` | `Vector3` | Raw unfiltered accelerometer values. |
| `get_orientation(channel = 0)` | `Vector3` | Pitch, roll, yaw in degrees. |
| `get_tilt(channel = 0)` | `Vector2` | Simplified 2D tilt (`x`, `y`). |
| `get_gyroscope(channel = 0)` | `Vector3` | MotionPlus angular velocity (deg/s). |
| `is_shaking(channel = 0, threshold = 1.8)` | `bool` | `true` when Wiimote shake exceeds `threshold`. |
| `set_motion_plus_enabled(channel, enabled)` | `void` | Enable/disable MotionPlus gyroscope polling. |
| `is_motion_plus_connected(channel = 0)` | `bool` | `true` if MotionPlus is detected. |

---

## 5. Extensions (Nunchuk & Classic Controller)

| Method | Returns | Description |
|---|---|---|
| `is_nunchuk_connected(channel = 0)` | `bool` | `true` if a Nunchuk is plugged into `channel`. |
| `get_nunchuk_stick(channel = 0)` | `Vector2` | Nunchuk analog stick (`-1.0..1.0`), deadzone applied. |
| `get_nunchuk_acceleration(channel = 0)` | `Vector3` | Nunchuk accelerometer vector. |
| `get_nunchuk_orientation(channel = 0)` | `Vector3` | Nunchuk pitch/roll/yaw. |
| `is_nunchuk_shaking(channel = 0, threshold = 1.8)` | `bool` | `true` when Nunchuk is shaken. |
| `is_classic_connected(channel = 0)` | `bool` | `true` if a Classic Controller is connected. |
| `is_classic_button_pressed(channel, button)` | `bool` | `true` while Classic button is held. |
| `is_classic_button_just_pressed(channel, button)` | `bool` | `true` on press frame. |
| `is_classic_button_just_released(channel, button)` | `bool` | `true` on release frame. |
| `get_classic_left_stick(channel = 0)` | `Vector2` | Left stick (`-1.0..1.0`). |
| `get_classic_right_stick(channel = 0)` | `Vector2` | Right stick (`-1.0..1.0`). |
| `get_classic_triggers(channel = 0)` | `Vector2` | Analog triggers (`x` = L, `y` = R, `0.0..1.0`). |
| `set_stick_deadzone(deadzone)` / `get_stick_deadzone()` | `void` / `float` | Sets analog stick deadzone (`0.0..0.5`, default `0.10`). |

**Classic Button Constants:**
`CLASSIC_UP`, `CLASSIC_DOWN`, `CLASSIC_LEFT`, `CLASSIC_RIGHT`, `CLASSIC_A`, `CLASSIC_B`, `CLASSIC_X`, `CLASSIC_Y`, `CLASSIC_L`, `CLASSIC_R`, `CLASSIC_ZL`, `CLASSIC_ZR`, `CLASSIC_PLUS`, `CLASSIC_MINUS`, `CLASSIC_HOME`

---

## 6. GameCube Controllers (Ports 0–3)

| Method | Returns | Description |
|---|---|---|
| `is_gc_connected(port = 0)` | `bool` | `true` if a GameCube controller is plugged into `port` (`0..3`). |
| `get_gc_connected_count()` | `int` | Number of currently connected GameCube controllers (`0..4`). |
| `is_gc_button_pressed(port, button)` | `bool` | `true` while GC button is held. |
| `is_gc_button_just_pressed(port, button)` | `bool` | `true` on press frame. |
| `is_gc_button_just_released(port, button)` | `bool` | `true` on release frame. |
| `get_gc_stick(port = 0)` | `Vector2` | Main analog stick (`-1.0..1.0`). |
| `get_gc_c_stick(port = 0)` | `Vector2` | C-Stick (`-1.0..1.0`). |
| `get_gc_triggers(port = 0)` | `Vector2` | Analog triggers (`x` = L, `y` = R, `0.0..1.0`). |
| `set_gc_rumble(port, enabled)` | `void` | Turn GameCube controller rumble on/off. |
| `gc_rumble_pulse(port, duration_ms)` | `void` | Timed rumble pulse in milliseconds. |

**GameCube Button Constants:**
`GC_A`, `GC_B`, `GC_X`, `GC_Y`, `GC_Z`, `GC_L`, `GC_R`, `GC_START`, `GC_UP`, `GC_DOWN`, `GC_LEFT`, `GC_RIGHT`

---

## 7. Feedback (Rumble, LEDs, Wiimote Speaker, Disc Slot Light)

| Method | Returns | Description |
|---|---|---|
| `set_rumble(channel, enabled)` | `void` | Turn Wiimote rumble on/off. |
| `rumble_pulse(channel, duration_ms)` | `void` | Timed Wiimote rumble pulse in milliseconds. |
| `stop_all_rumble()` | `void` | Immediately stops rumble on all 4 Wiimotes and all 4 GC controllers. |
| `set_leds(channel, mask)` | `void` | Set the 4 player LEDs on a Wiimote (bitmask `0x1..0xF`). |
| `set_speaker_enabled(channel, enabled)` | `void` | Enable/disable the built-in Wiimote speaker. |
| `play_speaker_beep(channel, frequency_hz = 880, duration_ms = 120)` | `void` | Play a tone on the Wiimote speaker. |
| `play_speaker_pcm(channel, pcm)` | `void` | Stream raw 8-bit PCM audio to the Wiimote speaker. |
| `set_disc_slot_led(enabled)` | `void` | Turn the Wii's blue disc slot LED on/off (great for notifications!). |

---

## 8. Save Data & SD / USB Storage

Save files are automatically written to `sd:/wiidot_saves/<filename>` on real Wii (or `user://wiidot_saves/<filename>` in the PC editor).

| Method | Returns | Description |
|---|---|---|
| `save_data(filename, data)` | `bool` | Writes `PackedByteArray` to save storage. Returns `true` on success. |
| `load_data(filename)` | `PackedByteArray` | Reads save bytes (empty `PackedByteArray` if not found). |
| `has_save_data(filename)` | `bool` | Returns `true` if the save file exists. |
| `delete_save_data(filename)` | `bool` | Deletes the save file. |
| `list_saves()` | `PackedStringArray` | Lists all save filenames in `sd:/wiidot_saves/`. |
| `save_json(filename, dict)` | `bool` | Serializes a `Dictionary` to JSON and saves it to `sd:/wiidot_saves/<filename>`. |
| `load_json(filename)` | `Dictionary` | Loads and parses a JSON `Dictionary` from `sd:/wiidot_saves/<filename>` (empty `Dictionary` on error). |
| `is_sd_mounted()` | `bool` | `true` if `sd:/` is mounted and readable. |
| `is_usb_mounted()` | `bool` | `true` if `usb:/` storage is mounted and readable. |

```gdscript
# Save game progress
var json_bytes = JSON.stringify({"level": 3, "coins": 42}).to_utf8_buffer()
wii.save_data("slot1.json", json_bytes)

# Load game progress
if wii.has_save_data("slot1.json"):
    var data = JSON.parse_string(wii.load_data("slot1.json").get_string_from_utf8())
```

---

## 9. Display, Modern TEV Graphics & Performance

| Method | Returns | Description |
|---|---|---|
| `set_wii_quality_preset(preset)` | `void` | Set GX preset (`QUALITY_PERFORMANCE`, `QUALITY_BALANCED`, `QUALITY_RETRO`). |
| `set_wii_fog(enabled, start, end, color)` | `void` | Configure hardware GX distance fog. |
| `set_widescreen(enabled)` / `is_widescreen()` | `void` / `bool` | Toggle or query 16:9 widescreen mode (`720` VI width, `854×480` 2D space). |
| `set_2d_overscan_padding(pad_x, pad_y)` | `void` | Adjust 2D UI TV-overscan safe-zone inset in pixels (default `16, 14`). |
| `get_2d_overscan_padding()` | `Vector2i` | Current 2D UI overscan padding. |
| `is_progressive_480p()` | `bool` | `true` if running in 480p progressive scan (component/HDMI). |
| `get_tv_region()` | `String` | Returns `"NTSC"`, `"PAL"`, or `"MPAL"`. |
| `set_clear_color(color)` | `void` | Sets hardware EFB clear color. |
| `set_ambient_light(color)` | `void` | Sets global GX ambient light color. |
| `set_debug_overlay_visible(visible)` / `is_debug_overlay_visible()` | `void` / `bool` | Toggle the on-screen FPS / MEM1 / MEM2 debug overlay. |
| `set_vfilter_enabled(enabled)` | `void` | Toggle hardware GX vertical copy filter (deflicker). |
| `set_dither_enabled(enabled)` | `void` | Toggle hardware GX framebuffer dithering. |
| `get_fps()` | `float` | Current smoothed rendering FPS. |
| `flush_gpu_caches()` | `void` | Syncs GPU and clears cached GPU meshes/textures (ideal between levels). |

---

## 10. System Info, Memory & Power

| Method | Returns | Description |
|---|---|---|
| `get_free_mem1_bytes()` | `int` | Free bytes in MEM1 (24 MB 1T-SRAM). |
| `get_free_mem2_bytes()` | `int` | Free bytes in MEM2 (64 MB GDDR3). |
| `get_system_language()` | `String` | Wii system language code (`"en"`, `"ja"`, `"de"`, `"fr"`, `"es"`, `"it"`, `"nl"`, `"zh_s"`, `"zh_t"`, `"ko"`). |
| `get_sensor_bar_position()` | `int` | `0` = below TV, `1` = above TV. |
| `get_sound_mode()` | `int` | `0` = Mono, `1` = Stereo, `2` = Surround. |
| `get_nickname()` | `String` | Console nickname set in Wii System Settings. |
| `is_dolphin_emulator()` | `bool` | `true` when running inside Dolphin Emulator, `false` on real Wii hardware. |
| `get_uptime_ms()` | `int` | Monotonic uptime in milliseconds since boot. |
| `get_system_datetime()` | `Dictionary` | Current Wii RTC clock as `{year, month, day, hour, minute, second, weekday}`. |
| `get_wiidot_version()` | `String` | Returns the WiiDot engine version string (e.g. `"0.4.2"`). |
| `debug_log(msg)` | `void` | Prints a `[GAME]` line directly to Dolphin OSReport / Wii console log. |
| `return_to_loader()` | `void` | Exits cleanly back to the Homebrew Channel. |
| `reboot_to_wii_menu()` | `void` | Reboots the console to the Wii System Menu. |
| `power_off()` | `void` | Powers off the Nintendo Wii. |

---

## 11. Signals

Connect to `WiiMote` signals just like any Godot object:

- `controller_connected(channel: int)`
- `controller_disconnected(channel: int)`
- `button_pressed(channel: int, button: int)`
- `button_released(channel: int, button: int)`
- `shake_detected(channel: int, intensity: float)`

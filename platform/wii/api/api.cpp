/**************************************************************************/
/*  api.cpp                                                               */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "api.h"

#include "wii_mote_singleton.h"

#include "core/config/engine.h"
#include "core/object/class_db.h"

static WiiMote *wii_mote_singleton = nullptr;

void register_wii_api() {
	GDREGISTER_ABSTRACT_CLASS(WiiMote);
	wii_mote_singleton = memnew(WiiMote);
	Engine::get_singleton()->add_singleton(Engine::Singleton("WiiMote", wii_mote_singleton));
}

void unregister_wii_api() {
	if (wii_mote_singleton) {
		memdelete(wii_mote_singleton);
		wii_mote_singleton = nullptr;
	}
}

WiiMote *WiiMote::singleton = nullptr;

WiiMote *WiiMote::get_singleton() {
	return singleton;
}

WiiMote::WiiMote() {
	ERR_FAIL_COND_MSG(singleton != nullptr, "WiiMote singleton already exists.");
	singleton = this;
}

WiiMote::~WiiMote() {
	if (singleton == this) {
		singleton = nullptr;
	}
}

void WiiMote::_bind_methods() {
	// Wiimote Connection & status
	ClassDB::bind_method(D_METHOD("is_controller_connected", "channel"), &WiiMote::is_controller_connected, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("get_connected_count"), &WiiMote::get_connected_count);
	ClassDB::bind_method(D_METHOD("get_battery_level", "channel"), &WiiMote::get_battery_level, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("get_extension_type", "channel"), &WiiMote::get_extension_type, DEFVAL(0));

	// Wiimote Buttons
	ClassDB::bind_method(D_METHOD("is_button_pressed", "channel", "button"), &WiiMote::is_button_pressed);
	ClassDB::bind_method(D_METHOD("is_button_just_pressed", "channel", "button"), &WiiMote::is_button_just_pressed);
	ClassDB::bind_method(D_METHOD("is_button_just_released", "channel", "button"), &WiiMote::is_button_just_released);
	ClassDB::bind_method(D_METHOD("get_dpad_vector", "channel", "sideways"), &WiiMote::get_dpad_vector, DEFVAL(0), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("is_any_button_just_pressed", "channel"), &WiiMote::is_any_button_just_pressed, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("is_home_pressed"), &WiiMote::is_home_pressed);
	ClassDB::bind_method(D_METHOD("set_wiimote_timeout", "seconds"), &WiiMote::set_wiimote_timeout);
	ClassDB::bind_method(D_METHOD("disconnect_wiimote", "channel"), &WiiMote::disconnect_wiimote);

	// IR Pointer
	ClassDB::bind_method(D_METHOD("is_ir_valid", "channel"), &WiiMote::is_ir_valid, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("get_ir_position", "channel"), &WiiMote::get_ir_position, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("get_smoothed_ir_position", "channel"), &WiiMote::get_smoothed_ir_position, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("get_ir_normalized", "channel"), &WiiMote::get_ir_normalized, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("get_ir_angle", "channel"), &WiiMote::get_ir_angle, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("get_ir_distance", "channel"), &WiiMote::get_ir_distance, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("get_ir_dots", "channel"), &WiiMote::get_ir_dots, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("set_ir_resolution", "channel", "width", "height"), &WiiMote::set_ir_resolution);

	// Motion & Gyro
	ClassDB::bind_method(D_METHOD("get_acceleration", "channel"), &WiiMote::get_acceleration, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("get_raw_acceleration", "channel"), &WiiMote::get_raw_acceleration, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("get_orientation", "channel"), &WiiMote::get_orientation, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("get_tilt", "channel"), &WiiMote::get_tilt, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("get_gyroscope", "channel"), &WiiMote::get_gyroscope, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("is_shaking", "channel", "threshold"), &WiiMote::is_shaking, DEFVAL(0), DEFVAL(1.8f));
	ClassDB::bind_method(D_METHOD("set_motion_plus_enabled", "channel", "enabled"), &WiiMote::set_motion_plus_enabled);
	ClassDB::bind_method(D_METHOD("is_motion_plus_connected", "channel"), &WiiMote::is_motion_plus_connected, DEFVAL(0));

	// Extensions
	ClassDB::bind_method(D_METHOD("is_nunchuk_connected", "channel"), &WiiMote::is_nunchuk_connected, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("get_nunchuk_stick", "channel"), &WiiMote::get_nunchuk_stick, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("get_nunchuk_acceleration", "channel"), &WiiMote::get_nunchuk_acceleration, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("get_nunchuk_orientation", "channel"), &WiiMote::get_nunchuk_orientation, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("is_nunchuk_shaking", "channel", "threshold"), &WiiMote::is_nunchuk_shaking, DEFVAL(0), DEFVAL(1.8f));
	ClassDB::bind_method(D_METHOD("is_classic_connected", "channel"), &WiiMote::is_classic_connected, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("is_classic_button_pressed", "channel", "button"), &WiiMote::is_classic_button_pressed);
	ClassDB::bind_method(D_METHOD("is_classic_button_just_pressed", "channel", "button"), &WiiMote::is_classic_button_just_pressed);
	ClassDB::bind_method(D_METHOD("is_classic_button_just_released", "channel", "button"), &WiiMote::is_classic_button_just_released);
	ClassDB::bind_method(D_METHOD("get_classic_left_stick", "channel"), &WiiMote::get_classic_left_stick, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("get_classic_right_stick", "channel"), &WiiMote::get_classic_right_stick, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("get_classic_triggers", "channel"), &WiiMote::get_classic_triggers, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("set_stick_deadzone", "deadzone"), &WiiMote::set_stick_deadzone);
	ClassDB::bind_method(D_METHOD("get_stick_deadzone"), &WiiMote::get_stick_deadzone);

	// GameCube Controller
	ClassDB::bind_method(D_METHOD("is_gc_connected", "port"), &WiiMote::is_gc_connected, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("get_gc_connected_count"), &WiiMote::get_gc_connected_count);
	ClassDB::bind_method(D_METHOD("is_gc_button_pressed", "port", "button"), &WiiMote::is_gc_button_pressed);
	ClassDB::bind_method(D_METHOD("is_gc_button_just_pressed", "port", "button"), &WiiMote::is_gc_button_just_pressed);
	ClassDB::bind_method(D_METHOD("is_gc_button_just_released", "port", "button"), &WiiMote::is_gc_button_just_released);
	ClassDB::bind_method(D_METHOD("get_gc_stick", "port"), &WiiMote::get_gc_stick, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("get_gc_c_stick", "port"), &WiiMote::get_gc_c_stick, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("get_gc_triggers", "port"), &WiiMote::get_gc_triggers, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("set_gc_rumble", "port", "enabled"), &WiiMote::set_gc_rumble);
	ClassDB::bind_method(D_METHOD("gc_rumble_pulse", "port", "duration_ms"), &WiiMote::gc_rumble_pulse);

	// Feedback
	ClassDB::bind_method(D_METHOD("set_rumble", "channel", "enabled"), &WiiMote::set_rumble);
	ClassDB::bind_method(D_METHOD("rumble_pulse", "channel", "duration_ms"), &WiiMote::rumble_pulse);
	ClassDB::bind_method(D_METHOD("stop_all_rumble"), &WiiMote::stop_all_rumble);
	ClassDB::bind_method(D_METHOD("set_leds", "channel", "mask"), &WiiMote::set_leds);
	ClassDB::bind_method(D_METHOD("set_speaker_enabled", "channel", "enabled"), &WiiMote::set_speaker_enabled);
	ClassDB::bind_method(D_METHOD("play_speaker_beep", "channel", "frequency_hz", "duration_ms"), &WiiMote::play_speaker_beep, DEFVAL(880), DEFVAL(120));
	ClassDB::bind_method(D_METHOD("play_speaker_pcm", "channel", "pcm"), &WiiMote::play_speaker_pcm);
	ClassDB::bind_method(D_METHOD("set_disc_slot_led", "enabled"), &WiiMote::set_disc_slot_led);

	// Custom IR Pointer Icon & Style
	ClassDB::bind_method(D_METHOD("set_ir_cursor_visible", "visible"), &WiiMote::set_ir_cursor_visible);
	ClassDB::bind_method(D_METHOD("is_ir_cursor_visible"), &WiiMote::is_ir_cursor_visible);
	ClassDB::bind_method(D_METHOD("set_ir_cursor_texture", "texture", "hotspot"), &WiiMote::set_ir_cursor_texture, DEFVAL(Vector2()));
	ClassDB::bind_method(D_METHOD("clear_ir_cursor_texture"), &WiiMote::clear_ir_cursor_texture);
	ClassDB::bind_method(D_METHOD("get_ir_cursor_texture"), &WiiMote::get_ir_cursor_texture);
	ClassDB::bind_method(D_METHOD("get_ir_cursor_hotspot"), &WiiMote::get_ir_cursor_hotspot);
	ClassDB::bind_method(D_METHOD("set_ir_cursor_color", "color"), &WiiMote::set_ir_cursor_color);
	ClassDB::bind_method(D_METHOD("get_ir_cursor_color"), &WiiMote::get_ir_cursor_color);
	ClassDB::bind_method(D_METHOD("set_ir_cursor_size", "size"), &WiiMote::set_ir_cursor_size);
	ClassDB::bind_method(D_METHOD("get_ir_cursor_size"), &WiiMote::get_ir_cursor_size);
	ClassDB::bind_method(D_METHOD("set_ir_cursor_smoothing", "smoothing"), &WiiMote::set_ir_cursor_smoothing);
	ClassDB::bind_method(D_METHOD("get_ir_cursor_smoothing"), &WiiMote::get_ir_cursor_smoothing);

	// Modern TEV / Wii GX Visual & System Controls
	ClassDB::bind_method(D_METHOD("set_wii_quality_preset", "preset"), &WiiMote::set_wii_quality_preset);
	ClassDB::bind_method(D_METHOD("set_wii_fog", "enabled", "start", "end", "color"), &WiiMote::set_wii_fog);
	ClassDB::bind_method(D_METHOD("set_widescreen", "enabled"), &WiiMote::set_widescreen);
	ClassDB::bind_method(D_METHOD("is_widescreen"), &WiiMote::is_widescreen);
	ClassDB::bind_method(D_METHOD("set_2d_overscan_padding", "pad_x", "pad_y"), &WiiMote::set_2d_overscan_padding);
	ClassDB::bind_method(D_METHOD("get_2d_overscan_padding"), &WiiMote::get_2d_overscan_padding);
	ClassDB::bind_method(D_METHOD("set_vfilter_enabled", "enabled"), &WiiMote::set_vfilter_enabled);
	ClassDB::bind_method(D_METHOD("set_dither_enabled", "enabled"), &WiiMote::set_dither_enabled);
	ClassDB::bind_method(D_METHOD("get_fps"), &WiiMote::get_fps);
	ClassDB::bind_method(D_METHOD("get_wiidot_version"), &WiiMote::get_wiidot_version);
	ClassDB::bind_method(D_METHOD("debug_log", "msg"), &WiiMote::debug_log);
	ClassDB::bind_method(D_METHOD("is_progressive_480p"), &WiiMote::is_progressive_480p);
	ClassDB::bind_method(D_METHOD("get_tv_region"), &WiiMote::get_tv_region);
	ClassDB::bind_method(D_METHOD("set_clear_color", "color"), &WiiMote::set_clear_color);
	ClassDB::bind_method(D_METHOD("set_ambient_light", "color"), &WiiMote::set_ambient_light);
	ClassDB::bind_method(D_METHOD("set_debug_overlay_visible", "visible"), &WiiMote::set_debug_overlay_visible);
	ClassDB::bind_method(D_METHOD("is_debug_overlay_visible"), &WiiMote::is_debug_overlay_visible);
	ClassDB::bind_method(D_METHOD("flush_gpu_caches"), &WiiMote::flush_gpu_caches);
	ClassDB::bind_method(D_METHOD("get_free_mem1_bytes"), &WiiMote::get_free_mem1_bytes);
	ClassDB::bind_method(D_METHOD("get_free_mem2_bytes"), &WiiMote::get_free_mem2_bytes);
	ClassDB::bind_method(D_METHOD("is_sd_mounted"), &WiiMote::is_sd_mounted);
	ClassDB::bind_method(D_METHOD("is_usb_mounted"), &WiiMote::is_usb_mounted);
	ClassDB::bind_method(D_METHOD("save_data", "filename", "data"), &WiiMote::save_data);
	ClassDB::bind_method(D_METHOD("load_data", "filename"), &WiiMote::load_data);
	ClassDB::bind_method(D_METHOD("has_save_data", "filename"), &WiiMote::has_save_data);
	ClassDB::bind_method(D_METHOD("delete_save_data", "filename"), &WiiMote::delete_save_data);
	ClassDB::bind_method(D_METHOD("list_saves"), &WiiMote::list_saves);
	ClassDB::bind_method(D_METHOD("save_json", "filename", "dict"), &WiiMote::save_json);
	ClassDB::bind_method(D_METHOD("load_json", "filename"), &WiiMote::load_json);
	ClassDB::bind_method(D_METHOD("get_system_datetime"), &WiiMote::get_system_datetime);
	ClassDB::bind_method(D_METHOD("get_system_language"), &WiiMote::get_system_language);
	ClassDB::bind_method(D_METHOD("get_sensor_bar_position"), &WiiMote::get_sensor_bar_position);
	ClassDB::bind_method(D_METHOD("get_sound_mode"), &WiiMote::get_sound_mode);
	ClassDB::bind_method(D_METHOD("get_nickname"), &WiiMote::get_nickname);
	ClassDB::bind_method(D_METHOD("is_dolphin_emulator"), &WiiMote::is_dolphin_emulator);
	ClassDB::bind_method(D_METHOD("get_uptime_ms"), &WiiMote::get_uptime_ms);
	ClassDB::bind_method(D_METHOD("return_to_loader"), &WiiMote::return_to_loader);
	ClassDB::bind_method(D_METHOD("reboot_to_wii_menu"), &WiiMote::reboot_to_wii_menu);
	ClassDB::bind_method(D_METHOD("power_off"), &WiiMote::power_off);

	// Wiimote Button Constants
	BIND_ENUM_CONSTANT(BUTTON_2);
	BIND_ENUM_CONSTANT(BUTTON_1);
	BIND_ENUM_CONSTANT(BUTTON_B);
	BIND_ENUM_CONSTANT(BUTTON_A);
	BIND_ENUM_CONSTANT(BUTTON_MINUS);
	BIND_ENUM_CONSTANT(BUTTON_HOME);
	BIND_ENUM_CONSTANT(BUTTON_LEFT);
	BIND_ENUM_CONSTANT(BUTTON_RIGHT);
	BIND_ENUM_CONSTANT(BUTTON_DOWN);
	BIND_ENUM_CONSTANT(BUTTON_UP);
	BIND_ENUM_CONSTANT(BUTTON_PLUS);
	BIND_ENUM_CONSTANT(NUNCHUK_Z);
	BIND_ENUM_CONSTANT(NUNCHUK_C);

	// GameCube Button Constants
	BIND_ENUM_CONSTANT(GC_LEFT);
	BIND_ENUM_CONSTANT(GC_RIGHT);
	BIND_ENUM_CONSTANT(GC_DOWN);
	BIND_ENUM_CONSTANT(GC_UP);
	BIND_ENUM_CONSTANT(GC_Z);
	BIND_ENUM_CONSTANT(GC_R);
	BIND_ENUM_CONSTANT(GC_L);
	BIND_ENUM_CONSTANT(GC_A);
	BIND_ENUM_CONSTANT(GC_B);
	BIND_ENUM_CONSTANT(GC_X);
	BIND_ENUM_CONSTANT(GC_Y);
	BIND_ENUM_CONSTANT(GC_START);

	BIND_ENUM_CONSTANT(EXT_NONE);
	BIND_ENUM_CONSTANT(EXT_NUNCHUK);
	BIND_ENUM_CONSTANT(EXT_CLASSIC);
	BIND_ENUM_CONSTANT(EXT_MOTIONPLUS);

	BIND_ENUM_CONSTANT(CLASSIC_UP);
	BIND_ENUM_CONSTANT(CLASSIC_LEFT);
	BIND_ENUM_CONSTANT(CLASSIC_ZR);
	BIND_ENUM_CONSTANT(CLASSIC_X);
	BIND_ENUM_CONSTANT(CLASSIC_A);
	BIND_ENUM_CONSTANT(CLASSIC_Y);
	BIND_ENUM_CONSTANT(CLASSIC_B);
	BIND_ENUM_CONSTANT(CLASSIC_ZL);
	BIND_ENUM_CONSTANT(CLASSIC_R);
	BIND_ENUM_CONSTANT(CLASSIC_PLUS);
	BIND_ENUM_CONSTANT(CLASSIC_HOME);
	BIND_ENUM_CONSTANT(CLASSIC_MINUS);
	BIND_ENUM_CONSTANT(CLASSIC_L);
	BIND_ENUM_CONSTANT(CLASSIC_DOWN);
	BIND_ENUM_CONSTANT(CLASSIC_RIGHT);

	BIND_ENUM_CONSTANT(QUALITY_PERFORMANCE);
	BIND_ENUM_CONSTANT(QUALITY_BALANCED);
	BIND_ENUM_CONSTANT(QUALITY_RETRO);

	// Signals
	ADD_SIGNAL(MethodInfo("controller_connected", PropertyInfo(Variant::INT, "channel")));
	ADD_SIGNAL(MethodInfo("controller_disconnected", PropertyInfo(Variant::INT, "channel")));
	ADD_SIGNAL(MethodInfo("button_pressed", PropertyInfo(Variant::INT, "channel"), PropertyInfo(Variant::INT, "button")));
	ADD_SIGNAL(MethodInfo("button_released", PropertyInfo(Variant::INT, "channel"), PropertyInfo(Variant::INT, "button")));
	ADD_SIGNAL(MethodInfo("shake_detected", PropertyInfo(Variant::INT, "channel"), PropertyInfo(Variant::FLOAT, "intensity")));
}

#ifndef WII_ENABLED

void WiiMote::poll() {}
bool WiiMote::is_controller_connected(int p_channel) const { return false; }
int WiiMote::get_connected_count() const { return 0; }
float WiiMote::get_battery_level(int p_channel) const { return 0.0f; }
int WiiMote::get_extension_type(int p_channel) const { return EXT_NONE; }
bool WiiMote::is_button_pressed(int p_channel, int p_button) const { return false; }
bool WiiMote::is_button_just_pressed(int p_channel, int p_button) const { return false; }
bool WiiMote::is_button_just_released(int p_channel, int p_button) const { return false; }
bool WiiMote::is_ir_valid(int p_channel) const { return false; }
Vector2 WiiMote::get_ir_position(int p_channel) const { return Vector2(); }
Vector2 WiiMote::get_smoothed_ir_position(int p_channel) const { return Vector2(); }
Vector2 WiiMote::get_ir_normalized(int p_channel) const { return Vector2(); }
float WiiMote::get_ir_angle(int p_channel) const { return 0.0f; }
float WiiMote::get_ir_distance(int p_channel) const { return 0.0f; }
Array WiiMote::get_ir_dots(int p_channel) const { return Array(); }
void WiiMote::set_ir_resolution(int p_channel, int p_width, int p_height) {}
Vector3 WiiMote::get_acceleration(int p_channel) const { return Vector3(); }
Vector3 WiiMote::get_raw_acceleration(int p_channel) const { return Vector3(); }
Vector3 WiiMote::get_orientation(int p_channel) const { return Vector3(); }
Vector2 WiiMote::get_tilt(int p_channel) const { return Vector2(); }
Vector3 WiiMote::get_gyroscope(int p_channel) const { return Vector3(); }
bool WiiMote::is_shaking(int p_channel, float p_threshold) const { return false; }
void WiiMote::set_motion_plus_enabled(int p_channel, bool p_enabled) {}
bool WiiMote::is_motion_plus_connected(int p_channel) const { return false; }
Vector2 WiiMote::get_nunchuk_stick(int p_channel) const { return Vector2(); }
Vector3 WiiMote::get_nunchuk_acceleration(int p_channel) const { return Vector3(); }
Vector3 WiiMote::get_nunchuk_orientation(int p_channel) const { return Vector3(); }
bool WiiMote::is_nunchuk_shaking(int p_channel, float p_threshold) const { return false; }
bool WiiMote::is_classic_connected(int p_channel) const { return false; }
bool WiiMote::is_classic_button_pressed(int p_channel, int p_button) const { return false; }
bool WiiMote::is_classic_button_just_pressed(int p_channel, int p_button) const { return false; }
bool WiiMote::is_classic_button_just_released(int p_channel, int p_button) const { return false; }
Vector2 WiiMote::get_classic_left_stick(int p_channel) const { return Vector2(); }
Vector2 WiiMote::get_classic_right_stick(int p_channel) const { return Vector2(); }
Vector2 WiiMote::get_classic_triggers(int p_channel) const { return Vector2(); }
bool WiiMote::is_gc_connected(int p_port) const { return false; }
bool WiiMote::is_gc_button_pressed(int p_port, int p_button) const { return false; }
bool WiiMote::is_gc_button_just_pressed(int p_port, int p_button) const { return false; }
Vector2 WiiMote::get_gc_stick(int p_port) const { return Vector2(); }
Vector2 WiiMote::get_gc_c_stick(int p_port) const { return Vector2(); }
Vector2 WiiMote::get_gc_triggers(int p_port) const { return Vector2(); }
void WiiMote::set_gc_rumble(int p_port, bool p_enabled) {}
void WiiMote::set_rumble(int p_channel, bool p_enabled) {}
void WiiMote::rumble_pulse(int p_channel, int p_duration_ms) {}
void WiiMote::set_leds(int p_channel, int p_mask) {}
void WiiMote::set_speaker_enabled(int p_channel, bool p_enabled) {}
void WiiMote::play_speaker_beep(int p_channel, int p_frequency_hz, int p_duration_ms) {}
void WiiMote::play_speaker_pcm(int p_channel, const PackedByteArray &p_pcm) {}
void WiiMote::set_ir_cursor_visible(bool p_visible) {}
bool WiiMote::is_ir_cursor_visible() const { return true; }
void WiiMote::set_ir_cursor_texture(const Ref<Resource> &p_texture, const Vector2 &p_hotspot) {}
void WiiMote::clear_ir_cursor_texture() {}
Ref<Resource> WiiMote::get_ir_cursor_texture() const { return Ref<Resource>(); }
Vector2 WiiMote::get_ir_cursor_hotspot() const { return Vector2(); }
void WiiMote::set_ir_cursor_color(const Color &p_color) {}
Color WiiMote::get_ir_cursor_color() const { return Color(1, 1, 1, 0.9f); }
void WiiMote::set_ir_cursor_size(float p_size) {}
float WiiMote::get_ir_cursor_size() const { return 10.0f; }
void WiiMote::set_ir_cursor_smoothing(float p_smoothing) {}
float WiiMote::get_ir_cursor_smoothing() const { return 0.35f; }
void WiiMote::set_wii_quality_preset(int p_preset) {}
void WiiMote::set_wii_fog(bool p_enabled, float p_start, float p_end, const Color &p_color) {}
void WiiMote::set_widescreen(bool p_enabled) {}
bool WiiMote::is_widescreen() const { return true; }
bool WiiMote::is_progressive_480p() const { return true; }
String WiiMote::get_tv_region() const { return "NTSC"; }
void WiiMote::set_clear_color(const Color &p_color) {}
void WiiMote::set_ambient_light(const Color &p_color) {}
void WiiMote::set_debug_overlay_visible(bool p_visible) {}
bool WiiMote::is_debug_overlay_visible() const { return false; }
int64_t WiiMote::get_free_mem1_bytes() const { return 0; }
int64_t WiiMote::get_free_mem2_bytes() const { return 0; }
bool WiiMote::is_sd_mounted() const { return false; }
void WiiMote::return_to_loader() {}
void WiiMote::reboot_to_wii_menu() {}
void WiiMote::power_off() {}
Vector2 WiiMote::get_dpad_vector(int p_channel, bool p_sideways) const { return Vector2(); }
bool WiiMote::is_nunchuk_connected(int p_channel) const { return false; }
void WiiMote::set_stick_deadzone(float p_deadzone) {}
float WiiMote::get_stick_deadzone() const { return 0.1f; }
bool WiiMote::is_gc_button_just_released(int p_port, int p_button) const { return false; }
void WiiMote::gc_rumble_pulse(int p_port, int p_duration_ms) {}
void WiiMote::stop_all_rumble() {}
void WiiMote::set_disc_slot_led(bool p_enabled) {}
void WiiMote::set_2d_overscan_padding(int p_pad_x, int p_pad_y) {}
Vector2i WiiMote::get_2d_overscan_padding() const { return Vector2i(16, 14); }
void WiiMote::flush_gpu_caches() {}
bool WiiMote::is_usb_mounted() const { return false; }
bool WiiMote::save_data(const String &p_filename, const PackedByteArray &p_data) { return false; }
PackedByteArray WiiMote::load_data(const String &p_filename) const { return PackedByteArray(); }
bool WiiMote::has_save_data(const String &p_filename) const { return false; }
bool WiiMote::delete_save_data(const String &p_filename) { return false; }
String WiiMote::get_system_language() const { return "en"; }
int WiiMote::get_sensor_bar_position() const { return 1; }
int WiiMote::get_sound_mode() const { return 1; }
String WiiMote::get_nickname() const { return "Wii"; }
bool WiiMote::is_dolphin_emulator() const { return false; }
int64_t WiiMote::get_uptime_ms() const { return 0; }
bool WiiMote::is_any_button_just_pressed(int p_channel) const { return false; }
bool WiiMote::is_home_pressed() const { return false; }
void WiiMote::set_wiimote_timeout(int p_seconds) {}
void WiiMote::disconnect_wiimote(int p_channel) {}
int WiiMote::get_gc_connected_count() const { return 0; }
void WiiMote::set_vfilter_enabled(bool p_enabled) {}
void WiiMote::set_dither_enabled(bool p_enabled) {}
float WiiMote::get_fps() const { return 60.0f; }
String WiiMote::get_wiidot_version() const { return "0.4.2"; }
void WiiMote::debug_log(const String &p_msg) { print_line(p_msg); }
PackedStringArray WiiMote::list_saves() const { return PackedStringArray(); }
bool WiiMote::save_json(const String &p_filename, const Dictionary &p_dict) { return false; }
Dictionary WiiMote::load_json(const String &p_filename) const { return Dictionary(); }
Dictionary WiiMote::get_system_datetime() const { return Dictionary(); }

#endif

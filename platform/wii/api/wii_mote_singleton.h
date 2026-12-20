/**************************************************************************/
/*  wii_mote_singleton.h                                                  */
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

#pragma once

#include "core/io/resource.h"
#include "core/math/color.h"
#include "core/math/vector2.h"
#include "core/math/vector3.h"
#include "core/object/object.h"
#include "core/variant/binder_common.h"

class WiiMote : public Object {
	GDCLASS(WiiMote, Object);

	static WiiMote *singleton;

protected:
	static void _bind_methods();

public:
	enum {
		MAX_CHANNELS = 4,
	};

	enum Button {
		BUTTON_2 = 1 << 0,
		BUTTON_1 = 1 << 1,
		BUTTON_B = 1 << 2,
		BUTTON_A = 1 << 3,
		BUTTON_MINUS = 1 << 4,
		BUTTON_HOME = 1 << 7,
		BUTTON_LEFT = 1 << 8,
		BUTTON_RIGHT = 1 << 9,
		BUTTON_DOWN = 1 << 10,
		BUTTON_UP = 1 << 11,
		BUTTON_PLUS = 1 << 12,
		NUNCHUK_Z = 1 << 16,
		NUNCHUK_C = 1 << 17,
	};

	enum GCButton {
		GC_LEFT = 0x0001,
		GC_RIGHT = 0x0002,
		GC_DOWN = 0x0004,
		GC_UP = 0x0008,
		GC_Z = 0x0010,
		GC_R = 0x0020,
		GC_L = 0x0040,
		GC_A = 0x0100,
		GC_B = 0x0200,
		GC_X = 0x0400,
		GC_Y = 0x0800,
		GC_START = 0x1000,
	};

	enum ExtensionType {
		EXT_NONE = 0,
		EXT_NUNCHUK = 1,
		EXT_CLASSIC = 2,
		EXT_MOTIONPLUS = 3,
	};

	enum ClassicButton {
		CLASSIC_UP = 1 << 0,
		CLASSIC_LEFT = 1 << 1,
		CLASSIC_ZR = 1 << 2,
		CLASSIC_X = 1 << 3,
		CLASSIC_A = 1 << 4,
		CLASSIC_Y = 1 << 5,
		CLASSIC_B = 1 << 6,
		CLASSIC_ZL = 1 << 7,
		CLASSIC_R = 1 << 9,
		CLASSIC_PLUS = 1 << 10,
		CLASSIC_HOME = 1 << 11,
		CLASSIC_MINUS = 1 << 12,
		CLASSIC_L = 1 << 13,
		CLASSIC_DOWN = 1 << 14,
		CLASSIC_RIGHT = 1 << 15,
	};

	enum QualityPreset {
		QUALITY_PERFORMANCE = 0,
		QUALITY_BALANCED = 1,
		QUALITY_RETRO = 2,
	};

	static WiiMote *get_singleton();

	// Internal frame poll
	void poll();

	// Wiimote Connection & Status
	bool is_controller_connected(int p_channel = 0) const;
	int get_connected_count() const;
	float get_battery_level(int p_channel = 0) const;
	int get_extension_type(int p_channel = 0) const;

	// Wiimote Buttons
	bool is_button_pressed(int p_channel, int p_button) const;
	bool is_button_just_pressed(int p_channel, int p_button) const;
	bool is_button_just_released(int p_channel, int p_button) const;
	Vector2 get_dpad_vector(int p_channel = 0, bool p_sideways = false) const;
	bool is_any_button_just_pressed(int p_channel = 0) const;
	bool is_home_pressed() const;
	void set_wiimote_timeout(int p_seconds);
	void disconnect_wiimote(int p_channel);

	// IR Pointer (Sensor Bar)
	bool is_ir_valid(int p_channel = 0) const;
	Vector2 get_ir_position(int p_channel = 0) const;
	Vector2 get_smoothed_ir_position(int p_channel = 0) const;
	Vector2 get_ir_normalized(int p_channel = 0) const;
	float get_ir_angle(int p_channel = 0) const;
	float get_ir_distance(int p_channel = 0) const;
	Array get_ir_dots(int p_channel = 0) const;
	void set_ir_resolution(int p_channel, int p_width, int p_height);

	// Motion / Accelerometer / MotionPlus Gyroscope
	Vector3 get_acceleration(int p_channel = 0) const;
	Vector3 get_raw_acceleration(int p_channel = 0) const;
	Vector3 get_orientation(int p_channel = 0) const;
	Vector2 get_tilt(int p_channel = 0) const;
	Vector3 get_gyroscope(int p_channel = 0) const;
	bool is_shaking(int p_channel = 0, float p_threshold = 1.8f) const;
	void set_motion_plus_enabled(int p_channel, bool p_enabled);
	bool is_motion_plus_connected(int p_channel = 0) const;

	// Extensions (Nunchuk & Classic Controller)
	bool is_nunchuk_connected(int p_channel = 0) const;
	Vector2 get_nunchuk_stick(int p_channel = 0) const;
	Vector3 get_nunchuk_acceleration(int p_channel = 0) const;
	Vector3 get_nunchuk_orientation(int p_channel = 0) const;
	bool is_nunchuk_shaking(int p_channel = 0, float p_threshold = 1.8f) const;
	bool is_classic_connected(int p_channel = 0) const;
	bool is_classic_button_pressed(int p_channel, int p_button) const;
	bool is_classic_button_just_pressed(int p_channel, int p_button) const;
	bool is_classic_button_just_released(int p_channel, int p_button) const;
	Vector2 get_classic_left_stick(int p_channel = 0) const;
	Vector2 get_classic_right_stick(int p_channel = 0) const;
	Vector2 get_classic_triggers(int p_channel = 0) const;
	void set_stick_deadzone(float p_deadzone);
	float get_stick_deadzone() const;

	// GameCube Controller (Ports 0..3)
	bool is_gc_connected(int p_port = 0) const;
	int get_gc_connected_count() const;
	bool is_gc_button_pressed(int p_port, int p_button) const;
	bool is_gc_button_just_pressed(int p_port, int p_button) const;
	bool is_gc_button_just_released(int p_port, int p_button) const;
	Vector2 get_gc_stick(int p_port = 0) const;
	Vector2 get_gc_c_stick(int p_port = 0) const;
	Vector2 get_gc_triggers(int p_port = 0) const;
	void set_gc_rumble(int p_port, bool p_enabled);
	void gc_rumble_pulse(int p_port, int p_duration_ms);

	// Feedback (Rumble, LEDs, Wiimote Speaker, Disc Slot LED)
	void set_rumble(int p_channel, bool p_enabled);
	void rumble_pulse(int p_channel, int p_duration_ms);
	void stop_all_rumble();
	void set_leds(int p_channel, int p_mask);
	void set_speaker_enabled(int p_channel, bool p_enabled);
	void play_speaker_beep(int p_channel, int p_frequency_hz = 880, int p_duration_ms = 120);
	void play_speaker_pcm(int p_channel, const PackedByteArray &p_pcm);
	void set_disc_slot_led(bool p_enabled);

	// Custom IR Pointer Icon, Smoothing & Style
	void set_ir_cursor_visible(bool p_visible);
	bool is_ir_cursor_visible() const;
	void set_ir_cursor_texture(const Ref<Resource> &p_texture, const Vector2 &p_hotspot = Vector2());
	void clear_ir_cursor_texture();
	Ref<Resource> get_ir_cursor_texture() const;
	Vector2 get_ir_cursor_hotspot() const;
	void set_ir_cursor_color(const Color &p_color);
	Color get_ir_cursor_color() const;
	void set_ir_cursor_size(float p_size);
	float get_ir_cursor_size() const;
	void set_ir_cursor_smoothing(float p_smoothing);
	float get_ir_cursor_smoothing() const;

	// Modern TEV / Wii GX Visual & System Controls
	void set_wii_quality_preset(int p_preset);
	void set_wii_fog(bool p_enabled, float p_start, float p_end, const Color &p_color);
	void set_widescreen(bool p_enabled);
	bool is_widescreen() const;
	void set_2d_overscan_padding(int p_pad_x, int p_pad_y);
	Vector2i get_2d_overscan_padding() const;
	void set_vfilter_enabled(bool p_enabled);
	void set_dither_enabled(bool p_enabled);
	float get_fps() const;
	String get_wiidot_version() const;
	void debug_log(const String &p_msg);
	bool is_progressive_480p() const;
	String get_tv_region() const;
	void set_clear_color(const Color &p_color);
	void set_ambient_light(const Color &p_color);
	void set_debug_overlay_visible(bool p_visible);
	bool is_debug_overlay_visible() const;
	void flush_gpu_caches();
	int64_t get_free_mem1_bytes() const;
	int64_t get_free_mem2_bytes() const;
	bool is_sd_mounted() const;
	bool is_usb_mounted() const;
	bool save_data(const String &p_filename, const PackedByteArray &p_data);
	PackedByteArray load_data(const String &p_filename) const;
	bool has_save_data(const String &p_filename) const;
	bool delete_save_data(const String &p_filename);
	PackedStringArray list_saves() const;
	bool save_json(const String &p_filename, const Dictionary &p_dict);
	Dictionary load_json(const String &p_filename) const;
	Dictionary get_system_datetime() const;
	String get_system_language() const;
	int get_sensor_bar_position() const;
	int get_sound_mode() const;
	String get_nickname() const;
	bool is_dolphin_emulator() const;
	int64_t get_uptime_ms() const;
	void return_to_loader();
	void reboot_to_wii_menu();
	void power_off();

	WiiMote();
	~WiiMote();
};

VARIANT_ENUM_CAST(WiiMote::Button);
VARIANT_ENUM_CAST(WiiMote::GCButton);
VARIANT_ENUM_CAST(WiiMote::ExtensionType);
VARIANT_ENUM_CAST(WiiMote::ClassicButton);
VARIANT_ENUM_CAST(WiiMote::QualityPreset);

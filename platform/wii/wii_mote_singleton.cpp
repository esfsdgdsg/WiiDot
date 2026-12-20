/**************************************************************************/
/*  wii_mote_singleton.cpp                                                */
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

#include "api/wii_mote_singleton.h"

#ifdef WII_ENABLED

#include "display_server_wii.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/json.h"
#include "core/input/input.h"
#include "core/input/input_event.h"
#include "core/os/os.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <malloc.h>
#include <sys/stat.h>
#include <gccore.h>
#include <ogc/ios.h>
#include <wiiuse/wpad.h>

namespace {
struct ChannelState {
	bool connected = false;
	bool format_applied = false;
	int connect_frames = 0;
	uint32_t buttons_held = 0;
	uint32_t buttons_down = 0;
	uint32_t buttons_up = 0;
	uint64_t rumble_end_usec = 0;
	Vector2 smoothed_ir = Vector2(320.0f, 240.0f);
	bool ir_init = false;
	bool spk_enabled = false;
	Vector<uint8_t> spk_pcm;
	int spk_offset = 0;
};

ChannelState g_channels[WiiMote::MAX_CHANNELS];
uint32_t g_gc_connected_mask = 0;
uint64_t g_gc_rumble_end_usec[4] = { 0, 0, 0, 0 };
float g_stick_deadzone = 0.10f;

bool g_ir_cursor_visible = true;
Ref<Resource> g_ir_cursor_texture;
Vector2 g_ir_cursor_hotspot;
Color g_ir_cursor_color = Color(1.0f, 1.0f, 1.0f, 0.9f);
float g_ir_cursor_size = 10.0f;
float g_ir_cursor_smoothing = 0.35f;
bool g_debug_overlay_visible = false;
bool g_widescreen = true;

inline bool _valid_chan(int p_channel) {
	return p_channel >= 0 && p_channel < WiiMote::MAX_CHANNELS;
}

inline Vector2 _normalize_joystick(const joystick_t &p_js) {
	// libogc/wiiuse pre-calculates calibrated angle (0=up, 90=right) and magnitude (0..1)
	if (p_js.mag > 0.01f) {
		float rad = Math::deg_to_rad(p_js.ang);
		float x = Math::sin(rad) * p_js.mag;
		float y = Math::cos(rad) * p_js.mag;
		return Vector2(CLAMP(x, -1.0f, 1.0f), CLAMP(y, -1.0f, 1.0f));
	}
	if (p_js.pos.x != 0 || p_js.pos.y != 0) {
		float cx = (p_js.max.x > p_js.min.x && p_js.max.x > p_js.center.x) ? (float)p_js.center.x : 128.0f;
		float sx = (p_js.max.x > p_js.min.x && p_js.max.x > p_js.center.x) ? (float)(p_js.max.x - p_js.center.x) : 96.0f;
		float cy = (p_js.max.y > p_js.min.y && p_js.max.y > p_js.center.y) ? (float)p_js.center.y : 128.0f;
		float sy = (p_js.max.y > p_js.min.y && p_js.max.y > p_js.center.y) ? (float)(p_js.max.y - p_js.center.y) : 96.0f;
		float x = ((float)p_js.pos.x - cx) / sx;
		float y = ((float)p_js.pos.y - cy) / sy;
		if (Math::abs(x) > 0.08f || Math::abs(y) > 0.08f) {
			return Vector2(CLAMP(x, -1.0f, 1.0f), CLAMP(y, -1.0f, 1.0f));
		}
	}
	return Vector2();
}
} // namespace

void WiiMote::poll() {
	WPAD_ScanPads();
	g_gc_connected_mask = PAD_ScanPads();
	uint64_t now = OS::get_singleton() ? OS::get_singleton()->get_ticks_usec() : 0;
	for (int p = 0; p < 4; p++) {
		if (g_gc_rumble_end_usec[p] != 0 && now >= g_gc_rumble_end_usec[p]) {
			g_gc_rumble_end_usec[p] = 0;
			PAD_ControlMotor(p, PAD_MOTOR_STOP);
		}
	}

	for (int ch = 0; ch < MAX_CHANNELS; ch++) {
		u32 type = 0;
		s32 probe_res = WPAD_Probe(ch, &type);
		bool now_connected = (probe_res != WPAD_ERR_NO_CONTROLLER);
		if (now_connected && !g_channels[ch].connected) {
			g_channels[ch].connected = true;
			g_channels[ch].format_applied = false;
			g_channels[ch].connect_frames = 0;
			emit_signal("controller_connected", ch);
		} else if (!now_connected && g_channels[ch].connected) {
			g_channels[ch].connected = false;
			g_channels[ch].format_applied = false;
			g_channels[ch].connect_frames = 0;
			emit_signal("controller_disconnected", ch);
		}

		if (g_channels[ch].rumble_end_usec > 0 && now >= g_channels[ch].rumble_end_usec) {
			WPAD_Rumble(ch, 0);
			g_channels[ch].rumble_end_usec = 0;
		}

		if (g_channels[ch].spk_offset < g_channels[ch].spk_pcm.size()) {
			int rem = g_channels[ch].spk_pcm.size() - g_channels[ch].spk_offset;
			int chunk = MIN(20, rem);
			uint8_t pkt[20] = {};
			memcpy(pkt, g_channels[ch].spk_pcm.ptr() + g_channels[ch].spk_offset, chunk);
			WPAD_SendStreamData(ch, pkt, 20);
			g_channels[ch].spk_offset += chunk;
			if (g_channels[ch].spk_offset >= g_channels[ch].spk_pcm.size()) {
				g_channels[ch].spk_pcm.clear();
				g_channels[ch].spk_offset = 0;
			}
		}

		if (!now_connected) {
			g_channels[ch].buttons_held = 0;
			g_channels[ch].buttons_down = 0;
			g_channels[ch].buttons_up = 0;
			continue;
		}

		// wait for extension handshake (Nunchuk/Classic) to settle before enabling ACC+IR format
		if (!g_channels[ch].format_applied && probe_res == WPAD_ERR_NONE) {
			g_channels[ch].connect_frames++;
			WPADData *wd = WPAD_Data(ch);
			bool has_ext = (type != WPAD_EXP_NONE) || (wd && wd->exp.type != WPAD_EXP_NONE);
			if (has_ext || g_channels[ch].connect_frames >= 20) {
				WPAD_SetDataFormat(ch, WPAD_FMT_BTNS_ACC_IR);
				WPAD_SetVRes(ch, 640, 480);
				g_channels[ch].format_applied = true;
				SYS_Report("[GODOT-WII] Wiimote %d ready (ext=%u, dp=0x%x)\n", ch, (unsigned)(wd ? wd->exp.type : type), wd ? (unsigned)wd->data_present : 0u);
			}
		}

		g_channels[ch].buttons_held = WPAD_ButtonsHeld(ch);
		g_channels[ch].buttons_down = WPAD_ButtonsDown(ch);
		g_channels[ch].buttons_up = WPAD_ButtonsUp(ch);

		ir_t ir;
		WPAD_IR(ch, &ir);
		if (ir.valid) {
			float sx = is_widescreen() ? (854.0f / 640.0f) : 1.0f;
			Vector2 raw(ir.x * sx, ir.y);
			if (!g_channels[ch].ir_init || g_ir_cursor_smoothing <= 0.001f) {
				g_channels[ch].smoothed_ir = raw;
				g_channels[ch].ir_init = true;
			} else {
				float alpha = 1.0f - CLAMP(g_ir_cursor_smoothing, 0.0f, 0.95f);
				g_channels[ch].smoothed_ir = g_channels[ch].smoothed_ir.lerp(raw, alpha);
			}
		}

		if (g_channels[ch].buttons_down != 0) {
			emit_signal("button_pressed", ch, (int)g_channels[ch].buttons_down);
		}
		if (g_channels[ch].buttons_up != 0) {
			emit_signal("button_released", ch, (int)g_channels[ch].buttons_up);
		}

		// Forward channel 0 IR pointer and A/B buttons to Godot mouse Input events.
		if (ch == 0 && Input::get_singleton()) {
			Vector2 mpos = g_channels[0].smoothed_ir;
			if (ProjectSettings::get_singleton()) {
				int pw = (int)ProjectSettings::get_singleton()->get_setting("display/window/size/viewport_width", 0);
				int ph = (int)ProjectSettings::get_singleton()->get_setting("display/window/size/viewport_height", 0);
				if (pw > 0 && ph > pw) {
					float disp_w = is_widescreen() ? 854.0f : 640.0f;
					float disp_h = 480.0f;
					float disp_aspect = disp_w / disp_h;
					float port_aspect = (float)pw / (float)ph;
					float frac = CLAMP(port_aspect / disp_aspect, 0.1f, 1.0f);
					float vp_w = disp_w * frac;
					float vp_x = (disp_w - vp_w) * 0.5f;
					mpos.x = ((mpos.x - vp_x) / vp_w) * (float)pw;
					mpos.y = (mpos.y / disp_h) * (float)ph;
				}
			}
			if (ir.valid) {
				Ref<InputEventMouseMotion> mm;
				mm.instantiate();
				mm->set_position(mpos);
				mm->set_global_position(mpos);
				Input::get_singleton()->parse_input_event(mm);
			}
			uint32_t fire_mask = WPAD_BUTTON_A | WPAD_BUTTON_B;
			if ((g_channels[0].buttons_down & fire_mask) != 0) {
				Ref<InputEventMouseButton> mb;
				mb.instantiate();
				mb->set_button_index(MouseButton::LEFT);
				mb->set_pressed(true);
				mb->set_position(mpos);
				mb->set_global_position(mpos);
				Input::get_singleton()->parse_input_event(mb);
			}
			if ((g_channels[0].buttons_up & fire_mask) != 0 && (g_channels[0].buttons_held & fire_mask) == 0) {
				Ref<InputEventMouseButton> mb;
				mb.instantiate();
				mb->set_button_index(MouseButton::LEFT);
				mb->set_pressed(false);
				mb->set_position(mpos);
				mb->set_global_position(mpos);
				Input::get_singleton()->parse_input_event(mb);
			}
		}

		Vector3 acc = get_acceleration(ch);
		float mag = acc.length();
		if (mag >= 2.2f) {
			emit_signal("shake_detected", ch, mag);
		}
	}
}

bool WiiMote::is_controller_connected(int p_channel) const {
	return _valid_chan(p_channel) && g_channels[p_channel].connected;
}

int WiiMote::get_connected_count() const {
	int count = 0;
	for (int i = 0; i < MAX_CHANNELS; i++) {
		if (g_channels[i].connected) count++;
	}
	return count;
}

float WiiMote::get_battery_level(int p_channel) const {
	if (!_valid_chan(p_channel)) return 0.0f;
	WPADData *data = WPAD_Data(p_channel);
	return data ? CLAMP((float)data->battery_level / 255.0f, 0.0f, 1.0f) : 0.0f;
}

int WiiMote::get_extension_type(int p_channel) const {
	if (!_valid_chan(p_channel)) return EXT_NONE;
	WPADData *data = WPAD_Data(p_channel);
	if (data) {
		if (data->exp.type == WPAD_EXP_NUNCHUK) return EXT_NUNCHUK;
		if (data->exp.type == WPAD_EXP_CLASSIC) return EXT_CLASSIC;
	}
	expansion_t exp;
	WPAD_Expansion(p_channel, &exp);
	if (exp.type == WPAD_EXP_NUNCHUK) return EXT_NUNCHUK;
	if (exp.type == WPAD_EXP_CLASSIC) return EXT_CLASSIC;
	u32 type = WPAD_EXP_NONE;
	if (WPAD_Probe(p_channel, &type) != WPAD_ERR_NONE) return EXT_NONE;
	if (type == WPAD_EXP_NUNCHUK) return EXT_NUNCHUK;
	if (type == WPAD_EXP_CLASSIC) return EXT_CLASSIC;
	return EXT_NONE;
}

bool WiiMote::is_button_pressed(int p_channel, int p_button) const {
	return _valid_chan(p_channel) && (g_channels[p_channel].buttons_held & (uint32_t)p_button) != 0;
}

bool WiiMote::is_button_just_pressed(int p_channel, int p_button) const {
	return _valid_chan(p_channel) && (g_channels[p_channel].buttons_down & (uint32_t)p_button) != 0;
}

bool WiiMote::is_button_just_released(int p_channel, int p_button) const {
	return _valid_chan(p_channel) && (g_channels[p_channel].buttons_up & (uint32_t)p_button) != 0;
}

bool WiiMote::is_ir_valid(int p_channel) const {
	if (!_valid_chan(p_channel)) return false;
	ir_t ir;
	WPAD_IR(p_channel, &ir);
	return ir.valid != 0;
}

Vector2 WiiMote::get_ir_position(int p_channel) const {
	if (!_valid_chan(p_channel)) return Vector2();
	ir_t ir;
	WPAD_IR(p_channel, &ir);
	float sx = is_widescreen() ? (854.0f / 640.0f) : 1.0f;
	return Vector2(ir.x * sx, ir.y);
}

Vector2 WiiMote::get_smoothed_ir_position(int p_channel) const {
	return _valid_chan(p_channel) ? g_channels[p_channel].smoothed_ir : Vector2();
}

Vector2 WiiMote::get_ir_normalized(int p_channel) const {
	Vector2 pos = get_ir_position(p_channel);
	float w = is_widescreen() ? 854.0f : 640.0f;
	return Vector2(CLAMP(pos.x / w, 0.0f, 1.0f), CLAMP(pos.y / 480.0f, 0.0f, 1.0f));
}

float WiiMote::get_ir_angle(int p_channel) const {
	if (!_valid_chan(p_channel)) return 0.0f;
	ir_t ir;
	WPAD_IR(p_channel, &ir);
	return ir.angle;
}

float WiiMote::get_ir_distance(int p_channel) const {
	if (!_valid_chan(p_channel)) return 0.0f;
	ir_t ir;
	WPAD_IR(p_channel, &ir);
	return ir.z;
}

Array WiiMote::get_ir_dots(int p_channel) const {
	Array out;
	if (!_valid_chan(p_channel)) return out;
	ir_t ir;
	WPAD_IR(p_channel, &ir);
	for (int i = 0; i < 4; i++) {
		if (ir.dot[i].visible) {
			out.push_back(Vector2((float)ir.dot[i].rx, (float)ir.dot[i].ry));
		}
	}
	return out;
}

void WiiMote::set_ir_resolution(int p_channel, int p_width, int p_height) {
	if (_valid_chan(p_channel) && p_width > 0 && p_height > 0) {
		WPAD_SetVRes(p_channel, (u32)p_width, (u32)p_height);
	}
}

Vector3 WiiMote::get_acceleration(int p_channel) const {
	if (!_valid_chan(p_channel)) return Vector3();
	gforce_t gf;
	WPAD_GForce(p_channel, &gf);
	return Vector3(gf.x, gf.y, gf.z);
}

Vector3 WiiMote::get_raw_acceleration(int p_channel) const {
	if (!_valid_chan(p_channel)) return Vector3();
	vec3w_t accel;
	WPAD_Accel(p_channel, &accel);
	return Vector3((float)accel.x, (float)accel.y, (float)accel.z);
}

Vector3 WiiMote::get_orientation(int p_channel) const {
	if (!_valid_chan(p_channel)) return Vector3();
	orient_t orient;
	WPAD_Orientation(p_channel, &orient);
	return Vector3(orient.pitch, orient.roll, orient.yaw);
}

Vector2 WiiMote::get_tilt(int p_channel) const {
	if (!_valid_chan(p_channel)) return Vector2();
	gforce_t gf;
	WPAD_GForce(p_channel, &gf);
	return Vector2(CLAMP(gf.x, -1.0f, 1.0f), CLAMP(gf.y, -1.0f, 1.0f));
}

Vector3 WiiMote::get_gyroscope(int p_channel) const {
	if (!_valid_chan(p_channel)) return Vector3();
	WPADData *data = WPAD_Data(p_channel);
	if (data && data->exp.type == EXP_MOTION_PLUS) {
		return Vector3((float)data->exp.mp.rx, (float)data->exp.mp.ry, (float)data->exp.mp.rz);
	}
	return Vector3();
}

void WiiMote::set_motion_plus_enabled(int p_channel, bool p_enabled) {
	if (_valid_chan(p_channel)) {
		WPAD_SetMotionPlus(p_channel, p_enabled ? 1 : 0);
	}
}

bool WiiMote::is_motion_plus_connected(int p_channel) const {
	if (!_valid_chan(p_channel)) return false;
	WPADData *data = WPAD_Data(p_channel);
	return data && data->exp.type == EXP_MOTION_PLUS;
}

bool WiiMote::is_shaking(int p_channel, float p_threshold) const {
	return get_acceleration(p_channel).length() >= p_threshold;
}

Vector2 WiiMote::get_nunchuk_stick(int p_channel) const {
	if (!_valid_chan(p_channel)) return Vector2();
	WPADData *data = WPAD_Data(p_channel);
	if (data && data->exp.type == WPAD_EXP_NUNCHUK) {
		return _normalize_joystick(data->exp.nunchuk.js);
	}
	expansion_t exp;
	WPAD_Expansion(p_channel, &exp);
	return (exp.type == WPAD_EXP_NUNCHUK) ? _normalize_joystick(exp.nunchuk.js) : Vector2();
}

Vector3 WiiMote::get_nunchuk_acceleration(int p_channel) const {
	if (!_valid_chan(p_channel)) return Vector3();
	expansion_t exp;
	WPAD_Expansion(p_channel, &exp);
	return (exp.type == WPAD_EXP_NUNCHUK) ? Vector3(exp.nunchuk.gforce.x, exp.nunchuk.gforce.y, exp.nunchuk.gforce.z) : Vector3();
}

Vector3 WiiMote::get_nunchuk_orientation(int p_channel) const {
	if (!_valid_chan(p_channel)) return Vector3();
	expansion_t exp;
	WPAD_Expansion(p_channel, &exp);
	return (exp.type == WPAD_EXP_NUNCHUK) ? Vector3(exp.nunchuk.orient.pitch, exp.nunchuk.orient.roll, exp.nunchuk.orient.yaw) : Vector3();
}

bool WiiMote::is_nunchuk_shaking(int p_channel, float p_threshold) const {
	return get_nunchuk_acceleration(p_channel).length() >= p_threshold;
}

bool WiiMote::is_classic_connected(int p_channel) const {
	if (!_valid_chan(p_channel)) return false;
	u32 type = 0;
	if (WPAD_Probe(p_channel, &type) == WPAD_ERR_NONE && type == WPAD_EXP_CLASSIC) {
		return true;
	}
	WPADData *data = WPAD_Data(p_channel);
	return data && data->exp.type == WPAD_EXP_CLASSIC;
}

bool WiiMote::is_classic_button_pressed(int p_channel, int p_button) const {
	return _valid_chan(p_channel) && (((g_channels[p_channel].buttons_held >> 16) & (uint32_t)p_button) != 0);
}

bool WiiMote::is_classic_button_just_pressed(int p_channel, int p_button) const {
	return _valid_chan(p_channel) && (((g_channels[p_channel].buttons_down >> 16) & (uint32_t)p_button) != 0);
}

bool WiiMote::is_classic_button_just_released(int p_channel, int p_button) const {
	return _valid_chan(p_channel) && (((g_channels[p_channel].buttons_up >> 16) & (uint32_t)p_button) != 0);
}

Vector2 WiiMote::get_classic_left_stick(int p_channel) const {
	if (!_valid_chan(p_channel)) return Vector2();
	expansion_t exp;
	WPAD_Expansion(p_channel, &exp);
	return (exp.type == WPAD_EXP_CLASSIC) ? _normalize_joystick(exp.classic.ljs) : Vector2();
}

Vector2 WiiMote::get_classic_right_stick(int p_channel) const {
	if (!_valid_chan(p_channel)) return Vector2();
	expansion_t exp;
	WPAD_Expansion(p_channel, &exp);
	return (exp.type == WPAD_EXP_CLASSIC) ? _normalize_joystick(exp.classic.rjs) : Vector2();
}

Vector2 WiiMote::get_classic_triggers(int p_channel) const {
	if (!_valid_chan(p_channel)) return Vector2();
	expansion_t exp;
	WPAD_Expansion(p_channel, &exp);
	return (exp.type == WPAD_EXP_CLASSIC) ? Vector2(CLAMP(exp.classic.l_shoulder, 0.0f, 1.0f), CLAMP(exp.classic.r_shoulder, 0.0f, 1.0f)) : Vector2();
}

bool WiiMote::is_gc_connected(int p_port) const {
	return _valid_chan(p_port) && (g_gc_connected_mask & (1u << p_port)) != 0;
}

bool WiiMote::is_gc_button_pressed(int p_port, int p_button) const {
	return _valid_chan(p_port) && (PAD_ButtonsHeld(p_port) & (u16)p_button) != 0;
}

bool WiiMote::is_gc_button_just_pressed(int p_port, int p_button) const {
	return _valid_chan(p_port) && (PAD_ButtonsDown(p_port) & (u16)p_button) != 0;
}

Vector2 WiiMote::get_gc_stick(int p_port) const {
	if (!_valid_chan(p_port)) return Vector2();
	return Vector2(CLAMP((float)PAD_StickX(p_port) / 100.0f, -1.0f, 1.0f), CLAMP((float)PAD_StickY(p_port) / 100.0f, -1.0f, 1.0f));
}

Vector2 WiiMote::get_gc_c_stick(int p_port) const {
	if (!_valid_chan(p_port)) return Vector2();
	return Vector2(CLAMP((float)PAD_SubStickX(p_port) / 100.0f, -1.0f, 1.0f), CLAMP((float)PAD_SubStickY(p_port) / 100.0f, -1.0f, 1.0f));
}

Vector2 WiiMote::get_gc_triggers(int p_port) const {
	if (!_valid_chan(p_port)) return Vector2();
	return Vector2(CLAMP((float)PAD_TriggerL(p_port) / 255.0f, 0.0f, 1.0f), CLAMP((float)PAD_TriggerR(p_port) / 255.0f, 0.0f, 1.0f));
}

void WiiMote::set_gc_rumble(int p_port, bool p_enabled) {
	if (_valid_chan(p_port)) {
		PAD_ControlMotor(p_port, p_enabled ? PAD_MOTOR_RUMBLE : PAD_MOTOR_STOP);
	}
}

void WiiMote::set_rumble(int p_channel, bool p_enabled) {
	if (!_valid_chan(p_channel)) return;
	WPAD_Rumble(p_channel, p_enabled ? 1 : 0);
	g_channels[p_channel].rumble_end_usec = 0;
}

void WiiMote::rumble_pulse(int p_channel, int p_duration_ms) {
	if (!_valid_chan(p_channel) || p_duration_ms <= 0) return;
	WPAD_Rumble(p_channel, 1);
	uint64_t now = OS::get_singleton() ? OS::get_singleton()->get_ticks_usec() : 0;
	g_channels[p_channel].rumble_end_usec = now + (uint64_t)p_duration_ms * 1000ULL;
}

void WiiMote::set_leds(int p_channel, int p_mask) { (void)p_channel; (void)p_mask; }

void WiiMote::set_speaker_enabled(int p_channel, bool p_enabled) {
	if (!_valid_chan(p_channel)) return;
	g_channels[p_channel].spk_enabled = p_enabled;
	WPAD_ControlSpeaker(p_channel, p_enabled ? 1 : 0);
	if (!p_enabled) {
		g_channels[p_channel].spk_pcm.clear();
		g_channels[p_channel].spk_offset = 0;
	}
}

void WiiMote::play_speaker_beep(int p_channel, int p_frequency_hz, int p_duration_ms) {
	if (!_valid_chan(p_channel) || p_frequency_hz <= 0 || p_duration_ms <= 0) return;
	if (!g_channels[p_channel].spk_enabled) {
		set_speaker_enabled(p_channel, true);
	}
	const int sample_rate = 1200; // 20 bytes per 60Hz frame
	int total = CLAMP((sample_rate * p_duration_ms) / 1000, 20, 4800);
	if (g_channels[p_channel].spk_pcm.resize(total) != OK) {
		return;
	}
	uint8_t *w = g_channels[p_channel].spk_pcm.ptrw();
	for (int i = 0; i < total; i++) {
		float phase = (float)(i * p_frequency_hz) / (float)sample_rate;
		float s = Math::sin(phase * (float)(Math::PI * 2.0));
		w[i] = (uint8_t)((int8_t)(s * 96.0f));
	}
	g_channels[p_channel].spk_offset = 0;
}

void WiiMote::play_speaker_pcm(int p_channel, const PackedByteArray &p_pcm) {
	if (!_valid_chan(p_channel) || p_pcm.is_empty()) return;
	if (!g_channels[p_channel].spk_enabled) {
		set_speaker_enabled(p_channel, true);
	}
	g_channels[p_channel].spk_pcm.clear();
	if (g_channels[p_channel].spk_pcm.resize(p_pcm.size()) != OK) {
		return;
	}
	memcpy(g_channels[p_channel].spk_pcm.ptrw(), p_pcm.ptr(), p_pcm.size());
	g_channels[p_channel].spk_offset = 0;
}

void WiiMote::set_ir_cursor_visible(bool p_visible) { g_ir_cursor_visible = p_visible; }
bool WiiMote::is_ir_cursor_visible() const { return g_ir_cursor_visible; }
void WiiMote::set_ir_cursor_texture(const Ref<Resource> &p_texture, const Vector2 &p_hotspot) {
	g_ir_cursor_texture = p_texture;
	g_ir_cursor_hotspot = p_hotspot;
}
void WiiMote::clear_ir_cursor_texture() {
	g_ir_cursor_texture.unref();
	g_ir_cursor_hotspot = Vector2();
}
Ref<Resource> WiiMote::get_ir_cursor_texture() const { return g_ir_cursor_texture; }
Vector2 WiiMote::get_ir_cursor_hotspot() const { return g_ir_cursor_hotspot; }
void WiiMote::set_ir_cursor_color(const Color &p_color) { g_ir_cursor_color = p_color; }
Color WiiMote::get_ir_cursor_color() const { return g_ir_cursor_color; }
void WiiMote::set_ir_cursor_size(float p_size) { g_ir_cursor_size = CLAMP(p_size, 2.0f, 128.0f); }
float WiiMote::get_ir_cursor_size() const { return g_ir_cursor_size; }
void WiiMote::set_ir_cursor_smoothing(float p_smoothing) { g_ir_cursor_smoothing = CLAMP(p_smoothing, 0.0f, 0.95f); }
float WiiMote::get_ir_cursor_smoothing() const { return g_ir_cursor_smoothing; }

void WiiMote::set_wii_quality_preset(int p_preset) {
	DisplayServerWii *ds = Object::cast_to<DisplayServerWii>(DisplayServer::get_singleton());
	if (ds && ds->get_gx_renderer()) {
		ds->get_gx_renderer()->set_quality_preset((GXRendererWii::QualityPreset)CLAMP(p_preset, 0, 2));
	}
}

void WiiMote::set_wii_fog(bool p_enabled, float p_start, float p_end, const Color &p_color) {
	DisplayServerWii *ds = Object::cast_to<DisplayServerWii>(DisplayServer::get_singleton());
	if (ds && ds->get_gx_renderer()) {
		ds->get_gx_renderer()->set_fog(p_enabled, p_start, p_end, p_color);
	}
}

void WiiMote::set_widescreen(bool p_enabled) { g_widescreen = p_enabled; }
bool WiiMote::is_widescreen() const { return CONF_GetAspectRatio() == CONF_ASPECT_16_9 || g_widescreen; }
bool WiiMote::is_progressive_480p() const { return VIDEO_HaveComponentCable() != 0; }
String WiiMote::get_tv_region() const {
	u32 m = VIDEO_GetCurrentTvMode();
	if (m == VI_PAL) return "PAL";
	if (m == VI_MPAL) return "MPAL";
	return "NTSC";
}

void WiiMote::set_clear_color(const Color &p_color) {
	DisplayServerWii *ds = Object::cast_to<DisplayServerWii>(DisplayServer::get_singleton());
	if (ds && ds->get_gx_renderer()) ds->get_gx_renderer()->set_clear_color(p_color);
}

void WiiMote::set_ambient_light(const Color &p_color) {
	DisplayServerWii *ds = Object::cast_to<DisplayServerWii>(DisplayServer::get_singleton());
	if (ds && ds->get_gx_renderer()) ds->get_gx_renderer()->set_ambient_color(p_color);
}

void WiiMote::set_debug_overlay_visible(bool p_visible) { g_debug_overlay_visible = p_visible; }
bool WiiMote::is_debug_overlay_visible() const { return g_debug_overlay_visible; }

int64_t WiiMote::get_free_mem1_bytes() const {
	return (int64_t)((uintptr_t)SYS_GetArena1Hi() - (uintptr_t)SYS_GetArena1Lo());
}

int64_t WiiMote::get_free_mem2_bytes() const {
	int64_t arena = (int64_t)((uintptr_t)SYS_GetArena2Hi() - (uintptr_t)SYS_GetArena2Lo());
#ifdef WII_ENABLED
	struct mallinfo mi = mallinfo();
	if (mi.fordblks > 0) {
		arena += (int64_t)mi.fordblks;
	}
#endif
	return arena;
}

bool WiiMote::is_sd_mounted() const {
	static int cached = -1;
	if (cached < 0) {
		FILE *f = fopen("sd:/", "r");
		if (f) {
			fclose(f);
			cached = 1;
		} else {
			cached = 0;
		}
	}
	return cached == 1;
}

void WiiMote::return_to_loader() {
	WPAD_Shutdown();
	exit(0);
}
void WiiMote::reboot_to_wii_menu() { SYS_ResetSystem(SYS_RETURNTOMENU, 0, 0); }
void WiiMote::power_off() { SYS_ResetSystem(SYS_POWEROFF, 0, 0); }

Vector2 WiiMote::get_dpad_vector(int p_channel, bool p_sideways) const {
	if (!_valid_chan(p_channel)) return Vector2();
	uint32_t h = g_channels[p_channel].buttons_held;
	float x = 0.0f, y = 0.0f;
	if (p_sideways) {
		if (h & BUTTON_UP) x -= 1.0f;
		if (h & BUTTON_DOWN) x += 1.0f;
		if (h & BUTTON_RIGHT) y -= 1.0f;
		if (h & BUTTON_LEFT) y += 1.0f;
	} else {
		if (h & BUTTON_LEFT) x -= 1.0f;
		if (h & BUTTON_RIGHT) x += 1.0f;
		if (h & BUTTON_UP) y -= 1.0f;
		if (h & BUTTON_DOWN) y += 1.0f;
	}
	Vector2 v(x, y);
	return v.length_squared() > 1.0f ? v.normalized() : v;
}

bool WiiMote::is_nunchuk_connected(int p_channel) const {
	return get_extension_type(p_channel) == EXT_NUNCHUK;
}

void WiiMote::set_stick_deadzone(float p_deadzone) { g_stick_deadzone = CLAMP(p_deadzone, 0.0f, 0.5f); }
float WiiMote::get_stick_deadzone() const { return g_stick_deadzone; }

bool WiiMote::is_gc_button_just_released(int p_port, int p_button) const {
	if (p_port < 0 || p_port >= 4) return false;
	return (PAD_ButtonsUp(p_port) & (u16)p_button) != 0;
}

void WiiMote::gc_rumble_pulse(int p_port, int p_duration_ms) {
	if (p_port < 0 || p_port >= 4 || p_duration_ms <= 0) return;
	PAD_ControlMotor(p_port, PAD_MOTOR_RUMBLE);
	uint64_t now = OS::get_singleton() ? OS::get_singleton()->get_ticks_usec() : 0;
	g_gc_rumble_end_usec[p_port] = now + (uint64_t)p_duration_ms * 1000ULL;
}

void WiiMote::stop_all_rumble() {
	for (int i = 0; i < MAX_CHANNELS; i++) {
		g_channels[i].rumble_end_usec = 0;
		WPAD_Rumble(i, 0);
	}
	for (int p = 0; p < 4; p++) {
		g_gc_rumble_end_usec[p] = 0;
		PAD_ControlMotor(p, PAD_MOTOR_STOP);
	}
}

void WiiMote::set_disc_slot_led(bool p_enabled) {
	// hollywood gpio bit 5 controls the blue disc slot light
	volatile u32 *gpio = (volatile u32 *)0xCD8000C0;
	if (p_enabled) *gpio |= 0x20u;
	else *gpio &= ~0x20u;
}

void WiiMote::set_2d_overscan_padding(int p_pad_x, int p_pad_y) {
	DisplayServerWii *ds = Object::cast_to<DisplayServerWii>(DisplayServer::get_singleton());
	if (ds && ds->get_gx_renderer()) ds->get_gx_renderer()->set_2d_overscan_padding(p_pad_x, p_pad_y);
}

Vector2i WiiMote::get_2d_overscan_padding() const {
	DisplayServerWii *ds = Object::cast_to<DisplayServerWii>(DisplayServer::get_singleton());
	if (ds && ds->get_gx_renderer()) return ds->get_gx_renderer()->get_2d_overscan_padding();
	return Vector2i(16, 14);
}

void WiiMote::flush_gpu_caches() {
	DisplayServerWii *ds = Object::cast_to<DisplayServerWii>(DisplayServer::get_singleton());
	if (ds && ds->get_gx_renderer()) {
		GXRendererWii::sync_gpu();
		ds->get_gx_renderer()->clear_textures();
	}
}

bool WiiMote::is_usb_mounted() const {
	static int cached = -1;
	if (cached < 0) {
		FILE *f = fopen("usb:/", "r");
		if (f) { fclose(f); cached = 1; } else { cached = 0; }
	}
	return cached == 1;
}

static String _wii_save_path(const String &p_filename) {
	String clean = p_filename.get_file();
	return String("sd:/wiidot_saves/") + clean;
}

bool WiiMote::save_data(const String &p_filename, const PackedByteArray &p_data) {
	if (p_filename.is_empty()) return false;
	mkdir("sd:/wiidot_saves", 0777);
	CharString path = _wii_save_path(p_filename).utf8();
	FILE *f = fopen(path.get_data(), "wb");
	if (!f) return false;
	size_t wrote = p_data.is_empty() ? 0 : fwrite(p_data.ptr(), 1, p_data.size(), f);
	fclose(f);
	return wrote == (size_t)p_data.size();
}

PackedByteArray WiiMote::load_data(const String &p_filename) const {
	PackedByteArray out;
	if (p_filename.is_empty()) return out;
	CharString path = _wii_save_path(p_filename).utf8();
	FILE *f = fopen(path.get_data(), "rb");
	if (!f) return out;
	fseek(f, 0, SEEK_END);
	long sz = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (sz > 0 && out.resize((int)sz) == OK) {
		fread(out.ptrw(), 1, (size_t)sz, f);
	}
	fclose(f);
	return out;
}

bool WiiMote::has_save_data(const String &p_filename) const {
	if (p_filename.is_empty()) return false;
	CharString path = _wii_save_path(p_filename).utf8();
	struct stat st;
	return stat(path.get_data(), &st) == 0;
}

bool WiiMote::delete_save_data(const String &p_filename) {
	if (p_filename.is_empty()) return false;
	CharString path = _wii_save_path(p_filename).utf8();
	return remove(path.get_data()) == 0;
}

String WiiMote::get_system_language() const {
	switch (CONF_GetLanguage()) {
		case CONF_LANG_JAPANESE: return "ja";
		case CONF_LANG_GERMAN: return "de";
		case CONF_LANG_FRENCH: return "fr";
		case CONF_LANG_SPANISH: return "es";
		case CONF_LANG_ITALIAN: return "it";
		case CONF_LANG_DUTCH: return "nl";
		case CONF_LANG_SIMP_CHINESE: return "zh_s";
		case CONF_LANG_TRAD_CHINESE: return "zh_t";
		case CONF_LANG_KOREAN: return "ko";
		default: return "en";
	}
}

int WiiMote::get_sensor_bar_position() const { return CONF_GetSensorBarPosition(); }
int WiiMote::get_sound_mode() const { return CONF_GetSoundMode(); }

String WiiMote::get_nickname() const {
	u8 nick[22] = {};
	if (CONF_GetNickName(nick) > 0) {
		return String::utf8((const char *)nick);
	}
	return "Wii";
}

bool WiiMote::is_dolphin_emulator() const {
	static int cached = -1;
	if (cached < 0) {
		s32 fd = IOS_Open("/dev/dolphin", 0);
		if (fd >= 0) { IOS_Close(fd); cached = 1; } else { cached = 0; }
	}
	return cached == 1;
}

int64_t WiiMote::get_uptime_ms() const {
	return OS::get_singleton() ? (int64_t)OS::get_singleton()->get_ticks_msec() : 0;
}

bool WiiMote::is_any_button_just_pressed(int p_channel) const {
	if (!_valid_chan(p_channel)) return false;
	return g_channels[p_channel].buttons_down != 0;
}

bool WiiMote::is_home_pressed() const {
	for (int i = 0; i < MAX_CHANNELS; i++) {
		if (g_channels[i].buttons_down & BUTTON_HOME) return true;
	}
	return false;
}

void WiiMote::set_wiimote_timeout(int p_seconds) {
	WPAD_SetIdleTimeout((u32)CLAMP(p_seconds, 10, 3600));
}

void WiiMote::disconnect_wiimote(int p_channel) {
	if (_valid_chan(p_channel)) WPAD_Disconnect(p_channel);
}

int WiiMote::get_gc_connected_count() const {
	int c = 0;
	for (int p = 0; p < 4; p++) {
		if (g_gc_connected_mask & (1u << p)) c++;
	}
	return c;
}

void WiiMote::set_vfilter_enabled(bool p_enabled) {
	DisplayServerWii *ds = Object::cast_to<DisplayServerWii>(DisplayServer::get_singleton());
	if (ds && ds->get_gx_renderer()) ds->get_gx_renderer()->set_vfilter_enabled(p_enabled);
}

void WiiMote::set_dither_enabled(bool p_enabled) {
	DisplayServerWii *ds = Object::cast_to<DisplayServerWii>(DisplayServer::get_singleton());
	if (ds && ds->get_gx_renderer()) ds->get_gx_renderer()->set_dither_enabled(p_enabled);
}

float WiiMote::get_fps() const {
	return Engine::get_singleton() ? (float)Engine::get_singleton()->get_frames_per_second() : 0.0f;
}

String WiiMote::get_wiidot_version() const { return "0.4.2"; }

void WiiMote::debug_log(const String &p_msg) {
	CharString cs = p_msg.utf8();
	SYS_Report("[GAME] %s\n", cs.get_data());
}

PackedStringArray WiiMote::list_saves() const {
	PackedStringArray out;
	DIR *dir = opendir("sd:/wiidot_saves");
	if (!dir) return out;
	while (struct dirent *ent = readdir(dir)) {
		if (ent->d_name[0] == '.') continue;
		out.push_back(String::utf8(ent->d_name));
	}
	closedir(dir);
	return out;
}

bool WiiMote::save_json(const String &p_filename, const Dictionary &p_dict) {
	String text = JSON::stringify(p_dict);
	PackedByteArray bytes = text.to_utf8_buffer();
	return save_data(p_filename, bytes);
}

Dictionary WiiMote::load_json(const String &p_filename) const {
	PackedByteArray bytes = load_data(p_filename);
	if (bytes.is_empty()) return Dictionary();
	String text = String::utf8((const char *)bytes.ptr(), bytes.size());
	Variant v = JSON::parse_string(text);
	return (v.get_type() == Variant::DICTIONARY) ? Dictionary(v) : Dictionary();
}

Dictionary WiiMote::get_system_datetime() const {
	Dictionary d;
	time_t now = time(nullptr);
	struct tm *t = localtime(&now);
	if (t) {
		d["year"] = t->tm_year + 1900;
		d["month"] = t->tm_mon + 1;
		d["day"] = t->tm_mday;
		d["hour"] = t->tm_hour;
		d["minute"] = t->tm_min;
		d["second"] = t->tm_sec;
		d["weekday"] = t->tm_wday;
	}
	return d;
}

#endif

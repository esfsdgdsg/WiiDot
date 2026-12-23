/**************************************************************************/
/*  os_wii.cpp                                                            */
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

#include "os_wii.h"

#include "api/wii_mote_singleton.h"
#include "display_server_wii.h"

#include "core/io/logger.h"
#include "drivers/unix/dir_access_unix.h"
#include "drivers/unix/file_access_unix.h"
#include "main/main.h"
#include "core/config/engine.h"
#include "servers/audio/audio_driver.h"

#include <cstring>
#include <ctime>

#ifdef WII_ENABLED
#include <fat.h>
#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <ogc/machine/processor.h>
#include <sys/iosupport.h>
#include <unistd.h>
#include <wiiuse/wpad.h>

extern "C" {
uint64_t __atomic_load_8(const volatile void *ptr, int) {
	u32 level;
	_CPU_ISR_Disable(level);
	uint64_t v = *(const volatile uint64_t *)ptr;
	_CPU_ISR_Restore(level);
	return v;
}
void __atomic_store_8(volatile void *ptr, uint64_t val, int) {
	u32 level;
	_CPU_ISR_Disable(level);
	*(volatile uint64_t *)ptr = val;
	_CPU_ISR_Restore(level);
}
bool __atomic_compare_exchange_8(volatile void *ptr, void *expected, uint64_t desired, bool, int, int) {
	u32 level;
	_CPU_ISR_Disable(level);
	volatile uint64_t *p = (volatile uint64_t *)ptr;
	uint64_t *exp = (uint64_t *)expected;
	bool ok = false;
	if (*p == *exp) {
		*p = desired;
		ok = true;
	} else {
		*exp = *p;
	}
	_CPU_ISR_Restore(level);
	return ok;
}
uint64_t __atomic_fetch_add_8(volatile void *ptr, uint64_t val, int) {
	u32 level;
	_CPU_ISR_Disable(level);
	volatile uint64_t *p = (volatile uint64_t *)ptr;
	uint64_t old = *p;
	*p = old + val;
	_CPU_ISR_Restore(level);
	return old;
}
}
#endif

static OS_Wii *g_os_wii_instance = nullptr;
static const uint8_t *g_embedded_pck_ptr = nullptr;
static uint64_t g_embedded_pck_len = 0;

void wii_set_embedded_pck(const uint8_t *p_ptr, uint64_t p_len) {
	g_embedded_pck_ptr = p_ptr;
	g_embedded_pck_len = p_len;
}

class FileAccessWii : public FileAccessUnix {
	GDSOFTCLASS(FileAccessWii, FileAccessUnix);
	bool mem_mode = false;
	mutable uint64_t mem_pos = 0;
	String mem_path;

	static bool _is_mem_pck(const String &p_path) {
		return g_embedded_pck_ptr != nullptr && g_embedded_pck_len > 0 &&
				(p_path == "wii_mem2.pck" || p_path.ends_with("/wii_mem2.pck") || p_path.ends_with("\\wii_mem2.pck"));
	}

public:
	virtual Error open_internal(const String &p_path, int p_mode_flags) override {
		if (_is_mem_pck(p_path)) {
			if (FileAccessUnix::is_open()) {
				FileAccessUnix::close();
			}
			if (p_mode_flags != READ) {
				return ERR_FILE_CANT_WRITE;
			}
			mem_mode = true;
			mem_pos = 0;
			mem_path = p_path;
			return OK;
		}
		mem_mode = false;
#ifdef WII_ENABLED
		{
			String fixed = fix_path(p_path);
			CharString cs = fixed.utf8();
			int dev = FindDevice(cs.get_data());
			if (dev < 0 || !devoptab_list[dev] || !devoptab_list[dev]->open_r) {
				return ERR_FILE_NOT_FOUND;
			}
		}
#endif
		return FileAccessUnix::open_internal(p_path, p_mode_flags);
	}
	virtual bool is_open() const override { return mem_mode ? true : FileAccessUnix::is_open(); }
	virtual String get_path() const override { return mem_mode ? mem_path : FileAccessUnix::get_path(); }
	virtual String get_path_absolute() const override { return mem_mode ? mem_path : FileAccessUnix::get_path_absolute(); }
	virtual void seek(uint64_t p_position) override {
		if (mem_mode) {
			mem_pos = p_position > g_embedded_pck_len ? g_embedded_pck_len : p_position;
		} else {
			FileAccessUnix::seek(p_position);
		}
	}
	virtual void seek_end(int64_t p_position = 0) override {
		if (mem_mode) {
			int64_t np = (int64_t)g_embedded_pck_len + p_position;
			mem_pos = np < 0 ? 0 : ((uint64_t)np > g_embedded_pck_len ? g_embedded_pck_len : (uint64_t)np);
		} else {
			FileAccessUnix::seek_end(p_position);
		}
	}
	virtual uint64_t get_position() const override { return mem_mode ? mem_pos : FileAccessUnix::get_position(); }
	virtual uint64_t get_length() const override { return mem_mode ? g_embedded_pck_len : FileAccessUnix::get_length(); }
	virtual bool eof_reached() const override { return mem_mode ? (mem_pos >= g_embedded_pck_len) : FileAccessUnix::eof_reached(); }
	virtual uint64_t get_buffer(uint8_t *p_dst, uint64_t p_length) const override {
		if (mem_mode) {
			if (!p_dst || mem_pos >= g_embedded_pck_len) return 0;
			uint64_t avail = g_embedded_pck_len - mem_pos;
			uint64_t to_read = p_length < avail ? p_length : avail;
			memcpy(p_dst, g_embedded_pck_ptr + mem_pos, (size_t)to_read);
			mem_pos += to_read;
			return to_read;
		}
		return FileAccessUnix::get_buffer(p_dst, p_length);
	}
	virtual Error get_error() const override { return mem_mode ? OK : FileAccessUnix::get_error(); }
	virtual bool file_exists(const String &p_path) override {
		if (_is_mem_pck(p_path)) return true;
		return FileAccessUnix::file_exists(p_path);
	}
};

#ifdef WII_ENABLED
static void _wii_reset_callback(u32 p_irq, void *p_ctx) {
	if (g_os_wii_instance) {
		g_os_wii_instance->request_quit();
	}
}

static void _wii_power_callback() {
	if (g_os_wii_instance) {
		g_os_wii_instance->request_quit();
	}
}
#endif

class WiiLogger : public Logger {
public:
	virtual void logv(const char *p_format, va_list p_list, bool p_err) override {
#ifdef WII_ENABLED
		char buf[1024];
		vsnprintf(buf, sizeof(buf), p_format, p_list);
		SYS_Report("%s", buf);
#endif
	}
	virtual void log_error(const char *p_function, const char *p_file, int p_line, const char *p_code, const char *p_rationale, bool p_editor_notify = false, ErrorType p_type = ERR_ERROR, const Vector<Ref<ScriptBacktrace>> &p_script_backtraces = {}) override {
#ifdef WII_ENABLED
		SYS_Report("[GODOT-WII %s] %s (%s:%d) %s\n", error_type_string(p_type), p_rationale && *p_rationale ? p_rationale : p_code, p_file ? p_file : "", p_line, p_function ? p_function : "");
#endif
	}
};

void OS_Wii::alert(const String &p_alert, const String &p_title) {
#ifdef WII_ENABLED
	SYS_Report("[GODOT-WII ALERT] %s: %s\n", p_title.utf8().get_data(), p_alert.utf8().get_data());
#endif
}

OS_Wii::OS_Wii() {
	Vector<Logger *> loggers;
	loggers.push_back(memnew(WiiLogger));
	_set_logger(memnew(CompositeLogger(loggers)));
	set_stdout_enabled(true);
	set_stderr_enabled(true);

	FileAccess::make_default<FileAccessWii>(FileAccess::ACCESS_RESOURCES);
	FileAccess::make_default<FileAccessWii>(FileAccess::ACCESS_USERDATA);
	FileAccess::make_default<FileAccessWii>(FileAccess::ACCESS_FILESYSTEM);
	DirAccess::make_default<DirAccessUnix>(DirAccess::ACCESS_RESOURCES);
	DirAccess::make_default<DirAccessUnix>(DirAccess::ACCESS_USERDATA);
	DirAccess::make_default<DirAccessUnix>(DirAccess::ACCESS_FILESYSTEM);
	DisplayServerWii::register_wii_driver();
	AudioDriverManager::add_driver(&audio_driver);
}

void OS_Wii::initialize() {
	g_os_wii_instance = this;
#ifdef WII_ENABLED
	ticks_start = ticks_to_microsecs(gettime());
	if (!g_embedded_pck_ptr) {
		fatInitDefault();
	}
	SYS_SetResetCallback(_wii_reset_callback);
	SYS_SetPowerCallback(_wii_power_callback);
#endif
}

void OS_Wii::initialize_joypads() {
#ifdef WII_ENABLED
	SYS_Report("[GODOT-WII] initialize_joypads() start\n");
	WPAD_Init();
	// don't call WPAD_SetDataFormat before connect; libogc 3.2.1 breaks Nunchuk handshake if IR format is forced early
	PAD_Init();
	SYS_Report("[GODOT-WII] initialize_joypads() OK\n");
#endif
}

void OS_Wii::set_main_loop(MainLoop *p_main_loop) {
	main_loop = p_main_loop;
}

void OS_Wii::delete_main_loop() {
	if (main_loop) {
		memdelete(main_loop);
		main_loop = nullptr;
	}
}

void OS_Wii::finalize() {
	delete_main_loop();
#ifdef WII_ENABLED
	WPAD_Shutdown();
#endif
	g_os_wii_instance = nullptr;
}

String OS_Wii::get_user_data_dir(const String &p_user_dir) const {
	return data_path.path_join(p_user_dir);
}

OS::DateTime OS_Wii::get_datetime(bool p_utc) const {
	time_t t = time(nullptr);
	struct tm *lt = p_utc ? gmtime(&t) : localtime(&t);
	DateTime dt;
	if (lt) {
		dt.year = 1900 + lt->tm_year;
		dt.month = (Month)(lt->tm_mon + 1);
		dt.day = lt->tm_mday;
		dt.weekday = (Weekday)lt->tm_wday;
		dt.hour = lt->tm_hour;
		dt.minute = lt->tm_min;
		dt.second = lt->tm_sec;
		dt.dst = lt->tm_isdst > 0;
	}
	return dt;
}

OS::TimeZoneInfo OS_Wii::get_time_zone_info() const {
	TimeZoneInfo info;
	info.bias = 0;
	info.name = "UTC";
	return info;
}

uint64_t OS_Wii::get_ticks_usec() const {
#ifdef WII_ENABLED
	return ticks_to_microsecs(gettime()) - ticks_start;
#else
	return 0;
#endif
}

void OS_Wii::delay_usec(uint32_t p_usec) const {
#ifdef WII_ENABLED
	usleep(p_usec);
#endif
}

bool OS_Wii::_check_internal_feature_support(const String &p_feature) {
	if (p_feature == "wii" || p_feature == "gx" || p_feature == "wiimote" || p_feature == "ppc32") {
		return true;
	}
	if (p_feature == "3d" || p_feature == "2d") {
		return true;
	}
	return false;
}

void OS_Wii::run() {
	if (!main_loop) {
		return;
	}
	main_loop->initialize();
	if (Engine::get_singleton()) {
		Engine::get_singleton()->set_physics_ticks_per_second(30);
		Engine::get_singleton()->set_max_physics_steps_per_frame(1);
	}

	while (!quit_requested) {
		if (WiiMote::get_singleton()) {
			WiiMote::get_singleton()->poll();
			if (WiiMote::get_singleton()->is_button_just_pressed(0, WiiMote::BUTTON_HOME)) {
				break;
			}
		}
		audio_driver.poll_audio();
		if (Main::iteration()) {
			break;
		}
		if (DisplayServer::get_singleton()) {
			// DUP-REMOVED: DisplayServer::get_singleton()->swap_buffers();
		}
	}

	main_loop->finalize();
}

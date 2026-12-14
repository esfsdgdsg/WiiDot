/**************************************************************************/
/*  os_wii.h                                                              */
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

#include "audio_driver_wii.h"

#include "core/os/main_loop.h"
#include "core/os/os.h"

class OS_Wii : public OS {
	MainLoop *main_loop = nullptr;
	AudioDriverWii audio_driver;
	uint64_t ticks_start = 0;
	bool quit_requested = false;
	String data_path = "sd:/apps/godot_wii/";

public:
	virtual void initialize() override;
	virtual void initialize_joypads() override;
	virtual void set_main_loop(MainLoop *p_main_loop) override;
	virtual MainLoop *get_main_loop() const override { return main_loop; }
	virtual void delete_main_loop() override;
	virtual void finalize() override;
	virtual void finalize_core() override {}

	virtual Vector<String> get_video_adapter_driver_info() const override { return Vector<String>(); }
	virtual String get_stdin_string(int64_t p_buffer_size = 1024) override { return String(); }
	virtual PackedByteArray get_stdin_buffer(int64_t p_buffer_size = 1024) override { return PackedByteArray(); }
	virtual StdHandleType get_stdin_type() const override { return STD_HANDLE_INVALID; }
	virtual StdHandleType get_stdout_type() const override { return STD_HANDLE_INVALID; }
	virtual StdHandleType get_stderr_type() const override { return STD_HANDLE_INVALID; }
	virtual Error get_entropy(uint8_t *r_buffer, int p_bytes) override {
		for (int i = 0; i < p_bytes; i++) r_buffer[i] = (uint8_t)(i * 37 + 13);
		return OK;
	}
	virtual Error execute(const String &p_path, const List<String> &p_arguments, String *r_pipe = nullptr, int *r_exitcode = nullptr, bool read_stderr = false, Mutex *p_pipe_mutex = nullptr, bool p_open_console = false) override { return ERR_UNAVAILABLE; }
	virtual Error create_process(const String &p_path, const List<String> &p_arguments, ProcessID *r_child_id = nullptr, bool p_open_console = false) override { return ERR_UNAVAILABLE; }
	virtual Error kill(const ProcessID &p_pid) override { return ERR_UNAVAILABLE; }
	virtual int get_process_id() const override { return 1; }
	virtual bool is_process_running(const ProcessID &p_pid) const override { return false; }
	virtual int get_process_exit_code(const ProcessID &p_pid) const override { return -1; }
	virtual bool has_environment(const String &p_var) const override { return false; }
	virtual String get_environment(const String &p_var) const override { return String(); }
	virtual void set_environment(const String &p_var, const String &p_value) const override {}
	virtual void unset_environment(const String &p_var) const override {}

	virtual String get_name() const override { return "Nintendo Wii"; }
	virtual String get_distribution_name() const override { return "Wii Homebrew (libogc)"; }
	virtual String get_version() const override { return "RVL-001"; }
	virtual String get_user_data_dir(const String &p_user_dir) const override;

	virtual DateTime get_datetime(bool p_utc = false) const override;
	virtual TimeZoneInfo get_time_zone_info() const override;
	virtual uint64_t get_ticks_usec() const override;
	virtual void delay_usec(uint32_t p_usec) const override;

	virtual bool _check_internal_feature_support(const String &p_feature) override;

	void request_quit() { quit_requested = true; }
	bool is_quit_requested() const { return quit_requested; }
	void run();

	virtual void alert(const String &p_alert, const String &p_title = "ALERT!") override;

	OS_Wii();
	~OS_Wii() = default;
};

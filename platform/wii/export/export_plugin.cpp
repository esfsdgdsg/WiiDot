/**************************************************************************/
/*  export_plugin.cpp                                                     */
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

#include "export_plugin.h"

#include "../wii_scene_format.h"
#include "logo_png.gen.h"

#include "core/config/project_settings.h"
#include "core/io/compression.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/script_language.h"
#include "core/os/os.h"
#include "editor/themes/editor_scale.h"
#include "scene/2d/node_2d.h"
#include "scene/2d/sprite_2d.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/light_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/gui/color_rect.h"
#include "scene/gui/control.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/material.h"
#include "scene/resources/packed_scene.h"

namespace {

static void wr_u32_le(Vector<uint8_t> &out, uint32_t v) {
	out.push_back((uint8_t)(v & 0xFF));
	out.push_back((uint8_t)((v >> 8) & 0xFF));
	out.push_back((uint8_t)((v >> 16) & 0xFF));
	out.push_back((uint8_t)((v >> 24) & 0xFF));
}

static void wr_f32_le(Vector<uint8_t> &out, float f) {
	uint32_t u = 0;
	memcpy(&u, &f, 4);
	wr_u32_le(out, u);
}

static uint32_t detect_script_flags(Node *p_node) {
	uint32_t flags = WII_FLAG_NONE;
	Ref<Script> scr = p_node->get_script();
	if (scr.is_valid()) {
		String code = scr->get_source_code();
		if (code.contains("rotate_y") || code.contains("rotation.y")) {
			flags |= WII_FLAG_SPIN;
		}
		if (code.contains("is_button_pressed") || code.contains("get_nunchuk_stick") || code.contains("Input.")) {
			flags |= WII_FLAG_WIIMOTE_MOVE;
		}
		if (code.contains("get_ir_position") || code.contains("get_ir_normalized")) {
			flags |= WII_FLAG_IR_CURSOR;
		}
	}
	return flags;
}

static void collect_scene_nodes(Node *p_node, WiiSceneHeader &r_hdr, Vector<WiiNode3D> &r_3d, Vector<WiiNode2D> &r_2d, bool &r_has_cam, bool &r_has_light) {
	if (!p_node) return;

	if (Camera3D *cam = Object::cast_to<Camera3D>(p_node)) {
		if (!r_has_cam) {
			Transform3D t = cam->get_transform();
			Vector3 fwd = -t.basis.get_column(2);
			r_hdr.cam_x = t.origin.x; r_hdr.cam_y = t.origin.y; r_hdr.cam_z = t.origin.z;
			r_hdr.cam_target_x = t.origin.x + fwd.x * 5.0f;
			r_hdr.cam_target_y = t.origin.y + fwd.y * 5.0f;
			r_hdr.cam_target_z = t.origin.z + fwd.z * 5.0f;
			r_hdr.cam_fov = cam->get_fov();
			r_hdr.cam_near = cam->get_near();
			r_hdr.cam_far = cam->get_far();
			r_has_cam = true;
		}
	} else if (DirectionalLight3D *dl = Object::cast_to<DirectionalLight3D>(p_node)) {
		if (!r_has_light) {
			Vector3 dir = -dl->get_transform().basis.get_column(2);
			r_hdr.light_x = -dir.x * 15.0f;
			r_hdr.light_y = -dir.y * 15.0f;
			r_hdr.light_z = -dir.z * 15.0f;
			Color c = dl->get_color();
			r_hdr.light_r = c.r; r_hdr.light_g = c.g; r_hdr.light_b = c.b;
			r_has_light = true;
		}
	} else if (MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(p_node)) {
		if (r_3d.size() < WSCN_MAX_3D_NODES) {
			WiiNode3D n{};
			Ref<Mesh> mesh = mi->get_mesh();
			Vector3 mesh_scale(1, 1, 1);
			if (Object::cast_to<PlaneMesh>(mesh.ptr())) {
				n.mesh_type = WII_MESH_PLANE;
				Size2 sz = Object::cast_to<PlaneMesh>(mesh.ptr())->get_size();
				mesh_scale = Vector3(sz.x, 1.0f, sz.y);
			} else if (Object::cast_to<SphereMesh>(mesh.ptr())) {
				n.mesh_type = WII_MESH_SPHERE;
				float r = Object::cast_to<SphereMesh>(mesh.ptr())->get_radius() * 2.0f;
				mesh_scale = Vector3(r, r, r);
			} else if (Object::cast_to<BoxMesh>(mesh.ptr())) {
				n.mesh_type = WII_MESH_BOX;
				mesh_scale = Object::cast_to<BoxMesh>(mesh.ptr())->get_size();
			} else {
				n.mesh_type = WII_MESH_BOX;
			}
			Transform3D t = mi->get_transform();
			Vector3 sc = t.basis.get_scale() * mesh_scale;
			Vector3 rot = t.basis.get_euler() * (180.0f / (float)Math::PI);
			n.pos_x = t.origin.x; n.pos_y = t.origin.y; n.pos_z = t.origin.z;
			n.rot_x = rot.x; n.rot_y = rot.y; n.rot_z = rot.z;
			n.scale_x = sc.x; n.scale_y = sc.y; n.scale_z = sc.z;

			Color col(0.82f, 0.84f, 0.88f, 1.0f);
			Ref<Material> mat = mi->get_active_material(0);
			if (StandardMaterial3D *sm = Object::cast_to<StandardMaterial3D>(mat.ptr())) {
				col = sm->get_albedo();
			}
			n.r = (uint8_t)(CLAMP(col.r, 0.0f, 1.0f) * 255.0f);
			n.g = (uint8_t)(CLAMP(col.g, 0.0f, 1.0f) * 255.0f);
			n.b = (uint8_t)(CLAMP(col.b, 0.0f, 1.0f) * 255.0f);
			n.a = (uint8_t)(CLAMP(col.a, 0.0f, 1.0f) * 255.0f);
			n.flags = detect_script_flags(mi);
			r_3d.push_back(n);
		}
	} else if (ColorRect *cr = Object::cast_to<ColorRect>(p_node)) {
		if (r_2d.size() < WSCN_MAX_2D_NODES) {
			WiiNode2D n{};
			Rect2 rect = cr->get_rect();
			Color col = cr->get_color();
			n.x = rect.position.x; n.y = rect.position.y;
			n.w = rect.size.x; n.h = rect.size.y;
			n.r = (uint8_t)(CLAMP(col.r, 0.0f, 1.0f) * 255.0f);
			n.g = (uint8_t)(CLAMP(col.g, 0.0f, 1.0f) * 255.0f);
			n.b = (uint8_t)(CLAMP(col.b, 0.0f, 1.0f) * 255.0f);
			n.a = (uint8_t)(CLAMP(col.a, 0.0f, 1.0f) * 255.0f);
			n.flags = detect_script_flags(cr);
			r_2d.push_back(n);
		}
	} else if (Sprite2D *sp = Object::cast_to<Sprite2D>(p_node)) {
		if (r_2d.size() < WSCN_MAX_2D_NODES) {
			WiiNode2D n{};
			Vector2 pos = sp->get_position();
			Vector2 sz = sp->get_texture().is_valid() ? sp->get_texture()->get_size() * sp->get_scale() : Vector2(48, 48);
			Color col = sp->get_modulate();
			n.x = pos.x - sz.x * 0.5f; n.y = pos.y - sz.y * 0.5f;
			n.w = sz.x; n.h = sz.y;
			n.r = (uint8_t)(CLAMP(col.r, 0.0f, 1.0f) * 255.0f);
			n.g = (uint8_t)(CLAMP(col.g, 0.0f, 1.0f) * 255.0f);
			n.b = (uint8_t)(CLAMP(col.b, 0.0f, 1.0f) * 255.0f);
			n.a = (uint8_t)(CLAMP(col.a, 0.0f, 1.0f) * 255.0f);
			n.flags = detect_script_flags(sp);
			r_2d.push_back(n);
		}
	}

	for (int i = 0; i < p_node->get_child_count(); i++) {
		collect_scene_nodes(p_node->get_child(i), r_hdr, r_3d, r_2d, r_has_cam, r_has_light);
	}
}

static Vector<uint8_t> build_wscene_from_project(const Ref<EditorExportPreset> &p_preset) {
	WiiSceneHeader hdr{};
	hdr.magic = WSCN_MAGIC;
	hdr.version = WSCN_VERSION;
	hdr.bg_r = 0.09f; hdr.bg_g = 0.12f; hdr.bg_b = 0.19f;
	hdr.fog_enabled = bool(p_preset->get("graphics/enable_fog")) ? 1 : 0;
	hdr.fog_start = 14.0f; hdr.fog_end = 52.0f;
	hdr.fog_r = 0.09f; hdr.fog_g = 0.12f; hdr.fog_b = 0.19f;
	hdr.cam_x = 0.0f; hdr.cam_y = 2.2f; hdr.cam_z = 7.5f;
	hdr.cam_fov = 50.0f; hdr.cam_near = 0.1f; hdr.cam_far = 120.0f;
	hdr.light_x = 6.0f; hdr.light_y = 10.0f; hdr.light_z = 8.0f;
	hdr.light_r = 1.0f; hdr.light_g = 0.98f; hdr.light_b = 0.94f;
	hdr.amb_r = 0.28f; hdr.amb_g = 0.32f; hdr.amb_b = 0.42f;

	Vector<WiiNode3D> nodes_3d;
	Vector<WiiNode2D> nodes_2d;
	bool has_cam = false, has_light = false;

	String main_scene_path = GLOBAL_GET("application/run/main_scene");
	if (!main_scene_path.is_empty() && ResourceLoader::exists(main_scene_path)) {
		Ref<PackedScene> ps = ResourceLoader::load(main_scene_path);
		if (ps.is_valid()) {
			Node *root = ps->instantiate();
			if (root) {
				collect_scene_nodes(root, hdr, nodes_3d, nodes_2d, has_cam, has_light);
				memdelete(root);
			}
		}
	}

	hdr.num_3d = (uint32_t)nodes_3d.size();
	hdr.num_2d = (uint32_t)nodes_2d.size();

	Vector<uint8_t> out;
	wr_u32_le(out, hdr.magic); wr_u32_le(out, hdr.version);
	wr_u32_le(out, hdr.num_3d); wr_u32_le(out, hdr.num_2d);
	wr_f32_le(out, hdr.bg_r); wr_f32_le(out, hdr.bg_g); wr_f32_le(out, hdr.bg_b);
	wr_u32_le(out, hdr.fog_enabled);
	wr_f32_le(out, hdr.fog_start); wr_f32_le(out, hdr.fog_end);
	wr_f32_le(out, hdr.fog_r); wr_f32_le(out, hdr.fog_g); wr_f32_le(out, hdr.fog_b);
	wr_f32_le(out, hdr.cam_x); wr_f32_le(out, hdr.cam_y); wr_f32_le(out, hdr.cam_z);
	wr_f32_le(out, hdr.cam_target_x); wr_f32_le(out, hdr.cam_target_y); wr_f32_le(out, hdr.cam_target_z);
	wr_f32_le(out, hdr.cam_fov); wr_f32_le(out, hdr.cam_near); wr_f32_le(out, hdr.cam_far);
	wr_f32_le(out, hdr.light_x); wr_f32_le(out, hdr.light_y); wr_f32_le(out, hdr.light_z);
	wr_f32_le(out, hdr.light_r); wr_f32_le(out, hdr.light_g); wr_f32_le(out, hdr.light_b);
	wr_f32_le(out, hdr.amb_r); wr_f32_le(out, hdr.amb_g); wr_f32_le(out, hdr.amb_b);

	for (int i = 0; i < nodes_3d.size(); i++) {
		const WiiNode3D &n = nodes_3d[i];
		wr_u32_le(out, n.mesh_type); wr_u32_le(out, n.flags);
		wr_f32_le(out, n.pos_x); wr_f32_le(out, n.pos_y); wr_f32_le(out, n.pos_z);
		wr_f32_le(out, n.rot_x); wr_f32_le(out, n.rot_y); wr_f32_le(out, n.rot_z);
		wr_f32_le(out, n.scale_x); wr_f32_le(out, n.scale_y); wr_f32_le(out, n.scale_z);
		out.push_back(n.r); out.push_back(n.g); out.push_back(n.b); out.push_back(n.a);
	}
	for (int i = 0; i < nodes_2d.size(); i++) {
		const WiiNode2D &n = nodes_2d[i];
		wr_u32_le(out, n.flags);
		wr_f32_le(out, n.x); wr_f32_le(out, n.y); wr_f32_le(out, n.w); wr_f32_le(out, n.h);
		out.push_back(n.r); out.push_back(n.g); out.push_back(n.b); out.push_back(n.a);
	}
	return out;
}

static bool compile_embedded_dol(const Vector<uint8_t> &p_wscene, bool p_debug, const String &p_dol_path) {
	String dkp = OS::get_singleton()->get_environment("DEVKITPRO");
	if (dkp.is_empty()) {
		return false;
	}
	const String exe_dir = OS::get_singleton()->get_executable_path().get_base_dir();
	const String gxx = dkp.path_join("devkitPPC/bin/powerpc-eabi-g++.exe");
	const String elf2dol = dkp.path_join("tools/bin/elf2dol.exe");
	const String runtime_cpp = exe_dir.get_base_dir().path_join("platform/wii/runtime/godot_wii_runtime.cpp");
	if (!FileAccess::exists(gxx) || !FileAccess::exists(elf2dol) || !FileAccess::exists(runtime_cpp)) {
		return false;
	}

	String base_dir = p_dol_path.get_base_dir();
	String scene_cpp = base_dir.path_join("_wii_embedded_scene.cpp");
	String elf_path = p_dol_path.get_basename() + ".elf";

	// Generate C++ byte array for the exported Godot scene
	String src = "#include <stdint.h>\nextern const uint8_t g_embedded_wscene[] = {\n";
	for (int i = 0; i < p_wscene.size(); i++) {
		src += itos(p_wscene[i]) + ",";
		if ((i & 31) == 31) src += "\n";
	}
	src += "\n};\nextern const uint32_t g_embedded_wscene_size = " + itos(p_wscene.size()) + "u;\n";

	Ref<FileAccess> sf = FileAccess::open(scene_cpp, FileAccess::WRITE);
	if (sf.is_null()) return false;
	sf->store_string(src);
	sf.unref();

	List<String> args;
	args.push_back(p_debug ? "-O1" : "-O2");
	args.push_back("-mrvl");
	args.push_back("-mcpu=750");
	args.push_back("-meabi");
	args.push_back("-mhard-float");
	args.push_back("-DGEKKO");
	args.push_back("-DHW_RVL");
	args.push_back("-DWII_EMBEDDED_SCENE");
	args.push_back("-ID:/devkitPro/libogc/include");
	args.push_back("-LD:/devkitPro/libogc/lib/wii");
	args.push_back(runtime_cpp);
	args.push_back(scene_cpp);
	args.push_back("-lwiiuse");
	args.push_back("-lbte");
	args.push_back("-lfat");
	args.push_back("-lasnd");
	args.push_back("-logc");
	args.push_back("-lm");
	args.push_back("-o");
	args.push_back(elf_path);

	int exit_code = -1;
	if (OS::get_singleton()->execute(gxx, args, nullptr, &exit_code) != OK || exit_code != 0) {
		return false;
	}

	List<String> dol_args;
	dol_args.push_back(elf_path);
	dol_args.push_back(p_dol_path);
	if (OS::get_singleton()->execute(elf2dol, dol_args, nullptr, &exit_code) != OK || exit_code != 0) {
		return false;
	}

	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	if (da.is_valid()) {
		da->remove(scene_cpp);
		da->remove(elf_path);
	}
	return FileAccess::exists(p_dol_path);
}

} // namespace

void EditorExportPlatformWii::initialize() {
	Ref<Image> img = memnew(Image);
	Vector<uint8_t> buf;
	buf.resize(_wii_logo_png_size);
	memcpy(buf.ptrw(), _wii_logo_png, _wii_logo_png_size);
	const Error err = img->load_png_from_buffer(buf);
	if (err == OK) {
		const int sz = MAX(16, (int)Math::round(32.0f * EDSCALE));
		img->resize(sz, sz, Image::INTERPOLATE_LANCZOS);
		img->convert(Image::FORMAT_RGBA8);
		// recolor Wii icon to dark grayscale so it fits the editor theme
		for (int y = 0; y < img->get_height(); y++) {
			for (int x = 0; x < img->get_width(); x++) {
				Color c = img->get_pixel(x, y);
				if (c.a > 0.01f) {
					float lum = c.get_luminance();
					// Smoothly map circle (mid-gray ~0.6-0.8) -> deep Godot-Wii blue, white text (~0.95+) -> crisp white
					float t = CLAMP((lum - 0.78f) / 0.18f, 0.0f, 1.0f);
					Color badge_bg(0.22f, 0.22f, 0.23f, c.a);
					Color text_fg(0.92f, 0.92f, 0.92f, c.a);
					img->set_pixel(x, y, badge_bg.lerp(text_fg, t));
				}
			}
		}
		logo = ImageTexture::create_from_image(img);
	}
}

Ref<Texture2D> EditorExportPlatformWii::get_logo() const {
	return logo;
}

void EditorExportPlatformWii::get_platform_features(List<String> *r_features) const {
	r_features->push_back("wii");
	r_features->push_back("gx");
	r_features->push_back("wiimote");
	r_features->push_back("ppc32");
	r_features->push_back("s3tc");
	r_features->push_back("bptc");
}

void EditorExportPlatformWii::get_preset_features(const Ref<EditorExportPreset> &p_preset, List<String> *r_features) const {
	r_features->push_back("wii");
	r_features->push_back("ppc32");
	if (p_preset->get("graphics/enable_3d")) {
		r_features->push_back("wii_3d");
	}
	if (p_preset->get("graphics/enable_2d")) {
		r_features->push_back("wii_2d");
	}
}

void EditorExportPlatformWii::get_export_options(List<ExportOption> *r_options) const {
	r_options->push_back(ExportOption(PropertyInfo(Variant::STRING, "custom_template/debug", PROPERTY_HINT_GLOBAL_FILE, "*.dol"), ""));
	r_options->push_back(ExportOption(PropertyInfo(Variant::STRING, "custom_template/release", PROPERTY_HINT_GLOBAL_FILE, "*.dol"), ""));

	r_options->push_back(ExportOption(PropertyInfo(Variant::STRING, "application/title"), "Godot Wii Game"));
	r_options->push_back(ExportOption(PropertyInfo(Variant::STRING, "application/coder"), "Godot Developer"));
	r_options->push_back(ExportOption(PropertyInfo(Variant::STRING, "application/version"), "1.0.0"));
	r_options->push_back(ExportOption(PropertyInfo(Variant::STRING, "application/short_description"), "Made with Godot for Nintendo Wii"));
	r_options->push_back(ExportOption(PropertyInfo(Variant::STRING, "application/long_description", PROPERTY_HINT_MULTILINE_TEXT), "A 2D/3D Godot Engine game exported for Nintendo Wii."));

	r_options->push_back(ExportOption(PropertyInfo(Variant::INT, "display/video_mode", PROPERTY_HINT_ENUM, "Auto,NTSC 480i,NTSC 480p,PAL 576i,PAL 480p"), 0));
	r_options->push_back(ExportOption(PropertyInfo(Variant::BOOL, "display/widescreen_16_9"), true));
	r_options->push_back(ExportOption(PropertyInfo(Variant::BOOL, "display/show_boot_splash"), true));

	r_options->push_back(ExportOption(PropertyInfo(Variant::INT, "graphics/quality_preset", PROPERTY_HINT_ENUM, "Performance (64px / 16-bit),Balanced (128px / 16-bit),Retro (256px / 24-bit)"), 1));
	r_options->push_back(ExportOption(PropertyInfo(Variant::BOOL, "graphics/enable_3d"), true));
	r_options->push_back(ExportOption(PropertyInfo(Variant::BOOL, "graphics/enable_2d"), true));
	r_options->push_back(ExportOption(PropertyInfo(Variant::BOOL, "graphics/enable_fog"), true));
	r_options->push_back(ExportOption(PropertyInfo(Variant::INT, "graphics/max_texture_size", PROPERTY_HINT_ENUM, "64,128,256"), 1));
	r_options->push_back(ExportOption(PropertyInfo(Variant::BOOL, "graphics/nearest_filtering"), false));

	r_options->push_back(ExportOption(PropertyInfo(Variant::INT, "input/max_wiimotes", PROPERTY_HINT_RANGE, "1,4,1"), 4));
	r_options->push_back(ExportOption(PropertyInfo(Variant::BOOL, "input/enable_ir_pointer"), true));
	r_options->push_back(ExportOption(PropertyInfo(Variant::BOOL, "input/enable_nunchuk"), true));
	r_options->push_back(ExportOption(PropertyInfo(Variant::BOOL, "input/enable_motionplus"), false));

	r_options->push_back(ExportOption(PropertyInfo(Variant::BOOL, "packaging/embed_pck_in_dol"), true));
	r_options->push_back(ExportOption(PropertyInfo(Variant::BOOL, "packaging/generate_meta_xml"), true));
}

List<String> EditorExportPlatformWii::get_binary_extensions(const Ref<EditorExportPreset> &p_preset) const {
	List<String> list;
	list.push_back("dol");
	return list;
}

static String _find_bundled_wii_template(bool p_debug) {
	const String filename = p_debug ? "wii_debug.dol" : "wii_release.dol";
	const String exe_dir = OS::get_singleton()->get_executable_path().get_base_dir();
	const String candidates[] = {
		exe_dir.path_join(filename),
		exe_dir.path_join("wii_templates").path_join(filename),
		exe_dir.get_base_dir().path_join("platform/wii/bin").path_join(filename),
	};
	for (const String &c : candidates) {
		if (FileAccess::exists(c)) {
			return c;
		}
	}
	return String();
}

bool EditorExportPlatformWii::has_valid_export_configuration(const Ref<EditorExportPreset> &p_preset, String &r_error, bool &r_missing_templates, bool p_debug) const {
	String custom = p_debug ? String(p_preset->get("custom_template/debug")) : String(p_preset->get("custom_template/release"));
	if (!custom.is_empty()) {
		if (!FileAccess::exists(custom)) {
			r_error += TTR("Custom Wii .dol template not found at the specified path.") + "\n";
			return false;
		}
		return true;
	}
	if (!_find_bundled_wii_template(p_debug).is_empty()) {
		return true;
	}
	String template_file = p_debug ? "wii_debug.dol" : "wii_release.dol";
	if (!exists_export_template(template_file, &r_error)) {
		r_missing_templates = true;
		return false;
	}
	return true;
}

bool EditorExportPlatformWii::has_valid_project_configuration(const Ref<EditorExportPreset> &p_preset, String &r_error) const {
	if (!bool(p_preset->get("graphics/enable_3d")) && !bool(p_preset->get("graphics/enable_2d"))) {
		r_error += TTR("At least one of 3D or 2D rendering must be enabled for Nintendo Wii.") + "\n";
		return false;
	}
	return true;
}

String EditorExportPlatformWii::_generate_meta_xml(const Ref<EditorExportPreset> &p_preset) const {
	String title = String(p_preset->get("application/title")).xml_escape();
	String coder = String(p_preset->get("application/coder")).xml_escape();
	String version = String(p_preset->get("application/version")).xml_escape();
	String short_desc = String(p_preset->get("application/short_description")).xml_escape();
	String long_desc = String(p_preset->get("application/long_description")).xml_escape();

	return vformat(
			"<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
			"<app version=\"1\">\n"
			"  <name>%s</name>\n"
			"  <coder>%s</coder>\n"
			"  <version>%s</version>\n"
			"  <short_description>%s</short_description>\n"
			"  <long_description>%s</long_description>\n"
			"  <ahb_access/>\n"
			"</app>\n",
			title, coder, version, short_desc, long_desc);
}

String EditorExportPlatformWii::_generate_wii_config_ini(const Ref<EditorExportPreset> &p_preset) const {
	return vformat(
			"[wii]\n"
			"video_mode=%d\n"
			"widescreen_16_9=%s\n"
			"quality_preset=%d\n"
			"enable_3d=%s\n"
			"enable_2d=%s\n"
			"enable_fog=%s\n"
			"max_texture_size=%d\n"
			"nearest_filtering=%s\n"
			"max_wiimotes=%d\n"
			"enable_ir_pointer=%s\n"
			"enable_nunchuk=%s\n"
			"enable_motionplus=%s\n",
			int(p_preset->get("display/video_mode")),
			bool(p_preset->get("display/widescreen_16_9")) ? "true" : "false",
			int(p_preset->get("graphics/quality_preset")),
			bool(p_preset->get("graphics/enable_3d")) ? "true" : "false",
			bool(p_preset->get("graphics/enable_2d")) ? "true" : "false",
			bool(p_preset->get("graphics/enable_fog")) ? "true" : "false",
			int(p_preset->get("graphics/max_texture_size")),
			bool(p_preset->get("graphics/nearest_filtering")) ? "true" : "false",
			int(p_preset->get("input/max_wiimotes")),
			bool(p_preset->get("input/enable_ir_pointer")) ? "true" : "false",
			bool(p_preset->get("input/enable_nunchuk")) ? "true" : "false",
			bool(p_preset->get("input/enable_motionplus")) ? "true" : "false");
}

static Error _inject_pck_into_dol_mem2(const String &p_dol_path, const String &p_pck_path) {
	Vector<uint8_t> dol = FileAccess::get_file_as_bytes(p_dol_path);
	Vector<uint8_t> pck = FileAccess::get_file_as_bytes(p_pck_path);
	if (dol.size() < 256 || pck.is_empty()) {
		return ERR_CANT_OPEN;
	}
	// Align DOL end to 32 bytes
	while (dol.size() & 31) {
		dol.push_back(0);
	}
	uint32_t sec_off = (uint32_t)dol.size();
	uint32_t sec_addr = 0x92000000u; // Wii MEM2 upper region (20MB available for embedded game.pck)
	uint32_t pck_len = (uint32_t)pck.size();

	// Use zero-copy WPCK in MEM2 so the Wii doesn't need a second RAM buffer to decompress game.pck
	bool use_zip = false;
	int cmp_sz = 0;
	Vector<uint8_t> cmp;

	if (use_zip) {
		uint32_t c_len = (uint32_t)cmp_sz;
		dol.push_back('W'); dol.push_back('P'); dol.push_back('K'); dol.push_back('Z');
		dol.push_back((uint8_t)((pck_len >> 24) & 0xFF));
		dol.push_back((uint8_t)((pck_len >> 16) & 0xFF));
		dol.push_back((uint8_t)((pck_len >> 8) & 0xFF));
		dol.push_back((uint8_t)(pck_len & 0xFF));
		dol.push_back((uint8_t)((c_len >> 24) & 0xFF));
		dol.push_back((uint8_t)((c_len >> 16) & 0xFF));
		dol.push_back((uint8_t)((c_len >> 8) & 0xFF));
		dol.push_back((uint8_t)(c_len & 0xFF));
		int old_sz = dol.size();
		dol.resize(old_sz + cmp_sz);
		memcpy(dol.ptrw() + old_sz, cmp.ptr(), cmp_sz);
	} else {
		// Write "WPCK" magic + big-endian PCK length + PCK bytes
		dol.push_back('W'); dol.push_back('P'); dol.push_back('C'); dol.push_back('K');
		dol.push_back((uint8_t)((pck_len >> 24) & 0xFF));
		dol.push_back((uint8_t)((pck_len >> 16) & 0xFF));
		dol.push_back((uint8_t)((pck_len >> 8) & 0xFF));
		dol.push_back((uint8_t)(pck_len & 0xFF));
		int old_sz = dol.size();
		dol.resize(old_sz + pck.size());
		memcpy(dol.ptrw() + old_sz, pck.ptr(), pck.size());

		// Append "WCFG" + big-endian length + wii_config.ini so standalone .dol exports honor all Wii settings
		String cfg_path = p_pck_path.get_base_dir().path_join("wii_config.ini");
		if (FileAccess::exists(cfg_path)) {
			Vector<uint8_t> cfg_bytes = FileAccess::get_file_as_bytes(cfg_path);
			if (!cfg_bytes.is_empty() && cfg_bytes.size() < 16384) {
				uint32_t clen = (uint32_t)cfg_bytes.size();
				dol.push_back('W'); dol.push_back('C'); dol.push_back('F'); dol.push_back('G');
				dol.push_back((uint8_t)((clen >> 24) & 0xFF));
				dol.push_back((uint8_t)((clen >> 16) & 0xFF));
				dol.push_back((uint8_t)((clen >> 8) & 0xFF));
				dol.push_back((uint8_t)(clen & 0xFF));
				int c_old = dol.size();
				dol.resize(c_old + cfg_bytes.size());
				memcpy(dol.ptrw() + c_old, cfg_bytes.ptr(), cfg_bytes.size());
			}
		}
	}
	while (dol.size() & 31) {
		dol.push_back(0);
	}
	uint32_t sec_size = (uint32_t)dol.size() - sec_off;

	// Patch DOL header slot 8 (data1): offset at 8*4, load_addr at 72+8*4, size at 144+8*4 (big-endian)
	auto write_be32 = [&](int off, uint32_t v) {
		dol.write[off + 0] = (uint8_t)((v >> 24) & 0xFF);
		dol.write[off + 1] = (uint8_t)((v >> 16) & 0xFF);
		dol.write[off + 2] = (uint8_t)((v >> 8) & 0xFF);
		dol.write[off + 3] = (uint8_t)(v & 0xFF);
	};
	write_be32(8 * 4, sec_off);
	write_be32(72 + 8 * 4, sec_addr);
	write_be32(144 + 8 * 4, sec_size);

	Ref<FileAccess> f = FileAccess::open(p_dol_path, FileAccess::WRITE);
	if (f.is_null()) {
		return ERR_CANT_CREATE;
	}
	f->store_buffer(dol.ptr(), dol.size());
	return OK;
}

Error EditorExportPlatformWii::export_project(const Ref<EditorExportPreset> &p_preset, bool p_debug, const String &p_path, BitField<EditorExportPlatform::DebugFlags> p_flags, bool p_notify) {
	ExportNotifier notifier(*this, p_preset, p_debug, p_path, p_flags);
	String base_dir = p_path.get_base_dir();

	// 1. Copy the real compiled Godot 4.9 Wii .dol template (with full GDScript VM + Wii GX + WiiMote)
	String template_path = p_debug ? String(p_preset->get("custom_template/debug")) : String(p_preset->get("custom_template/release"));
	if (template_path.is_empty()) {
		template_path = _find_bundled_wii_template(p_debug);
	}
	if (template_path.is_empty()) {
		template_path = find_export_template(p_debug ? "wii_debug.dol" : "wii_release.dol");
	}
	if (template_path.is_empty() || !FileAccess::exists(template_path)) {
		add_message(EXPORT_MESSAGE_ERROR, TTR("Prepare Templates"), TTR("Wii export template (.dol) not found."));
		return ERR_FILE_NOT_FOUND;
	}
	Ref<DirAccess> da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	if (da.is_null()) return ERR_CANT_CREATE;
	Error err = da->copy(template_path, p_path);
	if (err != OK) {
		add_message(EXPORT_MESSAGE_ERROR, TTR("Export"), TTR("Failed to copy Wii .dol binary."));
		return err;
	}

	// 2. Write wii_config.ini and pack the Godot project into game.pck
	Ref<FileAccess> cfg_f = FileAccess::open(base_dir.path_join("wii_config.ini"), FileAccess::WRITE);
	if (cfg_f.is_valid()) {
		cfg_f->store_string(_generate_wii_config_ini(p_preset));
		cfg_f.unref();
	}
	String pck_path = base_dir.path_join("game.pck");
	err = save_pack(p_preset, p_debug, pck_path);
	if (err != OK) {
		add_message(EXPORT_MESSAGE_ERROR, TTR("Export"), TTR("Failed to save game.pck for Wii."));
		return err;
	}

	// 3. Check Wii memory limits & either embed game.pck in MEM2 or offload to SD card
	const uint64_t WII_MEM1_LIMIT = 24ULL * 1024ULL * 1024ULL;
	const uint64_t WII_MEM2_WARN_LIMIT = 24ULL * 1024ULL * 1024ULL;
	const bool embed_pck = bool(p_preset->get("packaging/embed_pck_in_dol"));

	uint64_t dol_size = 0;
	if (Ref<FileAccess> df = FileAccess::open(p_path, FileAccess::READ); df.is_valid()) {
		dol_size = df->get_length();
	}
	uint64_t pck_size = 0;
	if (Ref<FileAccess> pf = FileAccess::open(pck_path, FileAccess::READ); pf.is_valid()) {
		pck_size = pf->get_length();
	}

	if (dol_size > WII_MEM1_LIMIT) {
		add_message(EXPORT_MESSAGE_WARNING, TTR("Wii Memory Warning"),
				vformat(TTR("The Wii .dol template is %.2f MB, exceeding the Wii's 24 MB MEM1 limit. Use a smaller template or disable unused modules."), (double)dol_size / (1024.0 * 1024.0)));
	}

	if (embed_pck) {
		if (pck_size > WII_MEM2_WARN_LIMIT) {
			add_message(EXPORT_MESSAGE_WARNING, TTR("Wii Memory Warning"),
					vformat(TTR("game.pck is %.2f MB (over 24 MB). Consider compressing textures/audio or disabling 'packaging/embed_pck_in_dol' to offload game.pck to the SD card."), (double)pck_size / (1024.0 * 1024.0)));
		}
		err = _inject_pck_into_dol_mem2(p_path, pck_path);
		if (err != OK) {
			add_message(EXPORT_MESSAGE_WARNING, TTR("Export"), TTR("Could not embed game.pck into .dol; copy game.pck beside boot.dol on SD card."));
		}
	} else {
		add_message(EXPORT_MESSAGE_INFO, TTR("SD Card Offload"),
				TTR("packaging/embed_pck_in_dol is disabled. Copy game.pck alongside your .dol file on the Wii SD card."));
	}

	// 4. Write Homebrew Channel meta.xml, 128x48 icon.png, and ready-to-copy apps/<name>/ folder
	if (bool(p_preset->get("packaging/generate_meta_xml"))) {
		String meta_xml = _generate_meta_xml(p_preset);
		Ref<FileAccess> meta_f = FileAccess::open(base_dir.path_join("meta.xml"), FileAccess::WRITE);
		if (meta_f.is_valid()) {
			meta_f->store_string(meta_xml);
		}

		// Build 128x48 Homebrew Channel icon.png from project icon (or clean WiiDot banner fallback)
		Ref<Image> hbc_icon = Image::create_empty(128, 48, false, Image::FORMAT_RGBA8);
		hbc_icon->fill(Color(0.08f, 0.14f, 0.24f, 1.0f));
		String proj_icon_path = GLOBAL_GET("application/config/icon");
		if (!proj_icon_path.is_empty() && FileAccess::exists(proj_icon_path)) {
			Ref<Image> src_img;
			src_img.instantiate();
			if (src_img->load(proj_icon_path) == OK && !src_img->is_empty()) {
				src_img->convert(Image::FORMAT_RGBA8);
				int th = 40;
				int tw = MAX(1, (src_img->get_width() * th) / MAX(1, src_img->get_height()));
				if (tw > 120) {
					tw = 120;
					th = MAX(1, (src_img->get_height() * tw) / MAX(1, src_img->get_width()));
				}
				src_img->resize(tw, th, Image::INTERPOLATE_LANCZOS);
				hbc_icon->blend_rect(src_img, Rect2i(0, 0, tw, th), Point2i((128 - tw) / 2, (48 - th) / 2));
			}
		} else {
			for (int y = 4; y < 44; y++) {
				for (int x = 4; x < 124; x++) {
					if (y == 4 || y == 43 || x == 4 || x == 123) {
						hbc_icon->set_pixel(x, y, Color(0.28f, 0.65f, 0.98f, 1.0f));
					}
				}
			}
		}
		String icon_path = base_dir.path_join("icon.png");
		hbc_icon->save_png(icon_path);

		// Assemble full Homebrew Channel SD folder: <export_dir>/apps/<app_name>/
		Variant v_name = p_preset->get("application/app_name");
		String raw_name = (v_name.get_type() == Variant::STRING) ? String(v_name).strip_edges() : String();
		if (raw_name.is_empty()) {
			raw_name = String(GLOBAL_GET("application/config/name")).strip_edges();
		}
		if (raw_name.is_empty()) {
			raw_name = "godot_wii";
		}
		String safe_name;
		for (int i = 0; i < raw_name.length(); i++) {
			char32_t c = raw_name[i];
			if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-') {
				safe_name += c;
			} else if (c == ' ') {
				safe_name += '_';
			}
		}
		if (safe_name.is_empty()) {
			safe_name = "godot_wii";
		}
		String hbc_dir = base_dir.path_join("apps").path_join(safe_name);
		Ref<DirAccess> hbc_da = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
		if (hbc_da.is_valid() && hbc_da->make_dir_recursive(hbc_dir) == OK) {
			hbc_da->copy(p_path, hbc_dir.path_join("boot.dol"));
			hbc_da->copy(base_dir.path_join("meta.xml"), hbc_dir.path_join("meta.xml"));
			hbc_da->copy(icon_path, hbc_dir.path_join("icon.png"));
			if (FileAccess::exists(base_dir.path_join("wii_config.ini"))) {
				hbc_da->copy(base_dir.path_join("wii_config.ini"), hbc_dir.path_join("wii_config.ini"));
			}
			if (!embed_pck && FileAccess::exists(pck_path)) {
				hbc_da->copy(pck_path, hbc_dir.path_join("game.pck"));
				String pcks_dir = base_dir.path_join("pcks").path_join(safe_name.to_lower());
				if (hbc_da->make_dir_recursive(pcks_dir) == OK) {
					hbc_da->copy(pck_path, pcks_dir.path_join("game.pck"));
				}
			}
		}
	}

	return OK;
}

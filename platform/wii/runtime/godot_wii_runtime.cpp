// Godot Engine - Nintendo Wii Real Scene GX 3D/2D + Wiimote Runtime
// Loads & renders real Godot scenes exported to WSCN (embedded or game.wscene)
// Compiles with devkitPPC + libogc to boot.dol (Homebrew Channel / Dolphin)

#include "../wii_scene_format.h"

#include <asndlib.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fat.h>
#include <gccore.h>
#include <malloc.h>
#include <ogc/lwp_watchdog.h>
#include <wiiuse/wpad.h>

#define DEFAULT_FIFO_SIZE (256 * 1024)
#define PI_F 3.14159265f

// Optional embedded WSCN scene (populated when exporter compiles directly to .dol)
#ifdef WII_EMBEDDED_SCENE
extern const uint8_t g_embedded_wscene[];
extern const uint32_t g_embedded_wscene_size;
#endif

struct WiiConfig {
	bool widescreen_16_9 = true;
	int quality_preset = 1; // 0=Performance, 1=Balanced, 2=Retro
	bool enable_3d = true;
	bool enable_2d = true;
	bool enable_fog = true;
};

static WiiConfig g_cfg;
static WiiSceneHeader g_scene;
static WiiNode3D g_nodes_3d[WSCN_MAX_3D_NODES];
static WiiNode2D g_nodes_2d[WSCN_MAX_2D_NODES];
static bool g_scene_loaded = false;
static volatile bool g_quit = false;

static void *g_xfb[2] = { nullptr, nullptr };
static void *g_fifo = nullptr;
static GXRModeObj *g_rmode = nullptr;
static int g_fb = 0;

static void on_reset(u32 irq, void *ctx) { (void)irq; (void)ctx; g_quit = true; }
static void on_power() { g_quit = true; }

// Explicit little-endian readers (Windows Editor -> Big-Endian Wii PowerPC)
static uint32_t rd_u32_le(const uint8_t *&p) {
	uint32_t v = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
	p += 4;
	return v;
}

static float rd_f32_le(const uint8_t *&p) {
	uint32_t u = rd_u32_le(p);
	float f = 0.0f;
	memcpy(&f, &u, 4);
	return f;
}

static bool parse_wscene_buffer(const uint8_t *buf, size_t size) {
	if (!buf || size < 100) return false;
	const uint8_t *p = buf;
	const uint8_t *end = buf + size;

	uint32_t magic = rd_u32_le(p);
	if (magic != WSCN_MAGIC) return false;

	g_scene.magic = magic;
	g_scene.version = rd_u32_le(p);
	g_scene.num_3d = rd_u32_le(p);
	g_scene.num_2d = rd_u32_le(p);

	g_scene.bg_r = rd_f32_le(p); g_scene.bg_g = rd_f32_le(p); g_scene.bg_b = rd_f32_le(p);
	g_scene.fog_enabled = rd_u32_le(p);
	g_scene.fog_start = rd_f32_le(p); g_scene.fog_end = rd_f32_le(p);
	g_scene.fog_r = rd_f32_le(p); g_scene.fog_g = rd_f32_le(p); g_scene.fog_b = rd_f32_le(p);

	g_scene.cam_x = rd_f32_le(p); g_scene.cam_y = rd_f32_le(p); g_scene.cam_z = rd_f32_le(p);
	g_scene.cam_target_x = rd_f32_le(p); g_scene.cam_target_y = rd_f32_le(p); g_scene.cam_target_z = rd_f32_le(p);
	g_scene.cam_fov = rd_f32_le(p);
	g_scene.cam_near = rd_f32_le(p); g_scene.cam_far = rd_f32_le(p);

	g_scene.light_x = rd_f32_le(p); g_scene.light_y = rd_f32_le(p); g_scene.light_z = rd_f32_le(p);
	g_scene.light_r = rd_f32_le(p); g_scene.light_g = rd_f32_le(p); g_scene.light_b = rd_f32_le(p);
	g_scene.amb_r = rd_f32_le(p); g_scene.amb_g = rd_f32_le(p); g_scene.amb_b = rd_f32_le(p);

	if (g_scene.num_3d > WSCN_MAX_3D_NODES) g_scene.num_3d = WSCN_MAX_3D_NODES;
	if (g_scene.num_2d > WSCN_MAX_2D_NODES) g_scene.num_2d = WSCN_MAX_2D_NODES;

	for (uint32_t i = 0; i < g_scene.num_3d && (p + 48 <= end); i++) {
		WiiNode3D &n = g_nodes_3d[i];
		n.mesh_type = rd_u32_le(p);
		n.flags = rd_u32_le(p);
		n.pos_x = rd_f32_le(p); n.pos_y = rd_f32_le(p); n.pos_z = rd_f32_le(p);
		n.rot_x = rd_f32_le(p); n.rot_y = rd_f32_le(p); n.rot_z = rd_f32_le(p);
		n.scale_x = rd_f32_le(p); n.scale_y = rd_f32_le(p); n.scale_z = rd_f32_le(p);
		n.r = *p++; n.g = *p++; n.b = *p++; n.a = *p++;
	}

	for (uint32_t i = 0; i < g_scene.num_2d && (p + 24 <= end); i++) {
		WiiNode2D &n = g_nodes_2d[i];
		n.flags = rd_u32_le(p);
		n.x = rd_f32_le(p); n.y = rd_f32_le(p); n.w = rd_f32_le(p); n.h = rd_f32_le(p);
		n.r = *p++; n.g = *p++; n.b = *p++; n.a = *p++;
	}

	g_scene_loaded = true;
	return true;
}

static void load_scene() {
#ifdef WII_EMBEDDED_SCENE
	if (parse_wscene_buffer(g_embedded_wscene, g_embedded_wscene_size)) {
		return;
	}
#endif
	const char *paths[] = { "game.wscene", "sd:/apps/godot_wii/game.wscene" };
	for (int i = 0; i < 2; i++) {
		FILE *f = fopen(paths[i], "rb");
		if (f) {
			fseek(f, 0, SEEK_END);
			long sz = ftell(f);
			fseek(f, 0, SEEK_SET);
			if (sz > 0 && sz < 4 * 1024 * 1024) {
				uint8_t *buf = (uint8_t *)malloc((size_t)sz);
				if (buf) {
					if (fread(buf, 1, (size_t)sz, f) == (size_t)sz) {
						parse_wscene_buffer(buf, (size_t)sz);
					}
					free(buf);
				}
			}
			fclose(f);
			if (g_scene_loaded) return;
		}
	}

	// Fallback default scene if launched standalone without a game.wscene
	memset(&g_scene, 0, sizeof(g_scene));
	g_scene.bg_r = 0.09f; g_scene.bg_g = 0.12f; g_scene.bg_b = 0.19f;
	g_scene.fog_enabled = 1; g_scene.fog_start = 14.0f; g_scene.fog_end = 48.0f;
	g_scene.fog_r = 0.09f; g_scene.fog_g = 0.12f; g_scene.fog_b = 0.19f;
	g_scene.cam_x = 0.0f; g_scene.cam_y = 2.2f; g_scene.cam_z = 7.5f;
	g_scene.cam_fov = 50.0f; g_scene.cam_near = 0.1f; g_scene.cam_far = 120.0f;
	g_scene.light_x = 6.0f; g_scene.light_y = 10.0f; g_scene.light_z = 8.0f;
	g_scene.light_r = 1.0f; g_scene.light_g = 0.98f; g_scene.light_b = 0.94f;
	g_scene.amb_r = 0.28f; g_scene.amb_g = 0.32f; g_scene.amb_b = 0.42f;
	g_scene.num_3d = 1;
	g_nodes_3d[0] = { WII_MESH_BOX, WII_FLAG_SPIN, 0, 0, 0, 18, 0, 0, 1.8f, 1.8f, 1.8f, 71, 140, 191, 255 };
}

static void load_wii_config() {
	const char *paths[] = { "wii_config.ini", "sd:/apps/godot_wii/wii_config.ini" };
	FILE *f = nullptr;
	for (int i = 0; i < 2 && !f; i++) f = fopen(paths[i], "r");
	if (!f) return;
	char line[256];
	while (fgets(line, sizeof(line), f)) {
		char key[128], val[128];
		if (sscanf(line, "%127[^=]=%127s", key, val) == 2) {
			if (strcmp(key, "widescreen_16_9") == 0) g_cfg.widescreen_16_9 = (strcmp(val, "true") == 0);
			else if (strcmp(key, "quality_preset") == 0) g_cfg.quality_preset = atoi(val);
			else if (strcmp(key, "enable_3d") == 0) g_cfg.enable_3d = (strcmp(val, "true") == 0);
			else if (strcmp(key, "enable_2d") == 0) g_cfg.enable_2d = (strcmp(val, "true") == 0);
			else if (strcmp(key, "enable_fog") == 0) g_cfg.enable_fog = (strcmp(val, "true") == 0);
		}
	}
	fclose(f);
}

static void apply_gx_quality() {
	if (g_cfg.quality_preset == 2) {
		GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
		GX_SetDither(GX_FALSE);
	} else {
		GX_SetPixelFmt(GX_PF_RGB565_Z16, GX_ZC_LINEAR);
		GX_SetDither(GX_TRUE);
	}
	if (g_cfg.enable_fog && g_scene.fog_enabled) {
		GXColor fc = { (u8)(g_scene.fog_r * 255), (u8)(g_scene.fog_g * 255), (u8)(g_scene.fog_b * 255), 255 };
		GX_SetFog(GX_FOG_PERSP_LIN, g_scene.fog_start, g_scene.fog_end, g_scene.cam_near, g_scene.cam_far, fc);
	} else {
		GXColor zero = { 0, 0, 0, 0 };
		GX_SetFog(GX_FOG_NONE, 0.0f, 1.0f, 0.1f, 120.0f, zero);
	}
}

static void init_video_gx() {
	VIDEO_Init();
	g_rmode = VIDEO_GetPreferredMode(nullptr);
	g_xfb[0] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(g_rmode));
	g_xfb[1] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(g_rmode));
	VIDEO_Configure(g_rmode);
	VIDEO_SetNextFramebuffer(g_xfb[g_fb]);
	VIDEO_SetBlack(FALSE);
	VIDEO_Flush();
	VIDEO_WaitVSync();
	if (g_rmode->viTVMode & VI_NON_INTERLACE) VIDEO_WaitVSync();

	g_fifo = memalign(32, DEFAULT_FIFO_SIZE);
	memset(g_fifo, 0, DEFAULT_FIFO_SIZE);
	GX_Init(g_fifo, DEFAULT_FIFO_SIZE);

	GXColor bg = { (u8)(g_scene.bg_r * 255), (u8)(g_scene.bg_g * 255), (u8)(g_scene.bg_b * 255), 255 };
	GX_SetCopyClear(bg, GX_MAX_Z24);

	GX_SetViewport(0, 0, g_rmode->fbWidth, g_rmode->efbHeight, 0, 1);
	f32 yscale = GX_GetYScaleFactor(g_rmode->efbHeight, g_rmode->xfbHeight);
	u32 xfb_h = GX_SetDispCopyYScale(yscale);
	GX_SetScissor(0, 0, g_rmode->fbWidth, g_rmode->efbHeight);
	GX_SetDispCopySrc(0, 0, g_rmode->fbWidth, g_rmode->efbHeight);
	GX_SetDispCopyDst(g_rmode->fbWidth, xfb_h);
	GX_SetCopyFilter(g_rmode->aa, g_rmode->sample_pattern, GX_TRUE, g_rmode->vfilter);
	GX_SetFieldMode(g_rmode->field_rendering, ((g_rmode->viHeight == 2 * g_rmode->xfbHeight) ? GX_ENABLE : GX_DISABLE));
	GX_SetDispCopyGamma(GX_GM_1_0);

	GX_ClearVtxDesc();
	GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
	GX_SetVtxDesc(GX_VA_NRM, GX_DIRECT);
	GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_NRM, GX_NRM_XYZ, GX_F32, 0);
	GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);

	GX_SetNumChans(1);
	GX_SetNumTexGens(0);
	GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
	GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);

	apply_gx_quality();
	GX_CopyDisp(g_xfb[g_fb], GX_TRUE);
}

static void draw_box(u8 r, u8 g, u8 b, u8 a) {
	const f32 s = 0.5f;
	const f32 faces[6][15] = {
		{  0,  0,  1, -s, -s,  s,  s, -s,  s,  s,  s,  s, -s,  s,  s },
		{  0,  0, -1,  s, -s, -s, -s, -s, -s, -s,  s, -s,  s,  s, -s },
		{ -1,  0,  0, -s, -s, -s, -s, -s,  s, -s,  s,  s, -s,  s, -s },
		{  1,  0,  0,  s, -s,  s,  s, -s, -s,  s,  s, -s,  s,  s,  s },
		{  0,  1,  0, -s,  s,  s,  s,  s,  s,  s,  s, -s, -s,  s, -s },
		{  0, -1,  0, -s, -s, -s,  s, -s, -s,  s, -s,  s, -s, -s,  s },
	};
	GX_Begin(GX_QUADS, GX_VTXFMT0, 24);
	for (int f = 0; f < 6; f++) {
		for (int i = 0; i < 4; i++) {
			GX_Position3f32(faces[f][3 + i * 3], faces[f][4 + i * 3], faces[f][5 + i * 3]);
			GX_Normal3f32(faces[f][0], faces[f][1], faces[f][2]);
			GX_Color4u8(r, g, b, a);
		}
	}
	GX_End();
}

static void draw_plane(u8 r, u8 g, u8 b, u8 a) {
	const f32 s = 0.5f;
	GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
	GX_Position3f32(-s, 0,  s); GX_Normal3f32(0, 1, 0); GX_Color4u8(r, g, b, a);
	GX_Position3f32( s, 0,  s); GX_Normal3f32(0, 1, 0); GX_Color4u8(r, g, b, a);
	GX_Position3f32( s, 0, -s); GX_Normal3f32(0, 1, 0); GX_Color4u8(r, g, b, a);
	GX_Position3f32(-s, 0, -s); GX_Normal3f32(0, 1, 0); GX_Color4u8(r, g, b, a);
	GX_End();
}

static void draw_sphere(u8 r, u8 g, u8 b, u8 a) {
	const int stacks = 8, slices = 12;
	GX_Begin(GX_QUADS, GX_VTXFMT0, stacks * slices * 4);
	for (int i = 0; i < stacks; i++) {
		f32 t0 = PI_F * i / stacks, t1 = PI_F * (i + 1) / stacks;
		for (int j = 0; j < slices; j++) {
			f32 p0 = 2.0f * PI_F * j / slices, p1 = 2.0f * PI_F * (j + 1) / slices;
			f32 pts[4][3] = {
				{ sinf(t0) * cosf(p0), cosf(t0), sinf(t0) * sinf(p0) },
				{ sinf(t1) * cosf(p0), cosf(t1), sinf(t1) * sinf(p0) },
				{ sinf(t1) * cosf(p1), cosf(t1), sinf(t1) * sinf(p1) },
				{ sinf(t0) * cosf(p1), cosf(t0), sinf(t0) * sinf(p1) },
			};
			for (int k = 0; k < 4; k++) {
				GX_Position3f32(pts[k][0] * 0.5f, pts[k][1] * 0.5f, pts[k][2] * 0.5f);
				GX_Normal3f32(pts[k][0], pts[k][1], pts[k][2]);
				GX_Color4u8(r, g, b, a);
			}
		}
	}
	GX_End();
}

static void draw_2d_rect(f32 x, f32 y, f32 w, f32 h, u8 r, u8 g, u8 b, u8 a) {
	GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
	GX_Position3f32(x,     y,     0.0f); GX_Normal3f32(0, 0, 1); GX_Color4u8(r, g, b, a);
	GX_Position3f32(x + w, y,     0.0f); GX_Normal3f32(0, 0, 1); GX_Color4u8(r, g, b, a);
	GX_Position3f32(x + w, y + h, 0.0f); GX_Normal3f32(0, 0, 1); GX_Color4u8(r, g, b, a);
	GX_Position3f32(x,     y + h, 0.0f); GX_Normal3f32(0, 0, 1); GX_Color4u8(r, g, b, a);
	GX_End();
}

int main(int argc, char **argv) {
	(void)argc; (void)argv;
	SYS_SetResetCallback(on_reset);
	SYS_SetPowerCallback(on_power);

	fatInitDefault();
	load_wii_config();
	load_scene();

	init_video_gx();
	ASND_Init();
	ASND_Pause(0);
	WPAD_Init();
	WPAD_SetDataFormat(WPAD_CHAN_ALL, WPAD_FMT_BTNS_ACC_IR);
	WPAD_SetVRes(WPAD_CHAN_ALL, 640, 480);
	PAD_Init();

	u64 rumble_until = 0;
	Mtx44 proj_3d, proj_2d;
	guOrtho(proj_2d, 0.0f, 480.0f, 0.0f, 640.0f, 0.0f, 300.0f);

	while (!g_quit) {
		WPAD_ScanPads();
		PAD_ScanPads();
		u32 wdown = WPAD_ButtonsDown(0);
		u32 wheld = WPAD_ButtonsHeld(0);
		u16 gdown = PAD_ButtonsDown(0);

		if ((wdown & WPAD_BUTTON_HOME) || (gdown & PAD_BUTTON_START)) break;
		if (wdown & WPAD_BUTTON_1) { g_cfg.quality_preset = (g_cfg.quality_preset + 1) % 3; apply_gx_quality(); }
		if (wdown & WPAD_BUTTON_B) { g_cfg.enable_fog = !g_cfg.enable_fog; apply_gx_quality(); }
		if (wdown & WPAD_BUTTON_A) { WPAD_Rumble(0, 1); rumble_until = ticks_to_millisecs(gettime()) + 120; }
		if (rumble_until > 0 && ticks_to_millisecs(gettime()) >= rumble_until) { WPAD_Rumble(0, 0); rumble_until = 0; }

		ir_t ir;
		WPAD_IR(0, &ir);

		GX_SetViewport(0, 0, g_rmode->fbWidth, g_rmode->efbHeight, 0, 1);
		GX_InvVtxCache();

		// --- 3D PASS (Real Exported Godot Scene Nodes) ---
		if (g_cfg.enable_3d && g_scene.num_3d > 0) {
			f32 aspect = g_cfg.widescreen_16_9 ? (16.0f / 9.0f) : (4.0f / 3.0f);
			guPerspective(proj_3d, g_scene.cam_fov > 1.0f ? g_scene.cam_fov : 50.0f, aspect,
					g_scene.cam_near > 0.01f ? g_scene.cam_near : 0.1f,
					g_scene.cam_far > 1.0f ? g_scene.cam_far : 120.0f);
			GX_LoadProjectionMtx(proj_3d, GX_PERSPECTIVE);

			Mtx view;
			guVector eye = { g_scene.cam_x, g_scene.cam_y, g_scene.cam_z };
			guVector up = { 0.0f, 1.0f, 0.0f };
			guVector look = { g_scene.cam_target_x, g_scene.cam_target_y, g_scene.cam_target_z };
			guLookAt(view, &eye, &up, &look);

			GXLightObj light;
			guVector lpos = { g_scene.light_x, g_scene.light_y, g_scene.light_z };
			guVecMultiply(view, &lpos, &lpos);
			GX_InitLightPos(&light, lpos.x, lpos.y, lpos.z);
			GX_InitLightColor(&light, (GXColor){ (u8)(g_scene.light_r * 255), (u8)(g_scene.light_g * 255), (u8)(g_scene.light_b * 255), 255 });
			GX_LoadLightObj(&light, GX_LIGHT0);
			GX_SetChanAmbColor(GX_COLOR0A0, (GXColor){ (u8)(g_scene.amb_r * 255), (u8)(g_scene.amb_g * 255), (u8)(g_scene.amb_b * 255), 255 });
			GX_SetChanMatColor(GX_COLOR0A0, (GXColor){ 255, 255, 255, 255 });
			GX_SetChanCtrl(GX_COLOR0A0, GX_ENABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHT0, GX_DF_CLAMP, GX_AF_NONE);

			GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
			GX_SetCullMode(GX_CULL_BACK);
			GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
			apply_gx_quality();

			for (uint32_t i = 0; i < g_scene.num_3d; i++) {
				WiiNode3D &n = g_nodes_3d[i];
				if (n.flags & WII_FLAG_SPIN) n.rot_y += 0.8f;
				if (n.flags & WII_FLAG_WIIMOTE_MOVE) {
					if (wheld & WPAD_BUTTON_LEFT) n.pos_x -= 0.06f;
					if (wheld & WPAD_BUTTON_RIGHT) n.pos_x += 0.06f;
					if (wheld & WPAD_BUTTON_UP) n.pos_z -= 0.06f;
					if (wheld & WPAD_BUTTON_DOWN) n.pos_z += 0.06f;
				}
				Mtx m_scale, m_rx, m_ry, m_rz, m_rot, m_tr, m_model, m_mv;
				guMtxScale(m_scale, n.scale_x, n.scale_y, n.scale_z);
				guMtxRotDeg(m_rx, 'x', n.rot_x);
				guMtxRotDeg(m_ry, 'y', n.rot_y);
				guMtxRotDeg(m_rz, 'z', n.rot_z);
				guMtxConcat(m_ry, m_rx, m_rot);
				guMtxConcat(m_rot, m_rz, m_rot);
				guMtxConcat(m_rot, m_scale, m_model);
				guMtxTrans(m_tr, n.pos_x, n.pos_y, n.pos_z);
				guMtxConcat(m_tr, m_model, m_model);
				guMtxConcat(view, m_model, m_mv);
				GX_LoadPosMtxImm(m_mv, GX_PNMTX0);
				GX_LoadNrmMtxImm(m_mv, GX_PNMTX0);

				if (n.mesh_type == WII_MESH_PLANE) draw_plane(n.r, n.g, n.b, n.a);
				else if (n.mesh_type == WII_MESH_SPHERE) draw_sphere(n.r, n.g, n.b, n.a);
				else draw_box(n.r, n.g, n.b, n.a);
			}
		}

		// --- 2D PASS (Real Exported Godot 2D Nodes + IR Pointer) ---
		if (g_cfg.enable_2d) {
			GX_LoadProjectionMtx(proj_2d, GX_ORTHOGRAPHIC);
			Mtx ident;
			guMtxIdentity(ident);
			GX_LoadPosMtxImm(ident, GX_PNMTX0);
			GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
			GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
			GX_SetCullMode(GX_CULL_NONE);
			GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
			GXColor zero = { 0, 0, 0, 0 };
			GX_SetFog(GX_FOG_NONE, 0.0f, 1.0f, 0.1f, 120.0f, zero);

			for (uint32_t i = 0; i < g_scene.num_2d; i++) {
				WiiNode2D &n = g_nodes_2d[i];
				f32 x = n.x, y = n.y;
				if ((n.flags & WII_FLAG_IR_CURSOR) && ir.valid) {
					x = ir.x - n.w * 0.5f;
					y = ir.y - n.h * 0.5f;
				}
				draw_2d_rect(x, y, n.w, n.h, n.r, n.g, n.b, n.a);
			}

			if (ir.valid) {
				draw_2d_rect(ir.x - 10.0f, ir.y - 2.0f, 20.0f, 4.0f, 255, 255, 255, 220);
				draw_2d_rect(ir.x - 2.0f, ir.y - 10.0f, 4.0f, 20.0f, 255, 255, 255, 220);
			}
		}

		GX_DrawDone();
		g_fb ^= 1;
		GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
		GX_SetColorUpdate(GX_TRUE);
		GX_CopyDisp(g_xfb[g_fb], GX_TRUE);
		VIDEO_SetNextFramebuffer(g_xfb[g_fb]);
		VIDEO_Flush();
		VIDEO_WaitVSync();
	}

	WPAD_Shutdown();
	ASND_End();
	return 0;
}

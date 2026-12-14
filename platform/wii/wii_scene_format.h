/**************************************************************************/
/*  wii_scene_format.h                                                    */
/**************************************************************************/
/*  Shared binary scene format (WSCN) between Godot Editor Wii Exporter   */
/*  and the Nintendo Wii GX runtime (.dol).                               */
/**************************************************************************/

#pragma once

#include <stdint.h>

#define WSCN_MAGIC 0x4E435357u // "WSCN"
#define WSCN_VERSION 1u
#define WSCN_MAX_3D_NODES 256
#define WSCN_MAX_2D_NODES 256

enum WiiMeshType : uint32_t {
	WII_MESH_BOX = 0,
	WII_MESH_PLANE = 1,
	WII_MESH_SPHERE = 2,
	WII_MESH_CYLINDER = 3,
	WII_MESH_PYRAMID = 4,
};

enum WiiNodeFlags : uint32_t {
	WII_FLAG_NONE = 0,
	WII_FLAG_SPIN = 1 << 0,
	WII_FLAG_WIIMOTE_MOVE = 1 << 1,
	WII_FLAG_IR_CURSOR = 1 << 2,
};

struct WiiSceneHeader {
	uint32_t magic;
	uint32_t version;
	uint32_t num_3d;
	uint32_t num_2d;

	float bg_r, bg_g, bg_b;
	uint32_t fog_enabled;
	float fog_start, fog_end;
	float fog_r, fog_g, fog_b;

	float cam_x, cam_y, cam_z;
	float cam_target_x, cam_target_y, cam_target_z;
	float cam_fov;
	float cam_near, cam_far;

	float light_x, light_y, light_z;
	float light_r, light_g, light_b;
	float amb_r, amb_g, amb_b;
};

struct WiiNode3D {
	uint32_t mesh_type;
	uint32_t flags;
	float pos_x, pos_y, pos_z;
	float rot_x, rot_y, rot_z; // degrees
	float scale_x, scale_y, scale_z;
	uint8_t r, g, b, a;
};

struct WiiNode2D {
	uint32_t flags;
	float x, y, w, h;
	uint8_t r, g, b, a;
};

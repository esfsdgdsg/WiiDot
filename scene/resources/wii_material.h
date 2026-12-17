/**************************************************************************/
/*  wii_material.h                                                        */
/**************************************************************************/

#pragma once

#include "scene/resources/material.h"
#include "scene/resources/texture.h"

class WiiMaterial : public Material {
	GDCLASS(WiiMaterial, Material);

public:
	enum TevCombineMode {
		TEV_COMBINE_MODULATE = 0,
		TEV_COMBINE_ADD = 1,
		TEV_COMBINE_BLEND = 2,
		TEV_COMBINE_DECAL = 3,
		TEV_COMBINE_REPLACE = 4,
	};

	enum BlendMode {
		BLEND_OPAQUE = 0,
		BLEND_ALPHA = 1,
		BLEND_ADD = 2,
		BLEND_MUL = 3,
		BLEND_ALPHA_SCISSOR = 4,
	};

	enum CullMode {
		CULL_BACK = 0,
		CULL_FRONT = 1,
		CULL_DISABLED = 2,
	};

private:
	Color albedo_color = Color(1, 1, 1, 1);
	Ref<Texture2D> albedo_texture;
	Ref<Texture2D> normal_texture;
	float normal_scale = 1.0f;

	Ref<Texture2D> detail_texture;
	TevCombineMode tev_combine_mode = TEV_COMBINE_MODULATE;
	BlendMode blend_mode = BLEND_OPAQUE;
	float alpha_scissor_threshold = 0.5f;
	CullMode cull_mode = CULL_BACK;

	Vector2 uv_scale = Vector2(1.0f, 1.0f);
	Vector2 uv_offset = Vector2(0.0f, 0.0f);
	Vector2 uv_scroll_speed = Vector2(0.0f, 0.0f);

	Vector2 detail_uv_scale = Vector2(1.0f, 1.0f);
	Vector2 detail_uv_offset = Vector2(0.0f, 0.0f);
	Vector2 detail_scroll_speed = Vector2(0.0f, 0.0f);

	Color emission_color = Color(0, 0, 0, 1);
	float emission_energy = 0.0f;
	float specular = 0.5f;
	float roughness = 1.0f;

	bool unshaded = false;
	bool no_depth_test = false;
	bool disable_fog = false;
	bool nearest_filter = false;
	bool use_vertex_color = false;

	mutable RID preview_shader;
	void _update_preview_shader();

protected:
	static void _bind_methods();

public:
	void set_albedo_color(const Color &p_color);
	Color get_albedo_color() const { return albedo_color; }

	void set_albedo_texture(const Ref<Texture2D> &p_tex);
	Ref<Texture2D> get_albedo_texture() const { return albedo_texture; }

	void set_normal_texture(const Ref<Texture2D> &p_tex);
	Ref<Texture2D> get_normal_texture() const { return normal_texture; }

	void set_normal_scale(float p_scale);
	float get_normal_scale() const { return normal_scale; }

	void set_detail_texture(const Ref<Texture2D> &p_tex);
	Ref<Texture2D> get_detail_texture() const { return detail_texture; }

	void set_tev_combine_mode(TevCombineMode p_mode);
	TevCombineMode get_tev_combine_mode() const { return tev_combine_mode; }

	void set_blend_mode(BlendMode p_mode);
	BlendMode get_blend_mode() const { return blend_mode; }

	void set_alpha_scissor_threshold(float p_thresh);
	float get_alpha_scissor_threshold() const { return alpha_scissor_threshold; }

	void set_cull_mode(CullMode p_mode);
	CullMode get_cull_mode() const { return cull_mode; }

	void set_uv_scale(const Vector2 &p_scale);
	Vector2 get_uv_scale() const { return uv_scale; }

	void set_uv_offset(const Vector2 &p_offset);
	Vector2 get_uv_offset() const { return uv_offset; }

	void set_uv_scroll_speed(const Vector2 &p_speed);
	Vector2 get_uv_scroll_speed() const { return uv_scroll_speed; }

	void set_detail_uv_scale(const Vector2 &p_scale);
	Vector2 get_detail_uv_scale() const { return detail_uv_scale; }

	void set_detail_uv_offset(const Vector2 &p_offset);
	Vector2 get_detail_uv_offset() const { return detail_uv_offset; }

	void set_detail_scroll_speed(const Vector2 &p_speed);
	Vector2 get_detail_scroll_speed() const { return detail_scroll_speed; }

	void set_emission_color(const Color &p_color);
	Color get_emission_color() const { return emission_color; }

	void set_emission_energy(float p_energy);
	float get_emission_energy() const { return emission_energy; }

	void set_specular(float p_specular);
	float get_specular() const { return specular; }

	void set_roughness(float p_roughness);
	float get_roughness() const { return roughness; }

	void set_unshaded(bool p_unshaded);
	bool is_unshaded() const { return unshaded; }

	void set_no_depth_test(bool p_no_depth);
	bool is_no_depth_test() const { return no_depth_test; }

	void set_disable_fog(bool p_disable);
	bool is_disable_fog() const { return disable_fog; }

	void set_nearest_filter(bool p_nearest);
	bool is_nearest_filter() const { return nearest_filter; }

	void set_use_vertex_color(bool p_use);
	bool is_use_vertex_color() const { return use_vertex_color; }

	virtual Shader::Mode get_shader_mode() const override { return Shader::MODE_SPATIAL; }
	virtual RID get_shader_rid() const override { return preview_shader; }

	WiiMaterial();
	~WiiMaterial();
};

VARIANT_ENUM_CAST(WiiMaterial::TevCombineMode);
VARIANT_ENUM_CAST(WiiMaterial::BlendMode);
VARIANT_ENUM_CAST(WiiMaterial::CullMode);

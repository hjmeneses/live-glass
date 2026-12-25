// Lienzos de 10 bits sin HDR (P010, I010): OBS los guarda en luz lineal y no convierte lo que dibuja
// una fuente sRGB (en un lienzo HDR sí lo hace), así que los colores salían lavados. Se dibuja en una
// textura de 8 bits y de ahí al lienzo, igual que hace OBS con HDR. En un lienzo de 8 bits no hace nada.
//
//   bool converted = canvas_begin(&tex, w, h);
//   ...dibujar como siempre, sobre transparente...
//   if (converted)
//           canvas_end(tex);

#pragma once

#include <graphics/graphics.h>
#include <obs-module.h>

static inline bool canvas_begin(gs_texrender_t **tex, uint32_t w, uint32_t h)
{
	if (gs_get_color_space() == GS_CS_SRGB)
		return false;
	if (!*tex)
		*tex = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	gs_texrender_reset(*tex);
	if (!gs_texrender_begin(*tex, w, h))
		return false;
	struct vec4 clear;
	vec4_zero(&clear);
	gs_clear(GS_CLEAR_COLOR, &clear, 0.0f, 0);
	gs_ortho(0.0f, (float)w, 0.0f, (float)h, -100.0f, 100.0f);
	gs_blend_state_push();
	gs_reset_blend_state();
	return true;
}

static inline void canvas_end(gs_texrender_t *tex)
{
	gs_blend_state_pop();
	gs_texrender_end(tex);

	gs_texture_t *t = gs_texrender_get_texture(tex);
	gs_effect_t *def = obs_get_base_effect(OBS_EFFECT_DEFAULT);
	const bool previous = gs_framebuffer_srgb_enabled();
	gs_enable_framebuffer_srgb(true);
	gs_effect_set_texture_srgb(gs_effect_get_param_by_name(def, "image"), t);
	gs_blend_state_push();
	gs_reset_blend_state();
	gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
	while (gs_effect_loop(def, "Draw"))
		gs_draw_sprite(t, 0, 0, 0);
	gs_blend_state_pop();
	gs_enable_framebuffer_srgb(previous);
}

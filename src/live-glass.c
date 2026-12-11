/*
Live Glass
Copyright (C) 2026 hjmeneses

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program. If not, see <https://www.gnu.org/licenses/>
*/

// Filtro de vidrio que se aplica directo a una fuente: la forma del vidrio es la propia fuente
// (su alfa) y lo que refracta es la escena que tiene debajo.
//
// Un filtro de OBS solo ve los píxeles de su fuente, así que el fondo se dibuja aparte: en cada
// cuadro el filtro vuelve a dibujar la escena donde está la fuente en una textura propia. Al
// hacerlo, la escena vuelve a pedirle a la fuente que se dibuje y llega otra vez a este filtro;
// la bandera `capturing` corta ese ciclo y la fuente no sale en su propio fondo. Con la posición,
// escala, rotación y recorte del elemento de escena se sabe qué parte de esa textura queda debajo
// de cada píxel de la fuente.

#include <obs-module.h>
#include <graphics/matrix4.h>
#include <util/dstr.h>
#include <util/platform.h>
#include <util/darray.h>
#include <plugin-support.h>

#define S_SCENE "scene"
#define S_BLUR "blur_radius"
#define S_BEZEL "bezel"
#define S_REFRACTION "refraction"
#define S_MAGNIFICATION "magnification"
#define S_DISPERSION "dispersion"
#define S_SATURATION "saturation"
#define S_TINT_COLOR "tint_color"
#define S_TINT_AMOUNT "tint_amount"
#define S_TINT_EDGE "tint_edge"
#define S_TINT_MODE "tint_gradient"
#define S_TINT_COLOR2 "tint_color2"
#define S_TINT_ANGLE "tint_angle"
#define S_TINT_SPEED "tint_speed"
#define S_TINT_CX "tint_center_x"
#define S_TINT_CY "tint_center_y"
#define S_TINT_SIZE "tint_size"
#define S_HIGHLIGHT "highlight"
#define S_LIGHT_ANGLE "light_angle"
#define S_LIGHT_SPEED "light_speed"
#define S_BACK_LIGHT "back_light"
#define S_BEZEL_PROFILE "bezel_profile"
#define S_FROST "frost_amount"
#define S_WAVE "liquid_wave"
#define S_WAVE_SPEED "liquid_speed"
#define S_SMOOTH_BEVEL "smooth_bevel"
#define S_RIM_LINE "rim_line"
#define S_SHADOW "shadow_opacity"
#define S_SHADOW_SIZE "shadow_size"
#define S_ADAPT "adapt_bg"
#define S_CONTENT "content_over"

struct live_glass {
	obs_source_t *context;
	gs_effect_t *effect;
	gs_texrender_t *background;
	gs_texrender_t *small[2]; // fondo reducido 1/8 y 1/64 para Adaptar al fondo
	gs_texrender_t *item_tex; // un elemento con textura (recorte, fusión, escena anidada) en la captura
	bool capturing;

	// Dónde está la fuente. Se busca en video_tick y solo se guarda lo necesario para dibujar:
	// una referencia débil a la escena de arriba (la que se dibuja como fondo) y la matriz de la
	// fuente en esa escena. Nunca se retiene una referencia fuerte entre cuadros: si el filtro
	// soltara la última referencia de una escena desde el hilo de video, la escena se destruiría
	// ahí y OBS se trabaría al cerrar (la interfaz espera al hilo de video y la destrucción espera
	// a la interfaz).
	char *scene_name; // vacío = automático
	obs_weak_source_t *scene_weak;
	struct matrix4 xform; // píxel de la fuente (sin recorte) -> píxel de la escena
	bool found;
	bool wanted;      // alguien dibujó la fuente desde la última captura
	bool has_bg;      // la última captura del fondo salió bien
	char *last_state; // último estado anotado en el log
	uint32_t bg_w, bg_h;
	float elapsed;
	float blur_radius, bezel, refraction, magnification, dispersion, saturation;
	struct vec4 tint_color, tint_color2;
	float tint_mode, tint_angle, tint_speed, tint_cx, tint_cy, tint_size;
	float tint_amount, tint_edge, highlight, light_angle, light_speed, back_light;
	float bezel_profile, frost, wave, wave_speed;
	bool smooth_bevel;
	float rim_line, shadow, shadow_size, adapt, content;
	uint32_t margin; // px de la fuente que se agregan alrededor para la sombra
};

static const char *lg_get_name(void *unused)
{
	UNUSED_PARAMETER(unused);
	return obs_module_text("LiveGlass");
}

// ------------------------------------------------------------------------- dónde está la fuente

// Matriz de píxel de la fuente (sin recorte) a píxel de la escena
static void item_matrix(obs_scene_t *scene, obs_sceneitem_t *item, struct matrix4 *out)
{
	struct matrix4 m;
	obs_sceneitem_get_draw_transform(item, &m);
	obs_sceneitem_t *group = obs_sceneitem_get_group(scene, item);
	if (group) {
		struct matrix4 g;
		obs_sceneitem_get_draw_transform(group, &g);
		matrix4_mul(&m, &m, &g);
	}
	// El elemento se dibuja ya recortado: su origen es la esquina del recorte
	struct obs_sceneitem_crop crop;
	obs_sceneitem_get_crop(item, &crop);
	struct matrix4 t;
	matrix4_identity(&t);
	t.t.x = -(float)crop.left;
	t.t.y = -(float)crop.top;
	matrix4_mul(out, &t, &m);
}

// ¿OBS dibuja este elemento a través de una textura propia? (misma regla que item_texture_enabled
// en obs-scene.c). Esa textura se reinicia una vez por cuadro en el tick de la escena.
static bool item_uses_texture(obs_sceneitem_t *item)
{
	struct obs_sceneitem_crop c;
	obs_sceneitem_get_crop(item, &c);
	obs_source_t *src = obs_sceneitem_get_source(item);
	bool nested_scene = obs_source_get_type(src) == OBS_SOURCE_TYPE_SCENE && !obs_source_is_group(src);
	return c.left || c.top || c.right || c.bottom || obs_sceneitem_get_bounds_crop(item) ||
	       obs_sceneitem_get_scale_filter(item) != OBS_SCALE_DISABLE ||
	       obs_sceneitem_get_blending_method(item) == OBS_BLEND_METHOD_SRGB_OFF ||
	       obs_sceneitem_get_blending_mode(item) != OBS_BLEND_NORMAL || nested_scene;
}

// Busca la fuente en una escena (también dentro de sus grupos); si está, guarda la escena
// (débil) y la matriz. Sin referencias fuertes al elemento.
static bool find_in_scene(struct live_glass *lg, obs_source_t *scene_source, const char *name)
{
	obs_scene_t *scene = obs_scene_from_source(scene_source);
	if (!scene)
		return false;
	obs_sceneitem_t *item = obs_scene_find_source_recursive(scene, name);
	if (!item)
		return false;
	item_matrix(scene, item, &lg->xform);
	obs_weak_source_release(lg->scene_weak);
	lg->scene_weak = obs_source_get_weak_source(scene_source);
	lg->found = true;
	return true;
}

typedef DARRAY(obs_weak_source_t *) weak_array_t;

// Solo junta referencias débiles: buscar dentro de cada escena aquí bloquearía la escena mientras
// OBS tiene tomada la lista de fuentes.
static bool collect_scene_cb(void *param, obs_source_t *source)
{
	weak_array_t *arr = param;
	// obs_enum_scenes también da los grupos: el vidrio debe refractar la escena de afuera, no
	// solo lo que hay dentro del grupo (obs_scene_find_source_recursive ya busca en los grupos)
	if (obs_source_is_group(source))
		return true;
	obs_weak_source_t *w = obs_source_get_weak_source(source);
	da_push_back(*arr, &w);
	return true;
}

// Prueba una escena de la lista; si active_only, solo si está activa (al aire o dentro de la que
// está al aire).
static bool try_weak(struct live_glass *lg, obs_weak_source_t *w, const char *name, bool active_only)
{
	obs_source_t *s = obs_weak_source_get_source(w);
	if (!s)
		return false;
	bool ok = (!active_only || obs_source_active(s)) && find_in_scene(lg, s, name);
	obs_source_release(s);
	return ok;
}

static void find_target(struct live_glass *lg)
{
	lg->found = false;
	obs_source_t *parent = obs_filter_get_parent(lg->context);
	if (!parent || obs_source_removed(parent))
		return;
	const char *name = obs_source_get_name(parent);

	weak_array_t scenes;
	da_init(scenes);
	obs_enum_scenes(collect_scene_cb, &scenes);

	if (lg->scene_name && *lg->scene_name) {
		for (size_t i = 0; i < scenes.num && !lg->found; i++) {
			obs_source_t *s = obs_weak_source_get_source(scenes.array[i]);
			if (s && strcmp(obs_source_get_name(s), lg->scene_name) == 0)
				find_in_scene(lg, s, name);
			obs_source_release(s);
		}
	} else {
		// Automático: primero una escena activa (la que está al aire), luego cualquiera
		for (size_t i = 0; i < scenes.num && !lg->found; i++)
			try_weak(lg, scenes.array[i], name, true);
		for (size_t i = 0; i < scenes.num && !lg->found; i++)
			try_weak(lg, scenes.array[i], name, false);
	}

	for (size_t i = 0; i < scenes.num; i++)
		obs_weak_source_release(scenes.array[i]);
	da_free(scenes);
}
// ------------------------------------------------------------------------------------ ajustes

static void lg_update(void *data, obs_data_t *settings)
{
	struct live_glass *lg = data;
	bfree(lg->scene_name);
	lg->scene_name = bstrdup(obs_data_get_string(settings, S_SCENE));
	lg->blur_radius = (float)obs_data_get_double(settings, S_BLUR);
	lg->bezel = (float)obs_data_get_double(settings, S_BEZEL);
	lg->refraction = (float)obs_data_get_double(settings, S_REFRACTION);
	lg->magnification = (float)obs_data_get_double(settings, S_MAGNIFICATION);
	lg->dispersion = (float)obs_data_get_double(settings, S_DISPERSION);
	lg->saturation = (float)obs_data_get_double(settings, S_SATURATION);
	vec4_from_rgba(&lg->tint_color, (uint32_t)obs_data_get_int(settings, S_TINT_COLOR));
	lg->tint_amount = (float)obs_data_get_double(settings, S_TINT_AMOUNT);
	lg->tint_edge = (float)obs_data_get_double(settings, S_TINT_EDGE);
	lg->tint_mode = (float)obs_data_get_int(settings, S_TINT_MODE);
	vec4_from_rgba(&lg->tint_color2, (uint32_t)obs_data_get_int(settings, S_TINT_COLOR2));
	lg->tint_angle = (float)obs_data_get_double(settings, S_TINT_ANGLE);
	lg->tint_speed = (float)obs_data_get_double(settings, S_TINT_SPEED);
	lg->tint_cx = (float)obs_data_get_double(settings, S_TINT_CX) / 100.0f;
	lg->tint_cy = (float)obs_data_get_double(settings, S_TINT_CY) / 100.0f;
	lg->tint_size = (float)obs_data_get_double(settings, S_TINT_SIZE) / 100.0f;
	lg->highlight = (float)obs_data_get_double(settings, S_HIGHLIGHT);
	lg->light_angle = (float)obs_data_get_double(settings, S_LIGHT_ANGLE);
	lg->light_speed = (float)obs_data_get_double(settings, S_LIGHT_SPEED);
	lg->back_light = (float)obs_data_get_double(settings, S_BACK_LIGHT);
	lg->bezel_profile = (float)obs_data_get_double(settings, S_BEZEL_PROFILE);
	lg->frost = (float)obs_data_get_double(settings, S_FROST);
	lg->wave = (float)obs_data_get_double(settings, S_WAVE);
	lg->wave_speed = (float)obs_data_get_double(settings, S_WAVE_SPEED);
	lg->smooth_bevel = obs_data_get_bool(settings, S_SMOOTH_BEVEL);
	lg->rim_line = (float)obs_data_get_double(settings, S_RIM_LINE);
	lg->shadow = (float)obs_data_get_double(settings, S_SHADOW);
	lg->shadow_size = (float)obs_data_get_double(settings, S_SHADOW_SIZE);
	lg->adapt = (float)obs_data_get_double(settings, S_ADAPT);
	lg->content = (float)obs_data_get_double(settings, S_CONTENT);
	// La sombra cae fuera de la forma: la salida crece este margen por lado (bajada + difuminado).
	// Va en px de la fuente y no depende de la escala del elemento, para no cambiar de tamaño cada
	// vez que la escala cambia.
	lg->margin = lg->shadow > 0.001f ? (uint32_t)ceilf(lg->shadow_size * 1.3f) + 2 : 0;
}

static uint32_t lg_get_width(void *data)
{
	struct live_glass *lg = data;
	obs_source_t *target = obs_filter_get_target(lg->context);
	uint32_t w = target ? obs_source_get_base_width(target) : 0;
	return w ? w + 2 * lg->margin : 0;
}

static uint32_t lg_get_height(void *data)
{
	struct live_glass *lg = data;
	obs_source_t *target = obs_filter_get_target(lg->context);
	uint32_t h = target ? obs_source_get_base_height(target) : 0;
	return h ? h + 2 * lg->margin : 0;
}

static void *lg_create(obs_data_t *settings, obs_source_t *source)
{
	struct live_glass *lg = bzalloc(sizeof(*lg));
	lg->context = source;

	char *path = obs_module_file("effects/live-glass.effect");
	// Se lee el archivo y se compila con gs_effect_create en vez de gs_effect_create_from_file:
	// este último guarda el efecto en caché por ruta durante toda la sesión, así que un cambio al
	// .effect no se vería hasta reiniciar OBS.
	char *text = os_quick_read_utf8_file(path);
	obs_enter_graphics();
	char *errors = NULL;
	lg->effect = text ? gs_effect_create(text, path, &errors) : NULL;
	if (errors)
		obs_log(LOG_ERROR, "%s", errors);
	bfree(errors);
	bfree(text);
	lg->background = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	lg->small[0] = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	lg->small[1] = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	lg->item_tex = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
	obs_leave_graphics();
	if (!lg->effect)
		obs_log(LOG_ERROR, "could not load %s", path);
	bfree(path);

	lg_update(lg, settings);
	return lg;
}

static void lg_destroy(void *data)
{
	struct live_glass *lg = data;
	obs_weak_source_release(lg->scene_weak);
	obs_enter_graphics();
	gs_effect_destroy(lg->effect);
	gs_texrender_destroy(lg->background);
	gs_texrender_destroy(lg->small[0]);
	gs_texrender_destroy(lg->small[1]);
	gs_texrender_destroy(lg->item_tex);
	obs_leave_graphics();
	bfree(lg->scene_name);
	bfree(lg->last_state);
	bfree(lg);
}

// Reduce el fondo a 1/8 y luego a 1/64 con promedios exactos de bloques de 8 x 8 (técnica Down del
// efecto): Adaptar al fondo lee esa imagen diminuta con filtro lineal y el brillo sale liso, sin
// las copias del fondo que deja promediar unas cuantas muestras por píxel.
static void downsample_background(struct live_glass *lg)
{
	gs_texture_t *src = gs_texrender_get_texture(lg->background);
	uint32_t sw = lg->bg_w, sh = lg->bg_h;
	for (int i = 0; i < 2 && src; i++) {
		uint32_t dw = sw / 8 ? sw / 8 : 1, dh = sh / 8 ? sh / 8 : 1;
		gs_texrender_reset(lg->small[i]);
		if (!gs_texrender_begin(lg->small[i], dw, dh))
			return;
		gs_ortho(0.0f, (float)dw, 0.0f, (float)dh, -100.0f, 100.0f);
		gs_effect_set_texture(gs_effect_get_param_by_name(lg->effect, "image"), src);
		struct vec2 t;
		vec2_set(&t, 1.0f / (float)sw, 1.0f / (float)sh);
		gs_effect_set_vec2(gs_effect_get_param_by_name(lg->effect, "down_texel"), &t);
		while (gs_effect_loop(lg->effect, "Down"))
			gs_draw_sprite(src, 0, dw, dh);
		gs_texrender_end(lg->small[i]);
		src = gs_texrender_get_texture(lg->small[i]);
		sw = dw;
		sh = dh;
	}
}

// Parámetros de mezcla de cada modo de fusión de OBS (los de obs_blend_mode_params en obs-scene.c)
static const struct {
	enum gs_blend_type src_c, src_a, dst_c, dst_a;
	enum gs_blend_op_type op;
} blend_params[] = {
	{GS_BLEND_ONE, GS_BLEND_ONE, GS_BLEND_INVSRCALPHA, GS_BLEND_INVSRCALPHA, GS_BLEND_OP_ADD}, // normal
	{GS_BLEND_ONE, GS_BLEND_ONE, GS_BLEND_ONE, GS_BLEND_ONE, GS_BLEND_OP_ADD},                 // aditivo
	{GS_BLEND_ONE, GS_BLEND_ONE, GS_BLEND_ONE, GS_BLEND_ONE, GS_BLEND_OP_REVERSE_SUBTRACT},    // resta
	{GS_BLEND_ONE, GS_BLEND_ONE, GS_BLEND_INVSRCCOLOR, GS_BLEND_INVSRCALPHA, GS_BLEND_OP_ADD}, // trama
	{GS_BLEND_DSTCOLOR, GS_BLEND_DSTALPHA, GS_BLEND_INVSRCALPHA, GS_BLEND_INVSRCALPHA,
	 GS_BLEND_OP_ADD},                                                         // multiplicar
	{GS_BLEND_ONE, GS_BLEND_ONE, GS_BLEND_ONE, GS_BLEND_ONE, GS_BLEND_OP_MAX}, // aclarar
	{GS_BLEND_ONE, GS_BLEND_ONE, GS_BLEND_ONE, GS_BLEND_ONE, GS_BLEND_OP_MIN}, // oscurecer
};

// Un elemento que OBS dibuja con textura propia: se pasa a lg->item_tex con el recorte, como
// render_item en obs-scene.c, y se dibuja con la matriz del elemento y su modo de fusión
static void draw_item_textured(struct live_glass *lg, obs_sceneitem_t *item, obs_source_t *src)
{
	struct obs_sceneitem_crop c;
	obs_sceneitem_get_crop(item, &c);
	int w = (int)obs_source_get_width(src), h = (int)obs_source_get_height(src);
	int cx = w - c.left - c.right, cy = h - c.top - c.bottom;
	if (cx <= 0 || cy <= 0)
		return;
	gs_texrender_reset(lg->item_tex);
	if (!gs_texrender_begin(lg->item_tex, (uint32_t)cx, (uint32_t)cy))
		return;
	struct vec4 clear;
	vec4_zero(&clear);
	gs_clear(GS_CLEAR_COLOR, &clear, 0.0f, 0);
	gs_ortho(0.0f, (float)cx, 0.0f, (float)cy, -100.0f, 100.0f);
	gs_matrix_translate3f(-(float)c.left, -(float)c.top, 0.0f);
	gs_blend_state_push();
	gs_reset_blend_state();
	obs_source_video_render(src);
	gs_blend_state_pop();
	gs_texrender_end(lg->item_tex);

	size_t mode = (size_t)obs_sceneitem_get_blending_mode(item);
	if (mode >= sizeof(blend_params) / sizeof(blend_params[0]))
		mode = 0;
	gs_blend_state_push();
	gs_blend_function_separate(blend_params[mode].src_c, blend_params[mode].dst_c, blend_params[mode].src_a,
				   blend_params[mode].dst_a);
	gs_blend_op(blend_params[mode].op);
	gs_effect_t *e = obs_get_base_effect(OBS_EFFECT_DEFAULT);
	gs_texture_t *tex = gs_texrender_get_texture(lg->item_tex);
	gs_effect_set_texture(gs_effect_get_param_by_name(e, "image"), tex);
	while (gs_effect_loop(e, "Draw"))
		gs_draw_sprite(tex, 0, (uint32_t)cx, (uint32_t)cy);
	gs_blend_op(GS_BLEND_OP_ADD);
	gs_blend_state_pop();
}

struct bg_walk {
	struct live_glass *lg;
	obs_source_t *self;
};

// Dibuja un elemento de la escena del fondo. La propia fuente no se dibuja; un grupo que la
// contiene se recorre por dentro para dibujar el resto de sus elementos.
static bool draw_bg_item(obs_scene_t *scene, obs_sceneitem_t *item, void *param)
{
	UNUSED_PARAMETER(scene);
	struct bg_walk *walk = param;
	obs_source_t *src = obs_sceneitem_get_source(item);
	if (src == walk->self || !obs_sceneitem_visible(item))
		return true;
	struct matrix4 m;
	obs_sceneitem_get_draw_transform(item, &m);
	gs_matrix_push();
	gs_matrix_mul(&m);
	if (obs_sceneitem_is_group(item) &&
	    obs_scene_find_source(obs_sceneitem_group_get_scene(item), obs_source_get_name(walk->self)))
		obs_sceneitem_group_enum_items(item, draw_bg_item, walk);
	else if (item_uses_texture(item))
		draw_item_textured(walk->lg, item, src);
	else
		obs_source_video_render(src);
	gs_matrix_pop();
	return true;
}

// Dibuja el fondo (la escena sin esta fuente) en lg->background. Se hace en video_tick, fuera del
// dibujo de la fuente: mientras OBS pasa una fuente por sus filtros, si alguien la vuelve a dibujar
// la dibuja sin filtros, y las fuentes que se dibujan solas saldrían en su propio fondo.
//
// La escena se recorre elemento por elemento en vez de dibujarla entera, para no pasar por la
// textura que OBS usa para dibujar el propio elemento (recorte, fusión, escena anidada): esa
// textura se reinicia una vez por cuadro, y dibujarla desde aquí la dejaba vacía o, desde el
// dibujo de la fuente, abierta dos veces, y entonces la salida seguía dibujando en el fondo del
// vidrio en vez de en la pantalla.
static void capture_background(struct live_glass *lg)
{
	obs_source_t *scene = lg->found ? obs_weak_source_get_source(lg->scene_weak) : NULL;
	if (!scene) {
		lg->has_bg = false;
		return;
	}
	uint32_t cw = obs_source_get_width(scene);
	uint32_t ch = obs_source_get_height(scene);
	if (cw && ch) {
		lg->capturing = true;
		gs_texrender_reset(lg->background);
		if (gs_texrender_begin(lg->background, cw, ch)) {
			struct vec4 clear;
			vec4_zero(&clear);
			gs_clear(GS_CLEAR_COLOR, &clear, 0.0f, 0);
			gs_ortho(0.0f, (float)cw, 0.0f, (float)ch, -100.0f, 100.0f);
			gs_blend_state_push();
			gs_reset_blend_state();
			struct bg_walk walk = {lg, obs_filter_get_parent(lg->context)};
			obs_scene_enum_items(obs_scene_from_source(scene), draw_bg_item, &walk);
			gs_blend_state_pop();
			gs_texrender_end(lg->background);
			lg->bg_w = cw;
			lg->bg_h = ch;
			lg->has_bg = true;
			if (lg->adapt > 0.001f && lg->effect) {
				gs_blend_state_push();
				gs_reset_blend_state();
				gs_enable_blending(false);
				downsample_background(lg);
				gs_blend_state_pop();
			}
		}
		lg->capturing = false;
	}
	// Referencia solo durante esta captura, como en find_target: nunca se queda de un cuadro a otro
	obs_source_release(scene);
}

// Captura en el tick: solo si la fuente se ve o alguien la dibujó desde la última captura
// (captura de pantalla, entrada de otro filtro); si no, no se gasta GPU y se conserva el fondo.
static void tick_capture(struct live_glass *lg)
{
	bool wanted = lg->wanted;
	lg->wanted = false;
	if (!lg->found) {
		lg->has_bg = false;
		return;
	}
	obs_source_t *parent = obs_filter_get_parent(lg->context);
	if (!parent || (!wanted && !obs_source_showing(parent)))
		return;
	obs_enter_graphics();
	capture_background(lg);
	obs_leave_graphics();
}

// Anota en el log de OBS cuando cambia qué escena refracta el vidrio o si tiene fondo, para
// poder diagnosticar una fuente que se ve sin vidrio
static void log_state(struct live_glass *lg)
{
	obs_source_t *scene = lg->found ? obs_weak_source_get_source(lg->scene_weak) : NULL;
	struct dstr state = {0};
	obs_source_t *target = obs_filter_get_target(lg->context);
	dstr_printf(&state, "scene '%s' %ux%u, background %s, input %ux%u",
		    scene ? obs_source_get_name(scene) : "(none)", lg->bg_w, lg->bg_h, lg->has_bg ? "yes" : "no",
		    target ? obs_source_get_base_width(target) : 0, target ? obs_source_get_base_height(target) : 0);
	obs_source_release(scene);
	if (!lg->last_state || strcmp(lg->last_state, state.array) != 0) {
		obs_source_t *parent = obs_filter_get_parent(lg->context);
		obs_log(LOG_INFO, "'%s': %s", parent ? obs_source_get_name(parent) : "?", state.array);
		bfree(lg->last_state);
		lg->last_state = bstrdup(state.array);
	}
	dstr_free(&state);
}

static void lg_tick(void *data, float seconds)
{
	struct live_glass *lg = data;
	lg->elapsed += seconds;
	// Se busca en cada cuadro: la fuente puede cambiar de escena, de grupo o de nombre
	find_target(lg);
	tick_capture(lg);
	log_state(lg);
}

// ------------------------------------------------------------------------------------- dibujo

static void set_float(gs_effect_t *e, const char *name, float v)
{
	gs_eparam_t *p = gs_effect_get_param_by_name(e, name);
	if (p)
		gs_effect_set_float(p, v);
}

static void lg_render(void *data, gs_effect_t *unused)
{
	UNUSED_PARAMETER(unused);
	struct live_glass *lg = data;

	// Estamos dentro de nuestra propia captura del fondo: la fuente no se dibuja
	if (lg->capturing)
		return;

	lg->wanted = true;
	obs_source_t *target = obs_filter_get_target(lg->context);
	uint32_t w = obs_source_get_base_width(target);
	uint32_t h = obs_source_get_base_height(target);
	uint32_t cw = lg->bg_w, ch = lg->bg_h;
	if (!lg->effect || !lg->has_bg || !w || !h || !cw || !ch) {
		obs_source_skip_video_filter(lg->context);
		return;
	}

	// Vidrio: la fuente da la forma, el fondo (capturado en video_tick) se lee donde cae cada píxel
	struct matrix4 m = lg->xform;
	float det = m.x.x * m.y.y - m.x.y * m.y.x;
	float scene_px = sqrtf(fabsf(det));
	float px_scale = scene_px > 1e-6f ? 1.0f / scene_px : 1.0f;

	if (!obs_source_process_filter_begin(lg->context, GS_RGBA, OBS_NO_DIRECT_RENDERING))
		return;

	gs_effect_t *e = lg->effect;
	gs_effect_set_texture(gs_effect_get_param_by_name(e, "bg"), gs_texrender_get_texture(lg->background));
	gs_effect_set_texture(gs_effect_get_param_by_name(e, "bg_small"), gs_texrender_get_texture(lg->small[1]));
	gs_effect_set_matrix4(gs_effect_get_param_by_name(e, "local_to_scene"), &m);
	struct vec2 v;
	vec2_set(&v, (float)w, (float)h);
	gs_effect_set_vec2(gs_effect_get_param_by_name(e, "size"), &v);
	const uint32_t mg = lg->margin;
	vec2_set(&v, (float)(w + 2 * mg), (float)(h + 2 * mg));
	gs_effect_set_vec2(gs_effect_get_param_by_name(e, "out_size"), &v);
	set_float(e, "margin", (float)mg);
	set_float(e, "rim_line", lg->rim_line);
	set_float(e, "shadow_opacity", lg->shadow);
	set_float(e, "shadow_size", lg->shadow_size);
	set_float(e, "adapt_bg", lg->adapt);
	set_float(e, "content_over", lg->content);
	vec2_set(&v, (float)cw, (float)ch);
	gs_effect_set_vec2(gs_effect_get_param_by_name(e, "scene_size"), &v);
	set_float(e, "px_scale", px_scale);
	set_float(e, "elapsed_time", lg->elapsed);
	set_float(e, "blur_radius", lg->blur_radius);
	set_float(e, "bezel", lg->bezel);
	set_float(e, "refraction", lg->refraction);
	set_float(e, "magnification", lg->magnification);
	set_float(e, "dispersion", lg->dispersion);
	set_float(e, "saturation_amount", lg->saturation);
	gs_effect_set_vec4(gs_effect_get_param_by_name(e, "tint_color"), &lg->tint_color);
	set_float(e, "tint_amount", lg->tint_amount);
	set_float(e, "tint_edge", lg->tint_edge);
	set_float(e, "tint_mode", lg->tint_mode);
	gs_effect_set_vec4(gs_effect_get_param_by_name(e, "tint_color2"), &lg->tint_color2);
	set_float(e, "tint_angle", lg->tint_angle);
	set_float(e, "tint_speed", lg->tint_speed);
	struct vec2 tcen;
	vec2_set(&tcen, lg->tint_cx, lg->tint_cy);
	gs_effect_set_vec2(gs_effect_get_param_by_name(e, "tint_center"), &tcen);
	set_float(e, "tint_scale", lg->tint_size);
	set_float(e, "highlight", lg->highlight);
	set_float(e, "light_angle", lg->light_angle);
	set_float(e, "light_speed", lg->light_speed);
	set_float(e, "back_light", lg->back_light);
	set_float(e, "bezel_profile", lg->bezel_profile);
	set_float(e, "frost_amount", lg->frost);
	set_float(e, "liquid_wave", lg->wave);
	set_float(e, "liquid_speed", lg->wave_speed);
	gs_effect_set_bool(gs_effect_get_param_by_name(e, "smooth_bevel"), lg->smooth_bevel);

	gs_blend_state_push();
	gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
	obs_source_process_filter_end(lg->context, e, w + 2 * mg, h + 2 * mg);
	gs_blend_state_pop();
}

// ---------------------------------------------------------------------------------- propiedades

static bool add_scene_cb(void *param, obs_source_t *source)
{
	if (obs_source_is_group(source))
		return true;
	obs_property_list_add_string(param, obs_source_get_name(source), obs_source_get_name(source));
	return true;
}

static void slider(obs_properties_t *props, const char *name, const char *text, double min, double max, double step)
{
	obs_properties_add_float_slider(props, name, obs_module_text(text), min, max, step);
}

// Muestra solo lo que usa el tipo de tinte: segundo color, centro y tamaño con los degradados;
// ángulo y giro con el lineal
static bool tint_mode_modified(obs_properties_t *props, obs_property_t *p, obs_data_t *settings)
{
	UNUSED_PARAMETER(p);
	long long mode = obs_data_get_int(settings, S_TINT_MODE);
	obs_property_set_visible(obs_properties_get(props, S_TINT_COLOR2), mode != 0);
	obs_property_set_visible(obs_properties_get(props, S_TINT_ANGLE), mode == 1);
	obs_property_set_visible(obs_properties_get(props, S_TINT_SPEED), mode == 1);
	obs_property_set_visible(obs_properties_get(props, S_TINT_CX), mode != 0);
	obs_property_set_visible(obs_properties_get(props, S_TINT_CY), mode != 0);
	obs_property_set_visible(obs_properties_get(props, S_TINT_SIZE), mode != 0);
	return true;
}

static obs_properties_t *lg_properties(void *data)
{
	UNUSED_PARAMETER(data);
	obs_properties_t *props = obs_properties_create();

	obs_property_t *p = obs_properties_add_list(props, S_SCENE, obs_module_text("Scene"), OBS_COMBO_TYPE_LIST,
						    OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(p, obs_module_text("Scene.Auto"), "");
	obs_enum_scenes(add_scene_cb, p);
	obs_property_set_long_description(p, obs_module_text("Scene.Help"));

	slider(props, S_BLUR, "Blur", 0.0, 40.0, 0.5);
	slider(props, S_BEZEL, "Bezel", 1.0, 120.0, 1.0);
	slider(props, S_REFRACTION, "Refraction", -150.0, 150.0, 1.0);
	slider(props, S_MAGNIFICATION, "Magnification", 0.8, 1.5, 0.01);
	slider(props, S_DISPERSION, "Dispersion", 0.0, 1.0, 0.01);
	slider(props, S_SATURATION, "Saturation", 0.0, 2.0, 0.01);
	obs_property_t *mode = obs_properties_add_list(props, S_TINT_MODE, obs_module_text("TintMode"),
						       OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(mode, obs_module_text("TintMode.Solid"), 0);
	obs_property_list_add_int(mode, obs_module_text("TintMode.Linear"), 1);
	obs_property_list_add_int(mode, obs_module_text("TintMode.Radial"), 2);
	obs_property_set_modified_callback(mode, tint_mode_modified);
	obs_properties_add_color_alpha(props, S_TINT_COLOR, obs_module_text("TintColor"));
	obs_properties_add_color_alpha(props, S_TINT_COLOR2, obs_module_text("TintColor2"));
	slider(props, S_TINT_ANGLE, "TintAngle", 0.0, 360.0, 1.0);
	slider(props, S_TINT_SPEED, "TintSpeed", -180.0, 180.0, 1.0);
	slider(props, S_TINT_CX, "TintCenterX", -50.0, 150.0, 1.0);
	slider(props, S_TINT_CY, "TintCenterY", -50.0, 150.0, 1.0);
	slider(props, S_TINT_SIZE, "TintSize", 5.0, 300.0, 1.0);
	slider(props, S_TINT_AMOUNT, "TintAmount", 0.0, 1.0, 0.01);
	slider(props, S_TINT_EDGE, "TintEdge", 0.0, 1.0, 0.01);
	slider(props, S_ADAPT, "AdaptBg", 0.0, 1.0, 0.01);
	obs_property_set_long_description(obs_properties_get(props, S_ADAPT), obs_module_text("AdaptBg.Help"));
	slider(props, S_HIGHLIGHT, "Highlight", 0.0, 2.0, 0.01);
	slider(props, S_LIGHT_ANGLE, "LightAngle", 0.0, 360.0, 1.0);
	slider(props, S_LIGHT_SPEED, "LightSpeed", -180.0, 180.0, 1.0);
	slider(props, S_BACK_LIGHT, "BackLight", 0.0, 1.0, 0.01);
	slider(props, S_RIM_LINE, "RimLine", 0.0, 1.0, 0.01);
	slider(props, S_BEZEL_PROFILE, "BezelProfile", 0.0, 2.0, 0.01);
	slider(props, S_FROST, "Frost", 0.0, 1.0, 0.01);
	slider(props, S_WAVE, "Wave", 0.0, 30.0, 0.5);
	slider(props, S_WAVE_SPEED, "WaveSpeed", 0.0, 10.0, 0.1);
	obs_properties_add_bool(props, S_SMOOTH_BEVEL, obs_module_text("SmoothBevel"));
	slider(props, S_SHADOW, "Shadow", 0.0, 1.0, 0.01);
	slider(props, S_SHADOW_SIZE, "ShadowSize", 1.0, 120.0, 0.5);
	obs_property_set_long_description(obs_properties_get(props, S_SHADOW), obs_module_text("Shadow.Help"));
	slider(props, S_CONTENT, "ContentOver", 0.0, 1.0, 0.01);
	obs_property_set_long_description(obs_properties_get(props, S_CONTENT), obs_module_text("ContentOver.Help"));
	return props;
}

static void lg_defaults(obs_data_t *settings)
{
	obs_data_set_default_string(settings, S_SCENE, "");
	obs_data_set_default_double(settings, S_BLUR, 10.0);
	obs_data_set_default_double(settings, S_BEZEL, 30.0);
	obs_data_set_default_double(settings, S_REFRACTION, 45.0);
	obs_data_set_default_double(settings, S_MAGNIFICATION, 1.0);
	obs_data_set_default_double(settings, S_DISPERSION, 0.25);
	obs_data_set_default_double(settings, S_SATURATION, 1.3);
	obs_data_set_default_int(settings, S_TINT_COLOR, 0xFFFFFFFF);
	obs_data_set_default_double(settings, S_TINT_AMOUNT, 0.12);
	obs_data_set_default_double(settings, S_TINT_EDGE, 0.0);
	obs_data_set_default_int(settings, S_TINT_MODE, 0);
	obs_data_set_default_int(settings, S_TINT_COLOR2, 0xFFFF9A4A);
	obs_data_set_default_double(settings, S_TINT_ANGLE, 0.0);
	obs_data_set_default_double(settings, S_TINT_SPEED, 0.0);
	obs_data_set_default_double(settings, S_TINT_CX, 50.0);
	obs_data_set_default_double(settings, S_TINT_CY, 50.0);
	obs_data_set_default_double(settings, S_TINT_SIZE, 100.0);
	obs_data_set_default_double(settings, S_HIGHLIGHT, 0.8);
	obs_data_set_default_double(settings, S_LIGHT_ANGLE, 135.0);
	obs_data_set_default_double(settings, S_LIGHT_SPEED, 0.0);
	obs_data_set_default_double(settings, S_BACK_LIGHT, 0.4);
	obs_data_set_default_double(settings, S_BEZEL_PROFILE, 0.0);
	obs_data_set_default_double(settings, S_FROST, 0.0);
	obs_data_set_default_double(settings, S_WAVE, 0.0);
	obs_data_set_default_double(settings, S_WAVE_SPEED, 1.5);
	obs_data_set_default_bool(settings, S_SMOOTH_BEVEL, true);
	obs_data_set_default_double(settings, S_RIM_LINE, 0.0);
	obs_data_set_default_double(settings, S_SHADOW, 0.0);
	obs_data_set_default_double(settings, S_SHADOW_SIZE, 24.0);
	obs_data_set_default_double(settings, S_ADAPT, 0.0);
	obs_data_set_default_double(settings, S_CONTENT, 0.0);
}

struct obs_source_info live_glass_filter = {
	.id = "live_glass_filter",
	.type = OBS_SOURCE_TYPE_FILTER,
	.output_flags = OBS_SOURCE_VIDEO,
	.get_name = lg_get_name,
	.create = lg_create,
	.destroy = lg_destroy,
	.update = lg_update,
	.get_defaults = lg_defaults,
	.get_properties = lg_properties,
	.video_tick = lg_tick,
	.video_render = lg_render,
	.get_width = lg_get_width,
	.get_height = lg_get_height,
};

/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

struct wl_display;
struct wl_surface;
typedef struct Engine Engine;

/* A JSON object: with "event" if something has just happened, or else with what has changed. Called from
   a thread of the engine; the text is only valid inside. */
typedef void (*EngineTell)(void *data, const char *message);

/* A small picture of the film: red, green, blue and nothing, in four bytes, without gaps between the lines.
   `file`: where it has to be kept, as a JPEG, or empty if it is for the seek bar. Also from a thread of the
   engine, and all of it only valid inside. */
typedef void (*EngineGive)(void *data, const char *file, const unsigned char *pixels, int width, int height);

/* The film goes in a surface under `parent`; both must outlive the engine. `options`: "name=value", of mpv,
   over everything that is in the settings. Null if it cannot be. It needs the locale for numbers to be C. */
Engine *engine_create(struct wl_display *display, struct wl_surface *parent, const char *const *options, size_t count, EngineTell tell,
                      EngineGive give, void *data);
void engine_destroy(Engine *engine);

/* What is wanted, as a JSON object like {"do": "open", "paths": […]}. They all are in engine/src/request.rs. */
void engine_ask(Engine *engine, const char *request);

/* First in the window's coordinates and then in pixels. `radius`: of the round corners, in the window's coordinates. */
void engine_resize(Engine *engine, int width, int height, int pixelWidth, int pixelHeight, bool fullScreen, int radius);
/* `sibling` is another surface in the same parent. It is seen when the parent is painted again. */
void engine_place_below(Engine *engine, struct wl_surface *sibling);

#ifdef __cplusplus
}
#endif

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

/* A JSON object with what has changed. Called from a thread of the engine; the text is only valid inside. */
typedef void (*EngineTell)(void *data, const char *message);

/* The film goes in a surface under `parent`; both must outlive the engine. `options`: "name=value", of mpv.
   Null if it cannot be. It needs the locale for numbers to be C. */
Engine *engine_create(struct wl_display *display, struct wl_surface *parent, const char *const *options, size_t count, EngineTell tell, void *data);
void engine_destroy(Engine *engine);

void engine_load(Engine *engine, const char *path);
void engine_command(Engine *engine, const char *const *arguments, size_t count);

/* First in the window's coordinates and then in pixels. */
void engine_resize(Engine *engine, int width, int height, int pixelWidth, int pixelHeight, bool fullScreen);
/* `sibling` is another surface in the same parent. It is seen when the parent is painted again. */
void engine_place_below(Engine *engine, struct wl_surface *sibling);

/* The next frame as the compositor gets it, as a PPM of 10 bits. When done, tells {"captured": path}. */
void engine_capture(Engine *engine, const char *path);
/* How the playback of these seconds goes, after a few to settle, as JSON. Tells {"measured": path}. */
void engine_measure(Engine *engine, double seconds, const char *path);

#ifdef __cplusplus
}
#endif

// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "fidelity.h"

#include <QRgb>
#include <QString>

#include <memory>
#include <optional>

struct wl_buffer;
struct wl_display;
struct wl_surface;

/** Queries Plasma's kde-output-device-v2 protocol for screen HDR, colour profile, modes, and bits. */
class Screens
{
public:
    explicit Screens(wl_display *display);
    ~Screens();
    Screens(const Screens &) = delete;
    Screens &operator=(const Screens &) = delete;

    bool valid() const;
    std::optional<ScreenInfo> find(const QString &name);

    struct Impl;

private:
    std::unique_ptr<Impl> m_impl;
};

/** Uses idle-inhibit-unstable-v1 to keep the display awake while a video is playing. */
class Awake
{
public:
    Awake(wl_display *display, wl_surface *window);
    ~Awake();
    Awake(const Awake &) = delete;
    Awake &operator=(const Awake &) = delete;

    void keep(bool awake);

    struct Impl;

private:
    std::unique_ptr<Impl> m_impl;
};

/**
 * One pixel, of one colour, for a whole surface: what is painted in one as big as a 4K screen takes 33 MiB, and often twice.
 * It counts on Qt having told the size of the surface with wp_viewport, as it does where there are fractional scales.
 */
class PlainPixel
{
public:
    PlainPixel(wl_display *display, QRgb colour);
    ~PlainPixel();
    PlainPixel(const PlainPixel &) = delete;
    PlainPixel &operator=(const PlainPixel &) = delete;

    /** Without it the surface has to be painted. */
    bool valid() const
    {
        return m_buffer;
    }
    void fill(wl_surface *surface) const;

private:
    wl_buffer *m_buffer = nullptr;
};

/** For what waits for its parent, such as the order of the surfaces inside, without painting it again. */
void commit(wl_surface *surface);

/**
 * Toggles "keep above" via Plasma's org-kde-plasma-window-management protocol.
 * Returns the new keep-above state, or an error string on failure.
 */
std::optional<bool> toggleOnTop(wl_display *display, QString *errorOut = nullptr);

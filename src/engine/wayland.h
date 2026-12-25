// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "fidelity.h"

#include <QString>

#include <memory>
#include <optional>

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
 * Toggles "keep above" via Plasma's org-kde-plasma-window-management protocol.
 * Returns the new keep-above state, or an error string on failure.
 */
std::optional<bool> toggleOnTop(wl_display *display, QString *errorOut = nullptr);

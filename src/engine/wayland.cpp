// SPDX-License-Identifier: GPL-3.0-or-later
#include "wayland.h"

#include "idle-inhibit-unstable-v1-client-protocol.h"
#include "kde-output-device-v2-client-protocol.h"
#include "plasma-window-management-client-protocol.h"
#include "single-pixel-buffer-v1-client-protocol.h"

#include <wayland-client.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <unistd.h>
#include <utility>
#include <vector>

using namespace Qt::StringLiterals;

namespace
{
template<typename... Args>
void noop(Args...)
{
}

constexpr uint32_t KeepAbove = 0x10;
constexpr uint32_t KeepBelow = 0x20;
}

// ---------- Screens (kde_output_device_v2) ----------

struct Screens::Impl {
    struct KnownDevice {
        kde_output_device_v2 *device = nullptr;
        ScreenInfo screen;
        std::vector<kde_output_device_mode_v2 *> modes;
        kde_output_device_mode_v2 *current = nullptr;
        std::array<std::optional<uint32_t>, 2> source{};
        std::array<QString, 2> files{};
    };

    wl_display *display = nullptr;
    wl_event_queue *queue = nullptr;
    wl_display *wrapper = nullptr;
    wl_registry *registry = nullptr;
    kde_output_device_registry_v2 *outputRegistry = nullptr;
    std::vector<KnownDevice> devices;
    std::vector<std::pair<kde_output_device_mode_v2 *, ScreenMode>> modes;

    ~Impl()
    {
        for (auto &[mode, _] : modes) {
            if (mode) {
                kde_output_device_mode_v2_release(mode);
            }
        }
        for (auto &dev : devices) {
            if (dev.device) {
                kde_output_device_v2_release(dev.device);
            }
        }
        if (outputRegistry) {
            kde_output_device_registry_v2_stop(outputRegistry);
            kde_output_device_registry_v2_destroy(outputRegistry);
        }
        if (registry) {
            wl_registry_destroy(registry);
        }
        if (wrapper) {
            wl_proxy_wrapper_destroy(wrapper);
        }
        if (queue) {
            wl_event_queue_destroy(queue);
        }
    }

    KnownDevice *findDevice(kde_output_device_v2 *dev)
    {
        for (auto &k : devices) {
            if (k.device == dev) {
                return &k;
            }
        }
        return nullptr;
    }

    ScreenMode *findMode(kde_output_device_mode_v2 *mode)
    {
        for (auto &[ptr, m] : modes) {
            if (ptr == mode) {
                return &m;
            }
        }
        return nullptr;
    }
};

namespace
{
const kde_output_device_mode_v2_listener s_modeListener = {
    .size =
        [](void *data, kde_output_device_mode_v2 *mode, int32_t width, int32_t height) {
            if (auto *m = static_cast<Screens::Impl *>(data)->findMode(mode)) {
                m->width = width;
                m->height = height;
            }
        },
    .refresh =
        [](void *data, kde_output_device_mode_v2 *mode, int32_t refresh) {
            if (auto *m = static_cast<Screens::Impl *>(data)->findMode(mode)) {
                m->rate = static_cast<double>(refresh) / 1000.0;
            }
        },
    .preferred = noop<void *, kde_output_device_mode_v2 *>,
    .removed =
        [](void *data, kde_output_device_mode_v2 *mode) {
            auto *impl = static_cast<Screens::Impl *>(data);
            std::erase_if(impl->modes, [&](const auto &pair) {
                return pair.first == mode;
            });
            for (auto &dev : impl->devices) {
                std::erase(dev.modes, mode);
                if (dev.current == mode) {
                    dev.current = nullptr;
                }
            }
            kde_output_device_mode_v2_release(mode);
        },
    .flags = noop<void *, kde_output_device_mode_v2 *, uint32_t>,
    .cvt = noop<void *,
                kde_output_device_mode_v2 *,
                uint32_t,
                uint32_t,
                uint32_t,
                uint32_t,
                uint32_t,
                uint32_t,
                uint32_t,
                uint32_t,
                uint32_t,
                uint32_t,
                uint32_t,
                uint32_t>,
};

const kde_output_device_v2_listener s_deviceListener = {
    .geometry =
        [](void *data, kde_output_device_v2 *dev, int32_t, int32_t, int32_t, int32_t, int32_t, const char *make, const char *model, int32_t) {
            if (auto *k = static_cast<Screens::Impl *>(data)->findDevice(dev)) {
                k->screen.model = u"%1 %2"_s.arg(QString::fromUtf8(make ? make : ""), QString::fromUtf8(model ? model : "")).trimmed();
            }
        },
    .current_mode =
        [](void *data, kde_output_device_v2 *dev, kde_output_device_mode_v2 *mode) {
            if (auto *k = static_cast<Screens::Impl *>(data)->findDevice(dev)) {
                k->current = mode;
            }
        },
    .mode =
        [](void *data, kde_output_device_v2 *dev, kde_output_device_mode_v2 *mode) {
            auto *impl = static_cast<Screens::Impl *>(data);
            if (auto *k = impl->findDevice(dev)) {
                impl->modes.emplace_back(mode, ScreenMode{});
                k->modes.push_back(mode);
                kde_output_device_mode_v2_add_listener(mode, &s_modeListener, impl);
            }
        },
    .done = noop<void *, kde_output_device_v2 *>,
    .scale = noop<void *, kde_output_device_v2 *, wl_fixed_t>,
    .edid = noop<void *, kde_output_device_v2 *, const char *>,
    .enabled = noop<void *, kde_output_device_v2 *, int32_t>,
    .uuid = noop<void *, kde_output_device_v2 *, const char *>,
    .serial_number = noop<void *, kde_output_device_v2 *, const char *>,
    .eisa_id = noop<void *, kde_output_device_v2 *, const char *>,
    .capabilities =
        [](void *data, kde_output_device_v2 *dev, uint32_t flags) {
            if (auto *k = static_cast<Screens::Impl *>(data)->findDevice(dev)) {
                k->screen.canHdr = (flags & KDE_OUTPUT_DEVICE_V2_CAPABILITY_HIGH_DYNAMIC_RANGE) != 0;
            }
        },
    .overscan = noop<void *, kde_output_device_v2 *, uint32_t>,
    .vrr_policy = noop<void *, kde_output_device_v2 *, uint32_t>,
    .rgb_range = noop<void *, kde_output_device_v2 *, uint32_t>,
    .name =
        [](void *data, kde_output_device_v2 *dev, const char *name) {
            if (auto *k = static_cast<Screens::Impl *>(data)->findDevice(dev)) {
                k->screen.name = QString::fromUtf8(name ? name : "");
            }
        },
    .high_dynamic_range =
        [](void *data, kde_output_device_v2 *dev, uint32_t enabled) {
            if (auto *k = static_cast<Screens::Impl *>(data)->findDevice(dev)) {
                k->screen.hdr = enabled != 0;
            }
        },
    .sdr_brightness =
        [](void *data, kde_output_device_v2 *dev, uint32_t brightness) {
            if (auto *k = static_cast<Screens::Impl *>(data)->findDevice(dev)) {
                k->screen.white = static_cast<double>(brightness);
            }
        },
    .wide_color_gamut = noop<void *, kde_output_device_v2 *, uint32_t>,
    .auto_rotate_policy = noop<void *, kde_output_device_v2 *, uint32_t>,
    .icc_profile_path =
        [](void *data, kde_output_device_v2 *dev, const char *path) {
            if (auto *k = static_cast<Screens::Impl *>(data)->findDevice(dev)) {
                k->files[0] = QString::fromUtf8(path ? path : "");
            }
        },
    .brightness_metadata =
        [](void *data, kde_output_device_v2 *dev, uint32_t maxPeak, uint32_t, uint32_t) {
            if (auto *k = static_cast<Screens::Impl *>(data)->findDevice(dev)) {
                k->screen.peak = static_cast<double>(maxPeak);
            }
        },
    .brightness_overrides = noop<void *, kde_output_device_v2 *, int32_t, int32_t, int32_t>,
    .sdr_gamut_wideness = noop<void *, kde_output_device_v2 *, uint32_t>,
    .color_profile_source =
        [](void *data, kde_output_device_v2 *dev, uint32_t source) {
            if (auto *k = static_cast<Screens::Impl *>(data)->findDevice(dev)) {
                k->source[0] = source;
            }
        },
    .brightness = noop<void *, kde_output_device_v2 *, uint32_t>,
    .color_power_tradeoff = noop<void *, kde_output_device_v2 *, uint32_t>,
    .dimming = noop<void *, kde_output_device_v2 *, uint32_t>,
    .replication_source = noop<void *, kde_output_device_v2 *, const char *>,
    .ddc_ci_allowed = noop<void *, kde_output_device_v2 *, uint32_t>,
    .max_bits_per_color =
        [](void *data, kde_output_device_v2 *dev, uint32_t maxBpc) {
            if (auto *k = static_cast<Screens::Impl *>(data)->findDevice(dev)) {
                k->screen.bits = maxBpc;
            }
        },
    .max_bits_per_color_range = noop<void *, kde_output_device_v2 *, uint32_t, uint32_t>,
    .automatic_max_bits_per_color_limit = noop<void *, kde_output_device_v2 *, uint32_t>,
    .edr_policy = noop<void *, kde_output_device_v2 *, uint32_t>,
    .sharpness = noop<void *, kde_output_device_v2 *, uint32_t>,
    .priority = noop<void *, kde_output_device_v2 *, uint32_t>,
    .auto_brightness = noop<void *, kde_output_device_v2 *, uint32_t>,
    .removed =
        [](void *data, kde_output_device_v2 *dev) {
            auto *impl = static_cast<Screens::Impl *>(data);
            std::erase_if(impl->devices, [&](const auto &k) {
                return k.device == dev;
            });
            kde_output_device_v2_release(dev);
        },
    .hdr_icc_profile_path =
        [](void *data, kde_output_device_v2 *dev, const char *path) {
            if (auto *k = static_cast<Screens::Impl *>(data)->findDevice(dev)) {
                k->files[1] = QString::fromUtf8(path ? path : "");
            }
        },
    .hdr_color_profile_source =
        [](void *data, kde_output_device_v2 *dev, uint32_t source) {
            if (auto *k = static_cast<Screens::Impl *>(data)->findDevice(dev)) {
                k->source[1] = source;
            }
        },
    .abm_level = noop<void *, kde_output_device_v2 *, uint32_t>,
};

const kde_output_device_registry_v2_listener s_outputRegistryListener = {
    .finished = noop<void *, kde_output_device_registry_v2 *>,
    .output =
        [](void *data, kde_output_device_registry_v2 *, kde_output_device_v2 *output) {
            auto *impl = static_cast<Screens::Impl *>(data);
            Screens::Impl::KnownDevice dev;
            dev.device = output;
            impl->devices.push_back(std::move(dev));
            kde_output_device_v2_add_listener(output, &s_deviceListener, impl);
        },
};

const wl_registry_listener s_screensRegistryListener = {
    .global =
        [](void *data, wl_registry *reg, uint32_t name, const char *iface, uint32_t ver) {
            auto *impl = static_cast<Screens::Impl *>(data);
            if (!impl->outputRegistry && std::strcmp(iface, kde_output_device_registry_v2_interface.name) == 0 && ver >= 21) {
                const uint32_t bindVer = std::min<uint32_t>(ver, 26);
                impl->outputRegistry =
                    static_cast<kde_output_device_registry_v2 *>(wl_registry_bind(reg, name, &kde_output_device_registry_v2_interface, bindVer));
                kde_output_device_registry_v2_add_listener(impl->outputRegistry, &s_outputRegistryListener, impl);
            }
        },
    .global_remove = noop<void *, wl_registry *, uint32_t>,
};
}

Screens::Screens(wl_display *display)
    : m_impl(std::make_unique<Impl>())
{
    if (!display) {
        return;
    }
    m_impl->display = display;
    m_impl->queue = wl_display_create_queue_with_name(display, "mediaplayer screens");
    if (!m_impl->queue) {
        return;
    }
    m_impl->wrapper = static_cast<wl_display *>(wl_proxy_create_wrapper(display));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(m_impl->wrapper), m_impl->queue);
    m_impl->registry = wl_display_get_registry(m_impl->wrapper);
    wl_registry_add_listener(m_impl->registry, &s_screensRegistryListener, m_impl.get());
    wl_display_roundtrip_queue(display, m_impl->queue);
    if (m_impl->outputRegistry) {
        wl_display_roundtrip_queue(display, m_impl->queue);
        wl_display_roundtrip_queue(display, m_impl->queue);
    }
}

Screens::~Screens() = default;

bool Screens::valid() const
{
    return m_impl && m_impl->outputRegistry != nullptr;
}

std::optional<ScreenInfo> Screens::find(const QString &name)
{
    if (!valid()) {
        return std::nullopt;
    }
    wl_display_dispatch_queue_pending(m_impl->display, m_impl->queue);
    for (const auto &known : m_impl->devices) {
        if (known.screen.name != name) {
            continue;
        }
        const auto profile = [&](size_t idx) {
            if (known.source[idx] == KDE_OUTPUT_DEVICE_V2_COLOR_PROFILE_SOURCE_ICC) {
                return ColorProfile::fromFile(known.files[idx]);
            }
            if (known.source[idx] == KDE_OUTPUT_DEVICE_V2_COLOR_PROFILE_SOURCE_EDID) {
                return ColorProfile::maker();
            }
            return ColorProfile::assumed();
        };
        ScreenInfo info = known.screen;
        if (known.current) {
            if (auto *m = m_impl->findMode(known.current)) {
                info.mode = *m;
            }
        }
        info.modes.clear();
        for (auto *modePtr : known.modes) {
            if (auto *m = m_impl->findMode(modePtr)) {
                info.modes.push_back(*m);
            }
        }
        info.profile = profile(0);
        info.hdrProfile = profile(1);
        return info;
    }
    return std::nullopt;
}

// ---------- Awake (zwp_idle_inhibit_manager_v1) ----------

struct Awake::Impl {
    wl_display *display = nullptr;
    wl_surface *window = nullptr;
    wl_event_queue *queue = nullptr;
    wl_display *wrapper = nullptr;
    wl_registry *registry = nullptr;
    zwp_idle_inhibit_manager_v1 *manager = nullptr;
    zwp_idle_inhibitor_v1 *inhibitor = nullptr;

    ~Impl()
    {
        if (inhibitor) {
            zwp_idle_inhibitor_v1_destroy(inhibitor);
        }
        if (manager) {
            zwp_idle_inhibit_manager_v1_destroy(manager);
        }
        if (registry) {
            wl_registry_destroy(registry);
        }
        if (wrapper) {
            wl_proxy_wrapper_destroy(wrapper);
        }
        if (queue) {
            wl_event_queue_destroy(queue);
        }
        if (display) {
            wl_display_flush(display);
        }
    }
};

namespace
{
const wl_registry_listener s_awakeRegistryListener = {
    .global =
        [](void *data, wl_registry *reg, uint32_t name, const char *iface, uint32_t) {
            auto *impl = static_cast<Awake::Impl *>(data);
            if (!impl->manager && std::strcmp(iface, zwp_idle_inhibit_manager_v1_interface.name) == 0) {
                impl->manager = static_cast<zwp_idle_inhibit_manager_v1 *>(wl_registry_bind(reg, name, &zwp_idle_inhibit_manager_v1_interface, 1));
            }
        },
    .global_remove = noop<void *, wl_registry *, uint32_t>,
};
}

Awake::Awake(wl_display *display, wl_surface *window)
    : m_impl(std::make_unique<Impl>())
{
    if (!display || !window) {
        return;
    }
    m_impl->display = display;
    m_impl->window = window;
    m_impl->queue = wl_display_create_queue_with_name(display, "mediaplayer awake");
    if (!m_impl->queue) {
        return;
    }
    m_impl->wrapper = static_cast<wl_display *>(wl_proxy_create_wrapper(display));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(m_impl->wrapper), m_impl->queue);
    m_impl->registry = wl_display_get_registry(m_impl->wrapper);
    wl_registry_add_listener(m_impl->registry, &s_awakeRegistryListener, m_impl.get());
    wl_display_roundtrip_queue(display, m_impl->queue);
}

Awake::~Awake() = default;

void Awake::keep(bool awake)
{
    if (!m_impl || !m_impl->manager) {
        return;
    }
    if (awake == (m_impl->inhibitor != nullptr)) {
        return;
    }
    if (m_impl->inhibitor) {
        zwp_idle_inhibitor_v1_destroy(m_impl->inhibitor);
        m_impl->inhibitor = nullptr;
    }
    if (awake) {
        m_impl->inhibitor = zwp_idle_inhibit_manager_v1_create_inhibitor(m_impl->manager, m_impl->window);
    }
    wl_display_flush(m_impl->display);
}

// ---------- PlainPixel (wp_single_pixel_buffer_v1) ----------

PlainPixel::PlainPixel(wl_display *display, QRgb colour)
{
    struct Found {
        wp_single_pixel_buffer_manager_v1 *manager = nullptr;
        bool viewporter = false;
        bool fractional = false;
    } found;
    static const wl_registry_listener listener = {
        .global =
            [](void *data, wl_registry *registry, uint32_t name, const char *interface, uint32_t) {
                auto *f = static_cast<Found *>(data);
                if (std::strcmp(interface, wp_single_pixel_buffer_manager_v1_interface.name) == 0) {
                    f->manager =
                        static_cast<wp_single_pixel_buffer_manager_v1 *>(wl_registry_bind(registry, name, &wp_single_pixel_buffer_manager_v1_interface, 1));
                } else if (std::strcmp(interface, "wp_viewporter") == 0) {
                    f->viewporter = true;
                } else if (std::strcmp(interface, "wp_fractional_scale_manager_v1") == 0) {
                    f->fractional = true;
                }
            },
        .global_remove = noop<void *, wl_registry *, uint32_t>,
    };

    wl_event_queue *queue = wl_display_create_queue(display);
    auto *wrapper = static_cast<wl_display *>(wl_proxy_create_wrapper(display));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(wrapper), queue);
    wl_registry *registry = wl_display_get_registry(wrapper);
    wl_proxy_wrapper_destroy(wrapper);
    wl_registry_add_listener(registry, &listener, &found);
    wl_display_roundtrip_queue(display, queue);
    if (found.manager) {
        if (found.viewporter && found.fractional) {
            // From 255 to all the bits.
            constexpr uint32_t part = UINT32_MAX / 255;
            m_buffer = wp_single_pixel_buffer_manager_v1_create_u32_rgba_buffer(found.manager,
                                                                                qRed(colour) * part,
                                                                                qGreen(colour) * part,
                                                                                qBlue(colour) * part,
                                                                                UINT32_MAX);
            // It outlives this queue. Nobody listens to when it is let go: it never changes.
            wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(m_buffer), nullptr);
        }
        wp_single_pixel_buffer_manager_v1_destroy(found.manager);
    }
    wl_registry_destroy(registry);
    wl_event_queue_destroy(queue);
}

PlainPixel::~PlainPixel()
{
    if (m_buffer) {
        wl_buffer_destroy(m_buffer);
    }
}

void PlainPixel::fill(wl_surface *surface) const
{
    wl_surface_attach(surface, m_buffer, 0, 0);
    wl_surface_damage_buffer(surface, 0, 0, INT32_MAX, INT32_MAX);
    wl_surface_commit(surface);
}

void commit(wl_surface *surface)
{
    wl_surface_commit(surface);
}

// ---------- toggleOnTop (org_kde_plasma_window_management) ----------

std::optional<bool> toggleOnTop(wl_display *display, QString *errorOut)
{
    if (!display) {
        if (errorOut) {
            *errorOut = u"no Wayland display"_s;
        }
        return std::nullopt;
    }
    struct WindowEntry {
        org_kde_plasma_window *window = nullptr;
        uint32_t pid = 0;
        uint32_t state = 0;
    };
    struct Context {
        org_kde_plasma_window_management *manager = nullptr;
        std::vector<WindowEntry> windows;
    } ctx;

    static const org_kde_plasma_window_listener windowListener = {
        .title_changed = noop<void *, org_kde_plasma_window *, const char *>,
        .app_id_changed = noop<void *, org_kde_plasma_window *, const char *>,
        .state_changed =
            [](void *data, org_kde_plasma_window *win, uint32_t flags) {
                for (auto &w : static_cast<Context *>(data)->windows) {
                    if (w.window == win) {
                        w.state = flags;
                        break;
                    }
                }
            },
        .virtual_desktop_changed = noop<void *, org_kde_plasma_window *, int32_t>,
        .themed_icon_name_changed = noop<void *, org_kde_plasma_window *, const char *>,
        .unmapped = noop<void *, org_kde_plasma_window *>,
        .initial_state = noop<void *, org_kde_plasma_window *>,
        .parent_window = noop<void *, org_kde_plasma_window *, org_kde_plasma_window *>,
        .geometry = noop<void *, org_kde_plasma_window *, int32_t, int32_t, uint32_t, uint32_t>,
        .icon_changed = noop<void *, org_kde_plasma_window *>,
        .pid_changed =
            [](void *data, org_kde_plasma_window *win, uint32_t pid) {
                for (auto &w : static_cast<Context *>(data)->windows) {
                    if (w.window == win) {
                        w.pid = pid;
                        break;
                    }
                }
            },
        .virtual_desktop_entered = noop<void *, org_kde_plasma_window *, const char *>,
        .virtual_desktop_left = noop<void *, org_kde_plasma_window *, const char *>,
        .application_menu = noop<void *, org_kde_plasma_window *, const char *, const char *>,
        .activity_entered = noop<void *, org_kde_plasma_window *, const char *>,
        .activity_left = noop<void *, org_kde_plasma_window *, const char *>,
        .resource_name_changed = noop<void *, org_kde_plasma_window *, const char *>,
        .client_geometry = noop<void *, org_kde_plasma_window *, int32_t, int32_t, uint32_t, uint32_t>,
    };

    static const org_kde_plasma_window_management_listener mgmtListener = {
        .show_desktop_changed = noop<void *, org_kde_plasma_window_management *, uint32_t>,
        .window = noop<void *, org_kde_plasma_window_management *, uint32_t>,
        .stacking_order_changed = noop<void *, org_kde_plasma_window_management *, wl_array *>,
        .stacking_order_uuid_changed = noop<void *, org_kde_plasma_window_management *, const char *>,
        .window_with_uuid =
            [](void *data, org_kde_plasma_window_management *mgr, uint32_t, const char *uuid) {
                auto *c = static_cast<Context *>(data);
                org_kde_plasma_window *w = org_kde_plasma_window_management_get_window_by_uuid(mgr, uuid);
                if (w) {
                    c->windows.push_back(WindowEntry{w, 0, 0});
                    org_kde_plasma_window_add_listener(w, &windowListener, c);
                }
            },
        .stacking_order_changed_2 = noop<void *, org_kde_plasma_window_management *>,
    };

    static const wl_registry_listener regListener = {
        .global =
            [](void *data, wl_registry *reg, uint32_t name, const char *iface, uint32_t ver) {
                auto *c = static_cast<Context *>(data);
                if (!c->manager && std::strcmp(iface, org_kde_plasma_window_management_interface.name) == 0 && ver >= 13) {
                    const uint32_t bindVer = std::min<uint32_t>(ver, 16);
                    c->manager =
                        static_cast<org_kde_plasma_window_management *>(wl_registry_bind(reg, name, &org_kde_plasma_window_management_interface, bindVer));
                    org_kde_plasma_window_management_add_listener(c->manager, &mgmtListener, c);
                }
            },
        .global_remove = noop<void *, wl_registry *, uint32_t>,
    };

    wl_event_queue *queue = wl_display_create_queue_with_name(display, "mediaplayer on-top");
    auto *wrapper = static_cast<wl_display *>(wl_proxy_create_wrapper(display));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(wrapper), queue);
    wl_registry *registry = wl_display_get_registry(wrapper);
    wl_registry_add_listener(registry, &regListener, &ctx);

    wl_display_roundtrip_queue(display, queue);
    if (ctx.manager) {
        wl_display_roundtrip_queue(display, queue);
        wl_display_roundtrip_queue(display, queue);
    }

    const uint32_t myPid = static_cast<uint32_t>(::getpid());
    std::optional<bool> result;
    for (const auto &w : ctx.windows) {
        if (w.pid == myPid) {
            const bool above = (w.state & KeepAbove) == 0;
            org_kde_plasma_window_set_state(w.window, KeepAbove | KeepBelow, above ? KeepAbove : 0);
            result = above;
            break;
        }
    }

    for (auto &w : ctx.windows) {
        org_kde_plasma_window_destroy(w.window);
    }
    if (ctx.manager) {
        org_kde_plasma_window_management_destroy(ctx.manager);
    }
    wl_registry_destroy(registry);
    wl_proxy_wrapper_destroy(wrapper);
    wl_event_queue_destroy(queue);
    wl_display_flush(display);

    if (!result && errorOut) {
        *errorOut = ctx.manager ? u"the window is not in the list of Plasma"_s : u"Plasma window management is unavailable"_s;
    }
    return result;
}

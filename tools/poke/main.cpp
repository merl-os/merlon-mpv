// SPDX-License-Identifier: GPL-3.0-or-later
// Drives the player through KWin in isolated sandbox sessions: mouse, keyboard, backdrop, idle check, screenshots.

#include "ext-idle-notify-v1-client-protocol.h"
#include "fake-input-client-protocol.h"
#include "single-pixel-buffer-v1-client-protocol.h"
#include "viewporter-client-protocol.h"
#define namespace wl_namespace
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#undef namespace

#include <wayland-client.h>

#include <chrono>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

namespace
{
constexpr uint32_t ButtonLeft = 0x110;
constexpr uint32_t ButtonRight = 0x111;

template<typename... Args>
void noop(Args...)
{
}

uint32_t keyCode(std::string_view key)
{
    static constexpr std::pair<std::string_view, uint32_t> named[] = {
        {"esc", 1},  {"minus", 12},   {"equal", 13}, {"backspace", 14}, {"tab", 15},  {"enter", 28}, {"ctrl", 29},      {"shift", 42},
        {"alt", 56}, {"space", 57},   {" ", 57},     {"f1", 59},        {"f2", 60},   {"f5", 63},    {"f11", 87},       {"home", 102},
        {"up", 103}, {"pageup", 104}, {"left", 105}, {"right", 106},    {"end", 107}, {"down", 108}, {"pagedown", 109}, {"delete", 111},
        {".", 52},   {",", 51},       {"/", 53},     {";", 39},         {"[", 26},    {"]", 27},     {"menu", 127},
    };
    for (const auto &[name, code] : named) {
        if (name == key) {
            return code;
        }
    }
    static constexpr std::pair<std::string_view, uint32_t> rows[] = {
        {"1234567890", 2},
        {"qwertyuiop", 16},
        {"asdfghjkl", 30},
        {"zxcvbnm", 44},
    };
    if (key.size() == 1) {
        for (const auto &[row, first] : rows) {
            if (const size_t pos = row.find(key[0]); pos != std::string_view::npos) {
                return first + static_cast<uint32_t>(pos);
            }
        }
    }
    std::fprintf(stderr, "poke: unknown key '%.*s'\n", static_cast<int>(key.size()), key.data());
    std::exit(1);
}

[[noreturn]] void showBackdrop(wl_display *display)
{
    struct Backdrop {
        wl_compositor *compositor = nullptr;
        wp_single_pixel_buffer_manager_v1 *pixels = nullptr;
        wp_viewporter *viewporter = nullptr;
        zwlr_layer_shell_v1 *shell = nullptr;
        wl_surface *surface = nullptr;
        wp_viewport *viewport = nullptr;
        wl_buffer *buffer = nullptr;
    } state;

    static const wl_registry_listener regListener = {
        .global =
            [](void *data, wl_registry *reg, uint32_t name, const char *iface, uint32_t) {
                auto *s = static_cast<Backdrop *>(data);
                if (std::strcmp(iface, wl_compositor_interface.name) == 0) {
                    s->compositor = static_cast<wl_compositor *>(wl_registry_bind(reg, name, &wl_compositor_interface, 4));
                } else if (std::strcmp(iface, wp_single_pixel_buffer_manager_v1_interface.name) == 0) {
                    s->pixels = static_cast<wp_single_pixel_buffer_manager_v1 *>(wl_registry_bind(reg, name, &wp_single_pixel_buffer_manager_v1_interface, 1));
                } else if (std::strcmp(iface, wp_viewporter_interface.name) == 0) {
                    s->viewporter = static_cast<wp_viewporter *>(wl_registry_bind(reg, name, &wp_viewporter_interface, 1));
                } else if (std::strcmp(iface, zwlr_layer_shell_v1_interface.name) == 0) {
                    s->shell = static_cast<zwlr_layer_shell_v1 *>(wl_registry_bind(reg, name, &zwlr_layer_shell_v1_interface, 1));
                }
            },
        .global_remove = noop<void *, wl_registry *, uint32_t>,
    };

    static const zwlr_layer_surface_v1_listener layerListener = {
        .configure =
            [](void *data, zwlr_layer_surface_v1 *layer, uint32_t serial, uint32_t width, uint32_t height) {
                auto *s = static_cast<Backdrop *>(data);
                zwlr_layer_surface_v1_ack_configure(layer, serial);
                wp_viewport_set_destination(s->viewport, static_cast<int32_t>(width), static_cast<int32_t>(height));
                wl_surface_attach(s->surface, s->buffer, 0, 0);
                wl_surface_damage(s->surface, 0, 0, INT32_MAX, INT32_MAX);
                wl_surface_commit(s->surface);
            },
        .closed = noop<void *, zwlr_layer_surface_v1 *>,
    };

    wl_registry *registry = wl_display_get_registry(display);
    wl_registry_add_listener(registry, &regListener, &state);
    wl_display_roundtrip(display);

    state.surface = wl_compositor_create_surface(state.compositor);
    zwlr_layer_surface_v1 *layer = zwlr_layer_shell_v1_get_layer_surface(state.shell, state.surface, nullptr, ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND, "desktop");
    zwlr_layer_surface_v1_set_anchor(layer,
                                     ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT
                                         | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
    zwlr_layer_surface_v1_set_exclusive_zone(layer, -1);
    zwlr_layer_surface_v1_add_listener(layer, &layerListener, &state);

    const auto part = [](double level) {
        return static_cast<uint32_t>(level * static_cast<double>(UINT32_MAX));
    };
    state.viewport = wp_viewporter_get_viewport(state.viewporter, state.surface);
    state.buffer = wp_single_pixel_buffer_manager_v1_create_u32_rgba_buffer(state.pixels, part(0.45), part(0.55), part(0.68), UINT32_MAX);
    wl_surface_commit(state.surface);

    while (wl_display_dispatch(display) >= 0) { }
    std::exit(0);
}

void tellIdle(wl_display *display, uint32_t afterMs)
{
    struct Idle {
        wl_seat *seat = nullptr;
        ext_idle_notifier_v1 *notifier = nullptr;
        bool idled = false;
    } state;

    static const wl_registry_listener regListener = {
        .global =
            [](void *data, wl_registry *reg, uint32_t name, const char *iface, uint32_t) {
                auto *s = static_cast<Idle *>(data);
                if (std::strcmp(iface, wl_seat_interface.name) == 0 && !s->seat) {
                    s->seat = static_cast<wl_seat *>(wl_registry_bind(reg, name, &wl_seat_interface, 1));
                } else if (std::strcmp(iface, ext_idle_notifier_v1_interface.name) == 0 && !s->notifier) {
                    s->notifier = static_cast<ext_idle_notifier_v1 *>(wl_registry_bind(reg, name, &ext_idle_notifier_v1_interface, 1));
                }
            },
        .global_remove = noop<void *, wl_registry *, uint32_t>,
    };

    static const ext_idle_notification_v1_listener notifListener = {
        .idled =
            [](void *data, ext_idle_notification_v1 *) {
                static_cast<Idle *>(data)->idled = true;
            },
        .resumed =
            [](void *data, ext_idle_notification_v1 *) {
                static_cast<Idle *>(data)->idled = false;
            },
    };

    wl_registry *registry = wl_display_get_registry(display);
    wl_registry_add_listener(registry, &regListener, &state);
    wl_display_roundtrip(display);

    ext_idle_notification_v1 *notif = ext_idle_notifier_v1_get_idle_notification(state.notifier, afterMs, state.seat);
    ext_idle_notification_v1_add_listener(notif, &notifListener, &state);

    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(afterMs + 300);
    while (std::chrono::steady_clock::now() < end) {
        wl_display_roundtrip(display);
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    ext_idle_notification_v1_destroy(notif);
    ext_idle_notifier_v1_destroy(state.notifier);
    wl_seat_destroy(state.seat);
    wl_registry_destroy(registry);
    std::printf("%s\n", state.idled ? "goes idle" : "stays awake");
    std::fflush(stdout);
}

int runCommand(const std::vector<const char *> &argv)
{
    const pid_t pid = ::fork();
    if (pid == 0) {
        ::execvp(argv[0], const_cast<char *const *>(argv.data()));
        ::_exit(127);
    }
    int status = 0;
    ::waitpid(pid, &status, 0);
    return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}
}

int main(int argc, char *argv[])
{
    wl_display *display = wl_display_connect(nullptr);
    if (!display) {
        std::fprintf(stderr, "poke: a Wayland session is required\n");
        return 1;
    }

    if (argc >= 2 && std::strcmp(argv[1], "backdrop") == 0) {
        showBackdrop(display);
    }

    org_kde_kwin_fake_input *input = nullptr;
    static const wl_registry_listener regListener = {
        .global =
            [](void *data, wl_registry *reg, uint32_t name, const char *iface, uint32_t) {
                auto **dst = static_cast<org_kde_kwin_fake_input **>(data);
                if (!*dst && std::strcmp(iface, org_kde_kwin_fake_input_interface.name) == 0) {
                    *dst = static_cast<org_kde_kwin_fake_input *>(wl_registry_bind(reg, name, &org_kde_kwin_fake_input_interface, 4));
                }
            },
        .global_remove = noop<void *, wl_registry *, uint32_t>,
    };
    wl_registry *registry = wl_display_get_registry(display);
    wl_registry_add_listener(registry, &regListener, &input);
    wl_display_roundtrip(display);
    if (!input) {
        std::fprintf(stderr, "poke: KWin fake input protocol unavailable\n");
        return 1;
    }
    org_kde_kwin_fake_input_authenticate(input, "poke", "tests");

    const auto waitMs = [&](uint64_t ms) {
        wl_display_roundtrip(display);
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
    };
    const auto button = [&](uint32_t btn, bool down) {
        org_kde_kwin_fake_input_button(input, btn, down ? 1 : 0);
        waitMs(20);
    };
    const auto click = [&](uint32_t btn) {
        button(btn, true);
        button(btn, false);
    };
    const auto keys = [&](std::string_view spec) {
        std::vector<uint32_t> codes;
        size_t pos = 0;
        while (pos <= spec.size()) {
            const size_t plus = spec.find('+', pos);
            const std::string_view part = (plus == std::string_view::npos) ? spec.substr(pos) : spec.substr(pos, plus - pos);
            codes.push_back(keyCode(part));
            if (plus == std::string_view::npos) {
                break;
            }
            pos = plus + 1;
        }
        for (uint32_t c : codes) {
            org_kde_kwin_fake_input_keyboard_key(input, c, 1);
        }
        waitMs(20);
        for (auto it = codes.rbegin(); it != codes.rend(); ++it) {
            org_kde_kwin_fake_input_keyboard_key(input, *it, 0);
        }
        waitMs(20);
    };

    double placeX = 0.0;
    double placeY = 0.0;
    int i = 1;
    const auto next = [&]() -> const char * {
        if (i >= argc) {
            std::fprintf(stderr, "poke: missing argument\n");
            std::exit(1);
        }
        return argv[i++];
    };

    while (i < argc) {
        const std::string_view action(next());
        if (action == "move") {
            placeX = std::strtod(next(), nullptr);
            placeY = std::strtod(next(), nullptr);
            org_kde_kwin_fake_input_pointer_motion_absolute(input, wl_fixed_from_double(placeX - 1.0), wl_fixed_from_double(placeY));
            waitMs(20);
            org_kde_kwin_fake_input_pointer_motion_absolute(input, wl_fixed_from_double(placeX), wl_fixed_from_double(placeY));
            waitMs(20);
        } else if (action == "drag") {
            const double toX = std::strtod(next(), nullptr);
            const double toY = std::strtod(next(), nullptr);
            button(ButtonLeft, true);
            for (int step = 1; step <= 20; ++step) {
                const double t = static_cast<double>(step) / 20.0;
                org_kde_kwin_fake_input_pointer_motion_absolute(input,
                                                                wl_fixed_from_double(placeX + (toX - placeX) * t),
                                                                wl_fixed_from_double(placeY + (toY - placeY) * t));
                waitMs(10);
            }
            button(ButtonLeft, false);
            placeX = toX;
            placeY = toY;
        } else if (action == "press") {
            button(ButtonLeft, true);
        } else if (action == "release") {
            button(ButtonLeft, false);
        } else if (action == "click") {
            click(ButtonLeft);
        } else if (action == "right") {
            click(ButtonRight);
        } else if (action == "double") {
            click(ButtonLeft);
            waitMs(60);
            click(ButtonLeft);
        } else if (action == "wheel") {
            const double delta = std::strtod(next(), nullptr);
            org_kde_kwin_fake_input_axis(input, WL_POINTER_AXIS_VERTICAL_SCROLL, wl_fixed_from_double(delta * 15.0));
            waitMs(20);
        } else if (action == "key") {
            keys(next());
        } else if (action == "type") {
            const std::string_view text(next());
            for (char c : text) {
                if (c == ':') {
                    keys("shift+;");
                } else {
                    const char s[2] = {c, '\0'};
                    keys(s);
                }
            }
        } else if (action == "wait") {
            waitMs(std::strtoull(next(), nullptr, 10));
        } else if (action == "shot") {
            const char *out = next();
            if (runCommand({"spectacle", "-b", "-n", "-f", "-o", out, nullptr}) != 0) {
                std::fprintf(stderr, "poke: spectacle failed\n");
                return 1;
            }
        } else if (action == "idle") {
            tellIdle(display, static_cast<uint32_t>(std::strtoul(next(), nullptr, 10)));
        } else if (action == "run") {
            runCommand({"sh", "-c", next(), nullptr});
        } else {
            std::fprintf(stderr, "poke: unknown action '%.*s'\n", static_cast<int>(action.size()), action.data());
            return 1;
        }
    }

    wl_registry_destroy(registry);
    wl_display_disconnect(display);
    return 0;
}

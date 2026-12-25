// SPDX-License-Identifier: GPL-3.0-or-later
#include "drivers.h"

#include <array>
#include <cstdlib>
#include <string>

namespace fs = std::filesystem;

bool onlyNvidia(const fs::path &cards)
{
    bool any = false;
    std::error_code ec;
    for (const auto &entry : fs::directory_iterator(cards, ec)) {
        const std::string name = entry.path().filename().string();
        // "card1", and not "card1-DP-1", which is a screen.
        if (!name.starts_with("card") || name.find('-') != std::string::npos) {
            continue;
        }
        if (fs::read_symlink(entry.path() / "device" / "driver", ec).filename() != "nvidia") {
            return false;
        }
        any = true;
    }
    return any;
}

void useOwnDrivers()
{
    if (!onlyNvidia("/sys/class/drm")) {
        return;
    }
    static constexpr std::array places = {"/etc/glvnd/egl_vendor.d/10_nvidia.json", "/usr/share/glvnd/egl_vendor.d/10_nvidia.json"};
    std::error_code ec;
    for (const char *place : places) {
        if (fs::exists(place, ec)) {
            setenv("__EGL_VENDOR_LIBRARY_FILENAMES", place, 0);
            setenv("VK_LOADER_DRIVERS_SELECT", "*nvidia*", 0);
            return;
        }
    }
}

// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>

#include <cstdint>
#include <filesystem>
#include <vector>

struct FoundFilm {
    QString path;
    uint64_t size = 0;
    int64_t modifiedNs = 0;

    bool operator==(const FoundFilm &) const = default;
};

/** Recursively scans video folders for films, newest first. */
std::vector<FoundFilm> scanLibrary(const std::vector<std::filesystem::path> &folders);

// SPDX-License-Identifier: GPL-3.0-or-later
#include "library.h"

#include "playlist.h"

#include <algorithm>
#include <chrono>

namespace fs = std::filesystem;

namespace
{
constexpr size_t s_depth = 6;
constexpr size_t s_patience = 50000;
constexpr size_t s_kept = 300;
constexpr uint64_t s_smallestTs = 1ULL << 20;

void lookIn(const fs::path &folder, size_t depth, size_t &left, std::vector<FoundFilm> &found, const std::stop_token &stop)
{
    std::error_code ec;
    for (const auto &entry : fs::directory_iterator(folder, ec)) {
        if (left == 0 || stop.stop_requested()) {
            return;
        }
        --left;
        const fs::path path = entry.path();
        const std::string name = path.filename().string();
        if (name.empty() || name[0] == '.') {
            continue;
        }
        // Check link status itself so symlink loops are not followed.
        std::error_code stEc;
        const fs::file_status st = entry.symlink_status(stEc);
        if (!stEc && fs::is_directory(st)) {
            if (depth > 0 && name != "BDMV" && name != "VIDEO_TS") {
                lookIn(path, depth - 1, left, found, stop);
            }
            continue;
        }
        if (!isFilmFile(path)) {
            continue;
        }
        const fs::file_status target = fs::status(path, stEc);
        if (stEc || !fs::is_regular_file(target)) {
            continue;
        }
        const uint64_t size = fs::file_size(path, stEc);
        if (stEc) {
            continue;
        }
        std::string lowerName = name;
        std::ranges::transform(lowerName, lowerName.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        const uint64_t minSize = lowerName.ends_with(".ts") ? s_smallestTs : 1;
        if (size < minSize) {
            continue;
        }
        const auto mtime = fs::last_write_time(path, stEc);
        const int64_t ns = stEc ? 0 : std::chrono::duration_cast<std::chrono::nanoseconds>(mtime.time_since_epoch()).count();
        found.push_back(FoundFilm{QString::fromStdString(path.string()), size, ns});
    }
}
}

std::vector<FoundFilm> scanLibrary(const std::vector<fs::path> &folders, const std::stop_token &stop)
{
    std::vector<FoundFilm> found;
    size_t left = s_patience;
    for (const auto &folder : folders) {
        lookIn(folder, s_depth, left, found, stop);
    }
    std::ranges::sort(found, [](const FoundFilm &a, const FoundFilm &b) {
        if (a.modifiedNs != b.modifiedNs) {
            return a.modifiedNs > b.modifiedNs;
        }
        return a.path < b.path;
    });
    const auto dup = std::ranges::unique(found, [](const FoundFilm &a, const FoundFilm &b) {
        return a.path == b.path;
    });
    found.erase(dup.begin(), dup.end());
    if (found.size() > s_kept) {
        found.resize(s_kept);
    }
    return found;
}

// SPDX-License-Identifier: GPL-3.0-or-later
#include "memory.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>

namespace Memory
{
namespace
{
constexpr int s_arenas = 4;
constexpr int s_large = 256 * 1024;
}

void setUp()
{
    mallopt(M_ARENA_MAX, s_arenas);
    mallopt(M_MMAP_THRESHOLD, s_large);
}

void giveBack()
{
    malloc_trim(0);
}

Usage read()
{
    Usage out;
    FILE *file = std::fopen("/proc/self/status", "r");
    if (!file) {
        return out;
    }
    char line[256];
    const auto parseKb = [](const char *text) {
        return static_cast<double>(std::strtoull(text, nullptr, 10)) / 1024.0;
    };
    while (std::fgets(line, sizeof(line), file)) {
        if (std::strncmp(line, "VmRSS:", 6) == 0) {
            out.rssMiB = parseKb(line + 6);
        } else if (std::strncmp(line, "VmHWM:", 6) == 0) {
            out.peakMiB = parseKb(line + 6);
        } else if (std::strncmp(line, "RssAnon:", 8) == 0) {
            out.anonMiB = parseKb(line + 8);
        } else if (std::strncmp(line, "RssFile:", 8) == 0) {
            out.fileMiB = parseKb(line + 8);
        } else if (std::strncmp(line, "RssShmem:", 9) == 0) {
            out.shmemMiB = parseKb(line + 9);
        } else if (std::strncmp(line, "Threads:", 8) == 0) {
            out.threads = static_cast<int>(std::strtol(line + 8, nullptr, 10));
        }
    }
    std::fclose(file);
    return out;
}
}

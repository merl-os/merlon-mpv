// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace Memory
{
struct Usage {
    double rssMiB = 0.0;
    double peakMiB = 0.0;
    double anonMiB = 0.0;
    double fileMiB = 0.0;
    double shmemMiB = 0.0;
    int threads = 0;
};

/** Configure glibc arenas before spawning playback threads so freed 4K frames return to the OS. */
void setUp();
/** Ask glibc to release unused heap memory back to the OS. */
void giveBack();
/** Read current process RSS/peak/anon memory and thread count from /proc/self/status. */
Usage read();
}

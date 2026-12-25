// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <filesystem>

/**
 * With nothing but NVIDIA cards, it tells EGL and Vulkan to leave the drivers of Mesa alone: both load them all just in
 * case, with LLVM, and that is some 30 ms and 30 MiB. What the user says in the environment goes first. Before Qt starts.
 */
void useOwnDrivers();

/** Whether all the cards in this folder, that of /sys, are NVIDIA's with their own driver. */
bool onlyNvidia(const std::filesystem::path &cards);

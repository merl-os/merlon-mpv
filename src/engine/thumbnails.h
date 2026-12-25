// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QImage>
#include <QString>

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

/**
 * Generates seek-bar thumbnails and Home-page film posters by decoding single
 * keyframes directly on CPU via libavformat/libavcodec/libswscale, never
 * touching the GPU and keeping memory overhead minimal.
 */
class Thumbnails
{
public:
    using GiveCallback = std::function<void(const std::optional<std::filesystem::path> &file, const QImage &image)>;

    explicit Thumbnails(GiveCallback give);
    ~Thumbnails();
    Thumbnails(const Thumbnails &) = delete;
    Thumbnails &operator=(const Thumbnails &) = delete;

    void of(const std::optional<QString> &path);
    void peek(double atSeconds);
    void faceOf(const QString &film, const std::filesystem::path &file);
    void face(const std::filesystem::path &file);

    /** Simple PQ + BT.2020 to SDR Reinhard tone-map for SW-rendered thumbnails. */
    static void darkenPq(uint8_t *rgba, size_t byteCount);

private:
    struct Shared {
        std::mutex mutex;
        std::condition_variable cv;
        std::optional<QString> film;
        std::optional<double> at;
        std::optional<std::filesystem::path> face;
        std::deque<std::pair<QString, std::filesystem::path>> others;
        bool quit = false;
    };

    static void run(std::shared_ptr<Shared> shared, GiveCallback give);

    std::shared_ptr<Shared> m_shared;
    std::thread m_thread;
};

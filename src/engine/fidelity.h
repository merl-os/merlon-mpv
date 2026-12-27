// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <cstdint>
#include <optional>
#include <vector>

struct ScreenMode {
    int width = 0;
    int height = 0;
    double rate = 0.0;

    bool operator==(const ScreenMode &) const = default;
};

struct ColorProfile {
    enum class Kind {
        Assumed,
        Maker,
        File,
    };

    Kind kind = Kind::Assumed;
    QString file;

    static ColorProfile assumed()
    {
        return {Kind::Assumed, {}};
    }
    static ColorProfile maker()
    {
        return {Kind::Maker, {}};
    }
    static ColorProfile fromFile(QString path)
    {
        return {Kind::File, std::move(path)};
    }

    QVariant toVariant() const;
    bool operator==(const ColorProfile &) const = default;
};

struct ScreenInfo {
    QString name;
    QString model;
    ScreenMode mode;
    std::vector<ScreenMode> modes;
    bool canHdr = false;
    bool hdr = false;
    ColorProfile profile = ColorProfile::assumed();
    ColorProfile hdrProfile = ColorProfile::assumed();
    double peak = 0.0;
    double white = 0.0;
    uint32_t bits = 0;

    QVariantMap toVariant() const;
    bool operator==(const ScreenInfo &) const = default;
};

enum class FidelityLevel {
    Note = 0,
    Unknown = 1,
    Adapted = 2,
    Degraded = 3,
};

struct SoundFormat {
    double rate = 0.0;
    int64_t channels = 0;

    QVariantMap toVariant() const;
    bool operator==(const SoundFormat &) const = default;
};

struct Finding {
    QString id;
    QString step;
    FidelityLevel level = FidelityLevel::Note;
    QVariantMap with;

    QVariantMap toVariant() const;
    bool operator==(const Finding &) const = default;
};

struct Facts {
    // Film.
    QString codec;
    QString profile;
    double width = 0.0;
    double height = 0.0;
    uint32_t bits = 0;
    QString transfer;
    QString primaries;
    double filmPeak = 0.0;
    double scenePeak = 0.0;
    std::optional<int64_t> dolbyVision;
    bool secondLayer = false;
    double rate = 0.0;
    bool interlaced = false;

    // Decoding & drawing.
    std::optional<QString> decoder;
    uint64_t lost = 0;
    uint64_t lostInAll = 0;
    double drawnWidth = 0.0;
    double drawnHeight = 0.0;
    QString scaler;
    QString toneMapping;
    double milliseconds = 0.0;
    QString renderer;
    bool deinterlaced = false;
    bool gammaConverted = false;
    bool adjusted = false;
    bool light = false;
    bool debanded = false;
    bool blended = false;
    size_t shaders = 0;
    bool stretched = false;
    bool cropped = false;
    double speed = 0.0;

    // Output to compositor.
    uint32_t outputBits = 0;
    bool outputHdr = false;
    double outputPeak = 0.0;
    bool untouched = false;
    bool refused = false;

    // Compositor & screen & pace.
    std::optional<ScreenInfo> screen;
    std::optional<double> nightLight;
    double refreshRate = 0.0;
    uint64_t frames = 0;
    uint64_t late = 0;
    bool direct = false;

    // Audio.
    std::optional<QString> sound;
    std::optional<SoundFormat> soundIn;
    std::optional<SoundFormat> soundOut;
    bool passthrough = false;
    double soundSpeed = 0.0;

    std::vector<Finding> findings() const;
    QVariantMap report() const;
    QVariantMap toVariant() const;
};

/** Bit depth per colour channel from an mpv pixel format name (p010, yuv420p10, nv12…). */
uint32_t bitsOfFormat(const QString &format);

/** Convert a normalised SMPTE ST 2084 PQ code value [0, 1] to cd/m² (nits). */
double pqToNits(double value);

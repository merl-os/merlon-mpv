// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QVariantMap>

#include <array>
#include <optional>
#include <utility>

/** SDR white, in cd/m², for mpv and BT.2408. */
inline constexpr double SdrWhite = 203.0;

/** CIE xy of red, green, blue and white. */
using Gamut = std::array<std::array<double, 2>, 4>;

/** What the compositor would like to be given for the display a surface is on. Luminances in cd/m². */
struct DisplayColor {
    double reference = 0.0;
    double maximum = 0.0;
    double targetMinimum = 0.0;
    double targetMaximum = 0.0;
    std::optional<Gamut> gamut;

    double headroom() const;
    bool isHdr() const;
    QVariantMap describe() const;

    bool operator==(const DisplayColor &) const = default;
};

/** What a film says of itself. Luminances in cd/m², 0 when unknown. */
struct FilmColor {
    bool hdr = false;
    /** SDR curve left untouched by mpv name, or empty to convert to gamma 2.2. */
    std::optional<QString> curve;
    double minimum = 0.0;
    double maximum = 0.0;
    std::optional<Gamut> gamut;
    double maxCll = 0.0;
    double maxFall = 0.0;

    std::optional<double> peak() const;

    bool operator==(const FilmColor &) const = default;
};

/** Returns the mpv curve name if it is an SDR display curve that can be preserved as-is. */
std::optional<QString> sdrCurve(const QString &name);

/** Chosen output colour configuration for mpv and the Wayland compositor. */
struct OutputColor {
    bool hdr = false;
    QString curve = QStringLiteral("gamma2.2");
    double peak = SdrWhite;
    FilmColor film;
    bool untouched = false;

    static OutputColor choose(const DisplayColor &display, const FilmColor &film);

    using MpvOption = std::pair<const char *, std::optional<QString>>;
    std::array<MpvOption, 7> mpvOptions() const;
    QVariantMap describe() const;

    bool operator==(const OutputColor &) const = default;
};

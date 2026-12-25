// SPDX-License-Identifier: GPL-3.0-or-later
#include "output.h"

#include <QVariantList>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace
{
constexpr std::array<const char *, 8> s_sdrCurves = {
    "bt.1886",
    "srgb",
    "gamma1.8",
    "gamma2.0",
    "gamma2.2",
    "gamma2.4",
    "gamma2.6",
    "gamma2.8",
};
}

double DisplayColor::headroom() const
{
    const double peak = targetMaximum > 0.0 ? targetMaximum : maximum;
    if (reference > 0.0 && peak > 0.0) {
        return peak / reference;
    }
    return 1.0;
}

bool DisplayColor::isHdr() const
{
    return headroom() > 1.0001;
}

QVariantMap DisplayColor::describe() const
{
    QVariant gamutValue;
    if (gamut) {
        QVariantList points;
        for (const auto &pt : *gamut) {
            points.append(QVariant(QVariantList{pt[0], pt[1]}));
        }
        gamutValue = points;
    }
    return {
        {u"hdr"_s, isHdr()},
        {u"white"_s, reference},
        {u"peak"_s, targetMaximum},
        {u"headroom"_s, headroom()},
        {u"gamut"_s, gamutValue},
    };
}

std::optional<double> FilmColor::peak() const
{
    const double p = std::max(maximum, maxCll);
    return p > 0.0 ? std::optional<double>(p) : std::nullopt;
}

std::optional<QString> sdrCurve(const QString &name)
{
    for (const char *curve : s_sdrCurves) {
        if (name == QLatin1StringView(curve)) {
            return QString::fromLatin1(curve);
        }
    }
    return std::nullopt;
}

OutputColor OutputColor::choose(const DisplayColor &display, const FilmColor &film)
{
    if (!film.hdr || !display.isHdr()) {
        OutputColor out;
        out.hdr = false;
        out.curve = film.curve.value_or(u"gamma2.2"_s);
        return out;
    }
    const double peak = std::clamp(display.headroom() * SdrWhite, SdrWhite, 10000.0);
    const auto filmPeak = film.peak();
    OutputColor out;
    out.hdr = true;
    out.peak = peak;
    out.film = film;
    out.untouched = filmPeak.has_value() && *filmPeak <= peak + 0.5;
    return out;
}

std::array<OutputColor::MpvOption, 7> OutputColor::mpvOptions() const
{
    const QString transfer = hdr ? u"pq"_s : curve;
    const QString primaries = hdr ? u"bt.2020"_s : u"bt.709"_s;
    const double targetPeak = hdr ? peak : SdrWhite;

    const auto ifUntouched = [&](const QString &value) -> std::optional<QString> {
        return (hdr && untouched) ? std::optional<QString>(value) : std::nullopt;
    };
    std::optional<QString> contrast;
    if (hdr && untouched && film.minimum > 0.0) {
        contrast = QString::number(static_cast<long long>(std::llround(std::round(targetPeak) / film.minimum)));
    }
    return {{
        {"target-trc", transfer},
        {"target-prim", primaries},
        {"target-peak", QString::number(static_cast<long long>(std::llround(targetPeak)))},
        {"hdr-compute-peak", ifUntouched(u"no"_s)},
        {"tone-mapping", ifUntouched(u"clip"_s)},
        {"gamut-mapping-mode", ifUntouched(u"clip"_s)},
        {"target-contrast", contrast},
    }};
}

QVariantMap OutputColor::describe() const
{
    if (!hdr) {
        return {{u"hdr"_s, false}, {u"curve"_s, curve}};
    }
    return {{u"hdr"_s, true}, {u"peak"_s, std::round(peak)}, {u"untouched"_s, untouched}};
}

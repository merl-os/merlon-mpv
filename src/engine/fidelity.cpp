// SPDX-License-Identifier: GPL-3.0-or-later
#include "fidelity.h"

#include <algorithm>
#include <array>
#include <cmath>

using namespace Qt::StringLiterals;

namespace
{
constexpr double s_elastic = 0.01;
constexpr uint64_t s_late = 3;
constexpr double s_daylight = 6500.0;
constexpr double s_about = 2.0;

QString levelName(FidelityLevel level)
{
    switch (level) {
    case FidelityLevel::Note:
        return u"note"_s;
    case FidelityLevel::Unknown:
        return u"unknown"_s;
    case FidelityLevel::Adapted:
        return u"adapted"_s;
    case FidelityLevel::Degraded:
        return u"degraded"_s;
    }
    return u"note"_s;
}

QString stepFor(const QString &id)
{
    if (id == "dolby-vision-layer"_L1 || id == "interlaced"_L1) {
        return u"film"_s;
    }
    if (id == "processor"_L1 || id == "lost"_L1) {
        return u"decoder"_s;
    }
    if (id == "refused"_L1 || id == "fewer-bits"_L1) {
        return u"output"_s;
    }
    if (id == "night-light"_L1) {
        return u"compositor"_s;
    }
    if (id == "no-screen"_L1 || id == "no-profile"_L1) {
        return u"screen"_s;
    }
    if (id == "no-pace"_L1 || id == "uneven"_L1 || id == "too-slow"_L1 || id == "late"_L1) {
        return u"pace"_s;
    }
    if (id == "fewer-channels"_L1 || id == "other-rate"_L1 || id == "sound-stretched"_L1) {
        return u"sound"_s;
    }
    return u"drawing"_s;
}

bool isEven(double refresh, double rate)
{
    const double each = refresh / rate;
    const double rounded = std::round(each);
    return rounded >= 1.0 && std::abs(each / rounded - 1.0) <= s_elastic;
}

std::optional<ScreenMode> betterMode(const ScreenInfo &screen, double rate)
{
    const auto isExact = [&](const ScreenMode &mode) {
        const double each = mode.rate / rate;
        return std::abs(each / std::round(each) - 1.0) < 0.0002;
    };
    std::optional<ScreenMode> best;
    for (const ScreenMode &mode : screen.modes) {
        if (mode.width != screen.mode.width || mode.height != screen.mode.height) {
            continue;
        }
        if (!isEven(mode.rate, rate)) {
            continue;
        }
        if (!best) {
            best = mode;
            continue;
        }
        const bool exactNew = isExact(mode);
        const bool exactBest = isExact(*best);
        if ((exactNew && !exactBest) || (exactNew == exactBest && mode.rate > best->rate)) {
            best = mode;
        }
    }
    return best;
}
}

QVariant ColorProfile::toVariant() const
{
    switch (kind) {
    case Kind::Assumed:
        return u"assumed"_s;
    case Kind::Maker:
        return u"maker"_s;
    case Kind::File:
        return QVariantMap{{u"file"_s, file}};
    }
    return u"assumed"_s;
}

QVariantMap ScreenInfo::toVariant() const
{
    return {
        {u"name"_s, name},
        {u"model"_s, model},
        {u"mode"_s, QVariantMap{{u"width"_s, mode.width}, {u"height"_s, mode.height}, {u"rate"_s, mode.rate}}},
        {u"canHdr"_s, canHdr},
        {u"hdr"_s, hdr},
        {u"profile"_s, profile.toVariant()},
        {u"hdrProfile"_s, hdrProfile.toVariant()},
        {u"peak"_s, peak},
        {u"white"_s, white},
        {u"bits"_s, bits},
    };
}

QVariantMap SoundFormat::toVariant() const
{
    return {{u"rate"_s, rate}, {u"channels"_s, static_cast<qint64>(channels)}};
}

QVariantMap Finding::toVariant() const
{
    QVariantMap out = with;
    out.insert(u"id"_s, id);
    out.insert(u"step"_s, step);
    out.insert(u"level"_s, levelName(level));
    return out;
}

std::vector<Finding> Facts::findings() const
{
    using enum FidelityLevel;
    std::vector<Finding> result;
    const auto add = [&](const QString &id, FidelityLevel level, QVariantMap with = {}) {
        result.push_back(Finding{id, stepFor(id), level, std::move(with)});
    };
    const ScreenInfo screenInfo = screen.value_or(ScreenInfo{});
    const bool isHdr = (transfer == "pq"_L1 || transfer == "hlg"_L1);

    // Film.
    if (dolbyVision == 7 && !secondLayer) {
        add(u"dolby-vision-layer"_s, Adapted);
    } else if (interlaced && !deinterlaced) {
        add(u"interlaced"_s, Degraded);
    }

    // Decoder.
    if (!decoder) {
        add(u"processor"_s, Note);
    }
    if (lost > 0) {
        add(u"lost"_s, Degraded, {{u"count"_s, static_cast<qulonglong>(lost)}, {u"processor"_s, !decoder.has_value()}, {u"light"_s, light}});
    }

    // Drawing.
    if (isHdr && !outputHdr) {
        add(u"hdr-to-sdr"_s, Adapted, {{u"can"_s, screenInfo.canHdr}, {u"on"_s, screenInfo.hdr}, {u"white"_s, screenInfo.white}, {u"peak"_s, screenInfo.peak}});
    } else if (isHdr && !untouched) {
        add(u"too-bright"_s, Adapted, {{u"film"_s, filmPeak}, {u"screen"_s, outputPeak}});
    } else if (!isHdr && (primaries == "bt.2020"_L1 || primaries == "display-p3"_L1 || primaries == "dci-p3"_L1 || primaries == "adobe"_L1)) {
        add(u"wide-gamut"_s, Adapted);
    }
    if (gammaConverted && !isHdr) {
        add(u"gamma-converted"_s, Adapted);
    }
    const std::array<std::pair<const char *, bool>, 8> flags = {{
        {"adjusted", adjusted},
        {"light", light},
        {"debanded", debanded},
        {"blended", blended},
        {"shaders", shaders > 0},
        {"deinterlaced", deinterlaced},
        {"stretched", stretched},
        {"cropped", cropped},
    }};
    for (const auto &[id, active] : flags) {
        if (active) {
            add(QString::fromLatin1(id), Adapted);
        }
    }
    if (speed > 0.0 && std::abs(speed - 1.0) > 0.0005) {
        add(u"speed"_s, Adapted, {{u"speed"_s, speed}});
    }
    if (drawnWidth > 0.0 && drawnWidth < width - s_about && drawnHeight < height - s_about) {
        const bool whole =
            static_cast<double>(screenInfo.mode.width) > drawnWidth + s_about && static_cast<double>(screenInfo.mode.height) > drawnHeight + s_about;
        add(u"shrunk"_s, Adapted, {{u"part"_s, drawnWidth / width}, {u"whole"_s, whole}});
    }

    // Compositor & output.
    if (refused) {
        add(u"refused"_s, isHdr ? Degraded : Unknown);
    }
    if (outputBits > 0 && outputBits < bits) {
        add(u"fewer-bits"_s, Adapted, {{u"film"_s, bits}, {u"output"_s, outputBits}});
    }
    if (nightLight && std::abs(*nightLight - s_daylight) > 50.0) {
        add(u"night-light"_s, Degraded, {{u"temperature"_s, *nightLight}});
    }

    // Screen.
    if (!screen) {
        add(u"no-screen"_s, Unknown);
    } else {
        const ColorProfile &prof = screen->hdr ? screen->hdrProfile : screen->profile;
        if (prof.kind == ColorProfile::Kind::Assumed) {
            add(u"no-profile"_s, Unknown, {{u"hdr"_s, screen->hdr}});
        }
    }

    // Pace.
    const double effectiveRate = rate * (speed > 0.0 ? speed : 1.0);
    if (effectiveRate <= 0.0) {
        add(u"no-pace"_s, Unknown);
    } else if (refreshRate > 0.0 && !blended && !isEven(refreshRate, effectiveRate)) {
        const auto better = betterMode(screenInfo, effectiveRate);
        const FidelityLevel level = better ? Degraded : Adapted;
        const QString id = refreshRate < effectiveRate ? u"too-slow"_s : u"uneven"_s;
        add(id, level, {{u"rate"_s, effectiveRate}, {u"refresh"_s, refreshRate}, {u"better"_s, better ? QVariant(better->rate) : QVariant()}});
    }
    if (late >= s_late) {
        add(u"late"_s, Degraded, {{u"count"_s, static_cast<qulonglong>(late)}, {u"frames"_s, static_cast<qulonglong>(frames)}});
    }

    // Sound.
    if (soundIn && soundOut && !passthrough) {
        if (soundOut->channels < soundIn->channels) {
            add(u"fewer-channels"_s, Adapted, {{u"film"_s, static_cast<qint64>(soundIn->channels)}, {u"output"_s, static_cast<qint64>(soundOut->channels)}});
        }
        if (std::abs(soundOut->rate - soundIn->rate) > 1.0) {
            add(u"other-rate"_s, Note, {{u"film"_s, soundIn->rate}, {u"output"_s, soundOut->rate}});
        } else if (std::abs(soundSpeed - 1.0) > 0.00001) {
            add(u"sound-stretched"_s, Note, {{u"part"_s, soundSpeed - 1.0}});
        }
    }

    std::ranges::stable_sort(result, [](const Finding &a, const Finding &b) {
        return static_cast<int>(a.level) > static_cast<int>(b.level);
    });
    return result;
}

QVariantMap Facts::toVariant() const
{
    return {
        {u"codec"_s, codec},
        {u"profile"_s, profile},
        {u"width"_s, width},
        {u"height"_s, height},
        {u"bits"_s, bits},
        {u"transfer"_s, transfer},
        {u"primaries"_s, primaries},
        {u"filmPeak"_s, filmPeak},
        {u"scenePeak"_s, scenePeak},
        {u"dolbyVision"_s, dolbyVision ? QVariant(static_cast<qint64>(*dolbyVision)) : QVariant()},
        {u"secondLayer"_s, secondLayer},
        {u"rate"_s, rate},
        {u"interlaced"_s, interlaced},
        {u"decoder"_s, decoder ? QVariant(*decoder) : QVariant()},
        {u"lost"_s, static_cast<qulonglong>(lost)},
        {u"lostInAll"_s, static_cast<qulonglong>(lostInAll)},
        {u"drawnWidth"_s, drawnWidth},
        {u"drawnHeight"_s, drawnHeight},
        {u"scaler"_s, scaler},
        {u"toneMapping"_s, toneMapping},
        {u"milliseconds"_s, milliseconds},
        {u"renderer"_s, renderer},
        {u"deinterlaced"_s, deinterlaced},
        {u"gammaConverted"_s, gammaConverted},
        {u"adjusted"_s, adjusted},
        {u"light"_s, light},
        {u"debanded"_s, debanded},
        {u"blended"_s, blended},
        {u"shaders"_s, static_cast<qulonglong>(shaders)},
        {u"stretched"_s, stretched},
        {u"cropped"_s, cropped},
        {u"speed"_s, speed},
        {u"outputBits"_s, outputBits},
        {u"outputHdr"_s, outputHdr},
        {u"outputPeak"_s, outputPeak},
        {u"untouched"_s, untouched},
        {u"refused"_s, refused},
        {u"screen"_s, screen ? QVariant(screen->toVariant()) : QVariant()},
        {u"nightLight"_s, nightLight ? QVariant(*nightLight) : QVariant()},
        {u"refreshRate"_s, refreshRate},
        {u"frames"_s, static_cast<qulonglong>(frames)},
        {u"late"_s, static_cast<qulonglong>(late)},
        {u"direct"_s, direct},
        {u"sound"_s, sound ? QVariant(*sound) : QVariant()},
        {u"soundIn"_s, soundIn ? QVariant(soundIn->toVariant()) : QVariant()},
        {u"soundOut"_s, soundOut ? QVariant(soundOut->toVariant()) : QVariant()},
        {u"passthrough"_s, passthrough},
        {u"soundSpeed"_s, soundSpeed},
    };
}

QVariantMap Facts::report() const
{
    const auto list = findings();
    QString verdict = u"faithful"_s;
    if (!list.empty()) {
        if (list.front().level == FidelityLevel::Degraded) {
            verdict = u"degraded"_s;
        } else if (list.front().level == FidelityLevel::Adapted) {
            verdict = u"adapted"_s;
        }
    }
    const bool sure = std::ranges::all_of(list, [](const Finding &f) {
        return f.level != FidelityLevel::Unknown;
    });
    QVariantList findingList;
    findingList.reserve(static_cast<qsizetype>(list.size()));
    for (const Finding &f : list) {
        findingList.append(f.toVariant());
    }
    return {
        {u"verdict"_s, verdict},
        {u"sure"_s, sure},
        {u"findings"_s, findingList},
        {u"facts"_s, toVariant()},
    };
}

uint32_t bitsOfFormat(const QString &format)
{
    const auto after = [&](qsizetype start) -> std::optional<uint32_t> {
        QString digits;
        for (qsizetype i = start; i < format.size(); ++i) {
            if (format[i] >= u'0' && format[i] <= u'9') {
                digits.append(format[i]);
            } else {
                break;
            }
        }
        bool ok = false;
        const uint32_t v = digits.toUInt(&ok);
        return ok ? std::optional<uint32_t>(v) : std::nullopt;
    };

    std::optional<uint32_t> parsed;
    if (format.size() >= 4 && format[0] == u'p' && format[1] >= u'0' && format[1] <= u'4' && format[2] == u'1') {
        parsed = after(2);
    } else {
        static constexpr std::array<const char *, 10> prefixes = {
            "yuv420p",
            "yuv422p",
            "yuv444p",
            "yuva420p",
            "yuva444p",
            "gbrp",
            "gbrap",
            "gray",
            "xv",
            "y",
        };
        for (const char *prefix : prefixes) {
            const QLatin1StringView p(prefix);
            if (format.startsWith(p)) {
                parsed = after(p.size());
                break;
            }
        }
    }
    if (parsed == 16) {
        return 12;
    }
    if (parsed && *parsed >= 9 && *parsed <= 14) {
        return *parsed;
    }
    return 8;
}

double pqToNits(double value)
{
    constexpr double m1 = 2610.0 / 16384.0;
    constexpr double m2 = 2523.0 / 4096.0 * 128.0;
    constexpr double c1 = 3424.0 / 4096.0;
    constexpr double c2 = 2413.0 / 4096.0 * 32.0;
    constexpr double c3 = 2392.0 / 4096.0 * 32.0;
    const double v = std::pow(std::clamp(value, 0.0, 1.0), 1.0 / m2);
    return 10000.0 * std::pow(std::max(v - c1, 0.0) / (c2 - c3 * v), 1.0 / m1);
}

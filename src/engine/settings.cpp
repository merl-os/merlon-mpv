// SPDX-License-Identifier: GPL-3.0-or-later
#include "settings.h"

#include "actions.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QSaveFile>
#include <QVariantList>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <variant>

using namespace Qt::StringLiterals;
namespace fs = std::filesystem;

namespace
{
// Minimal, strict TOML parser and comment-preserving updater supporting the exact types of settings.toml:
// booleans, numbers, basic/literal strings, string arrays, and [mpv] / [keys] tables.
using TomlScalar = std::variant<bool, double, QString, QStringList>;

QString stripInlineComment(QStringView line)
{
    bool inDouble = false;
    bool inSingle = false;
    bool escaped = false;
    for (qsizetype i = 0; i < line.size(); ++i) {
        const QChar c = line[i];
        if (inDouble) {
            if (escaped) {
                escaped = false;
            } else if (c == u'\\') {
                escaped = true;
            } else if (c == u'"') {
                inDouble = false;
            }
        } else if (inSingle) {
            if (c == u'\'') {
                inSingle = false;
            }
        } else if (c == u'"') {
            inDouble = true;
        } else if (c == u'\'') {
            inSingle = true;
        } else if (c == u'#') {
            return line.left(i).toString();
        }
    }
    return line.toString();
}

QString trailingComment(const QString &line)
{
    bool inDouble = false;
    bool inSingle = false;
    bool escaped = false;
    for (qsizetype i = 0; i < line.size(); ++i) {
        const QChar c = line[i];
        if (inDouble) {
            if (escaped) {
                escaped = false;
            } else if (c == u'\\') {
                escaped = true;
            } else if (c == u'"') {
                inDouble = false;
            }
        } else if (inSingle) {
            if (c == u'\'') {
                inSingle = false;
            }
        } else if (c == u'"') {
            inDouble = true;
        } else if (c == u'\'') {
            inSingle = true;
        } else if (c == u'#') {
            qsizetype start = i;
            while (start > 0 && (line[start - 1] == u' ' || line[start - 1] == u'\t')) {
                --start;
            }
            return line.mid(start);
        }
    }
    return {};
}

std::optional<QString> parseStringToken(QStringView &src, QString &err)
{
    src = src.trimmed();
    if (src.isEmpty()) {
        err = u"expected string"_s;
        return std::nullopt;
    }
    if (src[0] == u'"') {
        QString out;
        bool escaped = false;
        for (qsizetype i = 1; i < src.size(); ++i) {
            const QChar c = src[i];
            if (escaped) {
                switch (c.unicode()) {
                case 'n':
                    out.append(u'\n');
                    break;
                case 'r':
                    out.append(u'\r');
                    break;
                case 't':
                    out.append(u'\t');
                    break;
                case '\\':
                    out.append(u'\\');
                    break;
                case '"':
                    out.append(u'"');
                    break;
                default:
                    err = u"invalid escape sequence"_s;
                    return std::nullopt;
                }
                escaped = false;
            } else if (c == u'\\') {
                escaped = true;
            } else if (c == u'"') {
                src = src.mid(i + 1);
                return out;
            } else {
                out.append(c);
            }
        }
        err = u"unterminated string"_s;
        return std::nullopt;
    }
    if (src[0] == u'\'') {
        const qsizetype end = src.indexOf(u'\'', 1);
        if (end < 0) {
            err = u"unterminated literal string"_s;
            return std::nullopt;
        }
        QString out = src.mid(1, end - 1).toString();
        src = src.mid(end + 1);
        return out;
    }
    err = u"expected quoted string"_s;
    return std::nullopt;
}

std::optional<TomlScalar> parseTomlValue(QStringView raw, QString &err)
{
    QStringView s = raw.trimmed();
    if (s.isEmpty()) {
        err = u"missing value"_s;
        return std::nullopt;
    }
    if (s == "true"_L1) {
        return TomlScalar(true);
    }
    if (s == "false"_L1) {
        return TomlScalar(false);
    }
    if (s[0] == u'"' || s[0] == u'\'') {
        auto str = parseStringToken(s, err);
        if (!str) {
            return std::nullopt;
        }
        if (!s.trimmed().isEmpty()) {
            err = u"unexpected trailing characters after string"_s;
            return std::nullopt;
        }
        return TomlScalar(*str);
    }
    if (s[0] == u'[') {
        if (!s.endsWith(u']')) {
            err = u"unterminated array"_s;
            return std::nullopt;
        }
        QStringView inner = s.mid(1, s.size() - 2).trimmed();
        QStringList items;
        while (!inner.isEmpty()) {
            auto item = parseStringToken(inner, err);
            if (!item) {
                return std::nullopt;
            }
            items.append(*item);
            inner = inner.trimmed();
            if (inner.isEmpty()) {
                break;
            }
            if (inner[0] != u',') {
                err = u"expected ',' in array"_s;
                return std::nullopt;
            }
            inner = inner.mid(1).trimmed();
        }
        return TomlScalar(items);
    }
    bool ok = false;
    const double num = s.toString().toDouble(&ok);
    if (ok && std::isfinite(num)) {
        return TomlScalar(num);
    }
    err = u"invalid value: %1"_s.arg(s.toString());
    return std::nullopt;
}

QString formatTomlString(const QString &str)
{
    QString out = u"\""_s;
    for (QChar c : str) {
        switch (c.unicode()) {
        case '\\':
            out += "\\\\"_L1;
            break;
        case '"':
            out += "\\\""_L1;
            break;
        case '\n':
            out += "\\n"_L1;
            break;
        case '\r':
            out += "\\r"_L1;
            break;
        case '\t':
            out += "\\t"_L1;
            break;
        default:
            out += c;
            break;
        }
    }
    out += u'"';
    return out;
}

QString formatTomlNumber(double v)
{
    if (std::floor(v) == v && std::abs(v) < 1e12) {
        return u"%1.0"_s.arg(static_cast<long long>(v));
    }
    return QString::number(v, 'g', 15);
}

QString formatTomlValue(const TomlScalar &val)
{
    if (const auto *b = std::get_if<bool>(&val)) {
        return *b ? u"true"_s : u"false"_s;
    }
    if (const auto *d = std::get_if<double>(&val)) {
        return formatTomlNumber(*d);
    }
    if (const auto *s = std::get_if<QString>(&val)) {
        return formatTomlString(*s);
    }
    const auto &list = std::get<QStringList>(val);
    QStringList encoded;
    encoded.reserve(list.size());
    for (const QString &item : list) {
        encoded.append(formatTomlString(item));
    }
    return u"[%1]"_s.arg(encoded.join(", "_L1));
}

QString parseKeyName(QStringView raw, QString &err)
{
    QStringView s = raw.trimmed();
    if (s.isEmpty()) {
        err = u"empty key"_s;
        return {};
    }
    if (s[0] == u'"' || s[0] == u'\'') {
        auto parsed = parseStringToken(s, err);
        if (!parsed || !s.trimmed().isEmpty()) {
            if (err.isEmpty()) {
                err = u"invalid quoted key"_s;
            }
            return {};
        }
        return *parsed;
    }
    for (QChar c : s) {
        const bool ok = (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9') || c == u'-' || c == u'_';
        if (!ok) {
            err = u"invalid bare key: %1"_s.arg(s.toString());
            return {};
        }
    }
    return s.toString();
}

QString formatKeyName(const QString &key)
{
    bool bare = !key.isEmpty();
    for (QChar c : key) {
        const bool ok = (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9') || c == u'-' || c == u'_';
        if (!ok) {
            bare = false;
            break;
        }
    }
    return bare ? key : formatTomlString(key);
}

bool applyRootSetting(Settings &s, const QString &key, const TomlScalar &val, QString &err)
{
    const auto asString = [&](QString &dst) -> bool {
        if (const auto *v = std::get_if<QString>(&val)) {
            dst = *v;
            return true;
        }
        err = u"%1: expected string"_s.arg(key);
        return false;
    };
    const auto asBool = [&](bool &dst) -> bool {
        if (const auto *v = std::get_if<bool>(&val)) {
            dst = *v;
            return true;
        }
        err = u"%1: expected boolean"_s.arg(key);
        return false;
    };
    const auto asNumber = [&](double &dst) -> bool {
        if (const auto *v = std::get_if<double>(&val)) {
            dst = *v;
            return true;
        }
        err = u"%1: expected number"_s.arg(key);
        return false;
    };
    const auto asStringList = [&](QStringList &dst) -> bool {
        if (const auto *v = std::get_if<QStringList>(&val)) {
            dst = *v;
            return true;
        }
        err = u"%1: expected array of strings"_s.arg(key);
        return false;
    };

    if (key == "quality"_L1)
        return asString(s.quality);
    if (key == "sdr-gamma"_L1)
        return asString(s.sdrGamma);
    if (key == "tone-mapping"_L1)
        return asString(s.toneMapping);
    if (key == "measure-peak"_L1)
        return asBool(s.measurePeak);
    if (key == "deband"_L1)
        return asBool(s.deband);
    if (key == "interpolation"_L1)
        return asBool(s.interpolation);
    if (key == "subtitle-languages"_L1)
        return asStringList(s.subtitleLanguages);
    if (key == "audio-languages"_L1)
        return asStringList(s.audioLanguages);
    if (key == "subtitle-brightness"_L1)
        return asNumber(s.subtitleBrightness);
    if (key == "passthrough"_L1)
        return asBool(s.passthrough);
    if (key == "audio-device"_L1)
        return asString(s.audioDevice);
    if (key == "step-small"_L1)
        return asNumber(s.stepSmall);
    if (key == "step"_L1)
        return asNumber(s.step);
    if (key == "step-large"_L1)
        return asNumber(s.stepLarge);
    if (key == "step-back-button"_L1)
        return asNumber(s.stepBackButton);
    if (key == "step-forward-button"_L1)
        return asNumber(s.stepForwardButton);
    if (key == "resume"_L1)
        return asBool(s.resume);
    if (key == "remember"_L1)
        return asBool(s.remember);
    if (key == "play-folder"_L1)
        return asBool(s.playFolder);
    if (key == "details"_L1)
        return asBool(s.details);
    if (key == "thumbnails"_L1)
        return asBool(s.thumbnails);
    if (key == "hide-after"_L1)
        return asNumber(s.hideAfter);
    if (key == "pictures"_L1) {
        QString str;
        if (!asString(str)) {
            return false;
        }
        s.pictures = fs::path(str.toStdString());
        return true;
    }
    if (key == "folders"_L1) {
        QStringList list;
        if (!asStringList(list)) {
            return false;
        }
        s.folders.clear();
        for (const QString &item : list) {
            s.folders.emplace_back(item.toStdString());
        }
        return true;
    }
    // Unknown keys in TOML files are tolerated on load (matches serde #[serde(default)] without deny_unknown_fields).
    return true;
}

std::optional<TomlScalar> jsonToScalarFor(const QString &name, const QJsonValue &value, QString &err)
{
    const auto needBool = [&]() -> std::optional<TomlScalar> {
        if (value.isBool())
            return TomlScalar(value.toBool());
        err = u"%1: expected boolean"_s.arg(name);
        return std::nullopt;
    };
    const auto needDouble = [&]() -> std::optional<TomlScalar> {
        if (value.isDouble())
            return TomlScalar(value.toDouble());
        err = u"%1: expected number"_s.arg(name);
        return std::nullopt;
    };
    const auto needString = [&]() -> std::optional<TomlScalar> {
        if (value.isString())
            return TomlScalar(value.toString());
        err = u"%1: expected string"_s.arg(name);
        return std::nullopt;
    };
    const auto needStringList = [&]() -> std::optional<TomlScalar> {
        if (!value.isArray()) {
            err = u"%1: expected array"_s.arg(name);
            return std::nullopt;
        }
        QStringList list;
        for (const QJsonValue &item : value.toArray()) {
            if (!item.isString()) {
                err = u"%1: expected array of strings"_s.arg(name);
                return std::nullopt;
            }
            list.append(item.toString());
        }
        return TomlScalar(list);
    };

    if (name == "quality"_L1 || name == "sdr-gamma"_L1 || name == "tone-mapping"_L1 || name == "audio-device"_L1) {
        return needString();
    }
    if (name == "measure-peak"_L1 || name == "deband"_L1 || name == "interpolation"_L1 || name == "passthrough"_L1 || name == "resume"_L1
        || name == "remember"_L1 || name == "play-folder"_L1 || name == "details"_L1 || name == "thumbnails"_L1) {
        return needBool();
    }
    if (name == "subtitle-brightness"_L1 || name == "step-small"_L1 || name == "step"_L1 || name == "step-large"_L1 || name == "step-back-button"_L1
        || name == "step-forward-button"_L1 || name == "hide-after"_L1) {
        return needDouble();
    }
    if (name == "subtitle-languages"_L1 || name == "audio-languages"_L1 || name == "folders"_L1) {
        return needStringList();
    }
    if (name == "pictures"_L1) {
        if (value.isNull()) {
            return std::nullopt; // handled specially
        }
        return needString();
    }
    err = u"%1: no such setting"_s.arg(name);
    return std::nullopt;
}

/** Update or insert a single scalar key in the root section of a TOML document while preserving comments. */
QString updateRootKey(const QString &doc, const QString &key, const std::optional<TomlScalar> &val)
{
    QStringList lines = doc.isEmpty() ? QStringList{} : doc.split(u'\n');
    const bool hadTrailingNewline = !doc.isEmpty() && doc.endsWith(u'\n');
    if (hadTrailingNewline && !lines.isEmpty() && lines.last().isEmpty()) {
        lines.removeLast();
    }

    qsizetype firstSection = lines.size();
    qsizetype foundLine = -1;
    for (qsizetype i = 0; i < lines.size(); ++i) {
        const QString code = stripInlineComment(lines[i]).trimmed();
        if (code.startsWith(u'[') && code.endsWith(u']')) {
            firstSection = i;
            break;
        }
        const qsizetype eq = code.indexOf(u'=');
        if (eq > 0) {
            QString err;
            if (parseKeyName(QStringView(code).left(eq), err) == key) {
                foundLine = i;
                break;
            }
        }
    }

    if (!val) {
        if (foundLine >= 0) {
            lines.removeAt(foundLine);
        }
    } else {
        const QString assignment = u"%1 = %2"_s.arg(formatKeyName(key), formatTomlValue(*val));
        if (foundLine >= 0) {
            lines[foundLine] = assignment + trailingComment(lines[foundLine]);
        } else {
            qsizetype insertAt = firstSection;
            while (insertAt > 0 && lines[insertAt - 1].trimmed().isEmpty()) {
                --insertAt;
            }
            lines.insert(insertAt, assignment);
        }
    }
    return lines.isEmpty() ? QString() : (lines.join(u'\n') + u'\n');
}

/** Update a `[section]` table (such as `[keys]` or `[mpv]`), preserving untouched keys and comments. */
QString updateTableSection(const QString &doc, const QString &sectionName, const std::map<QString, TomlScalar> &entries)
{
    QStringList lines = doc.isEmpty() ? QStringList{} : doc.split(u'\n');
    const bool hadTrailingNewline = !doc.isEmpty() && doc.endsWith(u'\n');
    if (hadTrailingNewline && !lines.isEmpty() && lines.last().isEmpty()) {
        lines.removeLast();
    }

    qsizetype secStart = -1;
    qsizetype secEnd = lines.size();
    for (qsizetype i = 0; i < lines.size(); ++i) {
        const QString code = stripInlineComment(lines[i]).trimmed();
        if (code.startsWith(u'[') && code.endsWith(u']')) {
            const QString name = code.mid(1, code.size() - 2).trimmed();
            if (secStart >= 0) {
                secEnd = i;
                break;
            }
            if (name == sectionName) {
                secStart = i;
            }
        }
    }

    if (secStart < 0) {
        if (!lines.isEmpty() && !lines.last().trimmed().isEmpty()) {
            lines.append(QString());
        }
        lines.append(u"[%1]"_s.arg(sectionName));
        for (const auto &[k, v] : entries) {
            lines.append(u"%1 = %2"_s.arg(formatKeyName(k), formatTomlValue(v)));
        }
        return lines.join(u'\n') + u'\n';
    }

    std::map<QString, TomlScalar> remaining = entries;
    QStringList updated;
    for (qsizetype i = 0; i <= secStart; ++i) {
        updated.append(lines[i]);
    }
    for (qsizetype i = secStart + 1; i < secEnd; ++i) {
        const QString code = stripInlineComment(lines[i]).trimmed();
        const qsizetype eq = code.indexOf(u'=');
        if (eq <= 0) {
            updated.append(lines[i]);
            continue;
        }
        QString err;
        const QString k = parseKeyName(QStringView(code).left(eq), err);
        const auto it = remaining.find(k);
        if (it == remaining.end()) {
            // Key removed.
            continue;
        }
        // Keep existing formatting & inline comment if semantically identical.
        const auto oldVal = parseTomlValue(QStringView(code).mid(eq + 1), err);
        if (oldVal && *oldVal == it->second) {
            updated.append(lines[i]);
        } else {
            updated.append(u"%1 = %2%3"_s.arg(formatKeyName(k), formatTomlValue(it->second), trailingComment(lines[i])));
        }
        remaining.erase(it);
    }
    // Insert newly added keys right before any trailing blank lines at the end of this section.
    qsizetype insertAt = updated.size();
    while (insertAt > secStart + 1 && updated[insertAt - 1].trimmed().isEmpty()) {
        --insertAt;
    }
    for (const auto &[k, v] : remaining) {
        updated.insert(insertAt++, u"%1 = %2"_s.arg(formatKeyName(k), formatTomlValue(v)));
    }
    for (qsizetype i = secEnd; i < lines.size(); ++i) {
        updated.append(lines[i]);
    }
    return updated.join(u'\n') + u'\n';
}

std::optional<fs::file_time_type> fileModified(const fs::path &path)
{
    std::error_code ec;
    const auto t = fs::last_write_time(path, ec);
    return ec ? std::nullopt : std::optional<fs::file_time_type>(t);
}
}

std::vector<fs::path> Settings::library() const
{
    if (folders.empty()) {
        if (auto videos = desktopFolder(u"XDG_VIDEOS_DIR"_s)) {
            return {*videos};
        }
        return {};
    }
    return folders;
}

std::vector<std::pair<QString, QString>> Settings::mpvOptions() const
{
    const auto yes = [](bool v) {
        return v ? u"yes"_s : u"no"_s;
    };
    const QString brightness = QString::number(static_cast<long long>(std::llround(subtitleBrightness)));

    QString scale = u"ewa_lanczossharp"_s;
    QString antiring = u"0.6"_s;
    QString percentile = u"99.995"_s;
    QString recovery = u"0.3"_s;
    QString reduce = u"hermite"_s;
    bool exact = true;
    if (quality == "light"_L1) {
        scale = u"bilinear"_s;
        antiring = u"0"_s;
        percentile = u"0"_s;
        recovery = u"0"_s;
        reduce = u"bilinear"_s;
        exact = false;
    } else if (quality == "balanced"_L1) {
        scale = u"lanczos"_s;
        antiring = u"0"_s;
        percentile = u"0"_s;
        recovery = u"0"_s;
        reduce = u"hermite"_s;
        exact = true;
    }

    std::vector<std::pair<QString, QString>> opts = {
        {u"scale"_s, scale},
        {u"scale-antiring"_s, antiring},
        {u"hdr-peak-percentile"_s, percentile},
        {u"hdr-contrast-recovery"_s, recovery},
        {u"dscale"_s, reduce},
        {u"correct-downscaling"_s, yes(exact)},
        {u"linear-downscaling"_s, yes(exact)},
        {u"sigmoid-upscaling"_s, yes(exact)},
        {u"tone-mapping"_s, toneMapping},
        {u"hdr-compute-peak"_s, yes(measurePeak)},
        {u"deband"_s, yes(deband)},
        {u"interpolation"_s, yes(interpolation)},
        {u"slang"_s, subtitleLanguages.join(u',')},
        {u"alang"_s, audioLanguages.join(u',')},
        {u"sub-hdr-peak"_s, brightness},
        {u"image-subs-hdr-peak"_s, brightness},
        {u"audio-device"_s, audioDevice},
    };
    for (const auto &[k, v] : mpv) {
        opts.emplace_back(k, v);
    }
    return opts;
}

QVariantMap Settings::toVariantMap() const
{
    QVariantList folderList;
    for (const auto &f : folders) {
        folderList.append(QString::fromStdString(f.string()));
    }
    QVariantMap keyMap;
    for (const auto &[k, v] : keys) {
        keyMap.insert(k, v);
    }
    QVariantMap mpvMap;
    for (const auto &[k, v] : mpv) {
        mpvMap.insert(k, v);
    }
    return {
        {u"quality"_s, quality},
        {u"sdrGamma"_s, sdrGamma},
        {u"toneMapping"_s, toneMapping},
        {u"measurePeak"_s, measurePeak},
        {u"deband"_s, deband},
        {u"interpolation"_s, interpolation},
        {u"subtitleLanguages"_s, subtitleLanguages},
        {u"audioLanguages"_s, audioLanguages},
        {u"subtitleBrightness"_s, subtitleBrightness},
        {u"passthrough"_s, passthrough},
        {u"audioDevice"_s, audioDevice},
        {u"stepSmall"_s, stepSmall},
        {u"step"_s, step},
        {u"stepLarge"_s, stepLarge},
        {u"stepBackButton"_s, stepBackButton},
        {u"stepForwardButton"_s, stepForwardButton},
        {u"resume"_s, resume},
        {u"remember"_s, remember},
        {u"playFolder"_s, playFolder},
        {u"details"_s, details},
        {u"thumbnails"_s, thumbnails},
        {u"hideAfter"_s, hideAfter},
        {u"pictures"_s, pictures ? QVariant(QString::fromStdString(pictures->string())) : QVariant()},
        {u"folders"_s, folderList},
        {u"keys"_s, keyMap},
        {u"mpv"_s, mpvMap},
    };
}

QString SettingsStore::templateText()
{
    QString text =
        uR"(# Settings of the media player. What is changed in its window is written here, and what is changed here
# is read when going back to the window. A line that starts with # does not count: it says what is usual.

# How much work the graphics card does when scaling: "best", "balanced" or "light", for modest ones or for the
# battery.
# quality = "best"

# How SDR is shown: "keep" leaves the values of the video as they are, "convert" goes from the curve of
# the video to gamma 2.2, as mpv does.
# sdr-gamma = "keep"

# From HDR to a screen that is not: spline, bt.2390, bt.2446a, st2094-40, hable, mobius, reinhard, clip…
# tone-mapping = "spline"
# Measure each scene instead of believing what the video says of itself.
# measure-peak = true

# These two change the picture.
# deband = false
# interpolation = false

# Languages in order, such as ["es", "en"]. Without any: that of the system for the subtitles, and that of
# the video for the audio.
# subtitle-languages = []
# audio-languages = []

# White of the subtitles on an HDR screen, in cd/m².
# subtitle-brightness = 203.0

# The output for the sound, as `mpv --audio-device=help` calls it.
# audio-device = "auto"
# Dolby and DTS as they are, for a receiver to decode them. An output that does not take them gets them decoded.
# passthrough = false

# In seconds.
# step-small = 1.0
# step = 5.0
# step-large = 20.0
# step-back-button = 10.0
# step-forward-button = 30.0

# Go on where a video was left.
# resume = true
# Keep what has been seen, and up to where.
# remember = true
# At the end, go on with the next video of the folder.
# play-folder = false
# What is being seen (4K, HDR10…) next to the controls.
# details = true
# A small picture of where the mouse points in the seek bar. Only of files of this computer.
# thumbnails = true
# Seconds without moving the mouse for the controls to go.
# hide-after = 2.5

# Folder for the pictures of the video. Without it, the one of the desktop.
# pictures = "/home/me/Pictures"
# Folders of the videos of the home page, such as ["/home/me/Videos", "/mnt/films"]. Without any, that of the
# videos of the desktop.
# folders = []

# Any option of mpv, which goes over all of the above: https://mpv.io/manual
[mpv]
# sub-font = "Inter"

# What each key does.
[keys]
)"_s;
    for (const Action &action : allActions()) {
        QStringList encoded;
        for (const char *key : action.keys) {
            encoded.append(formatTomlString(QString::fromLatin1(key)));
        }
        text += u"# %1 = [%2]\n"_s.arg(QString::fromLatin1(action.id), encoded.join(", "_L1));
    }
    return text;
}

std::optional<Settings> SettingsStore::parseToml(const QString &text, QString *errorOut)
{
    Settings parsed;
    QString section;
    const QStringList lines = text.split(u'\n');
    for (qsizetype lineNo = 0; lineNo < lines.size(); ++lineNo) {
        const QString code = stripInlineComment(lines[lineNo]).trimmed();
        if (code.isEmpty()) {
            continue;
        }
        if (code.startsWith(u'[') && code.endsWith(u']')) {
            section = code.mid(1, code.size() - 2).trimmed();
            continue;
        }
        const qsizetype eq = code.indexOf(u'=');
        if (eq <= 0) {
            if (errorOut) {
                *errorOut = u"line %1: expected key = value"_s.arg(lineNo + 1);
            }
            return std::nullopt;
        }
        QString err;
        const QString key = parseKeyName(QStringView(code).left(eq), err);
        if (!err.isEmpty()) {
            if (errorOut) {
                *errorOut = u"line %1: %2"_s.arg(lineNo + 1).arg(err);
            }
            return std::nullopt;
        }
        const auto val = parseTomlValue(QStringView(code).mid(eq + 1), err);
        if (!val) {
            if (errorOut) {
                *errorOut = u"line %1: %2"_s.arg(lineNo + 1).arg(err);
            }
            return std::nullopt;
        }
        if (section.isEmpty()) {
            if (!applyRootSetting(parsed, key, *val, err)) {
                if (errorOut) {
                    *errorOut = u"line %1: %2"_s.arg(lineNo + 1).arg(err);
                }
                return std::nullopt;
            }
        } else if (section == "mpv"_L1) {
            if (const auto *str = std::get_if<QString>(&*val)) {
                parsed.mpv[key] = *str;
            } else {
                if (errorOut) {
                    *errorOut = u"line %1: [mpv] %2: expected string"_s.arg(lineNo + 1).arg(key);
                }
                return std::nullopt;
            }
        } else if (section == "keys"_L1) {
            if (const auto *list = std::get_if<QStringList>(&*val)) {
                parsed.keys[key] = *list;
            } else {
                if (errorOut) {
                    *errorOut = u"line %1: [keys] %2: expected array of strings"_s.arg(lineNo + 1).arg(key);
                }
                return std::nullopt;
            }
        }
    }
    return parsed;
}

SettingsStore SettingsStore::load(fs::path path)
{
    SettingsStore store;
    store.m_path = std::move(path);
    store.m_modified = fileModified(store.m_path);

    QString text;
    QFile f(QString::fromStdString(store.m_path.string()));
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        text = QString::fromUtf8(f.readAll());
    }
    QString err;
    if (auto parsed = parseToml(text, &err)) {
        store.settings = std::move(*parsed);
        store.m_rawDocument = std::move(text);
    } else {
        std::fprintf(stderr, "mediaplayer: %s: %s\n", store.m_path.c_str(), err.toUtf8().constData());
        store.mistake = std::move(err);
    }
    return store;
}

bool SettingsStore::reload()
{
    if (fileModified(m_path) == m_modified) {
        return false;
    }
    Settings before = settings;
    *this = load(m_path);
    if (mistake) {
        settings = std::move(before);
    }
    return true;
}

std::optional<fs::path> SettingsStore::ensureFile(QString *errorOut)
{
    std::error_code ec;
    if (!fs::exists(m_path, ec)) {
        if (auto err = atomicWrite(m_path, templateText().toUtf8())) {
            if (errorOut) {
                *errorOut = *err;
            }
            return std::nullopt;
        }
        *this = load(m_path);
    }
    return m_path;
}

std::optional<QString> SettingsStore::set(const QString &name, const QJsonValue &value)
{
    if (!m_rawDocument) {
        return mistake.value_or(u"settings file has syntax errors"_s);
    }

    if (name == "keys"_L1) {
        if (!value.isObject()) {
            return u"keys: expected object"_s;
        }
        std::map<QString, QStringList> nextKeys;
        std::map<QString, TomlScalar> table;
        const QJsonObject obj = value.toObject();
        for (auto it = obj.begin(); it != obj.end(); ++it) {
            if (!it.value().isArray()) {
                return u"keys.%1: expected array"_s.arg(it.key());
            }
            QStringList list;
            for (const QJsonValue &entry : it.value().toArray()) {
                if (!entry.isString()) {
                    return u"keys.%1: expected string"_s.arg(it.key());
                }
                list.append(entry.toString());
            }
            nextKeys[it.key()] = list;
            table[it.key()] = TomlScalar(list);
        }
        settings.keys = std::move(nextKeys);
        *m_rawDocument = updateTableSection(*m_rawDocument, u"keys"_s, table);
    } else if (name == "mpv"_L1) {
        if (!value.isObject()) {
            return u"mpv: expected object"_s;
        }
        std::map<QString, QString> nextMpv;
        std::map<QString, TomlScalar> table;
        const QJsonObject obj = value.toObject();
        for (auto it = obj.begin(); it != obj.end(); ++it) {
            if (!it.value().isString()) {
                return u"mpv.%1: expected string"_s.arg(it.key());
            }
            nextMpv[it.key()] = it.value().toString();
            table[it.key()] = TomlScalar(it.value().toString());
        }
        settings.mpv = std::move(nextMpv);
        *m_rawDocument = updateTableSection(*m_rawDocument, u"mpv"_s, table);
    } else if (name == "pictures"_L1 && value.isNull()) {
        settings.pictures = std::nullopt;
        *m_rawDocument = updateRootKey(*m_rawDocument, name, std::nullopt);
    } else {
        QString err;
        auto scalar = jsonToScalarFor(name, value, err);
        if (!scalar) {
            return err;
        }
        Settings candidate = settings;
        if (!applyRootSetting(candidate, name, *scalar, err)) {
            return err;
        }
        settings = std::move(candidate);
        *m_rawDocument = updateRootKey(*m_rawDocument, name, scalar);
    }

    if (auto err = atomicWrite(m_path, m_rawDocument->toUtf8())) {
        return err;
    }
    m_modified = fileModified(m_path);
    return std::nullopt;
}

std::optional<QString> atomicWrite(const fs::path &path, const QByteArray &content)
{
    std::error_code ec;
    if (path.has_parent_path()) {
        fs::create_directories(path.parent_path(), ec);
        if (ec) {
            return QString::fromStdString(ec.message());
        }
    }
    fs::path tmp = path;
    tmp += ".new";
    QFile file(QString::fromStdString(tmp.string()));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return file.errorString();
    }
    if (file.write(content) != content.size() || !file.flush()) {
        const QString err = file.errorString();
        file.close();
        fs::remove(tmp, ec);
        return err;
    }
    file.close();
    fs::rename(tmp, path, ec);
    if (ec) {
        return QString::fromStdString(ec.message());
    }
    return std::nullopt;
}

std::optional<fs::path> desktopFolder(const QString &name)
{
    const char *homeEnv = std::getenv("HOME");
    const fs::path home(homeEnv ? homeEnv : "");
    const char *xdgConfig = std::getenv("XDG_CONFIG_HOME");
    const fs::path config = (xdgConfig && xdgConfig[0] == '/') ? fs::path(xdgConfig) : (home / ".config");
    QFile f(QString::fromStdString((config / "user-dirs.dirs").string()));
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return std::nullopt;
    }
    const QString prefix = name + u'=';
    while (!f.atEnd()) {
        const QString line = QString::fromUtf8(f.readLine()).trimmed();
        if (!line.startsWith(prefix)) {
            continue;
        }
        QString val = line.mid(prefix.size());
        if (val.startsWith(u'"') && val.endsWith(u'"') && val.size() >= 2) {
            val = val.mid(1, val.size() - 2);
        }
        fs::path folder = val.startsWith("$HOME/"_L1) ? (home / val.mid(6).toStdString()) : fs::path(val.toStdString());
        if (folder.is_absolute() && folder != home) {
            return folder;
        }
        return std::nullopt;
    }
    return std::nullopt;
}

fs::path xdgFolder(const char *variable, const char *usual)
{
    const char *env = std::getenv(variable);
    if (env && env[0] == '/') {
        return fs::path(env) / "mediaplayer";
    }
    const char *home = std::getenv("HOME");
    return fs::path(home ? home : "") / usual / "mediaplayer";
}

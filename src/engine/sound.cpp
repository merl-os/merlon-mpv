// SPDX-License-Identifier: GPL-3.0-or-later
#include "sound.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStringList>

#include <array>
#include <utility>

using namespace Qt::StringLiterals;

namespace Sound
{
namespace
{
constexpr std::array<std::pair<const char *, const char *>, 5> s_codecs = {{
    {"AC3", "ac3"},
    {"EAC3", "eac3"},
    {"TrueHD", "truehd"},
    {"DTS", "dts"},
    {"DTS-HD", "dts-hd"},
}};

QStringList texts(const QJsonValue &value)
{
    QStringList out;
    if (value.isString()) {
        out.append(value.toString());
    } else if (value.isObject()) {
        const QJsonObject obj = value.toObject();
        for (auto it = obj.begin(); it != obj.end(); ++it) {
            if (it.value().isString()) {
                out.append(it.value().toString());
            }
        }
    }
    return out;
}
}

std::optional<QString> takes(const QString &device)
{
    QProcess proc;
    proc.setProcessChannelMode(QProcess::SeparateChannels);
    proc.start(u"pw-dump"_s, {});
    if (!proc.waitForFinished(3000) || proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
        return std::nullopt;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(proc.readAllStandardOutput());
    if (!doc.isArray()) {
        return std::nullopt;
    }
    return readDump(doc.array(), device);
}

std::optional<QString> readDump(const QJsonValue &dump, const QString &device)
{
    if (!dump.isArray()) {
        return std::nullopt;
    }
    const QJsonArray objects = dump.toArray();
    QString name;
    if (device.startsWith("pipewire/"_L1)) {
        name = device.mid(9);
    } else if (device == "auto"_L1 || device == "pipewire"_L1 || device.isEmpty()) {
        for (const QJsonValue &obj : objects) {
            const QJsonArray metadata = obj.toObject().value(u"metadata"_s).toArray();
            for (const QJsonValue &entry : metadata) {
                const QJsonObject e = entry.toObject();
                if (e.value(u"key"_s).toString() == "default.audio.sink"_L1) {
                    name = e.value(u"value"_s).toObject().value(u"name"_s).toString();
                    break;
                }
            }
            if (!name.isEmpty()) {
                break;
            }
        }
        if (name.isEmpty()) {
            return std::nullopt;
        }
    } else {
        return std::nullopt;
    }

    QJsonArray formats;
    bool foundSink = false;
    for (const QJsonValue &obj : objects) {
        const QJsonObject info = obj.toObject().value(u"info"_s).toObject();
        if (info.value(u"props"_s).toObject().value(u"node.name"_s).toString() == name) {
            formats = info.value(u"params"_s).toObject().value(u"EnumFormat"_s).toArray();
            foundSink = !formats.isEmpty();
            break;
        }
    }
    if (!foundSink) {
        return std::nullopt;
    }

    QStringList codecs;
    for (const QJsonValue &fmt : formats) {
        codecs.append(texts(fmt.toObject().value(u"iec958Codec"_s)));
    }
    QStringList taken;
    for (const auto &[pwName, mpvName] : s_codecs) {
        if (codecs.contains(QLatin1StringView(pwName))) {
            taken.append(QString::fromLatin1(mpvName));
        }
    }
    return taken.join(u',');
}
}

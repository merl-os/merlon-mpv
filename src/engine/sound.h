// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QJsonValue>
#include <QString>

#include <optional>

namespace Sound
{
/** Default mpv audio-spdif list when PipeWire capabilities are unknown. */
inline constexpr const char *AllCodecs = "ac3,eac3,truehd,dts-hd";

/** Queries PipeWire via `pw-dump` for IEC958 codecs accepted by `device`. */
std::optional<QString> takes(const QString &device);

/** Parses the JSON output of `pw-dump` for `device`. */
std::optional<QString> readDump(const QJsonValue &dump, const QString &device);
}

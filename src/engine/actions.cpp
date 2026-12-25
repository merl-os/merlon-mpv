// SPDX-License-Identifier: GPL-3.0-or-later
#include "actions.h"

#include <algorithm>
#include <array>

using namespace Qt::StringLiterals;

namespace
{
Action filmAction(const char *group, const char *id, std::initializer_list<const char *> keys, bool ofWindow = false, bool always = false)
{
    return Action{id, group, keys, ofWindow, always};
}

Action windowAction(const char *group, const char *id, std::initializer_list<const char *> keys)
{
    return Action{id, group, keys, true, true};
}
}

const std::vector<Action> &allActions()
{
    static const std::vector<Action> actions = {
        windowAction("file", "open", {"Ctrl+O", "Q"}),
        windowAction("file", "open-address", {"Ctrl+U"}),
        filmAction("file", "load-subtitle", {"Ctrl+L"}, true, false),
        filmAction("file", "save-picture", {"F5", "Alt+I"}),
        filmAction("file", "close-film", {"Ctrl+C"}),
        windowAction("file", "quit", {"Alt+X", "Ctrl+Q"}),

        filmAction("playback", "play-pause", {"Space", "Media Play", "Toggle Media Play/Pause"}),
        filmAction("playback", "stop", {".", "Media Stop"}),
        filmAction("playback", "back-button", {}),
        filmAction("playback", "forward-button", {}),
        filmAction("playback", "back-small", {"Shift+Left"}),
        filmAction("playback", "forward-small", {"Shift+Right"}),
        filmAction("playback", "back", {"Left"}),
        filmAction("playback", "forward", {"Right"}),
        filmAction("playback", "back-large", {"Ctrl+Shift+Left"}),
        filmAction("playback", "forward-large", {"Ctrl+Shift+Right"}),
        filmAction("playback", "frame-back", {"Ctrl+Left"}),
        filmAction("playback", "frame-forward", {"Ctrl+Right"}),
        filmAction("playback", "beginning", {"Home"}),
        filmAction("playback", "go-to", {"Ctrl+G"}, true, false),
        filmAction("playback", "previous", {"PgUp", "Media Previous"}),
        filmAction("playback", "next", {"PgDown", "Media Next"}),
        filmAction("playback", "previous-film", {"Ctrl+PgUp"}),
        filmAction("playback", "next-film", {"Ctrl+PgDown"}),
        filmAction("playback", "slower", {"Ctrl+Down"}),
        filmAction("playback", "faster", {"Ctrl+Up"}),
        filmAction("playback", "normal-speed", {"Ctrl+R"}),
        filmAction("playback", "loop-start", {"["}),
        filmAction("playback", "loop-end", {"]"}),
        filmAction("playback", "loop-clear", {"\\"}),
        filmAction("playback", "loop-film", {"Ctrl+Shift+R"}),

        filmAction("audio", "volume-up", {"Up", "Volume Up"}),
        filmAction("audio", "volume-down", {"Down", "Volume Down"}),
        filmAction("audio", "mute", {"Ctrl+M", "Volume Mute"}),
        filmAction("audio", "next-audio", {"A"}),
        filmAction("audio", "previous-audio", {"Shift+A"}),
        filmAction("audio", "audio-earlier", {"Num+-"}),
        filmAction("audio", "audio-later", {"Num++"}),

        filmAction("subtitles", "toggle-subtitles", {"W"}),
        filmAction("subtitles", "next-subtitle", {"S"}),
        filmAction("subtitles", "previous-subtitle", {"Shift+S"}),
        filmAction("subtitles", "subtitles-earlier", {"F1"}),
        filmAction("subtitles", "subtitles-later", {"F2"}),
        filmAction("subtitles", "subtitles-bigger", {"Ctrl++", "Ctrl+="}),
        filmAction("subtitles", "subtitles-smaller", {"Ctrl+-"}),
        filmAction("subtitles", "subtitles-up", {"Shift+Up"}),
        filmAction("subtitles", "subtitles-down", {"Shift+Down"}),

        windowAction("view", "full-screen", {"Alt+Return", "F11", "F"}),
        windowAction("view", "leave", {"Esc"}),
        filmAction("view", "on-top", {"Ctrl+A"}, false, true),
        filmAction("view", "size-50", {"Alt+1"}, true, false),
        filmAction("view", "size-100", {"Alt+2"}, true, false),
        filmAction("view", "size-200", {"Alt+3"}, true, false),
        windowAction("view", "panel-fidelity", {"Ctrl+4", "I"}),
        filmAction("view", "statistics", {"Ctrl+J"}, true, false),
        windowAction("view", "panel-picture", {"Ctrl+5"}),
        windowAction("view", "panel-subtitles", {"Ctrl+6"}),
        windowAction("view", "panel-playlist", {"Ctrl+7"}),
        windowAction("view", "panel-audio", {"Ctrl+8"}),
        windowAction("view", "settings", {"O"}),
        windowAction("view", "palette", {"Ctrl+Shift+P", "Ctrl+K", "?", "Shift+?"}),
    };
    return actions;
}

bool actionRepeats(const QString &id)
{
    static constexpr std::array<const char *, 7> notEnding = {"button", "film", "audio", "subtitle", "start", "end", "clear"};
    static constexpr std::array<const char *, 8> starting = {"back", "forward", "frame", "volume", "audio-", "subtitles-", "slower", "faster"};
    const bool starts = std::ranges::any_of(starting, [&](const char *prefix) {
        return id.startsWith(QLatin1StringView(prefix));
    });
    const bool ends = std::ranges::any_of(notEnding, [&](const char *suffix) {
        return id.endsWith(QLatin1StringView(suffix));
    });
    return starts && !ends;
}

const Action *findAction(const QString &id)
{
    for (const auto &action : allActions()) {
        if (id == QLatin1StringView(action.id)) {
            return &action;
        }
    }
    return nullptr;
}

Keys::Keys(const std::map<QString, QStringList> &changed)
{
    for (const auto &action : allActions()) {
        const QString id = QString::fromLatin1(action.id);
        if (changed.contains(id)) {
            continue;
        }
        for (const char *key : action.keys) {
            m_keys[QString::fromLatin1(key)] = id;
        }
    }
    for (const auto &[id, chosen] : changed) {
        if (findAction(id)) {
            for (const QString &key : chosen) {
                m_keys[key] = id;
            }
        }
    }
}

std::optional<QString> Keys::action(const QString &key) const
{
    const auto it = m_keys.find(key);
    if (it == m_keys.end()) {
        return std::nullopt;
    }
    return it->second;
}

void Keys::bind(std::map<QString, QStringList> &changed, const QString &id, const std::optional<QStringList> &keys)
{
    if (keys) {
        for (auto &[otherId, otherKeys] : changed) {
            otherKeys.removeIf([&](const QString &key) {
                return keys->contains(key);
            });
        }
        changed[id] = *keys;
    } else {
        changed.erase(id);
    }
}

QStringList Keys::of(const QString &id, const std::map<QString, QStringList> &changed) const
{
    QStringList all;
    if (const auto it = changed.find(id); it != changed.end()) {
        all = it->second;
    } else if (const Action *act = findAction(id)) {
        for (const char *key : act->keys) {
            all.append(QString::fromLatin1(key));
        }
    }
    QStringList kept;
    for (const QString &key : all) {
        if (action(key) == id) {
            kept.append(key);
        }
    }
    return kept;
}

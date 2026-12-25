// SPDX-License-Identifier: GPL-3.0-or-later
#include "director.h"

#include <QJsonArray>

#include <mpv/wayland_embed.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace Qt::StringLiterals;
namespace fs = std::filesystem;

namespace
{
constexpr uint64_t ReplyNothing = 0;
constexpr uint64_t ReplySubtitle = 1;
constexpr uint64_t ReplyPicture = 2;

constexpr double VolumeStep = 5.0;
constexpr double DelayStep = 0.1;
constexpr double AudioDelayStep = 0.01;
constexpr std::array<double, 12> Speeds = {0.25, 0.5, 0.75, 0.9, 1.0, 1.1, 1.25, 1.5, 1.75, 2.0, 3.0, 4.0};
}

double nextPlaybackSpeed(double current, bool faster)
{
    if (faster) {
        for (double s : Speeds) {
            if (s > current + 0.001) {
                return s;
            }
        }
    } else {
        for (auto it = Speeds.rbegin(); it != Speeds.rend(); ++it) {
            if (*it < current - 0.001) {
                return *it;
            }
        }
    }
    return current;
}

std::optional<int64_t> cycleTrackId(const std::vector<int64_t> &ids, std::optional<int64_t> current, bool forward, bool allowNone)
{
    std::vector<std::optional<int64_t>> all;
    if (allowNone || ids.empty()) {
        all.push_back(std::nullopt);
    }
    for (int64_t id : ids) {
        all.push_back(id);
    }
    size_t place = 0;
    for (size_t i = 0; i < all.size(); ++i) {
        if (all[i] == current) {
            place = i;
            break;
        }
    }
    const size_t next = (place + (forward ? 1 : all.size() - 1)) % all.size();
    return all[next];
}

void Director::answer(const QJsonObject &request)
{
    const QString cmd = request.value(u"do"_s).toString();
    if (cmd == "open"_L1) {
        QStringList paths;
        for (const QJsonValue &v : request.value(u"paths"_s).toArray()) {
            paths.append(v.toString());
        }
        openPaths(paths, request.value(u"append"_s).toBool());
    } else if (cmd == "mounted"_L1) {
        const QString path = request.value(u"path"_s).toString();
        // Unless another one has been opened while it was waited for.
        if (m_mounting && m_loading && m_loading->path == path) {
            const QString file = request.value(u"file"_s).toString();
            loadFile(file.isEmpty() ? path : file, *std::exchange(m_mounting, std::nullopt));
        }
    } else if (cmd == "key"_L1) {
        const QString key = request.value(u"key"_s).toString();
        const bool again = request.value(u"again"_s).toBool();
        if (const auto id = m_keys.action(key); id && (!again || actionRepeats(*id))) {
            act(*id);
        }
    } else if (cmd == "act"_L1) {
        act(request.value(u"action"_s).toString());
    } else if (cmd == "seek"_L1) {
        const double to = request.value(u"to"_s).toDouble();
        const bool quick = request.value(u"quick"_s).toBool();
        command(ReplyNothing, {u"seek"_s, QString::number(to, 'f', 6), quick ? u"absolute+keyframes"_s : u"absolute+exact"_s});
    } else if (cmd == "peek"_L1) {
        if (m_settings.settings.thumbnails) {
            m_thumbnails->peek(request.value(u"at"_s).toDouble());
        }
    } else if (cmd == "set"_L1) {
        setProperty(request.value(u"name"_s).toString(), request.value(u"value"_s));
    } else if (cmd == "choose"_L1) {
        chooseSetting(toKebabCase(request.value(u"name"_s).toString()), request.value(u"value"_s));
    } else if (cmd == "bind"_L1) {
        auto changed = m_settings.settings.keys;
        const QString action = request.value(u"action"_s).toString();
        std::optional<QStringList> keys;
        if (request.value(u"keys"_s).isArray()) {
            QStringList list;
            for (const QJsonValue &v : request.value(u"keys"_s).toArray()) {
                list.append(v.toString());
            }
            keys = std::move(list);
        }
        Keys::bind(changed, action, keys);
        QJsonObject obj;
        for (const auto &[k, v] : changed) {
            QJsonArray arr;
            for (const QString &item : v) {
                arr.append(item);
            }
            obj.insert(k, arr);
        }
        chooseSetting(u"keys"_s, obj);
    } else if (cmd == "edit-settings"_L1) {
        QString err;
        if (auto path = m_settings.ensureFile(&err)) {
            emitEvent(u"edit"_s, {{u"path"_s, QString::fromStdString(path->string())}});
        } else {
            emitEvent(u"error"_s, {{u"kind"_s, u"settings"_s}, {u"text"_s, err}});
        }
    } else if (cmd == "reload-settings"_L1) {
        const Settings before = m_settings.settings;
        if (m_settings.reload()) {
            changedSettings(before);
        }
        if (!m_film) {
            lookForFilms();
        }
    } else if (cmd == "night-light"_L1) {
        const QJsonValue t = request.value(u"temperature"_s);
        m_nightLight = t.isDouble() ? std::optional<double>(t.toDouble()) : std::nullopt;
    } else if (cmd == "cover"_L1) {
        m_covered = std::clamp(request.value(u"part"_s).toDouble(), 0.0, 0.9);
        placeSubtitles(m_subtitleHeight);
    } else if (cmd == "play"_L1) {
        const int idx = request.value(u"index"_s).toInt(-1);
        if (idx >= 0) {
            loadPath(m_playlist.go(static_cast<size_t>(idx)));
        }
    } else if (cmd == "remove"_L1) {
        const int idx = request.value(u"index"_s).toInt(-1);
        if (idx >= 0) {
            m_playlist.remove(static_cast<size_t>(idx));
            tellPlaylist();
        }
    } else if (cmd == "forget"_L1) {
        const QJsonValue p = request.value(u"path"_s);
        m_history.forget(p.isString() ? std::optional<QString>(p.toString()) : std::nullopt);
        m_history.save();
        tell({{u"recent"_s, m_history.recent()}});
        m_pictured.clear();
        lookForFilms();
    } else if (cmd == "capture"_L1) {
        m_capturePath = fs::path(request.value(u"to"_s).toString().toStdString());
        mpv_wayland_embed_capture(m_mpv->raw());
    } else if (cmd == "measure"_L1) {
        startMeasuring(request.value(u"seconds"_s).toDouble(), fs::path(request.value(u"to"_s).toString().toStdString()));
    }
}

void Director::chooseSetting(const QString &name, const QJsonValue &value)
{
    const Settings before = m_settings.settings;
    if (auto err = m_settings.set(name, value)) {
        emitEvent(u"error"_s, {{u"kind"_s, u"settings"_s}, {u"text"_s, *err}});
    }
    changedSettings(before);
}

void Director::changedSettings(const Settings &before)
{
    m_keys = Keys(m_settings.settings.keys);
    applySettings(before);
    tellSettings();
    if (before.folders != m_settings.settings.folders) {
        lookForFilms();
    }
}

void Director::command(uint64_t id, const QStringList &arguments) const
{
    if (int rc = m_mpv->ask(id, arguments); rc < 0) {
        std::fprintf(stderr, "mediaplayer: %s: %s\n", arguments.join(u' ').toUtf8().constData(), Mpv::errorString(rc).toUtf8().constData());
    }
}

void Director::handleReply(const MpvEventReply &reply)
{
    if (reply.id == ReplySubtitle) {
        if (reply.ok) {
            choseSubtitle();
        } else {
            emitEvent(u"error"_s, {{u"kind"_s, u"subtitle"_s}, {u"text"_s, reply.error}});
        }
    } else if (reply.id == ReplyPicture) {
        if (reply.ok) {
            emitEvent(u"osd"_s, {{u"id"_s, u"picture"_s}, {u"value"_s, reply.value.toObject().value(u"filename"_s).toVariant()}});
        } else {
            emitEvent(u"error"_s, {{u"kind"_s, u"picture"_s}, {u"text"_s, reply.error}});
        }
    } else if (!reply.ok) {
        std::fprintf(stderr, "mediaplayer: %s\n", reply.error.toUtf8().constData());
    }
}

void Director::osd(const QString &id, const QVariant &value) const
{
    emitEvent(u"osd"_s, {{u"id"_s, id}, {u"value"_s, value}});
}

void Director::openPaths(const QStringList &paths, bool append)
{
    QStringList subtitles;
    QStringList films;
    for (const QString &p : paths) {
        if (isSubtitleFile(p)) {
            subtitles.append(p);
        } else {
            films.append(p);
        }
    }
    if (films.isEmpty()) {
        if (m_film) {
            for (const QString &sub : subtitles) {
                addSubtitle(sub);
            }
        }
        return;
    }
    if (append && m_film) {
        m_playlist.append(films);
        tellPlaylist();
        return;
    }
    m_playlist = Playlist::open(films);
    const auto cur = m_playlist.current();
    if (cur) {
        loadPath(cur);
    } else {
        emitEvent(u"error"_s, {{u"kind"_s, u"empty"_s}, {u"text"_s, QString()}, {u"path"_s, films.first()}});
    }
    if (m_loading && !subtitles.isEmpty()) {
        m_loading->pendingSubtitle = subtitles.first();
    }
}

void Director::loadPath(const std::optional<QString> &path)
{
    if (!path) {
        return;
    }
    remember();
    OpenFilm film;
    film.path = *path;

    QStringList options;
    std::optional<double> resumed;
    if (const Seen *seen = m_history.find(film.path)) {
        if (m_settings.settings.resume) {
            resumed = seen->resume();
        }
        if (resumed) {
            options.append(u"start=%1"_s.arg(*resumed, 0, 'f', 3));
        }
        film.audio = seen->audio;
        film.subtitle = seen->subtitle;
        if (seen->audio) {
            options.append(u"aid=%1"_s.arg(*seen->audio));
        }
        if (seen->subtitle) {
            if (seen->subtitle->startsWith(u'/')) {
                film.pendingSubtitle = seen->subtitle;
            } else {
                options.append(u"sid=%1"_s.arg(*seen->subtitle));
            }
        }
    }

    tell({
        {u"loaded"_s, true},
        {u"path"_s, film.path},
        {u"title"_s, filmTitle(film.path)},
        {u"eofReached"_s, false},
    });
    tellPlaylist();
    setProperty(u"pause"_s, true);
    m_starting = false;
    m_paused = false;
    tell({{u"pause"_s, false}});
    settlePassthrough();
    m_mounting.reset();
    if (isShare(film.path)) {
        m_mounting = options.join(u',');
        emitEvent(u"mount"_s, {{u"path"_s, film.path}});
    } else {
        loadFile(film.path, options.join(u','));
    }
    m_loading = std::move(film);
    if (resumed) {
        osd(u"resumed"_s, *resumed);
    }
}

void Director::loadFile(const QString &file, const QString &options) const
{
    command(ReplyNothing, {u"loadfile"_s, file, u"replace"_s, u"-1"_s, options});
}

void Director::tellPlaylist() const
{
    tell({{u"playlist"_s, m_playlist.describe()}});
}

void Director::afterTheEnd()
{
    if (m_playlist.chosen || m_settings.settings.playFolder) {
        loadPath(m_playlist.step(true));
    }
}

void Director::addSubtitle(const QString &path)
{
    command(ReplySubtitle, {u"sub-add"_s, path, u"cached"_s});
    setProperty(u"sub-visibility"_s, true);
}

void Director::choseSubtitle()
{
    const QJsonObject chosen = m_mpv->value("current-tracks/sub").toObject();
    std::optional<QString> sub;
    if (chosen.value(u"external-filename"_s).isString()) {
        sub = chosen.value(u"external-filename"_s).toString();
    } else if (chosen.value(u"id"_s).isDouble()) {
        sub = QString::number(chosen.value(u"id"_s).toInteger());
    } else {
        sub = u"no"_s;
    }
    if (m_film) {
        m_film->subtitle = sub;
    }
}

void Director::setProperty(const QString &name, const QJsonValue &value)
{
    if (name == "audio-delay"_L1) {
        setAudioDelay(value.toDouble());
        return;
    }
    if (name == "sub-pos"_L1) {
        placeSubtitles(value.toDouble(100.0));
        return;
    }
    if (name == "pause"_L1 && m_starting) {
        *m_starting = value.toBool();
        m_paused = *m_starting;
        tell({{u"pause"_s, m_paused}});
        return;
    }
    QString text;
    if (value.isBool()) {
        text = value.toBool() ? u"yes"_s : u"no"_s;
    } else if (value.isString()) {
        text = value.toString();
    } else if (value.isDouble()) {
        text = QString::number(value.toDouble(), 'g', 15);
    } else {
        text = value.toVariant().toString();
    }
    if (int rc = m_mpv->set(name, text); rc < 0) {
        std::fprintf(stderr, "mediaplayer: %s=%s: %s\n", name.toUtf8().constData(), text.toUtf8().constData(), Mpv::errorString(rc).toUtf8().constData());
    } else if (name == "sid"_L1) {
        choseSubtitle();
    } else if (name == "aid"_L1 && m_film) {
        m_film->audio = text;
    }
}

double Director::mpvNumber(const char *name) const
{
    return m_mpv->number(name).value_or(0.0);
}

bool Director::mpvFlag(const char *name) const
{
    return m_mpv->value(name).toBool();
}

void Director::moveBy(const QString &name, double step, double lowest, double highest)
{
    const double cur = m_mpv->number(name).value_or(0.0);
    const double val = std::clamp(std::round((cur + step) * 1000.0) / 1000.0, lowest, highest);
    setProperty(name, val);
    osd(name, val);
}

void Director::changeTrack(const QString &kind, bool forward)
{
    std::vector<int64_t> ids;
    std::optional<int64_t> current;
    for (const Track &t : m_tracks) {
        if (t.kind == kind) {
            ids.push_back(t.id);
            if (t.selected) {
                current = t.id;
            }
        }
    }
    const auto next = cycleTrackId(ids, current, forward, kind == "sub"_L1);
    setProperty(kind == "sub"_L1 ? u"sid"_s : u"aid"_s, next ? QJsonValue(static_cast<qint64>(*next)) : QJsonValue(u"no"_s));
    if (kind == "sub"_L1 && next) {
        setProperty(u"sub-visibility"_s, true);
    }
    osd(kind, next ? QVariant(static_cast<qint64>(*next)) : QVariant());
}

void Director::jump(double seconds) const
{
    command(ReplyNothing, {u"seek"_s, QString::number(seconds, 'g', 15), u"relative+exact"_s});
    osd(u"seek"_s, seconds);
}

void Director::stepFilm(bool forward)
{
    loadPath(m_playlist.step(forward));
}

void Director::act(const QString &id)
{
    const Action *action = findAction(id);
    if (!action) {
        return;
    }
    if (!action->always && !m_film) {
        return;
    }
    if (action->ofWindow) {
        emitEvent(u"act"_s, {{u"action"_s, id}});
        return;
    }
    const Settings &steps = m_settings.settings;
    if (id == "save-picture"_L1) {
        savePicture();
    } else if (id == "close-film"_L1) {
        command(ReplyNothing, {u"stop"_s});
    } else if (id == "play-pause"_L1) {
        if (m_ended) {
            command(ReplyNothing, {u"seek"_s, u"0"_s, u"absolute+exact"_s});
        }
        const bool pause = !m_ended && !m_paused;
        setProperty(u"pause"_s, pause);
        osd(u"pause"_s, pause);
    } else if (id == "stop"_L1) {
        setProperty(u"pause"_s, true);
        command(ReplyNothing, {u"seek"_s, u"0"_s, u"absolute+exact"_s});
        osd(u"stop"_s);
    } else if (id == "back-button"_L1) {
        jump(-steps.stepBackButton);
    } else if (id == "forward-button"_L1) {
        jump(steps.stepForwardButton);
    } else if (id == "back-small"_L1) {
        jump(-steps.stepSmall);
    } else if (id == "forward-small"_L1) {
        jump(steps.stepSmall);
    } else if (id == "back"_L1) {
        jump(-steps.step);
    } else if (id == "forward"_L1) {
        jump(steps.step);
    } else if (id == "back-large"_L1) {
        jump(-steps.stepLarge);
    } else if (id == "forward-large"_L1) {
        jump(steps.stepLarge);
    } else if (id == "frame-back"_L1) {
        command(ReplyNothing, {u"frame-back-step"_s});
        osd(u"frame"_s, -1);
    } else if (id == "frame-forward"_L1) {
        command(ReplyNothing, {u"frame-step"_s});
        osd(u"frame"_s, 1);
    } else if (id == "beginning"_L1) {
        command(ReplyNothing, {u"seek"_s, u"0"_s, u"absolute+exact"_s});
        osd(u"seek"_s);
    } else if (id == "previous"_L1 || id == "next"_L1) {
        const bool forward = (id == "next"_L1);
        const double chapter = mpvNumber("chapter");
        const double last = mpvNumber("chapters") - 1.0;
        const bool atStart = m_film && m_film->position < 3.0;
        if (last >= 0.0 && (forward ? chapter < last : (chapter > 0.0 || !atStart))) {
            command(ReplyNothing, {u"add"_s, u"chapter"_s, forward ? u"1"_s : u"-1"_s});
            osd(u"chapter"_s);
        } else if (forward || atStart) {
            stepFilm(forward);
        } else {
            command(ReplyNothing, {u"seek"_s, u"0"_s, u"absolute+exact"_s});
            osd(u"seek"_s);
        }
    } else if (id == "previous-film"_L1) {
        stepFilm(false);
    } else if (id == "next-film"_L1) {
        stepFilm(true);
    } else if (id == "slower"_L1 || id == "faster"_L1) {
        const double speed = nextPlaybackSpeed(mpvNumber("speed"), id == "faster"_L1);
        setProperty(u"speed"_s, speed);
        osd(u"speed"_s, speed);
    } else if (id == "normal-speed"_L1) {
        setProperty(u"speed"_s, 1.0);
        osd(u"speed"_s, 1);
    } else if (id == "loop-start"_L1 || id == "loop-end"_L1) {
        const double pos = mpvNumber("time-pos");
        const QString prop = (id == "loop-start"_L1) ? u"ab-loop-a"_s : u"ab-loop-b"_s;
        setProperty(prop, pos);
        osd(prop, pos);
    } else if (id == "loop-clear"_L1) {
        setProperty(u"ab-loop-a"_s, u"no"_s);
        setProperty(u"ab-loop-b"_s, u"no"_s);
        osd(u"ab-loop-a"_s);
    } else if (id == "loop-film"_L1) {
        const bool on = m_mpv->get("loop-file").value_or(u"no"_s) == "no"_L1;
        setProperty(u"loop-file"_s, on ? u"inf"_s : u"no"_s);
        osd(u"loop-film"_s, on);
    } else if (id == "on-top"_L1) {
        QString err;
        if (auto above = toggleOnTop(m_wlDisplay, &err)) {
            osd(u"on-top"_s, *above);
        } else {
            emitEvent(u"error"_s, {{u"kind"_s, u"on-top"_s}, {u"text"_s, err}});
        }
    } else if (id == "volume-up"_L1 || id == "volume-down"_L1) {
        const bool up = (id == "volume-up"_L1);
        if (up && mpvFlag("mute")) {
            setProperty(u"mute"_s, false);
        }
        moveBy(u"volume"_s, up ? VolumeStep : -VolumeStep, 0.0, 100.0);
    } else if (id == "mute"_L1) {
        const bool mute = !mpvFlag("mute");
        setProperty(u"mute"_s, mute);
        osd(u"mute"_s, mute);
    } else if (id == "next-audio"_L1) {
        changeTrack(u"audio"_s, true);
    } else if (id == "previous-audio"_L1) {
        changeTrack(u"audio"_s, false);
    } else if (id == "audio-earlier"_L1 || id == "audio-later"_L1) {
        const double step = (id == "audio-later"_L1) ? AudioDelayStep : -AudioDelayStep;
        setAudioDelay(std::round((m_audioDelay + step) * 1000.0) / 1000.0);
        osd(u"audio-delay"_s, m_audioDelay);
    } else if (id == "toggle-subtitles"_L1) {
        const bool chosen = std::ranges::any_of(m_tracks, [](const Track &t) {
            return t.kind == "sub"_L1 && t.selected;
        });
        if (chosen) {
            const bool vis = !mpvFlag("sub-visibility");
            setProperty(u"sub-visibility"_s, vis);
            osd(u"sub-visibility"_s, vis);
        } else {
            changeTrack(u"sub"_s, true);
        }
    } else if (id == "next-subtitle"_L1) {
        changeTrack(u"sub"_s, true);
    } else if (id == "previous-subtitle"_L1) {
        changeTrack(u"sub"_s, false);
    } else if (id == "subtitles-earlier"_L1) {
        moveBy(u"sub-delay"_s, -DelayStep, -3600.0, 3600.0);
    } else if (id == "subtitles-later"_L1) {
        moveBy(u"sub-delay"_s, DelayStep, -3600.0, 3600.0);
    } else if (id == "subtitles-bigger"_L1) {
        moveBy(u"sub-scale"_s, 0.05, 0.2, 4.0);
    } else if (id == "subtitles-smaller"_L1) {
        moveBy(u"sub-scale"_s, -0.05, 0.2, 4.0);
    } else if (id == "subtitles-up"_L1 || id == "subtitles-down"_L1) {
        const double step = (id == "subtitles-up"_L1) ? -1.0 : 1.0;
        placeSubtitles(std::clamp(m_subtitleHeight + step, 0.0, 150.0));
        osd(u"sub-pos"_s, m_subtitleHeight);
    } else {
        std::fprintf(stderr, "mediaplayer: %s: nobody does it\n", id.toUtf8().constData());
    }
}

void Director::savePicture() const
{
    if (!m_film) {
        return;
    }
    fs::path folder;
    if (m_settings.settings.pictures) {
        folder = *m_settings.settings.pictures;
    } else if (auto pics = desktopFolder(u"XDG_PICTURES_DIR"_s)) {
        folder = *pics;
    } else {
        const char *home = std::getenv("HOME");
        folder = fs::path(home ? home : "");
    }
    const double time = std::max(0.0, m_film->position);
    const uint64_t minutes = static_cast<uint64_t>(time / 60.0);
    const double seconds = std::fmod(time, 60.0);
    char timeBuf[64];
    std::snprintf(timeBuf,
                  sizeof(timeBuf),
                  "%llu.%02llu.%06.3f",
                  static_cast<unsigned long long>(minutes / 60),
                  static_cast<unsigned long long>(minutes % 60),
                  seconds);
    QString name = u"%1 %2.png"_s.arg(filmTitle(m_film->path), QString::fromLatin1(timeBuf));
    name.replace(u'/', u'-');
    std::error_code ec;
    fs::create_directories(folder, ec);
    const fs::path target = folder / name.toStdString();
    command(ReplyPicture, {u"screenshot-to-file"_s, QString::fromStdString(target.string()), u"subtitles"_s});
}

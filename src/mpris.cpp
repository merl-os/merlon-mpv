// SPDX-License-Identifier: GPL-3.0-or-later
#include "mpris.h"

#include "film.h"
#include "window.h"

#include <KAboutData>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QJsonArray>
#include <QMetaProperty>

using namespace Qt::StringLiterals;

namespace
{
constexpr auto s_path = "/org/mpris/MediaPlayer2"_L1;
constexpr double s_second = 1e6;
const QStringList s_schemes = {u"file"_s, u"http"_s, u"https"_s};

QDBusObjectPath track()
{
    return QDBusObjectPath(u"/org/mediaplayer/film"_s);
}

/** All that an interface says now. */
QVariantMap properties(const QObject *adaptor)
{
    QVariantMap properties;
    const QMetaObject *meta = adaptor->metaObject();
    for (int i = meta->propertyOffset(); i < meta->propertyCount(); ++i) {
        const QMetaProperty property = meta->property(i);
        // Whoever wants to know where it goes asks for it.
        if (!property.isConstant() && QLatin1StringView(property.name()) != "Position"_L1) {
            properties.insert(QString::fromLatin1(property.name()), property.read(adaptor));
        }
    }
    return properties;
}

void tellChanges(const QObject *adaptor, QVariantMap &before)
{
    const QVariantMap now = properties(adaptor);
    QVariantMap changes;
    for (auto it = now.cbegin(); it != now.cend(); ++it) {
        if (before.value(it.key()) != it.value()) {
            changes.insert(it.key(), it.value());
        }
    }
    before = now;
    if (changes.isEmpty()) {
        return;
    }
    const QMetaObject *meta = adaptor->metaObject();
    const QString interface = QString::fromLatin1(meta->classInfo(meta->indexOfClassInfo("D-Bus Interface")).value());
    QDBusMessage message = QDBusMessage::createSignal(s_path, u"org.freedesktop.DBus.Properties"_s, u"PropertiesChanged"_s);
    message.setArguments({interface, changes, QStringList()});
    QDBusConnection::sessionBus().send(message);
}
}

Mpris::Mpris(Film *film, Window *window)
    : QObject(film)
    , m_film(film)
    , m_window(window)
{
    auto root = new MprisRoot(this);
    auto player = new MprisPlayer(this);
    m_root = properties(root);
    m_player = properties(player);

    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.registerObject(s_path, this);
    const QString name = u"org.mpris.MediaPlayer2.mediaplayer"_s;
    // With another window open, each one has its own.
    if (!bus.registerService(name)) {
        bus.registerService(name + u".instance%1"_s.arg(QCoreApplication::applicationPid()));
    }

    connect(film, &Film::told, this, [this, player](const QVariantMap &changes) {
        if (changes.size() == 1 && changes.contains(u"timePos"_s)) {
            // The first one after going somewhere else is where it is now.
            if (m_seeking && !m_film->value(u"seeking"_s).toBool()) {
                m_seeking = false;
                Q_EMIT player->Seeked(player->position());
            }
            return;
        }
        m_seeking |= changes.value(u"seeking"_s).toBool();
        tellChanges(player, m_player);
    });
    connect(window, &QWindow::visibilityChanged, this, [this, root] {
        tellChanges(root, m_root);
    });
}

Film *Mpris::film() const
{
    return m_film;
}

Window *Mpris::window() const
{
    return m_window;
}

MprisRoot::MprisRoot(Mpris *mpris)
    : QDBusAbstractAdaptor(mpris)
    , m_mpris(mpris)
{
}

bool MprisRoot::yes() const
{
    return true;
}

bool MprisRoot::no() const
{
    return false;
}

bool MprisRoot::fullscreen() const
{
    return m_mpris->window()->visibility() == QWindow::FullScreen;
}

void MprisRoot::setFullscreen(bool wanted)
{
    if (wanted != fullscreen()) {
        m_mpris->window()->toggleFullScreen();
    }
}

QString MprisRoot::identity() const
{
    return KAboutData::applicationData().displayName();
}

QString MprisRoot::desktopEntry() const
{
    return KAboutData::applicationData().desktopFileName();
}

QStringList MprisRoot::schemes() const
{
    return s_schemes;
}

QStringList MprisRoot::types() const
{
    return {u"video/x-matroska"_s, u"video/mp4"_s, u"video/webm"_s, u"video/mp2t"_s, u"video/quicktime"_s, u"video/x-msvideo"_s};
}

void MprisRoot::Raise()
{
    m_mpris->window()->raise();
    m_mpris->window()->requestActivate();
}

void MprisRoot::Quit()
{
    m_mpris->window()->close();
}

MprisPlayer::MprisPlayer(Mpris *mpris)
    : QDBusAbstractAdaptor(mpris)
    , m_film(mpris->film())
{
}

void MprisPlayer::act(const QString &action)
{
    m_film->ask({{u"do"_s, u"act"_s}, {u"action"_s, action}});
}

bool MprisPlayer::loaded() const
{
    return m_film->value(u"loaded"_s).toBool();
}

bool MprisPlayer::yes() const
{
    return true;
}

QString MprisPlayer::status() const
{
    if (!loaded()) {
        return u"Stopped"_s;
    }
    const bool still = m_film->value(u"pause"_s).toBool() || m_film->value(u"eofReached"_s).toBool();
    return still ? u"Paused"_s : u"Playing"_s;
}

QString MprisPlayer::loop() const
{
    // mpv says `false` or `no`, and `inf` or a number.
    const QString loop = m_film->value(u"loopFile"_s).toString();
    return loop == "no"_L1 || loop == "false"_L1 ? u"None"_s : u"Track"_s;
}

void MprisPlayer::setLoop(const QString &loop)
{
    m_film->set(u"loop-file"_s, loop == "None"_L1 ? u"no"_s : u"inf"_s);
}

double MprisPlayer::rate() const
{
    return m_film->value(u"speed"_s).toDouble();
}

void MprisPlayer::setRate(double rate)
{
    if (rate > 0) {
        m_film->set(u"speed"_s, qBound(minimumRate(), rate, maximumRate()));
    }
}

double MprisPlayer::minimumRate() const
{
    return 0.25;
}

double MprisPlayer::maximumRate() const
{
    return 4;
}

QVariantMap MprisPlayer::metadata() const
{
    if (!loaded()) {
        return {{u"mpris:trackid"_s, QVariant::fromValue(QDBusObjectPath(u"/org/mpris/MediaPlayer2/TrackList/NoTrack"_s))}};
    }
    const QString path = m_film->value(u"path"_s).toString();
    const QString face = m_film->value(u"face"_s).toString();
    QVariantMap metadata = {
        {u"mpris:trackid"_s, QVariant::fromValue(track())},
        {u"mpris:length"_s, qlonglong(m_film->value(u"duration"_s).toDouble() * s_second)},
        {u"xesam:title"_s, m_film->value(u"title"_s).toString()},
        {u"xesam:url"_s, path.startsWith(u'/') ? QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded) : path},
    };
    if (!face.isEmpty()) {
        metadata.insert(u"mpris:artUrl"_s, QUrl::fromLocalFile(face).toString(QUrl::FullyEncoded));
    }
    return metadata;
}

double MprisPlayer::volume() const
{
    return m_film->value(u"mute"_s).toBool() ? 0 : m_film->value(u"volume"_s).toDouble() / 100;
}

void MprisPlayer::setVolume(double volume)
{
    m_film->set(u"mute"_s, false);
    m_film->set(u"volume"_s, qBound(0.0, volume * 100, 100.0));
}

qlonglong MprisPlayer::position() const
{
    return qlonglong(m_film->value(u"timePos"_s).toDouble() * s_second);
}

bool MprisPlayer::canGoNext() const
{
    const QVariantMap list = m_film->value(u"playlist"_s).toMap();
    return loaded() && (list.value(u"index"_s).toInt() + 1 < list.value(u"items"_s).toList().size() || !m_film->value(u"chapterList"_s).toList().isEmpty());
}

bool MprisPlayer::canSeek() const
{
    return loaded() && m_film->value(u"seekable"_s).toBool();
}

void MprisPlayer::Next()
{
    act(u"next"_s);
}

void MprisPlayer::Previous()
{
    act(u"previous"_s);
}

void MprisPlayer::Pause()
{
    m_film->set(u"pause"_s, true);
}

void MprisPlayer::PlayPause()
{
    act(u"play-pause"_s);
}

void MprisPlayer::Stop()
{
    act(u"stop"_s);
}

void MprisPlayer::Play()
{
    if (status() == "Paused"_L1) {
        act(u"play-pause"_s);
    }
}

void MprisPlayer::Seek(qlonglong offset)
{
    const double to = m_film->value(u"timePos"_s).toDouble() + double(offset) / s_second;
    const double end = m_film->value(u"duration"_s).toDouble();
    if (end > 0 && to >= end) {
        act(u"next-film"_s);
    } else if (canSeek()) {
        m_film->ask({{u"do"_s, u"seek"_s}, {u"to"_s, qMax(0.0, to)}});
    }
}

void MprisPlayer::SetPosition(const QDBusObjectPath &of, qlonglong position)
{
    const double to = double(position) / s_second;
    // For another film, or out of this one, it says that nothing has to be done.
    if (of == track() && canSeek() && to >= 0 && to <= m_film->value(u"duration"_s).toDouble()) {
        m_film->ask({{u"do"_s, u"seek"_s}, {u"to"_s, to}});
    }
}

void MprisPlayer::OpenUri(const QString &address)
{
    const QUrl url(address);
    if (s_schemes.contains(url.scheme())) {
        m_film->ask({{u"do"_s, u"open"_s}, {u"paths"_s, QJsonArray{Window::path(url)}}});
    }
}

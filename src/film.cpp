// SPDX-License-Identifier: GPL-3.0-or-later
#include "film.h"

#include "engine/director.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

#include <utility>

using namespace Qt::StringLiterals;

namespace
{
/** In milliseconds: somebody may be typing a password. */
constexpr int s_mountWithin = 120000;
}

Film::Film(QObject *parent)
    : QQmlPropertyMap(this, parent)
{
    // QML does not find out about keys that appear later.
    const QVariantMap empty;
    const QVariantList none;
    const QVariantMap start = {
        {u"abLoopA"_s, {}},
        {u"abLoopB"_s, {}},
        {u"actions"_s, none},
        {u"audioDelay"_s, 0.0},
        {u"audioDevice"_s, u"auto"_s},
        {u"audioDeviceList"_s, none},
        {u"brightness"_s, 0},
        {u"chapter"_s, -1},
        {u"chapterList"_s, none},
        {u"containerFps"_s, 0.0},
        {u"contrast"_s, 0},
        {u"deinterlace"_s, u"no"_s},
        {u"display"_s, empty},
        {u"duration"_s, 0.0},
        {u"eofReached"_s, false},
        {u"face"_s, {}},
        {u"fidelity"_s, empty},
        {u"gamma"_s, 0},
        {u"hue"_s, 0},
        {u"hwdecCurrent"_s, {}},
        {u"library"_s, empty},
        {u"loaded"_s, false},
        {u"loopFile"_s, u"no"_s},
        {u"mediaTitle"_s, QString()},
        {u"mistake"_s, {}},
        {u"mute"_s, false},
        {u"output"_s, empty},
        {u"panscan"_s, 0.0},
        {u"passthroughRefused"_s, false},
        {u"path"_s, QString()},
        {u"pause"_s, false},
        {u"pausedForCache"_s, false},
        {u"playlist"_s, QVariantMap{{u"items"_s, none}, {u"index"_s, 0}}},
        {u"recent"_s, none},
        {u"refreshRate"_s, 0.0},
        {u"saturation"_s, 0},
        {u"seekable"_s, false},
        {u"seeking"_s, false},
        {u"settings"_s, empty},
        {u"settingsFile"_s, QString()},
        {u"shortcuts"_s, empty},
        {u"speed"_s, 1.0},
        {u"subDelay"_s, 0.0},
        {u"subPos"_s, 100.0},
        {u"subScale"_s, 1.0},
        {u"subVisibility"_s, true},
        {u"thumbnail"_s, empty},
        {u"timePos"_s, 0.0},
        {u"title"_s, QString()},
        {u"trackList"_s, none},
        {u"videoAspectOverride"_s, -2.0},
        {u"videoParams"_s, empty},
        {u"volume"_s, 100.0},
    };
    for (auto it = start.cbegin(); it != start.cend(); ++it) {
        insert(it.key(), it.value());
    }
}

void Film::setDirector(Director *director)
{
    m_director = director;
}

void Film::tell(const QVariantMap &message)
{
    QMetaObject::invokeMethod(
        this,
        [this, message] {
            receive(message);
        },
        Qt::QueuedConnection);
}

void Film::show(const QImage &thumbnail)
{
    QMetaObject::invokeMethod(
        this,
        [this, thumbnail] {
            m_thumbnail = thumbnail;
            // With another number, for QML to ask for it again.
            insert(u"thumbnail"_s, QVariantMap{{u"number"_s, ++m_shown}, {u"width"_s, thumbnail.width()}, {u"height"_s, thumbnail.height()}});
        },
        Qt::QueuedConnection);
}

QImage Film::thumbnail() const
{
    return m_thumbnail;
}

void Film::start()
{
    for (const QVariantMap &told : std::exchange(m_held, std::nullopt).value_or(QList<QVariantMap>())) {
        receive(told);
    }
}

void Film::receive(const QVariantMap &told)
{
    if (m_held) {
        m_held->append(told);
        return;
    }
    if (told.value(u"event"_s) == "mount"_L1) {
        mount(told.value(u"path"_s).toString());
        return;
    }
    if (told.contains(u"event"_s)) {
        Q_EMIT happened(told);
        return;
    }
    for (auto it = told.cbegin(); it != told.cend(); ++it) {
        if (!contains(it.key())) {
            qWarning("%s: QML does not know it", qPrintable(it.key()));
        }
        // Lists have to stay lists, even if there is nothing now.
        const QVariant now = value(it.key());
        const bool list = now.typeId() == QMetaType::QVariantList;
        insert(it.key(), it->isNull() && list ? QVariant(QVariantList()) : it.value());
    }
    Q_EMIT this->told(told);
}

/** KIO shows shared folders as files, and asks for the password if there is one. */
void Film::mount(const QString &path)
{
    auto message = QDBusMessage::createMethodCall(u"org.kde.KIOFuse"_s, u"/org/kde/KIOFuse"_s, u"org.kde.KIOFuse.VFS"_s, u"mountUrl"_s);
    message << path;
    auto watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message, s_mountWithin), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, path, watcher] {
        const QDBusPendingReply<QString> reply = *watcher;
        if (reply.isError()) {
            qWarning().noquote() << path << reply.error().message();
        }
        ask({{u"do"_s, u"mounted"_s}, {u"path"_s, path}, {u"file"_s, reply.isError() ? QString() : reply.value()}});
        watcher->deleteLater();
    });
}

void Film::ask(const QJsonObject &request)
{
    if (m_director) {
        m_director->ask(request);
    }
}

void Film::set(const QString &name, const QJsonValue &value)
{
    ask({{u"do"_s, u"set"_s}, {u"name"_s, name}, {u"value"_s, value}});
}

void Film::choose(const QString &name, const QJsonValue &value)
{
    ask({{u"do"_s, u"choose"_s}, {u"name"_s, name}, {u"value"_s, value}});
}

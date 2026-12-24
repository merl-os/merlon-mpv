// SPDX-License-Identifier: GPL-3.0-or-later
#include "film.h"

#include "engine.h"

#include <QJsonDocument>

using namespace Qt::StringLiterals;

void ask(Engine *engine, const QJsonObject &request)
{
    engine_ask(engine, QJsonDocument(request).toJson(QJsonDocument::Compact).constData());
}

Film::Film(QObject *parent)
    : QQmlPropertyMap(this, parent)
{
    // QML does not find out about those that appear later.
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
        {u"loaded"_s, false},
        {u"loopFile"_s, u"no"_s},
        {u"mediaTitle"_s, QString()},
        {u"mistake"_s, {}},
        {u"mute"_s, false},
        {u"output"_s, empty},
        {u"panscan"_s, 0.0},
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

void Film::setEngine(Engine *engine)
{
    m_engine = engine;
}

void Film::tell(const QByteArray &message)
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

void Film::receive(const QByteArray &message)
{
    const QVariantMap told = QJsonDocument::fromJson(message).object().toVariantMap();
    if (told.contains(u"event"_s)) {
        Q_EMIT happened(told);
        return;
    }
    for (auto it = told.cbegin(); it != told.cend(); ++it) {
        if (!contains(it.key())) {
            qWarning("%s: QML does not know it", qPrintable(it.key()));
        }
        // Lists have to be lists, even if there is nothing now.
        const QVariant now = value(it.key());
        const bool list = now.typeId() == QMetaType::QVariantList;
        insert(it.key(), it->isNull() && list ? QVariant(QVariantList()) : it.value());
    }
    Q_EMIT this->told(told);
}

void Film::ask(const QJsonObject &request)
{
    if (m_engine) {
        ::ask(m_engine, request);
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

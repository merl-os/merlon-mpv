// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QImage>
#include <QJsonObject>
#include <QQmlPropertyMap>

struct Engine;

/** @param request one of those of engine/src/request.rs */
void ask(Engine *engine, const QJsonObject &request);

/** What QML knows of the engine: each thing that it tells is a property. */
class Film : public QQmlPropertyMap
{
    Q_OBJECT

public:
    explicit Film(QObject *parent = nullptr);

    void setEngine(Engine *engine);
    /** From the thread of the engine. */
    void tell(const QByteArray &message);
    void show(const QImage &thumbnail);
    /** The last one, for the image provider. */
    QImage thumbnail() const;

    Q_INVOKABLE void ask(const QJsonObject &request);
    /** Something of mpv, for this film. */
    Q_INVOKABLE void set(const QString &name, const QJsonValue &value);
    /** Something of the settings, for ever. */
    Q_INVOKABLE void choose(const QString &name, const QJsonValue &value);

Q_SIGNALS:
    /** What has changed, already in its properties. */
    void told(const QVariantMap &changes);
    void happened(const QVariantMap &event);

private:
    void receive(const QByteArray &message);

    Engine *m_engine = nullptr;
    QImage m_thumbnail;
    int m_shown = 0;
};

// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QImage>
#include <QJsonObject>
#include <QList>
#include <QQmlPropertyMap>
#include <QVariantMap>

#include <optional>

class Director;

/** What QML knows of the engine: each property published by Director is exposed reactively. */
class Film : public QQmlPropertyMap
{
    Q_OBJECT

public:
    explicit Film(QObject *parent = nullptr);

    void setDirector(Director *director);
    /** Called from the Director thread. */
    void tell(const QVariantMap &message);
    void show(const QImage &thumbnail);
    /** From now on it passes on what it is told, and what it was told before. Until then nobody would hear it. */
    void start();
    /** The last seek-bar thumbnail, for the QML image provider. */
    QImage thumbnail() const;

    Q_INVOKABLE void ask(const QJsonObject &request);
    /** Something of mpv, for this film. */
    Q_INVOKABLE void set(const QString &name, const QJsonValue &value);
    /** Something of the settings, persisted to settings.toml. */
    Q_INVOKABLE void choose(const QString &name, const QJsonValue &value);

Q_SIGNALS:
    /** What has changed, already updated in the map's properties. */
    void told(const QVariantMap &changes);
    void happened(const QVariantMap &event);

private:
    void receive(const QVariantMap &message);
    void mount(const QString &path);

    Director *m_director = nullptr;
    QImage m_thumbnail;
    std::optional<QList<QVariantMap>> m_held = QList<QVariantMap>();
    int m_shown = 0;
};

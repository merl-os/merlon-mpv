// SPDX-License-Identifier: GPL-3.0-or-later
#include "nightlight.h"

#include "film.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QJsonObject>

using namespace Qt::StringLiterals;

namespace
{
const auto Service = u"org.kde.KWin.NightLight"_s;
const auto Path = u"/org/kde/KWin/NightLight"_s;
const auto Properties = u"org.freedesktop.DBus.Properties"_s;
}

NightLight::NightLight(Film *film)
    : QObject(film)
    , m_film(film)
{
    QDBusConnection::sessionBus().connect(Service, Path, Properties, u"PropertiesChanged"_s, this, SLOT(look()));
    look();
}

void NightLight::look()
{
    auto call = QDBusMessage::createMethodCall(Service, Path, Properties, u"GetAll"_s);
    call << Service;
    // Without starting anything, if there is no KWin.
    call.setAutoStartService(false);
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        const QDBusPendingReply<QVariantMap> reply = *watcher;
        if (reply.isError()) {
            return;
        }
        const QVariantMap now = reply.value();
        std::optional<double> temperature;
        if (now[u"running"_s].toBool() && !now[u"inhibited"_s].toBool()) {
            temperature = now[u"currentTemperature"_s].toDouble();
        }
        if (temperature != m_told) {
            m_told = temperature;
            m_film->ask({{u"do"_s, u"night-light"_s}, {u"temperature"_s, temperature ? QJsonValue(*temperature) : QJsonValue()}});
        }
    });
}

void NightLight::inhibit()
{
    if (!m_inhibited) {
        m_inhibited = true;
        QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(Service, Path, Service, u"inhibit"_s));
    }
}

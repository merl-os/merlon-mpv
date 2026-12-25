// SPDX-License-Identifier: GPL-3.0-or-later
#include "history.h"

#include "playlist.h"
#include "settings.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVariantMap>

#include <algorithm>
#include <cstdint>
#include <cstdio>

using namespace Qt::StringLiterals;
namespace fs = std::filesystem;

namespace
{
constexpr size_t s_kept = 200;
constexpr size_t s_shown = 12;
}

std::optional<double> Seen::resume() const
{
    const double left = duration - position;
    if (position > 30.0 && left > std::clamp(duration * 0.05, 10.0, 240.0)) {
        return position;
    }
    return std::nullopt;
}

History History::load(fs::path path, fs::path faces)
{
    History history;
    history.m_path = std::move(path);
    history.m_faces = std::move(faces);

    QFile file(QString::fromStdString(history.m_path.string()));
    if (!file.open(QIODevice::ReadOnly)) {
        return history;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject()) {
        return history;
    }
    const QJsonObject root = doc.object();
    if (root.value(u"volume"_s).isDouble()) {
        history.m_volume = root.value(u"volume"_s).toDouble();
    }
    const QJsonArray arr = root.value(u"seen"_s).toArray();
    for (const QJsonValue &val : arr) {
        const QJsonObject obj = val.toObject();
        Seen s;
        s.path = obj.value(u"path"_s).toString();
        s.title = obj.value(u"title"_s).toString();
        s.position = obj.value(u"position"_s).toDouble();
        s.duration = obj.value(u"duration"_s).toDouble();
        if (obj.value(u"audio"_s).isString()) {
            s.audio = obj.value(u"audio"_s).toString();
        }
        if (obj.value(u"subtitle"_s).isString()) {
            s.subtitle = obj.value(u"subtitle"_s).toString();
        }
        history.m_seen.push_back(std::move(s));
    }
    return history;
}

fs::path History::face(const QString &film) const
{
    const QByteArray bytes = film.toUtf8();
    uint64_t hash = 0xcbf29ce484222325ULL;
    for (unsigned char byte : bytes) {
        hash = (hash ^ byte) * 0x0100000001b3ULL;
    }
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%016llx.jpg", static_cast<unsigned long long>(hash));
    return m_faces / buf;
}

const Seen *History::find(const QString &path) const
{
    for (const Seen &s : m_seen) {
        if (s.path == path) {
            return &s;
        }
    }
    return nullptr;
}

void History::put(Seen seen)
{
    std::erase_if(m_seen, [&](const Seen &other) {
        return other.path == seen.path;
    });
    m_seen.insert(m_seen.begin(), std::move(seen));
    std::error_code ec;
    while (m_seen.size() > s_kept) {
        fs::remove(face(m_seen.back().path), ec);
        m_seen.pop_back();
    }
    m_changed = true;
}

void History::forget(const std::optional<QString> &path)
{
    std::error_code ec;
    if (path) {
        std::erase_if(m_seen, [&](const Seen &s) {
            return s.path == *path;
        });
        fs::remove(face(*path), ec);
    } else {
        m_seen.clear();
        fs::remove_all(m_faces, ec);
    }
    m_changed = true;
}

double History::volume() const
{
    return std::clamp(m_volume.value_or(100.0), 0.0, 100.0);
}

void History::setVolume(double volume)
{
    if (m_volume != volume) {
        m_volume = volume;
        m_changed = true;
    }
}

QVariantList History::recent() const
{
    QVariantList list;
    std::error_code ec;
    for (const Seen &s : m_seen) {
        if (static_cast<size_t>(list.size()) >= s_shown) {
            break;
        }
        const bool isUrl = s.path.contains("://"_L1);
        const fs::path p(s.path.toStdString());
        if (!isUrl && !fs::exists(p, ec)) {
            continue;
        }
        const fs::path f = face(s.path);
        const QVariant faceVal = fs::exists(f, ec) ? QVariant(QString::fromStdString(f.string())) : QVariant();
        QVariant folderVal;
        if (!isUrl && p.has_parent_path()) {
            const std::string fn = p.parent_path().filename().string();
            if (!fn.empty()) {
                folderVal = QString::fromStdString(fn);
            }
        }
        list.append(QVariantMap{
            {u"path"_s, s.path},
            {u"title"_s, briefTitle(s.title)},
            {u"position"_s, s.resume().value_or(0.0)},
            {u"duration"_s, s.duration},
            {u"face"_s, faceVal},
            {u"folder"_s, folderVal},
        });
    }
    return list;
}

void History::save()
{
    if (!m_changed) {
        return;
    }
    m_changed = false;
    QJsonArray arr;
    for (const Seen &s : m_seen) {
        QJsonObject obj{
            {u"path"_s, s.path},
            {u"title"_s, s.title},
            {u"position"_s, s.position},
            {u"duration"_s, s.duration},
        };
        if (s.audio) {
            obj.insert(u"audio"_s, *s.audio);
        }
        if (s.subtitle) {
            obj.insert(u"subtitle"_s, *s.subtitle);
        }
        arr.append(obj);
    }
    QJsonObject root{{u"seen"_s, arr}};
    if (m_volume) {
        root.insert(u"volume"_s, *m_volume);
    }
    const QByteArray json = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (auto err = atomicWrite(m_path, json); err) {
        std::fprintf(stderr, "mediaplayer: %s: %s\n", m_path.c_str(), err->toUtf8().constData());
    }
}

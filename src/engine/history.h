// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QVariantList>

#include <filesystem>
#include <optional>
#include <vector>

struct Seen {
    QString path;
    QString title;
    double position = 0.0;
    double duration = 0.0;
    std::optional<QString> audio;
    std::optional<QString> subtitle;

    std::optional<double> resume() const;

    bool operator==(const Seen &) const = default;
};

class History
{
public:
    static History load(std::filesystem::path path, std::filesystem::path faces);

    /** Deterministic FNV-1a thumbnail path for a film. */
    std::filesystem::path face(const QString &film) const;
    const Seen *find(const QString &path) const;
    void put(Seen seen);
    void forget(const std::optional<QString> &path);

    double volume() const;
    void setVolume(double volume);

    QVariantList recent() const;
    void save();

    const std::vector<Seen> &items() const
    {
        return m_seen;
    }

private:
    std::filesystem::path m_path;
    std::filesystem::path m_faces;
    std::optional<double> m_volume;
    std::vector<Seen> m_seen;
    bool m_changed = false;
};

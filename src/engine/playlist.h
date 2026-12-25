// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <filesystem>
#include <optional>
#include <vector>

bool isFilmFile(const std::filesystem::path &path);
/** In a shared folder, of Windows or by SSH: Plasma is asked to mount it, because our FFmpeg does not know how. */
bool isShare(const QString &path);
bool isSubtitleFile(const QString &path);
/** Natural case-insensitive comparison so "2" sorts before "10". */
bool naturalLess(const QString &a, const QString &b);

QString fileNameOf(const QString &path);
QString filmTitle(const QString &path);
QString briefTitle(const QString &title);

class Playlist
{
public:
    static Playlist open(const QStringList &paths);

    void append(const QStringList &paths);
    std::optional<QString> current() const;
    std::optional<QString> go(size_t index);
    std::optional<QString> step(bool forward);
    void remove(size_t index);
    QVariantMap describe() const;

    const std::vector<QString> &items() const
    {
        return m_items;
    }
    bool chosen = false;

private:
    static std::vector<QString> openEach(const QStringList &paths);

    std::vector<QString> m_items;
    size_t m_index = 0;
};

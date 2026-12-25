// SPDX-License-Identifier: GPL-3.0-or-later
#include "playlist.h"

#include <QFile>
#include <QFileInfo>
#include <QTextStream>
#include <QVariantList>

#include <algorithm>
#include <array>

using namespace Qt::StringLiterals;
namespace fs = std::filesystem;

namespace
{
constexpr std::array<const char *, 25> s_films = {
    "3gp", "asf", "avi", "divx", "flv", "iso", "m2ts", "m2v", "m4v", "mkv",  "mov", "mp4", "mpeg",
    "mpg", "mts", "mxf", "ogm",  "ogv", "rm",  "rmvb", "ts",  "vob", "webm", "wmv", "y4m",
};
constexpr std::array<const char *, 12> s_subtitles = {
    "ass",
    "idx",
    "lrc",
    "mks",
    "scc",
    "smi",
    "srt",
    "ssa",
    "sub",
    "sup",
    "ttml",
    "vtt",
};
constexpr std::array<const char *, 10> s_addresses = {
    "ftp",
    "ftps",
    "http",
    "https",
    "rtmp",
    "rtmps",
    "rtsp",
    "sftp",
    "smb",
    "srt",
};

template<size_t N>
bool hasExtension(const fs::path &path, const std::array<const char *, N> &list)
{
    std::string ext = path.extension().string();
    if (ext.empty() || ext[0] != '.') {
        return false;
    }
    ext.erase(0, 1);
    std::ranges::transform(ext, ext.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return std::ranges::any_of(list, [&](const char *known) {
        return ext == known;
    });
}

std::vector<QString> filmsInFolder(const fs::path &folder)
{
    std::vector<QString> result;
    std::error_code ec;
    for (const auto &entry : fs::directory_iterator(folder, ec)) {
        const fs::path p = entry.path();
        const std::string fname = p.filename().string();
        if (fname.empty() || fname[0] == '.') {
            continue;
        }
        std::error_code fileEc;
        if (isFilmFile(p) && fs::is_regular_file(p, fileEc)) {
            result.push_back(QString::fromStdString(p.string()));
        }
    }
    std::ranges::sort(result, naturalLess);
    return result;
}

bool isListFile(const QString &path)
{
    const fs::path p(path.toStdString());
    static constexpr std::array<const char *, 2> listExts = {"m3u", "m3u8"};
    if (!hasExtension(p, listExts)) {
        return false;
    }
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return false;
    }
    const QString text = QString::fromUtf8(f.readAll());
    return !text.contains("#EXT-X-"_L1);
}

std::vector<QString> readListFile(const fs::path &path)
{
    std::vector<QString> items;
    const fs::path folder = path.has_parent_path() ? path.parent_path() : fs::path("/");
    QFile f(QString::fromStdString(path.string()));
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return items;
    }
    QTextStream in(&f);
    while (!in.atEnd()) {
        QString line = in.readLine();
        if (line.startsWith(QChar(0xfeff))) {
            line.remove(0, 1);
        }
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith(u'#')) {
            continue;
        }
        const qsizetype schemePos = line.indexOf("://"_L1);
        if (schemePos >= 0) {
            const QString scheme = line.left(schemePos).toLower();
            const bool allowed = std::ranges::any_of(s_addresses, [&](const char *known) {
                return scheme == QLatin1StringView(known);
            });
            if (allowed) {
                items.push_back(line);
            }
        } else {
            items.push_back(QString::fromStdString((folder / line.toStdString()).string()));
        }
    }
    return items;
}
}

bool isFilmFile(const fs::path &path)
{
    return hasExtension(path, s_films);
}

bool isShare(const QString &path)
{
    return path.startsWith("smb://"_L1, Qt::CaseInsensitive) || path.startsWith("sftp://"_L1, Qt::CaseInsensitive);
}

bool isSubtitleFile(const QString &path)
{
    return hasExtension(fs::path(path.toStdString()), s_subtitles);
}

bool naturalLess(const QString &a, const QString &b)
{
    const QString la = a.toLower();
    const QString lb = b.toLower();
    qsizetype ia = 0;
    qsizetype ib = 0;
    const auto isAsciiDigit = [](QChar c) {
        return c >= u'0' && c <= u'9';
    };
    while (ia < la.size() && ib < lb.size()) {
        if (isAsciiDigit(la[ia]) && isAsciiDigit(lb[ib])) {
            qsizetype ea = ia;
            while (ea < la.size() && isAsciiDigit(la[ea])) {
                ++ea;
            }
            qsizetype eb = ib;
            while (eb < lb.size() && isAsciiDigit(lb[eb])) {
                ++eb;
            }
            qsizetype sa = ia;
            while (sa < ea && la[sa] == u'0') {
                ++sa;
            }
            qsizetype sb = ib;
            while (sb < eb && lb[sb] == u'0') {
                ++sb;
            }
            const qsizetype lenA = ea - sa;
            const qsizetype lenB = eb - sb;
            if (lenA != lenB) {
                return lenA < lenB;
            }
            const int cmp = QStringView(la).mid(sa, lenA).compare(QStringView(lb).mid(sb, lenB));
            if (cmp != 0) {
                return cmp < 0;
            }
            ia = ea;
            ib = eb;
        } else {
            if (la[ia] != lb[ib]) {
                return la[ia] < lb[ib];
            }
            ++ia;
            ++ib;
        }
    }
    return (la.size() - ia) < (lb.size() - ib);
}

QString fileNameOf(const QString &path)
{
    if (path.contains("://"_L1)) {
        return path;
    }
    const fs::path p(path.toStdString());
    const std::string fname = p.filename().string();
    return fname.empty() ? path : QString::fromStdString(fname);
}

QString filmTitle(const QString &path)
{
    const QString fname = fileNameOf(path);
    if (path.contains("://"_L1)) {
        return fname;
    }
    const qsizetype dot = fname.lastIndexOf(u'.');
    if (dot > 0 && fname.size() - dot - 1 < 6) {
        return fname.left(dot);
    }
    return fname;
}

QString briefTitle(const QString &title)
{
    if (title.contains(u' ') || title.contains("://"_L1)) {
        return title;
    }
    QStringList words;
    qsizetype start = 0;
    for (qsizetype i = 0; i <= title.size(); ++i) {
        if (i == title.size() || title[i] == u'.' || title[i] == u'_') {
            if (i > start) {
                words.append(title.mid(start, i - start));
            }
            start = i + 1;
        }
    }
    const auto isYear = [](const QString &w) {
        if (w.size() != 4) {
            return false;
        }
        bool ok = false;
        const int y = w.toInt(&ok);
        return ok && y >= 1900 && y < 2100;
    };
    const auto isSize = [](const QString &w) {
        const QString lw = w.toLower();
        return lw == "2160p"_L1 || lw == "1080p"_L1 || lw == "1080i"_L1 || lw == "720p"_L1 || lw == "576p"_L1 || lw == "480p"_L1;
    };
    qsizetype end = words.size();
    for (qsizetype i = 0; i < words.size(); ++i) {
        if (isSize(words[i])) {
            end = i;
            break;
        }
    }
    qsizetype yearPos = -1;
    for (qsizetype i = end - 1; i >= 1; --i) {
        if (isYear(words[i])) {
            yearPos = i;
            break;
        }
    }
    if (yearPos > 0) {
        return u"%1 (%2)"_s.arg(words.mid(0, yearPos).join(u' '), words[yearPos]);
    }
    if (end > 0 && end < words.size()) {
        return words.mid(0, end).join(u' ');
    }
    return title;
}

Playlist Playlist::open(const QStringList &paths)
{
    std::error_code ec;
    if (paths.size() == 1) {
        const QString &path = paths[0];
        const fs::path p(path.toStdString());
        if (fs::is_regular_file(p, ec) && !isListFile(path)) {
            Playlist pl;
            pl.chosen = false;
            std::vector<QString> items = p.has_parent_path() ? filmsInFolder(p.parent_path()) : std::vector<QString>{};
            const auto it = std::ranges::find(items, path);
            if (it != items.end()) {
                pl.m_index = static_cast<size_t>(it - items.begin());
                pl.m_items = std::move(items);
            } else {
                pl.m_items = {path};
                pl.m_index = 0;
            }
            return pl;
        }
    }
    Playlist pl;
    pl.chosen = true;
    for (const QString &path : paths) {
        const fs::path p(path.toStdString());
        if (fs::is_directory(p, ec)) {
            auto sub = filmsInFolder(p);
            pl.m_items.insert(pl.m_items.end(), sub.begin(), sub.end());
        } else if (isListFile(path)) {
            auto sub = readListFile(p);
            pl.m_items.insert(pl.m_items.end(), sub.begin(), sub.end());
        } else {
            pl.m_items.push_back(path);
        }
    }
    return pl;
}

std::vector<QString> Playlist::openEach(const QStringList &paths)
{
    std::vector<QString> result;
    std::error_code ec;
    for (const QString &path : paths) {
        const fs::path p(path.toStdString());
        if (fs::is_directory(p, ec)) {
            auto sub = filmsInFolder(p);
            result.insert(result.end(), sub.begin(), sub.end());
        } else {
            result.push_back(path);
        }
    }
    return result;
}

void Playlist::append(const QStringList &paths)
{
    auto more = openEach(paths);
    m_items.insert(m_items.end(), more.begin(), more.end());
    chosen = true;
}

std::optional<QString> Playlist::current() const
{
    if (m_index < m_items.size()) {
        return m_items[m_index];
    }
    return std::nullopt;
}

std::optional<QString> Playlist::go(size_t index)
{
    if (index >= m_items.size()) {
        return std::nullopt;
    }
    m_index = index;
    return current();
}

std::optional<QString> Playlist::step(bool forward)
{
    if (forward) {
        return go(m_index + 1);
    }
    if (m_index == 0) {
        return std::nullopt;
    }
    return go(m_index - 1);
}

void Playlist::remove(size_t index)
{
    if (index < m_items.size() && index != m_index) {
        m_items.erase(m_items.begin() + static_cast<std::ptrdiff_t>(index));
        if (index < m_index) {
            --m_index;
        }
    }
}

QVariantMap Playlist::describe() const
{
    QVariantList list;
    list.reserve(static_cast<qsizetype>(m_items.size()));
    for (const QString &path : m_items) {
        list.append(QVariantMap{{u"path"_s, path}, {u"name"_s, filmTitle(path)}});
    }
    return {{u"items"_s, list}, {u"index"_s, static_cast<int>(m_index)}};
}

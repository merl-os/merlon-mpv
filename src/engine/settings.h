// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QJsonValue>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <filesystem>
#include <map>
#include <optional>
#include <utility>
#include <vector>

struct Settings {
    QString quality = QStringLiteral("best");
    QString sdrGamma = QStringLiteral("keep");
    QString toneMapping = QStringLiteral("spline");
    bool measurePeak = true;
    bool deband = false;
    bool interpolation = false;

    QStringList subtitleLanguages;
    QStringList audioLanguages;
    double subtitleBrightness = 203.0;
    bool passthrough = false;
    QString audioDevice = QStringLiteral("auto");

    double stepSmall = 1.0;
    double step = 5.0;
    double stepLarge = 20.0;
    double stepBackButton = 10.0;
    double stepForwardButton = 30.0;

    bool resume = true;
    bool remember = true;
    bool playFolder = false;
    bool details = true;
    bool thumbnails = true;
    double hideAfter = 2.5;
    std::optional<std::filesystem::path> pictures;
    std::vector<std::filesystem::path> folders;

    std::map<QString, QStringList> keys;
    std::map<QString, QString> mpv;

    std::vector<std::filesystem::path> library() const;
    std::vector<std::pair<QString, QString>> mpvOptions() const;
    QVariantMap toVariantMap() const;

    bool operator==(const Settings &) const = default;
};

/**
 * Loads and saves `~/.config/mediaplayer/settings.toml` while preserving
 * user-written comments, formatting, and untouched keys.
 */
class SettingsStore
{
public:
    static SettingsStore load(std::filesystem::path path);
    static QString templateText();
    static std::optional<Settings> parseToml(const QString &text, QString *errorOut = nullptr);

    bool reload();
    /** Creates the template file if it does not exist yet and returns its path. */
    std::optional<std::filesystem::path> ensureFile(QString *errorOut = nullptr);
    /** `name` uses kebab-case as in the TOML file. */
    std::optional<QString> set(const QString &name, const QJsonValue &value);

    const std::filesystem::path &path() const
    {
        return m_path;
    }

    Settings settings;
    std::optional<QString> mistake;

private:
    std::filesystem::path m_path;
    std::optional<QString> m_rawDocument;
    std::optional<std::filesystem::file_time_type> m_modified;
};

/** Atomic write via temp sibling + rename. Returns an error string on failure. */
std::optional<QString> atomicWrite(const std::filesystem::path &path, const QByteArray &content);

/** Reads an XDG user directory such as `XDG_VIDEOS_DIR` or `XDG_PICTURES_DIR`. */
std::optional<std::filesystem::path> desktopFolder(const QString &name);

/** Resolves `$variable/mediaplayer` or `$HOME/$usual/mediaplayer`. */
std::filesystem::path xdgFolder(const char *variable, const char *usual);

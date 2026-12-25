// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QJsonValue>
#include <QString>
#include <QStringList>

#include <mpv/client.h>

#include <array>
#include <cstdint>
#include <optional>
#include <utility>
#include <variant>

/** Built-in mpv scripts disabled because the application provides its own UI. */
inline constexpr std::array<std::pair<const char *, const char *>, 10> MpvNoScripts = {{
    {"load-scripts", "no"},
    {"osc", "no"},
    {"load-stats-overlay", "no"},
    {"load-console", "no"},
    {"load-auto-profiles", "no"},
    {"load-select", "no"},
    {"load-positioning", "no"},
    {"load-commands", "no"},
    {"load-context-menu", "no"},
    {"ytdl", "no"},
}};

struct MpvEventNone { };
struct MpvEventOther { };
struct MpvEventShutdown { };
struct MpvEventStartFile { };
struct MpvEventEndFile {
    std::optional<QString> error;
};
struct MpvEventVideoReconfig { };
struct MpvEventPlaybackRestart { };
struct MpvEventProperty {
    QString name;
    QJsonValue value;
};
struct MpvEventReply {
    uint64_t id = 0;
    bool ok = true;
    QJsonValue value;
    QString error;
};

using MpvEvent = std::variant<MpvEventNone,
                              MpvEventOther,
                              MpvEventShutdown,
                              MpvEventStartFile,
                              MpvEventEndFile,
                              MpvEventVideoReconfig,
                              MpvEventPlaybackRestart,
                              MpvEventProperty,
                              MpvEventReply>;

/** RAII wrapper over a single libmpv handle. Client API calls are thread-safe except wait(). */
class Mpv
{
public:
    Mpv() = default;
    ~Mpv();
    Mpv(const Mpv &) = delete;
    Mpv &operator=(const Mpv &) = delete;
    Mpv(Mpv &&other) noexcept;
    Mpv &operator=(Mpv &&other) noexcept;

    static std::optional<Mpv> create();
    static QString errorString(int code);

    mpv_handle *raw() const
    {
        return m_handle;
    }
    int initialize() const;
    int set(const QString &name, const QString &value) const;
    int set(const char *name, const char *value) const;
    std::optional<QString> get(const QString &name) const;
    std::optional<QString> get(const char *name) const;
    QJsonValue value(const QString &name) const;
    QJsonValue value(const char *name) const;
    std::optional<double> number(const QString &name) const;
    std::optional<double> number(const char *name) const;
    int ask(uint64_t id, const QStringList &arguments) const;
    int observe(const char *name) const;
    void wake() const;
    /** Only call from a single event-loop thread. timeout < 0 waits indefinitely. */
    MpvEvent wait(double timeoutSeconds) const;

private:
    explicit Mpv(mpv_handle *handle)
        : m_handle(handle)
    {
    }

    mpv_handle *m_handle = nullptr;
};

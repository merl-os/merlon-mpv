// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "actions.h"
#include "clock.h"
#include "fidelity.h"
#include "history.h"
#include "library.h"
#include "mpv.h"
#include "output.h"
#include "playlist.h"
#include "settings.h"
#include "thumbnails.h"
#include "wayland.h"

#include <QImage>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

struct wl_display;
struct wl_surface;

/** `time-pos` -> `timePos`. */
QString toCamelCase(const QString &kebab);
/** `timePos` -> `time-pos`. */
QString toKebabCase(const QString &camel);

/** Helper exposed for unit tests. */
double nextPlaybackSpeed(double current, bool faster);
std::optional<int64_t> cycleTrackId(const std::vector<int64_t> &ids, std::optional<int64_t> current, bool forward, bool allowNone);

/**
 * Coordinates libmpv (running vo=gpu-next over Vulkan in a Wayland subsurface),
 * display colour/fidelity checks, settings, history, playlists, and thumbnails.
 */
class Director
{
public:
    using TellCallback = std::function<void(const QVariantMap &message)>;
    using GiveCallback = std::function<void(const std::optional<std::filesystem::path> &file, const QImage &image)>;
    using SurfaceReadyCallback = std::function<void()>;

    Director(wl_display *display,
             wl_surface *parent,
             const std::vector<std::pair<QString, QString>> &cliOptions,
             TellCallback tell,
             GiveCallback give,
             SurfaceReadyCallback surfaceReady);
    ~Director();
    Director(const Director &) = delete;
    Director &operator=(const Director &) = delete;

    bool valid() const
    {
        return m_valid;
    }

    /** Thread-safe UI/window commands. */
    void ask(const QJsonObject &request);
    void resize(int logicalW, int logicalH, int pixelW, int pixelH, bool fullScreen, int radius);
    void placeBelow(wl_surface *sibling);

private:
    struct OpenFilm {
        QString path;
        double position = 0.0;
        double duration = 0.0;
        std::optional<QString> audio;
        std::optional<QString> subtitle;
        std::optional<QString> pendingSubtitle;
    };

    struct Track {
        QString kind;
        int64_t id = 0;
        bool selected = false;
    };

    struct Counted {
        uint64_t frames = 0;
        uint64_t late = 0;
        uint64_t lost = 0;
        uint64_t commits = 0;
        uint64_t direct = 0;
    };

    struct MeasureJob {
        std::chrono::steady_clock::time_point start;
        std::chrono::steady_clock::time_point end;
        std::filesystem::path path;
        std::optional<std::pair<std::array<double, 4>, double>> before;
    };

    struct MsgAsk {
        QJsonObject request;
    };
    struct MsgDisplayColor {
        DisplayColor display;
    };
    struct MsgOutput {
        QString name;
        double refreshRate = 0.0;
    };
    struct MsgColorRefused {
        bool refused = false;
    };
    struct MsgFrameDrawn { };
    struct MsgCaptured {
        std::vector<uint16_t> rgb10;
        int width = 0;
        int height = 0;
    };
    struct MsgFace {
        std::filesystem::path file;
    };
    struct MsgLibrary {
        std::vector<FoundFilm> found;
    };
    struct MsgQuit { };

    using Message = std::variant<MsgAsk, MsgDisplayColor, MsgOutput, MsgColorRefused, MsgFrameDrawn, MsgCaptured, MsgFace, MsgLibrary, MsgQuit>;

    void post(Message msg);
    void run();

    // Event & property handling (director.cpp).
    void tell(const QVariantMap &message) const;
    void emitEvent(const QString &name, QVariantMap extra = {}) const;
    void handleMpvEvent(MpvEvent &&event);
    void handleProperty(const QString &name, const QJsonValue &value);
    void handleMessage(Message &&msg);
    void startPlayback();
    void stayAwake();
    void lookAtTheFilm();
    void agreeOnColor();
    void settlePassthrough();
    void applySettings(const Settings &before);
    void setAudioDelay(double delay);
    void placeSubtitles(double height);
    void keepJudging();
    std::pair<Counted, uint64_t> countPace(double rate);
    void settle();
    Facts gatherFacts();
    void startMeasuring(double seconds, std::filesystem::path path);
    void keepMeasuring();
    void remember();
    void tellSettings() const;
    void tellFace() const;
    void makeFace();
    void lookForFilms();
    void tellLibrary(const std::vector<FoundFilm> &found);

    // Control & actions (control.cpp).
    void answer(const QJsonObject &request);
    void chooseSetting(const QString &name, const QJsonValue &value);
    void changedSettings(const Settings &before);
    void command(uint64_t id, const QStringList &arguments) const;
    void handleReply(const MpvEventReply &reply);
    void osd(const QString &id, const QVariant &value = {}) const;
    void openPaths(const QStringList &paths, bool append);
    void loadPath(const std::optional<QString> &path);
    void loadFile(const QString &file, const QString &options) const;
    void tellPlaylist() const;
    void afterTheEnd();
    void addSubtitle(const QString &path);
    void choseSubtitle();
    void setProperty(const QString &name, const QJsonValue &value);
    double mpvNumber(const char *name) const;
    bool mpvFlag(const char *name) const;
    void moveBy(const QString &name, double step, double lowest, double highest);
    void changeTrack(const QString &kind, bool forward);
    void jump(double seconds) const;
    void stepFilm(bool forward);
    void act(const QString &id);
    void savePicture() const;

    bool m_valid = false;
    wl_display *m_wlDisplay = nullptr;
    wl_surface *m_wlParent = nullptr;
    TellCallback m_tell;
    GiveCallback m_give;
    SurfaceReadyCallback m_surfaceReady;

    std::shared_ptr<Mpv> m_mpv;
    std::unique_ptr<Thumbnails> m_thumbnails;
    std::unique_ptr<Screens> m_screens;
    std::unique_ptr<Awake> m_awake;

    std::mutex m_queueMutex;
    std::deque<Message> m_queue;
    std::mutex m_clockMutex;
    /** Being told of every frame would wake this thread up sixty times a second for nothing. */
    std::atomic<bool> m_wantsFrame = false;
    PresentClock m_clock;
    double m_lastPresentedRefresh = 0.0;
    std::thread m_thread;

    // State owned exclusively by the Director thread.
    DisplayColor m_display;
    std::optional<double> m_pretendedPeak;
    std::optional<bool> m_convertGamma;
    std::optional<FilmColor> m_filmColor;
    std::optional<OutputColor> m_output;
    std::array<QString, 7> m_usual;

    SettingsStore m_settings;
    History m_history;
    Keys m_keys;
    std::vector<QString> m_given;
    Playlist m_playlist;
    std::optional<OpenFilm> m_film;
    std::optional<OpenFilm> m_loading;
    /** The options of the one that is loading, while where it is gets mounted. */
    std::optional<QString> m_mounting;
    std::vector<Track> m_tracks;
    /** mpv has found the enhancement layer of a Dolby Vision film, and adds it to the picture. */
    bool m_secondLayer = false;
    bool m_paused = false;
    bool m_faceRequested = false;
    std::optional<bool> m_starting;
    std::optional<std::chrono::steady_clock::time_point> m_startBy;
    bool m_ended = false;
    double m_toldPosition = 0.0;
    std::chrono::steady_clock::time_point m_remembered = std::chrono::steady_clock::now();
    double m_audioDelay = 0.0;
    QString m_untouchedSound;
    double m_subtitleHeight = 100.0;
    double m_covered = 0.0;

    QString m_outputName;
    double m_refreshRate = 0.0;
    bool m_refused = false;
    std::optional<double> m_nightLight;
    std::optional<std::chrono::steady_clock::time_point> m_judged;
    std::deque<Counted> m_counted;
    std::chrono::steady_clock::time_point m_settled = std::chrono::steady_clock::now();
    bool m_trimmed = false;
    /** After closing a film: mpv says so before it has let go of what it had. */
    std::optional<std::chrono::steady_clock::time_point> m_giveBackAt;

    QVariantMap m_library;
    std::set<QString> m_pictured;
    std::jthread m_search;
    std::optional<std::filesystem::path> m_capturePath;
    std::optional<MeasureJob> m_measure;
};

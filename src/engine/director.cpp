// SPDX-License-Identifier: GPL-3.0-or-later
#include "director.h"

#include "memory.h"
#include "sound.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QVariantList>

#include <mpv/wayland_embed.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <sys/resource.h>
#include <time.h>

using namespace Qt::StringLiterals;
using Clock = std::chrono::steady_clock;
namespace fs = std::filesystem;

namespace
{
constexpr auto s_warmUp = std::chrono::seconds(4);
constexpr auto s_rememberEvery = std::chrono::seconds(30);
constexpr auto s_startWithin = std::chrono::milliseconds(500);
constexpr auto s_letGoWithin = std::chrono::seconds(1);
constexpr auto s_judgeEvery = std::chrono::seconds(1);
constexpr size_t s_secondsJudged = 20;
constexpr double s_tellEvery = 0.1;
constexpr uintmax_t s_shaderCacheLimitBytes = 16ULL * 1024ULL * 1024ULL;

void pruneShaderCache(const fs::path &dir)
{
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) {
        return;
    }
    struct Entry {
        fs::path path;
        fs::file_time_type mtime;
        uintmax_t size;
    };
    std::vector<Entry> entries;
    uintmax_t total = 0;
    for (const auto &it : fs::directory_iterator(dir, ec)) {
        if (!it.is_regular_file(ec)) {
            continue;
        }
        const uintmax_t sz = it.file_size(ec);
        const auto mt = it.last_write_time(ec);
        if (!ec) {
            total += sz;
            entries.push_back(Entry{it.path(), mt, sz});
        }
    }
    if (total <= s_shaderCacheLimitBytes) {
        return;
    }
    std::ranges::sort(entries, [](const Entry &a, const Entry &b) {
        return a.mtime < b.mtime;
    });
    for (const Entry &e : entries) {
        if (total <= s_shaderCacheLimitBytes) {
            break;
        }
        if (fs::remove(e.path, ec)) {
            total = (total > e.size) ? (total - e.size) : 0;
        }
    }
}

constexpr std::array<const char *, 4> s_counters = {
    "frame-drop-count",
    "decoder-frame-drop-count",
    "mistimed-frame-count",
    "vo-delayed-frame-count",
};

constexpr std::array<const char *, 34> s_observed = {
    "ab-loop-a",      "ab-loop-b",
    "audio-device",   "audio-device-list",
    "brightness",     "chapter",
    "chapter-list",   "container-fps",
    "contrast",       "deinterlace",
    "duration",       "eof-reached",
    "gamma",          "hue",
    "hwdec-current",  "idle-active",
    "loop-file",      "media-title",
    "mute",           "panscan",
    "pause",          "paused-for-cache",
    "saturation",     "seekable",
    "seeking",        "speed",
    "sub-delay",      "sub-scale",
    "sub-visibility", "time-pos",
    "track-list",     "video-aspect-override",
    "video-params",   "volume",
};

constexpr const char *s_ofEachFilm =
    "ab-loop-a,ab-loop-b,aid,deinterlace,loop-file,panscan,secondary-sid,sid,speed,sub-delay,"
    "sub-visibility,video-aspect-override";

int64_t monotonicNs()
{
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    return static_cast<int64_t>(now.tv_sec) * 1000000000LL + static_cast<int64_t>(now.tv_nsec);
}

double processorTime()
{
    rusage usage{};
    getrusage(RUSAGE_SELF, &usage);
    const auto toSec = [](const timeval &tv) {
        return static_cast<double>(tv.tv_sec) + static_cast<double>(tv.tv_usec) / 1e6;
    };
    return toSec(usage.ru_utime) + toSec(usage.ru_stime);
}

std::array<double, 4> readCounters(const Mpv &mpv)
{
    std::array<double, 4> vals{};
    for (size_t i = 0; i < s_counters.size(); ++i) {
        vals[i] = mpv.number(s_counters[i]).value_or(0.0);
    }
    return vals;
}

std::optional<QString> writePpm10(const fs::path &path, const std::vector<uint16_t> &rgb10, int width, int height)
{
    QFile file(QString::fromStdString(path.string()));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return file.errorString();
    }
    const QByteArray header = u"P6\n%1 %2\n1023\n"_s.arg(width).arg(height).toLatin1();
    if (file.write(header) != header.size()) {
        return file.errorString();
    }
    QByteArray bigEndian(static_cast<qsizetype>(rgb10.size() * 2), Qt::Uninitialized);
    auto *out = reinterpret_cast<uint8_t *>(bigEndian.data());
    for (size_t i = 0; i < rgb10.size(); ++i) {
        out[i * 2] = static_cast<uint8_t>((rgb10[i] >> 8) & 0xFF);
        out[i * 2 + 1] = static_cast<uint8_t>(rgb10[i] & 0xFF);
    }
    if (file.write(bigEndian) != bigEndian.size() || !file.flush()) {
        return file.errorString();
    }
    return std::nullopt;
}
}

QString toCamelCase(const QString &kebab)
{
    QString out;
    out.reserve(kebab.size());
    bool upper = false;
    for (QChar c : kebab) {
        if (c == u'-') {
            upper = true;
        } else if (upper) {
            out.append(c.toUpper());
            upper = false;
        } else {
            out.append(c);
        }
    }
    return out;
}

QString toKebabCase(const QString &camel)
{
    QString out;
    out.reserve(camel.size() + 4);
    for (QChar c : camel) {
        if (c >= u'A' && c <= u'Z') {
            out.append(u'-');
            out.append(c.toLower());
        } else {
            out.append(c);
        }
    }
    return out;
}

Director::Director(wl_display *display,
                   wl_surface *parent,
                   const std::vector<std::pair<QString, QString>> &cliOptions,
                   TellCallback tell,
                   GiveCallback give,
                   SurfaceReadyCallback surfaceReady)
    : m_wlDisplay(display)
    , m_wlParent(parent)
    , m_tell(std::move(tell))
    , m_give(std::move(give))
    , m_surfaceReady(std::move(surfaceReady))
    , m_settings(SettingsStore::load(xdgFolder("XDG_CONFIG_HOME", ".config") / "settings.toml"))
    , m_history(History::load(xdgFolder("XDG_STATE_HOME", ".local/state") / "history.json", xdgFolder("XDG_CACHE_HOME", ".cache") / "faces"))
    , m_keys(m_settings.settings.keys)
{
    Memory::setUp();

    auto mpvOpt = Mpv::create();
    if (!mpvOpt) {
        std::fprintf(stderr, "mediaplayer: mpv does not start\n");
        return;
    }
    m_mpv = std::make_shared<Mpv>(std::move(*mpvOpt));

    // Separate custom player options from raw mpv options.
    std::vector<std::pair<QString, QString>> mpvCliOptions;
    for (const auto &[name, val] : cliOptions) {
        if (name == "pretend-peak"_L1) {
            bool ok = false;
            const double peak = val.toDouble(&ok);
            if (ok) {
                m_pretendedPeak = peak;
            }
        } else if (name == "sdr-gamma"_L1) {
            if (val == "keep"_L1) {
                m_convertGamma = false;
            } else if (val == "convert"_L1) {
                m_convertGamma = true;
            } else {
                std::fprintf(stderr, "mediaplayer: sdr-gamma=%s: keep or convert\n", val.toUtf8().constData());
                return;
            }
        } else {
            mpvCliOptions.emplace_back(name, val);
            m_given.push_back(name);
        }
    }

    const fs::path shadersDir = xdgFolder("XDG_CACHE_HOME", ".cache") / "shaders";
    std::error_code ec;
    fs::create_directories(shadersDir, ec);
    const QString shadersPath = QString::fromStdString(shadersDir.string());
    const QString volumeStr = QString::number(m_history.volume());
    // Cap software-fallback decoder threads (e.g. dav1d AV1, H.264 High 10): mpv's default spawns
    // up to 16 frame-threading workers on high-core CPUs, inflating DPB and Vulkan staging RAM by
    // 150-300 MiB with no real-time playback benefit over 6 workers.
    const unsigned swThreads = std::min(6u, std::max(1u, std::thread::hardware_concurrency()));

    const std::vector<std::pair<QString, QString>> ownOptions = {
        {u"vo"_s, u"gpu-next"_s},
        {u"gpu-api"_s, u"vulkan"_s},
        {u"gpu-context"_s, u"waylandvk"_s},
        {u"target-colorspace-hint"_s, u"yes"_s},
        {u"target-colorspace-hint-mode"_s, u"source"_s},
        {u"config"_s, u"no"_s},
        {u"idle"_s, u"yes"_s},
        {u"force-window"_s, u"no"_s},
        {u"terminal"_s, u"yes"_s},
        {u"msg-level"_s, u"all=warn"_s},
        {u"osd-level"_s, u"0"_s},
        {u"input-default-bindings"_s, u"no"_s},
        {u"input-vo-keyboard"_s, u"no"_s},
        {u"input-cursor"_s, u"no"_s},
        {u"cursor-autohide"_s, u"no"_s},
        {u"gpu-shader-cache-dir"_s, shadersPath},
        // Prefer Vulkan Video (NVIDIA Turing+, AMD RADV, Intel ANV) and VA-API fallback (AMD/Intel).
        // Avoid auto-safe probing nvdec on unsupported codecs (AV1 on Turing, H.264 10-bit), which
        // creates a permanent ~100-300 MiB CUDA context even when NVDEC rejects the stream.
        {u"hwdec"_s, u"vulkan,vaapi"_s},
        {u"hwdec-threads"_s, u"1"_s},
        {u"vd-lavc-threads"_s, QString::number(swThreads)},
        {u"demuxer-max-bytes"_s, u"32MiB"_s},
        {u"demuxer-max-back-bytes"_s, u"16MiB"_s},
        {u"demuxer-readahead-secs"_s, u"2"_s},
        {u"video-sync"_s, u"display-resample"_s},
        {u"wayland-content-type"_s, u"video"_s},
        {u"keep-open"_s, u"yes"_s},
        {u"volume-max"_s, u"100"_s},
        {u"volume"_s, volumeStr},
        {u"audio-client-name"_s, u"mediaplayer"_s},
        {u"title"_s, u"${media-title}"_s},
        {u"sub-auto"_s, u"fuzzy"_s},
        {u"sub-file-paths"_s, u"subs:Subs:subtitles:Subtitles:subtítulos:Subtítulos"_s},
        {u"subs-with-matching-audio"_s, u"forced"_s},
        {u"screenshot-format"_s, u"png"_s},
        // To know whether mpv has the second layer of a Dolby Vision film: they are taken out of the list again.
        {u"show-dependent-tracks"_s, u"yes"_s},
        {u"reset-on-next-file"_s, QString::fromLatin1(s_ofEachFilm)},
    };

    for (const auto &[name, val] : ownOptions) {
        if (int rc = m_mpv->set(name, val); rc < 0) {
            std::fprintf(stderr, "mediaplayer: %s=%s: %s\n", name.toUtf8().constData(), val.toUtf8().constData(), Mpv::errorString(rc).toUtf8().constData());
            return;
        }
    }
    for (const auto &[name, val] : MpvNoScripts) {
        if (int rc = m_mpv->set(name, val); rc < 0) {
            std::fprintf(stderr, "mediaplayer: %s=%s: %s\n", name, val, Mpv::errorString(rc).toUtf8().constData());
            return;
        }
    }
    for (const auto &[name, val] : m_settings.settings.mpvOptions()) {
        if (int rc = m_mpv->set(name, val); rc < 0) {
            std::fprintf(stderr, "mediaplayer: %s=%s: %s\n", name.toUtf8().constData(), val.toUtf8().constData(), Mpv::errorString(rc).toUtf8().constData());
        }
    }
    for (const auto &[name, val] : mpvCliOptions) {
        if (int rc = m_mpv->set(name, val); rc < 0) {
            std::fprintf(stderr, "mediaplayer: %s=%s: %s\n", name.toUtf8().constData(), val.toUtf8().constData(), Mpv::errorString(rc).toUtf8().constData());
            return;
        }
    }

    mpv_wayland_embed_callbacks cbs{};
    cbs.on_surface_ready = [](void *ud) {
        auto *self = static_cast<Director *>(ud);
        if (self->m_surfaceReady) {
            self->m_surfaceReady();
        }
    };
    cbs.on_present = [](void *ud, int64_t timeNs, int64_t refreshNs, bool fromPlayer, bool repeat, bool direct, bool discarded) {
        auto *self = static_cast<Director *>(ud);
        std::lock_guard lock(self->m_clockMutex);
        if (discarded) {
            self->m_clock.discarded();
            return;
        }
        if (fromPlayer) {
            self->m_clock.presented(timeNs, refreshNs, repeat, direct);
            self->m_clock.told(monotonicNs() - timeNs);
        }
        if (refreshNs > 0) {
            const double rate = 1e9 / static_cast<double>(refreshNs);
            if (std::abs(rate - self->m_lastPresentedRefresh) > 0.05) {
                self->m_lastPresentedRefresh = rate;
                self->post(MsgOutput{QString(), rate});
            }
        }
    };
    cbs.on_display_color = [](void *ud, const mpv_wayland_display_color *dc) {
        if (!dc) {
            return;
        }
        DisplayColor display;
        display.reference = dc->reference;
        display.maximum = dc->maximum;
        display.targetMinimum = dc->target_minimum;
        display.targetMaximum = dc->target_maximum;
        if (dc->has_gamut) {
            Gamut g{};
            for (size_t i = 0; i < 4; ++i) {
                g[i][0] = dc->gamut[i][0];
                g[i][1] = dc->gamut[i][1];
            }
            display.gamut = g;
        }
        static_cast<Director *>(ud)->post(MsgDisplayColor{display});
    };
    cbs.on_output = [](void *ud, const char *name, double refreshHz) {
        static_cast<Director *>(ud)->post(MsgOutput{QString::fromUtf8(name ? name : ""), refreshHz});
    };
    cbs.on_color_refused = [](void *ud, bool refused) {
        static_cast<Director *>(ud)->post(MsgColorRefused{refused});
    };
    cbs.on_frame_drawn = [](void *ud) {
        auto *self = static_cast<Director *>(ud);
        if (self->m_wantsFrame.exchange(false)) {
            self->post(MsgFrameDrawn{});
        }
    };
    cbs.on_capture = [](void *ud, const uint16_t *rgb10, int width, int height) {
        if (!rgb10 || width <= 0 || height <= 0) {
            return;
        }
        const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height) * 3;
        std::vector<uint16_t> copy(rgb10, rgb10 + count);
        static_cast<Director *>(ud)->post(MsgCaptured{std::move(copy), width, height});
    };

    if (int rc = mpv_wayland_embed_set(m_mpv->raw(), display, parent, &cbs, this); rc < 0) {
        std::fprintf(stderr, "mediaplayer: wayland embed: %s\n", Mpv::errorString(rc).toUtf8().constData());
        return;
    }

    if (int rc = m_mpv->initialize(); rc < 0) {
        std::fprintf(stderr, "mediaplayer: %s\n", Mpv::errorString(rc).toUtf8().constData());
        return;
    }

    for (const char *prop : s_observed) {
        if (int rc = m_mpv->observe(prop); rc < 0) {
            std::fprintf(stderr, "mediaplayer: observe %s: %s\n", prop, Mpv::errorString(rc).toUtf8().constData());
            return;
        }
    }

    const auto defaults = OutputColor{}.mpvOptions();
    for (size_t i = 0; i < defaults.size(); ++i) {
        m_usual[i] = m_mpv->get(defaults[i].first).value_or(QString());
    }

    m_thumbnails = std::make_unique<Thumbnails>([this](const std::optional<fs::path> &file, const QImage &image) {
        if (m_give) {
            m_give(file, image);
        }
        if (file) {
            post(MsgFace{*file});
        }
    });

    m_valid = true;
    m_thread = std::thread([this, shadersDir] {
        pthread_setname_np(pthread_self(), "player");
        run();
        pruneShaderCache(shadersDir);
    });
}

Director::~Director()
{
    if (m_valid) {
        post(MsgQuit{});
        if (m_thread.joinable()) {
            m_thread.join();
        }
    }
    // It gives what it finds to the queue of this one.
    m_search = {};
    m_thumbnails.reset();
    // Destroy mpv before Wayland helpers so the VO unregisters its callbacks cleanly.
    m_mpv.reset();
    m_awake.reset();
    m_screens.reset();
}

void Director::post(Message msg)
{
    {
        std::lock_guard lock(m_queueMutex);
        m_queue.push_back(std::move(msg));
    }
    if (m_mpv) {
        m_mpv->wake();
    }
}

void Director::ask(const QJsonObject &request)
{
    post(MsgAsk{request});
}

void Director::resize(int logicalW, int logicalH, int pixelW, int pixelH, bool fullScreen, int radius)
{
    if (m_mpv) {
        mpv_wayland_embed_resize(m_mpv->raw(), logicalW, logicalH, pixelW, pixelH, fullScreen, radius);
    }
}

void Director::placeBelow(wl_surface *sibling)
{
    if (m_mpv) {
        mpv_wayland_embed_place_below(m_mpv->raw(), sibling);
    }
}

void Director::tell(const QVariantMap &message) const
{
    if (m_tell) {
        m_tell(message);
    }
}

void Director::emitEvent(const QString &name, QVariantMap extra) const
{
    extra.insert(u"event"_s, name);
    tell(extra);
}

void Director::run()
{
    tellSettings();
    tell({{u"recent"_s, m_history.recent()}});

    QVariantList actionList;
    for (const Action &a : allActions()) {
        actionList.append(QVariantMap{
            {u"id"_s, QString::fromLatin1(a.id)},
            {u"group"_s, QString::fromLatin1(a.group)},
            {u"always"_s, a.always},
            {u"window"_s, a.ofWindow},
        });
    }
    tell({{u"actions"_s, actionList}});

    // Dispatch any initial queued open request immediately so mpv begins opening/Vulkan init
    // before Screens/Awake perform their Wayland roundtrips.
    {
        std::deque<Message> initial;
        {
            std::lock_guard lock(m_queueMutex);
            initial.swap(m_queue);
        }
        for (Message &msg : initial) {
            if (std::holds_alternative<MsgQuit>(msg)) {
                return;
            }
            handleMessage(std::move(msg));
        }
    }
    m_screens = std::make_unique<Screens>(m_wlDisplay);
    m_awake = std::make_unique<Awake>(m_wlDisplay, m_wlParent);

    while (true) {
        const double timeout = m_measure ? 0.1 : (m_film || m_giveBackAt ? 1.0 : -1.0);
        MpvEvent ev = m_mpv->wait(timeout);
        handleMpvEvent(std::move(ev));

        std::deque<Message> batch;
        {
            std::lock_guard lock(m_queueMutex);
            batch.swap(m_queue);
        }
        for (Message &msg : batch) {
            if (std::holds_alternative<MsgQuit>(msg)) {
                remember();
                m_history.save();
                return;
            }
            handleMessage(std::move(msg));
        }

        if (m_startBy && Clock::now() > *m_startBy) {
            startPlayback();
        }
        if (m_giveBackAt && Clock::now() > *m_giveBackAt) {
            m_giveBackAt.reset();
            Memory::giveBack();
        }
        keepMeasuring();
        stayAwake();
        keepJudging();
    }
}

void Director::handleMessage(Message &&msg)
{
    if (auto *req = std::get_if<MsgAsk>(&msg)) {
        const QString action = req->request.value(u"do"_s).toString();
        if (action != "seek"_L1 && action != "cover"_L1 && action != "peek"_L1) {
            m_judged.reset();
        }
        answer(req->request);
    } else if (auto *dc = std::get_if<MsgDisplayColor>(&msg)) {
        DisplayColor display = dc->display;
        if (m_pretendedPeak) {
            display.reference = SdrWhite;
            display.targetMaximum = *m_pretendedPeak;
        }
        m_display = display;
        tell({{u"display"_s, m_display.describe()}});
        agreeOnColor();
    } else if (auto *out = std::get_if<MsgOutput>(&msg)) {
        if (!out->name.isEmpty()) {
            m_outputName = out->name;
        }
        if (out->refreshRate > 0.0 && std::abs(out->refreshRate - m_refreshRate) > 0.05) {
            m_refreshRate = out->refreshRate;
            settle();
            tell({{u"refreshRate"_s, m_refreshRate}});
        }
    } else if (auto *ref = std::get_if<MsgColorRefused>(&msg)) {
        m_refused = ref->refused;
    } else if (std::holds_alternative<MsgFrameDrawn>(msg)) {
        if (m_startBy) {
            startPlayback();
        }
    } else if (auto *cap = std::get_if<MsgCaptured>(&msg)) {
        if (m_capturePath) {
            const fs::path target = std::exchange(m_capturePath, std::nullopt).value();
            const auto err = writePpm10(target, cap->rgb10, cap->width, cap->height);
            emitEvent(u"captured"_s, {{u"error"_s, err ? QVariant(*err) : QVariant()}});
        }
    } else if (auto *face = std::get_if<MsgFace>(&msg)) {
        tellFace();
        const QString fileStr = QString::fromStdString(face->file.string());
        QVariantList films = m_library.value(u"films"_s).toList();
        for (QVariant &entry : films) {
            QVariantMap map = entry.toMap();
            if (map.value(u"face"_s).toString() == fileStr) {
                map.insert(u"pictured"_s, true);
                entry = map;
            }
        }
        if (!films.isEmpty()) {
            m_library.insert(u"films"_s, films);
        }
        emitEvent(u"face"_s, {{u"file"_s, fileStr}});
    } else if (auto *lib = std::get_if<MsgLibrary>(&msg)) {
        tellLibrary(lib->found);
    }
}

void Director::handleMpvEvent(MpvEvent &&event)
{
    if (std::holds_alternative<MpvEventStartFile>(event)) {
        m_film = std::exchange(m_loading, std::nullopt);
        m_faceRequested = false;
        m_trimmed = false;
        m_thumbnails->of(m_film ? std::optional<QString>(m_film->path) : std::nullopt);
        tellFace();
        m_ended = false;
        setAudioDelay(0.0);
        m_filmColor.reset();
        m_output.reset();
        if (m_pretendedPeak) {
            m_display.reference = SdrWhite;
            m_display.targetMaximum = *m_pretendedPeak;
        }
    } else if (std::holds_alternative<MpvEventVideoReconfig>(event)) {
        lookAtTheFilm();
    } else if (std::holds_alternative<MpvEventPlaybackRestart>(event)) {
        lookAtTheFilm();
        settle();
        m_judged.reset();
        makeFace();
        if (m_starting) {
            m_startBy = Clock::now() + s_startWithin;
            m_wantsFrame = true;
        }
        if (m_film && m_film->pendingSubtitle) {
            const QString sub = *std::exchange(m_film->pendingSubtitle, std::nullopt);
            addSubtitle(sub);
        }
    } else if (auto *end = std::get_if<MpvEventEndFile>(&event)) {
        remember();
        m_film.reset();
        if (!m_loading) {
            startPlayback();
            m_thumbnails->of(std::nullopt);
        }
        if (end->error) {
            const auto cur = m_playlist.current();
            emitEvent(u"error"_s, {{u"kind"_s, u"film"_s}, {u"text"_s, *end->error}, {u"path"_s, cur ? QVariant(*cur) : QVariant()}});
        }
    } else if (auto *prop = std::get_if<MpvEventProperty>(&event)) {
        handleProperty(prop->name, prop->value);
    } else if (auto *reply = std::get_if<MpvEventReply>(&event)) {
        handleReply(*reply);
    }
}

void Director::handleProperty(const QString &name, const QJsonValue &value)
{
    if (name == "time-pos"_L1) {
        if (!value.isDouble()) {
            return;
        }
        const double pos = value.toDouble();
        if (m_film) {
            m_film->position = pos;
        }
        const double delta = pos - m_toldPosition;
        if (m_paused || delta < 0.0 || delta >= s_tellEvery) {
            m_toldPosition = pos;
            tell({{u"timePos"_s, pos}});
        }
        if (Clock::now() - m_remembered > s_rememberEvery) {
            remember();
            m_history.save();
        }
        return;
    }
    if (name == "duration"_L1) {
        if (m_film && value.isDouble()) {
            m_film->duration = value.toDouble();
        }
    } else if (name == "pause"_L1) {
        if (m_starting) {
            return;
        }
        m_paused = value.toBool();
        if (m_paused && m_film) {
            tell({{u"timePos"_s, m_film->position}});
            remember();
            m_history.save();
        }
    } else if (name == "volume"_L1) {
        if (value.isDouble()) {
            m_history.setVolume(value.toDouble());
        }
    } else if (name == "eof-reached"_L1) {
        if (value.toBool()) {
            m_ended = true;
            tell({{u"eofReached"_s, true}});
            afterTheEnd();
            return;
        }
        m_ended = false;
    } else if (name == "idle-active"_L1) {
        if (value.toBool() && !m_loading) {
            tell({{u"loaded"_s, false}, {u"recent"_s, m_history.recent()}});
            lookForFilms();
            m_giveBackAt = Clock::now() + s_letGoWithin;
        }
        return;
    } else if (name == "audio-device-list"_L1) {
        settlePassthrough();
    } else if (name == "track-list"_L1) {
        m_tracks.clear();
        m_secondLayer = false;
        QJsonArray shown;
        for (const QJsonValue &entry : value.toArray()) {
            const QJsonObject obj = entry.toObject();
            // Parts of another track: nobody can choose them.
            if (obj.value(u"dependent"_s).toBool()) {
                m_secondLayer |= obj.value(u"dolby-vision-profile"_s).toInt() == 7;
                continue;
            }
            shown.push_back(entry);
            if (!obj.value(u"type"_s).isString() || !obj.value(u"id"_s).isDouble()) {
                continue;
            }
            const bool selected = obj.value(u"selected"_s).toBool() && obj.value(u"main-selection"_s).toInt() != 1 && !obj.value(u"albumart"_s).toBool();
            m_tracks.push_back(Track{obj.value(u"type"_s).toString(), static_cast<int64_t>(obj.value(u"id"_s).toInteger()), selected});
        }
        makeFace();
        tell({{u"trackList"_s, shown.toVariantList()}});
        return;
    }
    tell({{toCamelCase(name), value.toVariant()}});
}

void Director::startPlayback()
{
    m_startBy.reset();
    if (m_starting && *m_starting == false) {
        m_starting.reset();
        if (int rc = m_mpv->set("pause", "no"); rc < 0) {
            std::fprintf(stderr, "mediaplayer: pause: %s\n", Mpv::errorString(rc).toUtf8().constData());
        }
    } else {
        m_starting.reset();
    }
}

void Director::stayAwake()
{
    const bool hasVideo = std::ranges::any_of(m_tracks, [](const Track &t) {
        return t.kind == "video"_L1 && t.selected;
    });
    const bool playing = m_film.has_value() && !m_paused && !m_ended && hasVideo;
    if (m_awake) {
        m_awake->keep(playing);
    }
}

void Director::setAudioDelay(double delay)
{
    m_audioDelay = delay;
    if (int rc = m_mpv->set(u"audio-delay"_s, QString::number(delay, 'f', 6)); rc < 0) {
        std::fprintf(stderr, "mediaplayer: audio-delay: %s\n", Mpv::errorString(rc).toUtf8().constData());
    }
    tell({{u"audioDelay"_s, delay}});
}

void Director::placeSubtitles(double height)
{
    m_subtitleHeight = height;
    const double effective = std::min(height, 100.0 - 100.0 * m_covered);
    if (int rc = m_mpv->set(u"sub-pos"_s, QString::number(effective, 'f', 1)); rc < 0) {
        std::fprintf(stderr, "mediaplayer: sub-pos: %s\n", Mpv::errorString(rc).toUtf8().constData());
    }
    tell({{u"subPos"_s, m_subtitleHeight}});
}

void Director::lookAtTheFilm()
{
    const auto transfer = m_mpv->get("video-params/gamma");
    if (!transfer) {
        return;
    }
    const auto num = [&](const QString &field) {
        return m_mpv->number(u"video-params/%1"_s.arg(field));
    };
    const auto pt = [&](const QString &name) -> std::optional<std::array<double, 2>> {
        const auto x = num(u"prim-%1-x"_s.arg(name));
        const auto y = num(u"prim-%1-y"_s.arg(name));
        if (!x || !y) {
            return std::nullopt;
        }
        return std::array<double, 2>{*x, *y};
    };
    std::optional<Gamut> gamut;
    if (auto r = pt(u"red"_s), g = pt(u"green"_s), b = pt(u"blue"_s), w = pt(u"white"_s); r && g && b && w) {
        gamut = Gamut{*r, *g, *b, *w};
    }
    const bool convertGamma = m_convertGamma.value_or(m_settings.settings.sdrGamma == "convert"_L1);
    FilmColor fc;
    fc.hdr = (*transfer == "pq"_L1 || *transfer == "hlg"_L1);
    fc.curve = convertGamma ? std::nullopt : sdrCurve(*transfer);
    fc.minimum = num(u"min-luma"_s).value_or(0.0);
    fc.maximum = num(u"max-luma"_s).value_or(0.0);
    fc.gamut = gamut;
    fc.maxCll = num(u"max-cll"_s).value_or(0.0);
    fc.maxFall = num(u"max-fall"_s).value_or(0.0);
    m_filmColor = fc;
    agreeOnColor();
}

void Director::agreeOnColor()
{
    if (!m_filmColor) {
        return;
    }
    const OutputColor chosen = OutputColor::choose(m_display, *m_filmColor);
    if (m_output == chosen) {
        return;
    }
    // Keep SDR pixel values untouched in Wayland (tag surface gamma 2.2 when keeping video curve).
    const bool forceGamma22 = !chosen.hdr && m_filmColor->curve.has_value();
    mpv_wayland_embed_set_sdr_gamma22(m_mpv->raw(), forceGamma22);

    const auto opts = chosen.mpvOptions();
    for (size_t i = 0; i < opts.size(); ++i) {
        const QString val = opts[i].second.value_or(m_usual[i]);
        if (int rc = m_mpv->set(QString::fromLatin1(opts[i].first), val); rc < 0) {
            std::fprintf(stderr, "mediaplayer: %s=%s: %s\n", opts[i].first, val.toUtf8().constData(), Mpv::errorString(rc).toUtf8().constData());
        }
    }
    m_output = chosen;
    m_refused = false;
    m_judged.reset();
    tell({{u"output"_s, chosen.describe()}});
}

void Director::settlePassthrough()
{
    const QString opt = u"audio-spdif"_s;
    const Settings &s = m_settings.settings;
    if (std::ranges::find(m_given, opt) != m_given.end() || s.mpv.contains(opt)) {
        return;
    }
    QString device;
    if (std::ranges::find(m_given, u"audio-device"_s) != m_given.end()) {
        device = m_mpv->get("audio-device").value_or(QString());
    } else if (auto it = s.mpv.find(u"audio-device"_s); it != s.mpv.end()) {
        device = it->second;
    } else {
        device = s.audioDevice;
    }
    const auto taken = s.passthrough ? Sound::takes(device) : std::nullopt;
    const bool refused = taken.has_value() && taken->isEmpty();
    const QString wanted = s.passthrough ? taken.value_or(QString::fromLatin1(Sound::AllCodecs)) : QString();
    tell({{u"passthroughRefused"_s, refused}});
    if (wanted == m_untouchedSound) {
        return;
    }
    if (int rc = m_mpv->set(opt, wanted); rc < 0) {
        std::fprintf(stderr, "mediaplayer: audio-spdif=%s: %s\n", wanted.toUtf8().constData(), Mpv::errorString(rc).toUtf8().constData());
        return;
    }
    m_untouchedSound = wanted;
    if (m_film) {
        command(0, {u"seek"_s, u"0"_s, u"relative+exact"_s});
    }
}

void Director::applySettings(const Settings &before)
{
    const Settings &now = m_settings.settings;
    if (before.passthrough != now.passthrough || before.audioDevice != now.audioDevice || before.mpv != now.mpv) {
        settlePassthrough();
    }
    bool colorChanged = before.sdrGamma != now.sdrGamma;
    const auto oldOpts = before.mpvOptions();
    const auto outputNames = OutputColor{}.mpvOptions();
    for (const auto &[name, val] : now.mpvOptions()) {
        if (std::ranges::find(m_given, name) != m_given.end()) {
            continue;
        }
        const bool sameAsBefore = std::ranges::any_of(oldOpts, [&](const auto &pair) {
            return pair.first == name && pair.second == val;
        });
        if (sameAsBefore) {
            continue;
        }
        size_t outputSlot = outputNames.size();
        for (size_t i = 0; i < outputNames.size(); ++i) {
            if (name == QLatin1StringView(outputNames[i].first)) {
                outputSlot = i;
                break;
            }
        }
        if (outputSlot < outputNames.size()) {
            m_usual[outputSlot] = val;
            colorChanged = true;
        } else if (int rc = m_mpv->set(name, val); rc < 0) {
            std::fprintf(stderr, "mediaplayer: %s=%s: %s\n", name.toUtf8().constData(), val.toUtf8().constData(), Mpv::errorString(rc).toUtf8().constData());
        }
    }
    if (colorChanged) {
        m_output.reset();
        lookAtTheFilm();
    }
}

void Director::keepJudging()
{
    if (!m_film || (m_judged && (Clock::now() - *m_judged) < s_judgeEvery)) {
        return;
    }
    m_judged = Clock::now();
    if (!m_trimmed && *m_judged > m_settled) {
        // Return temporary shader-compiler (libshaderc) and demux-probe heap arenas once settled.
        m_trimmed = true;
        Memory::giveBack();
    }
    const Facts facts = gatherFacts();
    if (!m_untouchedSound.isEmpty() && facts.sound && !facts.soundOut && !(m_paused || m_ended)) {
        settlePassthrough();
    }
    if (facts.width > 0.0) {
        tell({{u"fidelity"_s, facts.report()}});
    }
}

void Director::settle()
{
    m_counted.clear();
    m_settled = Clock::now() + s_warmUp;
}

std::pair<Director::Counted, uint64_t> Director::countPace(double rate)
{
    PresentClock snap;
    {
        std::lock_guard lock(m_clockMutex);
        snap = m_clock;
    }
    const auto [frames, late] = snap.frames(rate);
    const auto [commits, direct] = snap.commits();
    const uint64_t lost = static_cast<uint64_t>(m_mpv->number("frame-drop-count").value_or(0.0) + m_mpv->number("decoder-frame-drop-count").value_or(0.0));
    const Counted now{frames, late, lost, commits, direct};
    if (m_paused || m_ended) {
        settle();
    } else if (Clock::now() > m_settled) {
        m_counted.push_back(now);
    }
    while (m_counted.size() > s_secondsJudged) {
        m_counted.pop_front();
    }
    const Counted &first = m_counted.empty() ? now : m_counted.front();
    const auto sub = [](uint64_t a, uint64_t b) {
        return a >= b ? a - b : 0;
    };
    const Counted recent{
        sub(frames, first.frames),
        sub(late, first.late),
        sub(lost, first.lost),
        sub(commits, first.commits),
        sub(direct, first.direct),
    };
    return {recent, lost};
}

Facts Director::gatherFacts()
{
    const QJsonObject video = m_mpv->value("video-params").toObject();
    const QJsonObject track = m_mpv->value("current-tracks/video").toObject();
    const QJsonObject outParams = m_mpv->value("video-out-params").toObject();
    const QJsonObject osdDims = m_mpv->value("osd-dimensions").toObject();
    const auto get = [&](const char *name) {
        return m_mpv->get(name).value_or(QString());
    };
    const auto isChanged = [&](const char *name, const char *usual) {
        const QString v = get(name);
        return !v.isEmpty() && v != QLatin1StringView(usual);
    };
    const double rate = m_mpv->number("container-fps").value_or(m_mpv->number("estimated-vf-fps").value_or(0.0));

    uint32_t videoBits = 8;
    if (const QString hw = video.value(u"hw-pixelformat"_s).toString(); !hw.isEmpty()) {
        videoBits = bitsOfFormat(hw);
    } else if (const QString pf = video.value(u"pixelformat"_s).toString(); !pf.isEmpty()) {
        videoBits = bitsOfFormat(pf);
    }

    const auto readSound = [&](const char *name) -> std::optional<SoundFormat> {
        const QJsonObject s = m_mpv->value(name).toObject();
        if (!s.value(u"samplerate"_s).isDouble() || !s.value(u"channel-count"_s).isDouble()) {
            return std::nullopt;
        }
        return SoundFormat{s.value(u"samplerate"_s).toDouble(), static_cast<int64_t>(s.value(u"channel-count"_s).toInteger())};
    };

    double gpuTimeNs = 0.0;
    const QJsonArray fresh = m_mpv->value("vo-passes").toObject().value(u"fresh"_s).toArray();
    for (const QJsonValue &pass : fresh) {
        gpuTimeNs += pass.toObject().value(u"avg"_s).toDouble();
    }

    char rendererBuf[128] = {};
    int outputBits = 0;
    mpv_wayland_embed_get_info(m_mpv->raw(), rendererBuf, sizeof(rendererBuf), &outputBits);

    const bool interlaced = m_mpv->value("video-frame-info/interlaced").toBool();
    const QString hwdec = get("hwdec-current");
    const std::optional<QString> decoder = (!hwdec.isEmpty() && hwdec != "no"_L1) ? std::optional<QString>(hwdec) : std::nullopt;
    const bool hdr = m_filmColor && m_filmColor->hdr;

    Facts facts;
    facts.codec = track.value(u"codec"_s).toString();
    facts.profile = track.value(u"codec-profile"_s).toString();
    facts.width = video.value(u"dw"_s).toDouble();
    facts.height = video.value(u"dh"_s).toDouble();
    facts.bits = videoBits;
    facts.transfer = video.value(u"gamma"_s).toString();
    facts.primaries = video.value(u"primaries"_s).toString();
    facts.filmPeak = hdr && m_filmColor ? m_filmColor->peak().value_or(0.0) : 0.0;
    if (outParams.value(u"max-pq-y"_s).isDouble()) {
        facts.scenePeak = pqToNits(outParams.value(u"max-pq-y"_s).toDouble());
    }
    if (track.value(u"dolby-vision-profile"_s).isDouble()) {
        facts.dolbyVision = static_cast<int64_t>(track.value(u"dolby-vision-profile"_s).toInteger());
    }
    facts.secondLayer = m_secondLayer;
    facts.rate = rate;
    facts.interlaced = interlaced;
    facts.decoder = decoder;
    facts.drawnWidth = osdDims.value(u"w"_s).toDouble() - osdDims.value(u"ml"_s).toDouble() - osdDims.value(u"mr"_s).toDouble();
    facts.drawnHeight = osdDims.value(u"h"_s).toDouble() - osdDims.value(u"mt"_s).toDouble() - osdDims.value(u"mb"_s).toDouble();
    facts.toneMapping = get("tone-mapping");
    facts.milliseconds = gpuTimeNs / 1e6;
    facts.renderer = QString::fromUtf8(rendererBuf);
    facts.deinterlaced = get("deinterlace-active") == "yes"_L1;
    facts.gammaConverted = !hdr && m_filmColor && !m_filmColor->curve.has_value();

    static constexpr std::array<const char *, 5> knobs = {"brightness", "contrast", "saturation", "gamma", "hue"};
    facts.adjusted = std::ranges::any_of(knobs, [&](const char *k) {
        return m_mpv->number(k).value_or(0.0) != 0.0;
    });
    facts.light = get("scale") == "bilinear"_L1;
    facts.debanded = isChanged("deband", "no");
    facts.blended = isChanged("interpolation", "no");
    facts.shaders = static_cast<size_t>(m_mpv->value("glsl-shaders").toArray().size());
    facts.stretched = m_mpv->number("video-aspect-override").value_or(-2.0) > 0.0;
    facts.cropped = m_mpv->number("panscan").value_or(0.0) > 0.0;
    facts.speed = m_mpv->number("speed").value_or(1.0);
    facts.outputBits = outputBits > 0 ? static_cast<uint32_t>(outputBits) : 0;
    facts.outputHdr = m_output && m_output->hdr;
    facts.outputPeak = m_output && m_output->hdr ? m_output->peak : SdrWhite;
    facts.untouched = m_output && m_output->hdr && m_output->untouched;
    facts.refused = m_refused;
    facts.screen = m_screens ? m_screens->find(m_outputName) : std::nullopt;
    facts.nightLight = m_nightLight;
    facts.refreshRate = m_refreshRate;

    if (const QJsonValue audioCodec = m_mpv->value("current-tracks/audio/codec"); audioCodec.isString()) {
        facts.sound = audioCodec.toString();
    }
    facts.soundIn = readSound("audio-params");
    facts.soundOut = readSound("audio-out-params");
    facts.passthrough = get("audio-out-params/format").startsWith("spdif"_L1);
    facts.soundSpeed = m_mpv->number("audio-speed-correction").value_or(1.0);

    const bool smaller = facts.drawnWidth < facts.width || facts.drawnHeight < facts.height;
    const QString dscale = get("dscale");
    facts.scaler = (smaller && !dscale.isEmpty()) ? dscale : get("scale");

    const auto [recent, lostTotal] = countPace(rate * facts.speed);
    facts.lost = recent.lost;
    facts.lostInAll = lostTotal;
    facts.frames = recent.frames;
    facts.late = recent.late;
    facts.direct = recent.commits > 0 && recent.direct == recent.commits;
    return facts;
}

void Director::startMeasuring(double seconds, fs::path path)
{
    const auto start = Clock::now() + s_warmUp;
    const auto dur = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(std::max(seconds, 0.1)));
    m_measure = MeasureJob{start, start + dur, std::move(path), std::nullopt};
}

void Director::keepMeasuring()
{
    if (!m_measure) {
        return;
    }
    const auto now = Clock::now();
    if (!m_measure->before && now >= m_measure->start) {
        m_measure->start = now;
        m_measure->before = std::make_pair(readCounters(*m_mpv), processorTime());
        std::lock_guard lock(m_clockMutex);
        m_clock = PresentClock{};
    }
    if (now < m_measure->end || !m_measure->before) {
        return;
    }
    MeasureJob job = *std::exchange(m_measure, std::nullopt);
    const double seconds = std::chrono::duration<double>(now - job.start).count();
    const auto after = readCounters(*m_mpv);
    QJsonObject counted;
    for (size_t i = 0; i < s_counters.size(); ++i) {
        counted.insert(QString::fromLatin1(s_counters[i]), after[i] - job.before->first[i]);
    }
    PresentClock snap;
    {
        std::lock_guard lock(m_clockMutex);
        snap = m_clock;
    }
    const auto optStr = [&](const char *name) -> QJsonValue {
        const auto v = m_mpv->get(name);
        return v ? QJsonValue(*v) : QJsonValue();
    };
    const auto optNum = [&](const char *name) -> QJsonValue {
        const auto v = m_mpv->number(name);
        return v ? QJsonValue(*v) : QJsonValue();
    };
    QJsonArray outArr;
    if (m_output) {
        for (const auto &[optName, _] : m_output->mpvOptions()) {
            outArr.append(optStr(optName));
        }
    }
    const Memory::Usage mem = Memory::read();
    const QJsonObject report{
        {u"seconds"_s, seconds},
        {u"film"_s,
         QJsonObject{
             {u"size"_s, QJsonArray{optNum("video-params/w"), optNum("video-params/h")}},
             {u"transfer"_s, optStr("video-params/gamma")},
             {u"primaries"_s, optStr("video-params/primaries")},
             {u"framesPerSecond"_s, optNum("container-fps")},
         }},
        {u"decoder"_s, optStr("hwdec-current")},
        {u"display"_s, QJsonObject::fromVariantMap(m_display.describe())},
        {u"output"_s, m_output ? QJsonValue(outArr) : QJsonValue()},
        {u"presentation"_s, snap.report(m_mpv->number("container-fps").value_or(0.0))},
        {u"mpv"_s, counted},
        {u"lostWhenOpening"_s, job.before->first[0] + job.before->first[1]},
        {u"vsyncJitter"_s, optNum("vsync-jitter")},
        {u"processor"_s, (processorTime() - job.before->second) / seconds},
        {u"memory"_s,
         QJsonObject{
             {u"rssMiB"_s, mem.rssMiB},
             {u"peakMiB"_s, mem.peakMiB},
             {u"anonMiB"_s, mem.anonMiB},
             {u"fileMiB"_s, mem.fileMiB},
             {u"shmemMiB"_s, mem.shmemMiB},
             {u"threads"_s, mem.threads},
         }},
    };
    const auto err = atomicWrite(job.path, QJsonDocument(report).toJson(QJsonDocument::Indented));
    emitEvent(u"measured"_s, {{u"error"_s, err ? QVariant(*err) : QVariant()}});
}

void Director::remember()
{
    m_remembered = Clock::now();
    if (m_settings.settings.remember && m_film && m_film->duration > 0.0) {
        m_history.put(Seen{
            m_film->path,
            filmTitle(m_film->path),
            m_film->position,
            m_film->duration,
            m_film->audio,
            m_film->subtitle,
        });
    }
}

void Director::tellSettings() const
{
    QVariantMap shortcuts;
    for (const Action &a : allActions()) {
        const QString id = QString::fromLatin1(a.id);
        shortcuts.insert(id, m_keys.of(id, m_settings.settings.keys));
    }
    tell({
        {u"settings"_s, m_settings.settings.toVariantMap()},
        {u"shortcuts"_s, shortcuts},
        {u"settingsFile"_s, QString::fromStdString(m_settings.path().string())},
        {u"mistake"_s, m_settings.mistake ? QVariant(*m_settings.mistake) : QVariant()},
    });
}

void Director::tellFace() const
{
    QVariant faceVal;
    if (m_film) {
        const fs::path f = m_history.face(m_film->path);
        std::error_code ec;
        if (fs::exists(f, ec)) {
            faceVal = QString::fromStdString(f.string());
        }
    }
    tell({{u"face"_s, faceVal}});
}

void Director::makeFace()
{
    if (m_faceRequested) {
        return;
    }
    const bool hasVideo = std::ranges::any_of(m_tracks, [](const Track &t) {
        return t.kind == "video"_L1 && t.selected;
    });
    if (m_film && m_settings.settings.remember && hasVideo && !m_film->path.contains("://"_L1)) {
        m_faceRequested = true;
        const fs::path f = m_history.face(m_film->path);
        std::error_code ec;
        if (!fs::exists(f, ec)) {
            m_thumbnails->face(f);
        }
    }
}

void Director::lookForFilms()
{
    // The one before, if it has not finished, is told to stop and waited for.
    m_search = std::jthread([this, folders = m_settings.settings.library()](std::stop_token stop) {
        pthread_setname_np(pthread_self(), "library");
        auto found = scanLibrary(folders, stop);
        if (!stop.stop_requested()) {
            post(MsgLibrary{std::move(found)});
        }
    });
}

void Director::tellLibrary(const std::vector<FoundFilm> &found)
{
    std::error_code ec;
    QVariantList films;
    films.reserve(static_cast<qsizetype>(found.size()));
    for (const FoundFilm &f : found) {
        const fs::path facePath = m_history.face(f.path);
        const bool pictured = fs::exists(facePath, ec);
        const Seen *seen = m_history.find(f.path);
        films.append(QVariantMap{
            {u"path"_s, f.path},
            {u"title"_s, briefTitle(filmTitle(f.path))},
            {u"size"_s, static_cast<qulonglong>(f.size)},
            {u"position"_s, seen ? seen->resume().value_or(0.0) : 0.0},
            {u"duration"_s, seen ? seen->duration : 0.0},
            {u"face"_s, QString::fromStdString(facePath.string())},
            {u"pictured"_s, pictured},
        });
        if (!pictured && m_pictured.insert(f.path).second) {
            m_thumbnails->faceOf(f.path, facePath);
        }
    }

    QVariantList folderList;
    for (const fs::path &folder : m_settings.settings.library()) {
        const std::string name = folder.filename().empty() ? folder.string() : folder.filename().string();
        folderList.append(QVariantMap{
            {u"path"_s, QString::fromStdString(folder.string())},
            {u"name"_s, QString::fromStdString(name)},
            {u"there"_s, fs::is_directory(folder, ec)},
        });
    }
    const QVariantMap library{
        {u"films"_s, films},
        {u"folders"_s, folderList},
        {u"chosen"_s, !m_settings.settings.folders.empty()},
    };
    if (library != m_library) {
        tell({{u"library"_s, library}});
        m_library = library;
    }
}

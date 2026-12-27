// SPDX-License-Identifier: GPL-3.0-or-later
// Unit tests for the C++20 engine and translation coverage.

#include "engine/actions.h"
#include "engine/clock.h"
#include "engine/director.h"
#include "engine/drivers.h"
#include "engine/fidelity.h"
#include "engine/history.h"
#include "engine/library.h"
#include "engine/memory.h"
#include "engine/output.h"
#include "engine/playlist.h"
#include "engine/settings.h"
#include "engine/sound.h"
#include "engine/thumbnails.h"

#include <QCoreApplication>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
}

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>
#include <unistd.h>
#include <vector>

using namespace Qt::StringLiterals;
namespace fs = std::filesystem;

namespace
{
int s_failed = 0;

void fail(const char *file, int line, const QString &msg)
{
    std::fprintf(stderr, "FAIL %s:%d: %s\n", file, line, msg.toUtf8().constData());
    ++s_failed;
}

#define CHECK(cond)                                                                                                                                            \
    do {                                                                                                                                                       \
        if (!(cond)) {                                                                                                                                         \
            fail(__FILE__, __LINE__, QStringLiteral(#cond));                                                                                                   \
            return;                                                                                                                                            \
        }                                                                                                                                                      \
    } while (false)

fs::path sourceRoot()
{
    return fs::path(SOURCE_DIR);
}

QString readText(const fs::path &path)
{
    QFile f(QString::fromStdString(path.string()));
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return {};
    }
    return QString::fromUtf8(f.readAll());
}

// ---------- output tests ----------

void testOutput()
{
    const DisplayColor sdr{200.0, 200.0, 0.01, 200.0, std::nullopt};
    const DisplayColor hdr{200.0, 10000.0, 0.01, 400.0, std::nullopt};
    const FilmColor film{true, std::nullopt, 0.0001, 1000.0, std::nullopt, 900.0, 200.0};
    const OutputColor converted{false, u"gamma2.2"_s, SdrWhite, {}, false};

    CHECK(OutputColor::choose(sdr, film) == converted);
    CHECK(OutputColor::choose(hdr, FilmColor{}) == converted);
    CHECK(OutputColor::choose(hdr, film).hdr);
    CHECK(OutputColor::choose(DisplayColor{}, film) == converted);

    const OutputColor hdrOut = OutputColor::choose(hdr, film);
    CHECK(std::abs(hdrOut.peak - 406.0) < 1e-9);

    const auto optsHdr = hdrOut.mpvOptions();
    CHECK(optsHdr[0].second == u"pq"_s);
    CHECK(optsHdr[1].second == u"bt.2020"_s);
    CHECK(optsHdr[2].second == u"406"_s);
    CHECK(!optsHdr[3].second.has_value());

    const auto optsSdr = converted.mpvOptions();
    CHECK(optsSdr[0].second == u"gamma2.2"_s);
    CHECK(optsSdr[1].second == u"bt.709"_s);
    CHECK(optsSdr[2].second == u"203"_s);

    for (const DisplayColor &d : {sdr, hdr}) {
        FilmColor f;
        f.curve = sdrCurve(u"bt.1886"_s);
        CHECK(OutputColor::choose(d, f).mpvOptions()[0].second == u"bt.1886"_s);
        f.curve = sdrCurve(u"srgb"_s);
        CHECK(OutputColor::choose(d, f).mpvOptions()[0].second == u"srgb"_s);
        f.curve = sdrCurve(u"s-log2"_s);
        CHECK(OutputColor::choose(d, f).mpvOptions()[0].second == u"gamma2.2"_s);
    }

    DisplayColor display1000 = hdr;
    display1000.reference = 203.0;
    display1000.targetMaximum = 1000.0;
    const auto untouchedOpts = OutputColor::choose(display1000, film).mpvOptions();
    CHECK(untouchedOpts[0].second == u"pq"_s);
    CHECK(untouchedOpts[1].second == u"bt.2020"_s);
    CHECK(untouchedOpts[2].second == u"1000"_s);
    CHECK(untouchedOpts[3].second == u"no"_s);
    CHECK(untouchedOpts[4].second == u"clip"_s);
    CHECK(untouchedOpts[5].second == u"clip"_s);
    CHECK(untouchedOpts[6].second == u"10000000"_s);

    FilmColor brighter = film;
    brighter.maxCll = 1200.0;
    CHECK(!OutputColor::choose(display1000, brighter).untouched);
    FilmColor unknownPeak = film;
    unknownPeak.maximum = 0.0;
    unknownPeak.maxCll = 0.0;
    CHECK(!OutputColor::choose(display1000, unknownPeak).untouched);

    // HLG HDR film on 1000-nit HDR screen, 400-nit HDR screen, and SDR screen.
    const FilmColor hlg{true, std::nullopt, 0.005, 1000.0, std::nullopt, 0.0, 0.0};
    const OutputColor hlgFull = OutputColor::choose(display1000, hlg);
    CHECK(hlgFull.hdr && hlgFull.untouched && hlgFull.mpvOptions()[0].second == u"pq"_s && hlgFull.mpvOptions()[1].second == u"bt.2020"_s);
    const OutputColor hlgDim = OutputColor::choose(hdr, hlg);
    CHECK(hlgDim.hdr && !hlgDim.untouched && hlgDim.mpvOptions()[0].second == u"pq"_s);
    const OutputColor hlgSdr = OutputColor::choose(sdr, hlg);
    CHECK(!hlgSdr.hdr && hlgSdr.mpvOptions()[0].second == u"gamma2.2"_s && hlgSdr.mpvOptions()[1].second == u"bt.709"_s);
}

// ---------- clock tests ----------

void testClock()
{
    constexpr int64_t hz60 = 16666667;
    const auto play = [](std::initializer_list<int64_t> pattern, int64_t refresh) {
        PresentClock clock;
        int64_t t = 1000000000;
        std::vector<int64_t> pat(pattern);
        for (size_t i = 0; i < 100; ++i) {
            const int64_t len = pat[i % pat.size()];
            for (int64_t r = 0; r < len; ++r) {
                clock.presented(t, refresh, r > 0, true);
                t += refresh;
            }
        }
        return clock;
    };

    const QJsonObject rep = play({2, 3}, hz60).report(24000.0 / 1001.0);
    CHECK(rep.value(u"framesOffCadence"_s).toInteger() == 0);
    CHECK(rep.value(u"gaps"_s).toInteger() == 0);
    CHECK(rep.value(u"refreshesPerFrame"_s).toObject().value(u"2"_s).toInteger() == 50);

    CHECK(play({2, 3, 2, 4}, hz60).report(24000.0 / 1001.0).value(u"framesOffCadence"_s).toInteger() == 24);

    const int64_t hz48 = 1000000000 / 48;
    CHECK(play({2}, hz48).report(24000.0 / 1001.0).value(u"framesOffCadence"_s).toInteger() == 0);
    CHECK(play({2, 3}, hz48).report(24000.0 / 1001.0).value(u"framesOffCadence"_s).toInteger() > 40);

    PresentClock gapsClock;
    for (int64_t tick : {1, 2, 4, 5}) {
        gapsClock.presented(tick * hz60, hz60, false, false);
    }
    CHECK(gapsClock.report(60.0).value(u"gaps"_s).toInteger() == 1);
}

// ---------- fidelity tests ----------

void testFidelity()
{
    constexpr double cinema = 24000.0 / 1001.0;
    const auto mode = [](double rate) {
        return ScreenMode{3840, 2160, rate};
    };
    const auto tv = [&] {
        ScreenInfo s;
        s.name = u"DP-1"_s;
        s.mode = mode(47.952);
        s.modes = {mode(23.976), mode(47.952), mode(50.0), mode(59.94), mode(60.0)};
        s.canHdr = true;
        s.hdr = true;
        s.profile = ColorProfile::maker();
        s.hdrProfile = ColorProfile::maker();
        s.peak = 1000.0;
        s.white = 203.0;
        return s;
    };
    const auto perfect = [&] {
        Facts f;
        f.codec = u"hevc"_s;
        f.width = 3840.0;
        f.height = 2160.0;
        f.bits = 10;
        f.transfer = u"pq"_s;
        f.primaries = u"bt.2020"_s;
        f.filmPeak = 1000.0;
        f.rate = cinema;
        f.decoder = u"nvdec"_s;
        f.drawnWidth = 3840.0;
        f.drawnHeight = 2160.0;
        f.speed = 1.0;
        f.outputBits = 10;
        f.outputHdr = true;
        f.outputPeak = 1000.0;
        f.untouched = true;
        f.screen = tv();
        f.refreshRate = 47.952;
        f.frames = 480;
        f.soundSpeed = 1.0;
        return f;
    };
    const auto plain = [&] {
        Facts f = perfect();
        f.transfer = u"bt.1886"_s;
        f.primaries = u"bt.709"_s;
        f.bits = 8;
        f.outputHdr = false;
        f.untouched = false;
        ScreenInfo s = tv();
        s.canHdr = false;
        s.hdr = false;
        f.screen = s;
        return f;
    };
    const auto checkExpect = [](const Facts &f, const QString &verdict, const QStringList &expectedIds) {
        const QVariantMap rep = f.report();
        QStringList got;
        for (const Finding &finding : f.findings()) {
            got.append(finding.id);
        }
        return rep.value(u"verdict"_s).toString() == verdict && got == expectedIds;
    };

    CHECK(checkExpect(perfect(), u"faithful"_s, {}));
    CHECK(checkExpect(plain(), u"faithful"_s, {}));
    CHECK(perfect().report().value(u"sure"_s).toBool());

    {
        Facts f = perfect();
        f.width = 1920.0;
        f.height = 1080.0;
        CHECK(checkExpect(f, u"faithful"_s, {}));
    }
    {
        Facts f = perfect();
        f.height = 1600.0;
        f.drawnHeight = 1600.0;
        CHECK(checkExpect(f, u"faithful"_s, {}));
    }
    {
        Facts f = perfect();
        f.screen->hdrProfile = ColorProfile::assumed();
        CHECK(checkExpect(f, u"faithful"_s, {u"no-profile"_s}));
        CHECK(!f.report().value(u"sure"_s).toBool());
    }
    {
        Facts f = perfect();
        f.screen.reset();
        CHECK(checkExpect(f, u"faithful"_s, {u"no-screen"_s}));
        CHECK(!f.report().value(u"sure"_s).toBool());
    }
    {
        Facts f = perfect();
        f.outputHdr = false;
        f.untouched = false;
        f.screen->hdr = false;
        CHECK(checkExpect(f, u"adapted"_s, {u"hdr-to-sdr"_s}));
        CHECK(f.findings()[0].with.value(u"can"_s).toBool());
        CHECK(!f.findings()[0].with.value(u"on"_s).toBool());
    }
    {
        Facts f = perfect();
        f.dolbyVision = 7;
        CHECK(checkExpect(f, u"adapted"_s, {u"dolby-vision-layer"_s}));
        f.secondLayer = true;
        CHECK(checkExpect(f, u"faithful"_s, {}));
        f.secondLayer = false;
        f.dolbyVision = 8;
        CHECK(checkExpect(f, u"faithful"_s, {}));
        f.dolbyVision = 5;
        CHECK(checkExpect(f, u"faithful"_s, {}));
    }
    // Vulkan Video decoder vs CPU fallback (e.g. AV1 / H.264 10-bit).
    {
        Facts f = perfect();
        f.decoder = u"vulkan"_s;
        CHECK(checkExpect(f, u"faithful"_s, {}));
        f.decoder.reset();
        CHECK(checkExpect(f, u"faithful"_s, {u"processor"_s}));
    }
    // HLG on HDR display, dim HDR display, and SDR display.
    {
        Facts f = perfect();
        f.transfer = u"hlg"_s;
        CHECK(checkExpect(f, u"faithful"_s, {}));
        f.untouched = false;
        f.outputPeak = 400.0;
        CHECK(checkExpect(f, u"adapted"_s, {u"too-bright"_s}));
        f.outputHdr = false;
        f.screen->hdr = false;
        CHECK(checkExpect(f, u"adapted"_s, {u"hdr-to-sdr"_s}));
    }
    // Wide-gamut SDR, 10-bit on 8-bit output, and interlaced/deinterlaced video.
    {
        Facts f = plain();
        f.primaries = u"display-p3"_s;
        CHECK(checkExpect(f, u"adapted"_s, {u"wide-gamut"_s}));
    }
    {
        Facts f = plain();
        f.bits = 10;
        f.outputBits = 8;
        CHECK(checkExpect(f, u"adapted"_s, {u"fewer-bits"_s}));
    }
    {
        Facts f = plain();
        f.interlaced = true;
        CHECK(checkExpect(f, u"degraded"_s, {u"interlaced"_s}));
        f.deinterlaced = true;
        CHECK(checkExpect(f, u"adapted"_s, {u"deinterlaced"_s}));
    }
    {
        Facts f = perfect();
        f.refreshRate = 60.0;
        CHECK(checkExpect(f, u"degraded"_s, {u"uneven"_s}));
        CHECK(std::abs(f.findings()[0].with.value(u"better"_s).toDouble() - 47.952) < 1e-6);
    }
    {
        Facts f = perfect();
        f.late = 3;
        CHECK(checkExpect(f, u"degraded"_s, {u"late"_s}));
        f.late = 2;
        CHECK(checkExpect(f, u"faithful"_s, {}));
    }
    {
        Facts f = perfect();
        f.nightLight = 4500.0;
        CHECK(checkExpect(f, u"degraded"_s, {u"night-light"_s}));
        f.nightLight = 6500.0;
        CHECK(checkExpect(f, u"faithful"_s, {}));
    }

    // Verify all finding IDs in fidelity.cpp have words in Fidelity.qml.
    const QString qml = readText(sourceRoot() / "src/qml/Fidelity.qml");
    const QString cpp = readText(sourceRoot() / "src/engine/fidelity.cpp");
    const QStringList knownIds = {
        u"dolby-vision-layer"_s, u"interlaced"_s,      u"processor"_s, u"lost"_s,     u"hdr-to-sdr"_s, u"too-bright"_s, u"wide-gamut"_s,
        u"gamma-converted"_s,    u"adjusted"_s,        u"light"_s,     u"debanded"_s, u"blended"_s,    u"shaders"_s,    u"deinterlaced"_s,
        u"stretched"_s,          u"cropped"_s,         u"speed"_s,     u"shrunk"_s,   u"refused"_s,    u"fewer-bits"_s, u"night-light"_s,
        u"no-screen"_s,          u"no-profile"_s,      u"no-pace"_s,   u"uneven"_s,   u"too-slow"_s,   u"late"_s,       u"fewer-channels"_s,
        u"other-rate"_s,         u"sound-stretched"_s,
    };
    for (const QString &id : knownIds) {
        CHECK(qml.contains(u"case \"%1\":"_s.arg(id)));
        CHECK(cpp.contains(id));
    }

    CHECK(bitsOfFormat(u"p010"_s) == 10);
    CHECK(bitsOfFormat(u"p012"_s) == 12);
    CHECK(bitsOfFormat(u"p016"_s) == 12);
    CHECK(bitsOfFormat(u"nv12"_s) == 8);
    CHECK(bitsOfFormat(u"yuv420p10"_s) == 10);
    CHECK(bitsOfFormat(u"yuv444p12"_s) == 12);
    CHECK(bitsOfFormat(u"gbrp10"_s) == 10);
    CHECK(bitsOfFormat(u"gray"_s) == 8);

    CHECK(std::abs(pqToNits(1.0) - 10000.0) < 0.01);
    CHECK(std::abs(pqToNits(0.5080784) - 100.0) < 0.1);
    CHECK(std::abs(pqToNits(0.0)) < 1e-9);
}

// ---------- actions & control tests ----------

void testActionsAndControl()
{
    size_t totalKeys = 0;
    for (const Action &a : allActions()) {
        totalKeys += a.keys.size();
    }
    CHECK(Keys().count() == totalKeys);

    std::map<QString, QStringList> changed = {{u"mute"_s, {u"Space"_s}}};
    Keys keys(changed);
    CHECK(keys.action(u"Space"_s) == u"mute"_s);
    CHECK(!keys.action(u"Ctrl+M"_s).has_value());
    CHECK(!keys.of(u"play-pause"_s, changed).contains(u"Space"_s));
    CHECK(keys.of(u"mute"_s, changed) == QStringList{u"Space"_s});

    std::map<QString, QStringList> rebound;
    Keys::bind(rebound, u"mute"_s, QStringList{u"M"_s});
    Keys::bind(rebound, u"go-to"_s, QStringList{u"M"_s, u"G"_s});
    CHECK(Keys(rebound).action(u"M"_s) == u"go-to"_s);
    CHECK(rebound[u"mute"_s].isEmpty());
    Keys::bind(rebound, u"mute"_s, std::nullopt);
    CHECK(Keys(rebound).action(u"Ctrl+M"_s) == u"mute"_s);

    size_t repeatCount = 0;
    for (const Action &a : allActions()) {
        if (actionRepeats(QString::fromLatin1(a.id))) {
            ++repeatCount;
        }
    }
    CHECK(repeatCount == 20);
    CHECK(!actionRepeats(u"play-pause"_s) && !actionRepeats(u"next-film"_s) && !actionRepeats(u"full-screen"_s));

    const QString actionsQml = readText(sourceRoot() / "src/qml/Actions.qml");
    const QString controlCpp = readText(sourceRoot() / "src/engine/control.cpp");
    for (const Action &a : allActions()) {
        const QString id = QString::fromLatin1(a.id);
        CHECK(actionsQml.contains(u"\"%1\":"_s.arg(id)));
        if (!a.ofWindow) {
            CHECK(controlCpp.contains(u"\"%1\""_s.arg(id)));
        }
    }

    CHECK(nextPlaybackSpeed(1.0, true) == 1.1);
    CHECK(nextPlaybackSpeed(1.0, false) == 0.9);
    CHECK(nextPlaybackSpeed(1.3, false) == 1.25);
    CHECK(nextPlaybackSpeed(4.0, true) == 4.0);

    CHECK(!cycleTrackId({1, 2}, 2, true, true).has_value());
    CHECK(cycleTrackId({1, 2}, std::nullopt, false, true) == 2);
    CHECK(cycleTrackId({1, 2}, 2, true, false) == 1);
    CHECK(!cycleTrackId({}, std::nullopt, true, false).has_value());
}

// ---------- settings tests ----------

void testSettings()
{
    const fs::path base = fs::temp_directory_path() / ("mediaplayer-settings-" + std::to_string(::getpid()));
    std::error_code ec;
    fs::remove_all(base, ec);

    const auto makeFile = [&](const char *name, const char *content) {
        fs::path p = base / name / "settings.toml";
        atomicWrite(p, QByteArray(content));
        return p;
    };

    // Comments preserved across writes.
    {
        const fs::path p = makeFile("comments", "# mine\ndeband = true # just in case\n\n[mpv]\nsub-font = \"Inter\"\n");
        SettingsStore store = SettingsStore::load(p);
        CHECK(store.settings.deband);
        CHECK(store.settings.mpv.at(u"sub-font"_s) == u"Inter"_s);
        CHECK(!store.set(u"tone-mapping"_s, u"bt.2390"_s).has_value());
        const QString text = readText(p);
        CHECK(text.contains("# mine"_L1) && text.contains("# just in case"_L1) && text.contains("sub-font"_L1));
        CHECK(SettingsStore::load(p).settings.toneMapping == u"bt.2390"_s);
    }

    // Keys table preserves untouched formatting & comments.
    {
        const fs::path p = makeFile("keys", "deband = true\n\n[keys]\n# with the thumb\nmute = [ 'N' ] # mine\nopen = [\"P\"]\n");
        SettingsStore store = SettingsStore::load(p);
        const QJsonObject nextKeys{{u"mute"_s, QJsonArray{u"N"_s}}, {u"go-to"_s, QJsonArray{u"M"_s, u"G"_s}}};
        CHECK(!store.set(u"keys"_s, nextKeys).has_value());
        CHECK(!store.set(u"interpolation"_s, true).has_value());
        const QString text = readText(p);
        CHECK(text.contains("# with the thumb\nmute = [ 'N' ] # mine\ngo-to = [\"M\", \"G\"]\n"_L1));
        CHECK(!text.contains("open"_L1));
        CHECK(SettingsStore::load(p).settings == store.settings);
    }

    // Template parses cleanly both commented and uncommented.
    {
        const QString tmpl = SettingsStore::templateText();
        const auto def = SettingsStore::parseToml(tmpl);
        CHECK(def.has_value() && *def == Settings{});

        QStringList uncommented;
        for (const QString &line : tmpl.split(u'\n')) {
            if (line.startsWith("# "_L1)) {
                const QString rest = line.mid(2);
                const qsizetype eq = rest.indexOf(" = "_L1);
                if (eq > 0 && !rest.left(eq).contains(u' ')) {
                    uncommented.append(rest);
                    continue;
                }
            }
            uncommented.append(line);
        }
        const auto all = SettingsStore::parseToml(uncommented.join(u'\n'));
        CHECK(all.has_value());
        Settings expected;
        expected.pictures = all->pictures;
        expected.mpv = all->mpv;
        for (const Action &a : allActions()) {
            QStringList ks;
            for (const char *k : a.keys) {
                ks.append(QString::fromLatin1(k));
            }
            expected.keys[QString::fromLatin1(a.id)] = ks;
        }
        CHECK(*all == expected);
    }

    // Syntax error refuses overwrite.
    {
        const fs::path p = makeFile("mistake", "deband = \"maybe\"\n");
        SettingsStore store = SettingsStore::load(p);
        CHECK(store.mistake.has_value());
        CHECK(store.set(u"deband"_s, true).has_value());
        CHECK(readText(p) == "deband = \"maybe\"\n"_L1);
    }

    // Type validation.
    {
        const fs::path p = makeFile("types", "");
        SettingsStore store = SettingsStore::load(p);
        CHECK(store.set(u"nonsense"_s, 1).has_value());
        CHECK(store.set(u"deband"_s, u"yes"_s).has_value());
        CHECK(!store.set(u"keys"_s, QJsonObject{{u"mute"_s, QJsonArray{u"M"_s}}}).has_value());
        CHECK(!store.set(u"subtitle-languages"_s, QJsonArray{u"es"_s, u"en"_s}).has_value());
        CHECK(SettingsStore::load(p).settings == store.settings);
    }

    fs::remove_all(base, ec);
}

// ---------- history, playlist, library, sound, thumbnails, director helpers ----------

void testHistoryPlaylistLibrarySound()
{
    const fs::path base = fs::temp_directory_path() / ("mediaplayer-tests-" + std::to_string(::getpid()));
    std::error_code ec;
    fs::remove_all(base, ec);

    // History.
    {
        const auto mkSeen = [](const QString &p, double pos, double dur = 6000.0) {
            return Seen{p, p, pos, dur, std::nullopt, std::nullopt};
        };
        CHECK(!mkSeen(u"a"_s, 10.0).resume().has_value());
        CHECK(mkSeen(u"a"_s, 1234.0).resume() == 1234.0);
        CHECK(!mkSeen(u"a"_s, 5900.0).resume().has_value());
        CHECK(mkSeen(u"short"_s, 45.0, 90.0).resume() == 45.0);

        const fs::path hpath = base / "history.json";
        const fs::path faces = base / "faces";
        History h = History::load(hpath, faces);
        for (const QString &n : {u"a"_s, u"b"_s, u"a"_s}) {
            h.put(mkSeen(n, 100.0));
        }
        h.setVolume(40.0);
        h.save();

        History again = History::load(hpath, faces);
        CHECK(again.items().size() == 2 && again.items()[0].path == u"a"_s && again.items()[1].path == u"b"_s);
        CHECK(again.volume() == 40.0);
        atomicWrite(again.face(u"a"_s), "pic");
        atomicWrite(again.face(u"b"_s), "pic");
        CHECK(again.face(u"a"_s) != again.face(u"b"_s));
        again.forget(u"a"_s);
        CHECK(!fs::exists(again.face(u"a"_s)) && fs::exists(again.face(u"b"_s)));
        again.forget(std::nullopt);
        CHECK(!fs::exists(faces));
    }

    // Playlist.
    {
        QStringList names = {u"Cap 10"_s, u"cap 2"_s, u"Cap 01"_s, u"Bonus"_s, u"Cap 1b"_s};
        std::ranges::sort(names, naturalLess);
        CHECK(names == QStringList({u"Bonus"_s, u"Cap 01"_s, u"Cap 1b"_s, u"cap 2"_s, u"Cap 10"_s}));

        CHECK(briefTitle(u"Michael.2026.2160p.UHD.BluRay.REMUX.DV.P7.HDR"_s) == u"Michael (2026)"_s);
        CHECK(briefTitle(u"2001.A.Space.Odyssey.1968.1080p.x264"_s) == u"2001 A Space Odyssey (1968)"_s);
        CHECK(briefTitle(u"Some_Series.S01E02.1080p.WEB"_s) == u"Some Series S01E02"_s);
        CHECK(briefTitle(u"Blade Runner 2049.2017"_s) == u"Blade Runner 2049.2017"_s);
        CHECK(briefTitle(u"holiday.beach"_s) == u"holiday.beach"_s);

        const fs::path folder = base / "folder";
        for (const char *f : {"e2.mkv", "e10.mkv", "e1.mkv", "e1.srt", ".hidden.mkv"}) {
            atomicWrite(folder / f, "");
        }
        const auto p = [&](const char *f) {
            return QString::fromStdString((folder / f).string());
        };
        Playlist pl = Playlist::open({p("e2.mkv")});
        CHECK(!pl.chosen);
        CHECK(pl.current() == p("e2.mkv"));
        CHECK(pl.step(true) == p("e10.mkv"));
        CHECK(!pl.step(true).has_value());
        CHECK(pl.step(false) == p("e2.mkv"));
        pl.remove(0);
        CHECK(pl.current() == p("e2.mkv"));

        atomicWrite(folder / "list.m3u", "#EXTM3U\ne1.mkv\nhttps://example.org/b.mkv\nedl://c.mkv\n");
        atomicWrite(folder / "stream.m3u8", "#EXTM3U\n#EXT-X-VERSION:3\npart1.ts\n");
        CHECK(Playlist::open({p("list.m3u")}).items().size() == 2);
        CHECK(Playlist::open({p("stream.m3u8")}).items().size() == 1);
    }

    // Library.
    {
        const fs::path lib = base / "lib";
        const std::array<std::pair<const char *, int>, 3> films = {{{"a/old.mkv", 1}, {"a/b/new.mp4", 3}, {"middle.webm", 2}}};
        for (const auto &[f, _] : films) {
            atomicWrite(lib / f, "film");
        }
        for (const char *other : {"a/notes.txt", "a/empty.mkv", ".hidden/x.mkv", "a/.y.mkv", "disc/BDMV/1.m2ts", "code/main.ts"}) {
            atomicWrite(lib / other, std::string(other).find("empty") != std::string::npos ? "" : "film");
        }
        const auto baseTime = fs::file_time_type::clock::now() - std::chrono::hours(10);
        for (const auto &[f, age] : films) {
            fs::last_write_time(lib / f, baseTime + std::chrono::seconds(age * 1000));
        }
        fs::create_directory_symlink(lib, lib / "a/again", ec);
        const auto found = scanLibrary({lib});
        CHECK(found.size() == 3);
        CHECK(found[0].path.endsWith("new.mp4"_L1));
        CHECK(found[1].path.endsWith("middle.webm"_L1));
        CHECK(found[2].path.endsWith("old.mkv"_L1));

        std::stop_source closing;
        closing.request_stop();
        CHECK(scanLibrary({lib}, closing.get_token()).empty());
    }

    // Shared folders: only what our FFmpeg does not open by itself.
    {
        CHECK(isShare(u"smb://nas/films/a b.mkv"_s));
        CHECK(isShare(u"sftp://nas/a.mkv"_s));
        CHECK(!isShare(u"https://example.org/smb://a.mkv"_s));
        CHECK(!isShare(u"/home/a/smb/a.mkv"_s));
        CHECK(!isShare(u""_s));
    }

    // Drivers.
    {
        const auto card = [&](const fs::path &cards, const char *name, const char *driver) {
            fs::create_directories(cards / name / "device");
            fs::create_symlink(fs::path("../../../bus/pci/drivers") / driver, cards / name / "device/driver");
        };
        const fs::path one = base / "one";
        card(one, "card1", "nvidia");
        fs::create_directories(one / "card1-DP-1");
        fs::create_directories(one / "renderD128");
        CHECK(onlyNvidia(one));
        const fs::path two = base / "two";
        card(two, "card0", "amdgpu");
        card(two, "card1", "nvidia");
        CHECK(!onlyNvidia(two));
        const fs::path open = base / "nouveau";
        card(open, "card0", "nouveau");
        CHECK(!onlyNvidia(open));
        fs::create_directories(base / "none");
        CHECK(!onlyNvidia(base / "none"));
        CHECK(!onlyNvidia(base / "missing"));
    }

    // Sound (PipeWire dump parser).
    {
        const QJsonArray dump = QJsonDocument::fromJson(R"([
            {"info": {"props": {"node.name": "microphone"}, "params": {"EnumFormat": [{"mediaSubtype": "raw"}]}}},
            {"info": {"props": {"node.name": "screen"}, "params": {"EnumFormat": [{"mediaSubtype": "raw"}, {"mediaSubtype": "iec958", "iec958Codec": {"default": "PCM", "alt1": "PCM"}}]}}},
            {"info": {"props": {"node.name": "receiver"}, "params": {"EnumFormat": [{"mediaSubtype": "raw"}, {"mediaSubtype": "iec958", "iec958Codec": {"default": "PCM", "alt2": "DTS", "alt3": "AC3", "alt4": "TrueHD"}}]}}},
            {"info": {"props": {"node.name": "one"}, "params": {"EnumFormat": [{"mediaSubtype": "iec958", "iec958Codec": "AC3"}]}}},
            {"info": {"props": {"node.name": "silent"}, "params": {"EnumFormat": []}}},
            {"metadata": [{"key": "default.audio.sink", "value": {"name": "receiver"}}]}
        ])")
                                    .array();
        CHECK(Sound::readDump(dump, u"pipewire/microphone"_s) == u""_s);
        CHECK(Sound::readDump(dump, u"pipewire/screen"_s) == u""_s);
        CHECK(Sound::readDump(dump, u"pipewire/one"_s) == u"ac3"_s);
        CHECK(Sound::readDump(dump, u"auto"_s) == u"ac3,truehd,dts"_s);
        CHECK(!Sound::readDump(dump, u"pipewire/silent"_s).has_value());
        CHECK(!Sound::readDump(dump, u"alsa/hdmi"_s).has_value());
    }

    // Thumbnails PQ darken.
    {
        uint8_t prev = 0;
        for (uint8_t v : {0, 40, 80, 130, 150, 192}) {
            uint8_t px[4] = {v, v, v, 0};
            Thumbnails::darkenPq(px, 4);
            CHECK(std::abs(int(px[0]) - int(px[1])) <= 2 && std::abs(int(px[1]) - int(px[2])) <= 2);
            CHECK(px[1] >= prev);
            prev = px[1];
        }
        uint8_t peak[4] = {192, 192, 192, 0};
        Thumbnails::darkenPq(peak, 4);
        CHECK(peak[1] > 245);
    }

    // Camel/kebab + Film property coverage.
    {
        CHECK(toCamelCase(u"ab-loop-a"_s) == u"abLoopA"_s);
        CHECK(toKebabCase(u"abLoopA"_s) == u"ab-loop-a"_s);
        const QString filmCpp = readText(sourceRoot() / "src/film.cpp");
        for (const char *name : {"ab-loop-a",
                                 "ab-loop-b",
                                 "audio-device",
                                 "audio-device-list",
                                 "brightness",
                                 "chapter",
                                 "chapter-list",
                                 "container-fps",
                                 "contrast",
                                 "deinterlace",
                                 "duration",
                                 "eof-reached",
                                 "gamma",
                                 "hue",
                                 "hwdec-current",
                                 "loop-file",
                                 "media-title",
                                 "mute",
                                 "panscan",
                                 "pause",
                                 "paused-for-cache",
                                 "saturation",
                                 "seekable",
                                 "seeking",
                                 "speed",
                                 "sub-delay",
                                 "sub-scale",
                                 "sub-visibility",
                                 "time-pos",
                                 "track-list",
                                 "video-aspect-override",
                                 "video-params",
                                 "volume"}) {
            const QString camel = toCamelCase(QString::fromLatin1(name));
            CHECK(toKebabCase(camel) == QLatin1StringView(name));
            CHECK(filmCpp.contains(u"{u\"%1\"_s,"_s.arg(camel)));
        }
    }

    fs::remove_all(base, ec);
}

// ---------- translations test (ported from engine/tests/translations.rs) ----------

void testTranslations()
{
    const auto quoted = [](QStringView s) -> std::optional<std::pair<QString, QStringView>> {
        s = s.trimmed();
        if (!s.startsWith(u'"')) {
            return std::nullopt;
        }
        bool esc = false;
        for (qsizetype i = 1; i < s.size(); ++i) {
            if (s[i] == u'"' && !esc) {
                return std::make_pair(s.mid(1, i - 1).toString(), s.mid(i + 1));
            }
            esc = (s[i] == u'\\' && !esc);
        }
        return std::nullopt;
    };

    const auto places = [](const QString &text) {
        QString out;
        for (qsizetype i = 0; i + 1 < text.size(); ++i) {
            if (text[i] == u'%' && text[i + 1] >= u'0' && text[i + 1] <= u'9') {
                out.append(text[i + 1]);
            }
        }
        std::sort(out.begin(), out.end());
        return out;
    };

    std::set<QStringList> used;
    for (const auto &entry : fs::recursive_directory_iterator(sourceRoot() / "src")) {
        if (!entry.is_regular_file()) {
            continue;
        }
        const std::string ext = entry.path().extension().string();
        if (ext != ".cpp" && ext != ".h" && ext != ".qml") {
            continue;
        }
        const QString content = readText(entry.path());
        qsizetype pos = 0;
        while ((pos = content.indexOf("i18n"_L1, pos)) >= 0) {
            const qsizetype paren = content.indexOf(u'(', pos);
            if (paren < 0) {
                break;
            }
            const QStringView name = QStringView(content).mid(pos, paren - pos);
            int count = 0;
            if (name == "i18nc"_L1) {
                count = 2;
            } else if (name == "i18ncp"_L1) {
                count = 3;
            } else {
                pos += 4;
                continue;
            }
            QStringView rest = QStringView(content).mid(paren + 1);
            QStringList text;
            for (int i = 0; i < count; ++i) {
                auto q = quoted(rest);
                CHECK(q.has_value());
                text.append(q->first);
                rest = q->second.trimmed();
                if (rest.startsWith(u',')) {
                    rest = rest.mid(1);
                }
            }
            used.insert(std::move(text));
            pos = paren + 1;
        }
    }
    CHECK(used.size() > 300);

    bool foundPo = false;
    for (const auto &entry : fs::recursive_directory_iterator(sourceRoot() / "po")) {
        if (!entry.is_regular_file() || entry.path().extension() != ".po") {
            continue;
        }
        foundPo = true;
        std::map<QStringList, QStringList> known;
        const QString po = readText(entry.path());
        for (const QString &block : po.split("\n\n"_L1)) {
            QStringList text;
            QStringList translations;
            for (const QString &line : block.split(u'\n')) {
                const qsizetype sp = line.indexOf(u' ');
                if (sp <= 0) {
                    continue;
                }
                const QStringView key = QStringView(line).left(sp);
                auto val = quoted(QStringView(line).mid(sp + 1));
                if (!val) {
                    continue;
                }
                if (key == "msgctxt"_L1 || key == "msgid"_L1 || key == "msgid_plural"_L1) {
                    text.append(val->first);
                } else if (key == "msgstr"_L1 || key == "msgstr[0]"_L1 || key == "msgstr[1]"_L1) {
                    translations.append(val->first);
                }
            }
            if (text.size() > 1) {
                CHECK(!known.contains(text));
                known[text] = translations;
            }
        }
        for (const auto &t : used) {
            if (!known.contains(t)) {
                fail(__FILE__, __LINE__, u"missing translation: %1"_s.arg(t.join(" | "_L1)));
            }
        }
        for (const auto &[t, trs] : known) {
            if (!used.contains(t)) {
                fail(__FILE__, __LINE__, u"unused translation: %1"_s.arg(t.join(" | "_L1)));
            }
            if (trs.size() != t.size() - 1) {
                fail(__FILE__, __LINE__, u"wrong plural count: %1"_s.arg(t.join(" | "_L1)));
            }
            for (const QString &tr : trs) {
                if (tr.isEmpty() || places(tr) != places(t[1])) {
                    fail(__FILE__, __LINE__, u"bad translation: %1 -> %2"_s.arg(t.join(" | "_L1), tr));
                }
            }
        }
    }
    CHECK(foundPo);
}

// ---------- real FFmpeg thumbnail decoding tests ----------

bool writeSyntheticClip(const fs::path &path, AVCodecID codecId, AVPixelFormat pixFmt, int width, int height, AVRational sar, bool hdrPq)
{
    const AVCodec *codec = avcodec_find_encoder(codecId);
    if (!codec) {
        return false;
    }
    AVFormatContext *fmt = nullptr;
    if (avformat_alloc_output_context2(&fmt, nullptr, nullptr, path.c_str()) < 0 || !fmt) {
        return false;
    }
    AVStream *st = avformat_new_stream(fmt, codec);
    AVCodecContext *enc = avcodec_alloc_context3(codec);
    if (!st || !enc) {
        avcodec_free_context(&enc);
        avformat_free_context(fmt);
        return false;
    }
    enc->width = width;
    enc->height = height;
    enc->time_base = {1, 25};
    enc->framerate = {25, 1};
    enc->pix_fmt = pixFmt;
    enc->gop_size = 10;
    enc->max_b_frames = 0;
    enc->sample_aspect_ratio = sar;
    enc->color_range = AVCOL_RANGE_MPEG;
    if (hdrPq) {
        enc->color_primaries = AVCOL_PRI_BT2020;
        enc->color_trc = AVCOL_TRC_SMPTE2084;
        enc->colorspace = AVCOL_SPC_BT2020_NCL;
        av_opt_set(enc->priv_data, "deadline", "realtime", 0);
        av_opt_set(enc->priv_data, "cpu-used", "8", 0);
        av_opt_set_int(enc->priv_data, "profile", 2, 0);
    } else {
        enc->color_primaries = AVCOL_PRI_BT470BG;
        enc->color_trc = AVCOL_TRC_BT709;
        enc->colorspace = AVCOL_SPC_BT470BG;
    }
    if (fmt->oformat->flags & AVFMT_GLOBALHEADER) {
        enc->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    }

    bool ok = false;
    AVFrame *frame = av_frame_alloc();
    AVPacket *pkt = av_packet_alloc();
    if (frame && pkt && avcodec_open2(enc, codec, nullptr) >= 0 && avcodec_parameters_from_context(st->codecpar, enc) >= 0) {
        st->time_base = enc->time_base;
        st->sample_aspect_ratio = sar;
        if (avio_open(&fmt->pb, path.c_str(), AVIO_FLAG_WRITE) >= 0 && avformat_write_header(fmt, nullptr) >= 0) {
            frame->format = pixFmt;
            frame->width = width;
            frame->height = height;
            frame->color_range = enc->color_range;
            frame->color_primaries = enc->color_primaries;
            frame->color_trc = enc->color_trc;
            frame->colorspace = enc->colorspace;
            if (av_frame_get_buffer(frame, 0) >= 0) {
                const auto drain = [&] {
                    while (avcodec_receive_packet(enc, pkt) == 0) {
                        av_packet_rescale_ts(pkt, enc->time_base, st->time_base);
                        pkt->stream_index = st->index;
                        av_interleaved_write_frame(fmt, pkt);
                        av_packet_unref(pkt);
                    }
                };
                for (int i = 0; i < 30; ++i) {
                    av_frame_make_writable(frame);
                    if (pixFmt == AV_PIX_FMT_YUV420P10LE) {
                        for (int y = 0; y < height; ++y) {
                            auto *row = reinterpret_cast<uint16_t *>(frame->data[0] + y * frame->linesize[0]);
                            for (int x = 0; x < width; ++x) {
                                row[x] = static_cast<uint16_t>(200 + ((x * 500) / width));
                            }
                        }
                        for (int y = 0; y < height / 2; ++y) {
                            auto *u = reinterpret_cast<uint16_t *>(frame->data[1] + y * frame->linesize[1]);
                            auto *v = reinterpret_cast<uint16_t *>(frame->data[2] + y * frame->linesize[2]);
                            for (int x = 0; x < width / 2; ++x) {
                                u[x] = 680;
                                v[x] = 360;
                            }
                        }
                    } else {
                        for (int y = 0; y < height; ++y) {
                            uint8_t *row = frame->data[0] + y * frame->linesize[0];
                            for (int x = 0; x < width; ++x) {
                                row[x] = static_cast<uint8_t>(40 + ((x * 180) / width));
                            }
                        }
                        for (int y = 0; y < height / 2; ++y) {
                            uint8_t *u = frame->data[1] + y * frame->linesize[1];
                            uint8_t *v = frame->data[2] + y * frame->linesize[2];
                            for (int x = 0; x < width / 2; ++x) {
                                u[x] = 170;
                                v[x] = 90;
                            }
                        }
                    }
                    frame->pts = i;
                    avcodec_send_frame(enc, frame);
                    drain();
                }
                avcodec_send_frame(enc, nullptr);
                drain();
                av_write_trailer(fmt);
                ok = true;
            }
            avio_closep(&fmt->pb);
        }
    }
    av_packet_free(&pkt);
    av_frame_free(&frame);
    avcodec_free_context(&enc);
    avformat_free_context(fmt);
    return ok;
}

void testThumbnailsRealDecoding()
{
    const fs::path base = fs::temp_directory_path() / ("mediaplayer-thumbs-" + std::to_string(::getpid()));
    std::error_code ec;
    fs::remove_all(base, ec);
    fs::create_directories(base, ec);

    std::mutex mutex;
    std::condition_variable cv;
    QImage lastImage;
    int delivered = 0;

    Thumbnails thumbs([&](const std::optional<fs::path> &, const QImage &img) {
        {
            std::lock_guard lock(mutex);
            lastImage = img;
            ++delivered;
        }
        cv.notify_all();
    });

    const auto waitFor = [&](int expected) -> bool {
        std::unique_lock lock(mutex);
        return cv.wait_for(lock, std::chrono::seconds(4), [&] {
            return delivered >= expected;
        });
    };

    // 1. Anamorphic PAL MPEG-2 BT.601 (720x576, SAR 64:45 -> 16:9 output 400x225).
    const fs::path mpeg2 = base / "pal-anamorphic.mkv";
    if (writeSyntheticClip(mpeg2, AV_CODEC_ID_MPEG2VIDEO, AV_PIX_FMT_YUV420P, 720, 576, {64, 45}, false)) {
        thumbs.of(QString::fromStdString(mpeg2.string()));
        thumbs.peek(0.2);
        CHECK(waitFor(1));
        CHECK(lastImage.width() == 400 && lastImage.height() == 225);
        const QRgb mid = lastImage.pixel(lastImage.width() / 2, lastImage.height() / 2);
        CHECK(qRed(mid) + qGreen(mid) + qBlue(mid) > 80);

        // Cache hit on same GOP + seek to later keyframe.
        thumbs.peek(0.2);
        CHECK(waitFor(2));
        thumbs.peek(0.9);
        CHECK(waitFor(3));
        CHECK(lastImage.width() == 400 && lastImage.height() == 225);
    }

    // 2. 10-bit HDR PQ VP9 Profile 2 (320x180 -> PQ darkened RGB).
    const fs::path vp9Hdr = base / "vp9-pq.webm";
    if (writeSyntheticClip(vp9Hdr, AV_CODEC_ID_VP9, AV_PIX_FMT_YUV420P10LE, 320, 180, {1, 1}, true)) {
        const int before = delivered;
        thumbs.of(QString::fromStdString(vp9Hdr.string()));
        thumbs.peek(0.4);
        CHECK(waitFor(before + 1));
        CHECK(lastImage.width() == 320 && lastImage.height() == 180);
        const QRgb mid = lastImage.pixel(lastImage.width() / 2, lastImage.height() / 2);
        CHECK(qRed(mid) + qGreen(mid) + qBlue(mid) > 40);
    }

    // 3. Corrupt file must not crash or hang subsequent valid requests.
    const fs::path bad = base / "corrupt.mkv";
    atomicWrite(bad, QByteArrayLiteral("not a real video file"));
    thumbs.of(QString::fromStdString(bad.string()));
    thumbs.peek(0.1);

    // 4. Process memory reporting from /proc/self/status.
    const Memory::Usage mem = Memory::read();
    CHECK(mem.rssMiB > 0.0);
    CHECK(mem.peakMiB >= mem.rssMiB);
    CHECK(mem.threads >= 1);

    fs::remove_all(base, ec);
}
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    testOutput();
    testClock();
    testFidelity();
    testActionsAndControl();
    testSettings();
    testHistoryPlaylistLibrarySound();
    testThumbnailsRealDecoding();
    testTranslations();
    if (s_failed > 0) {
        std::fprintf(stderr, "%d test failure(s)\n", s_failed);
        return 1;
    }
    std::printf("All engine and translation tests passed.\n");
    return 0;
}

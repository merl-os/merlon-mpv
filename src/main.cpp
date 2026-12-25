// SPDX-License-Identifier: GPL-3.0-or-later
#include "captionglyph.h"
#include "engine/director.h"
#include "engine/drivers.h"
#include "engine/memory.h"
#include "film.h"
#include "mpris.h"
#include "nightlight.h"
#include "shadow.h"
#include "window.h"

#include <KAboutData>
#include <KCrash>
#include <KDBusService>
#include <KIconTheme>
#include <KLocalizedQmlContext>
#include <KLocalizedString>
#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QQuickStyle>
#include <QTimer>
#include <qguiapplication_platform.h>
#include <qpa/qplatformwindow_p.h>

#include <clocale>
#include <filesystem>
#include <memory>
#include <utility>
#include <vector>

using namespace Qt::StringLiterals;

namespace
{
/** Files as seen from `folder`, and addresses. */
QJsonArray paths(const QStringList &arguments, const QString &folder)
{
    QJsonArray list;
    for (const QString &argument : arguments) {
        list.append(Window::path(QUrl::fromUserInput(argument, folder, QUrl::AssumeLocalFile)));
    }
    return list;
}

/** "image://thumbnail/…", whatever it is: the last one that the engine has given. */
class Thumbnail : public QQuickImageProvider
{
public:
    explicit Thumbnail(const Film *film)
        : QQuickImageProvider(Image)
        , m_film(film)
    {
    }

    QImage requestImage(const QString &, QSize *size, const QSize &) override
    {
        const QImage image = m_film->thumbnail();
        *size = image.size();
        return image;
    }

private:
    const Film *m_film;
};

/**
 * "image://face/…", with the path of the picture. Given a file, Qt Quick asks which formats there are, and for that it
 * loads the plugins of all of them.
 */
class Face : public QQuickImageProvider
{
public:
    Face()
        : QQuickImageProvider(Image, ForceAsynchronousImageLoading)
    {
    }

    QImage requestImage(const QString &id, QSize *size, const QSize &) override
    {
        const QImage image = QImageReader(QUrl::fromPercentEncoding(id.toUtf8())).read();
        *size = image.size();
        return image;
    }
};

/** Called from the thumbnails thread. */
void takeThumbnail(Film *film, const std::optional<std::filesystem::path> &file, const QImage &image)
{
    if (!file) {
        film->show(image);
        return;
    }
    const QString path = QString::fromStdString(file->string());
    QDir().mkpath(QFileInfo(path).path());
    // By the name of a file Qt goes straight to the plugin for it. Asked for a format, or with a QSaveFile, it loads one
    // after another until it finds it, and those of KDE bring in tens of libraries that would stay.
    QFile written(path + ".new.jpg"_L1);
    QImageWriter writer(&written, {});
    writer.setQuality(88);
    std::error_code error;
    if (!writer.write(image)) {
        qWarning().noquote() << path << writer.errorString();
    } else {
        written.close();
        std::filesystem::rename(written.filesystemFileName(), *file, error);
    }
    if (error) {
        qWarning().noquote() << path << QString::fromStdString(error.message());
    }
}

/** For the tests: writes what the engine tells, and quits when it has what was asked for. */
void listen(Film *film, const QCommandLineParser &parser)
{
    QObject::connect(film, &Film::happened, qApp, [](const QVariantMap &event) {
        const QString name = event.value(u"event"_s).toString();
        if (name == "measured"_L1 || name == "captured"_L1) {
            QCoreApplication::quit();
        } else if (name == "error"_L1) {
            qWarning().noquote() << QJsonDocument(QJsonObject::fromVariantMap(event)).toJson(QJsonDocument::Compact);
        }
    });
    const QString to = parser.value(u"to"_s);
    if (parser.isSet(u"measure"_s)) {
        film->ask({{u"do"_s, u"measure"_s}, {u"seconds"_s, parser.value(u"measure"_s).toDouble()}, {u"to"_s, to}});
    }
    if (parser.isSet(u"capture"_s)) {
        // Of the frame with the colour just agreed on.
        auto timer = new QTimer(film);
        QObject::connect(timer, &QTimer::timeout, film, [=] {
            if (!film->value(u"output"_s).toMap().isEmpty()) {
                timer->stop();
                QTimer::singleShot(500, film, [=] {
                    film->ask({{u"do"_s, u"capture"_s}, {u"to"_s, to}});
                });
            }
        });
        timer->start(50);
    }
}
}

int main(int argc, char *argv[])
{
    // Configure glibc arenas and mmap threshold before Qt or drivers spawn threads.
    Memory::setUp();
    useOwnDrivers();
    KIconTheme::initTheme();
    QApplication application(argc, argv);
    // Qt sets the user's, and mpv does not read decimals with a comma.
    std::setlocale(LC_NUMERIC, "C");

    // When running from the build directory, translations are not installed yet.
    const QDir buildLocale(QCoreApplication::applicationDirPath() + "/../locale"_L1);
    if (buildLocale.exists()) {
        KLocalizedString::addDomainLocaleDir("mediaplayer", buildLocale.absolutePath());
    }
    KLocalizedString::setApplicationDomain("mediaplayer");
    KAboutData about(u"mediaplayer"_s, i18nc("@title application name", "Media Player"), QStringLiteral(VERSION));
    about.setOrganizationDomain("plasmacenter");
    about.setDesktopFileName(u"mediaplayer"_s);
    about.setLicense(KAboutLicense::GPL_V3, KAboutLicense::OrLaterVersions);
    KAboutData::setApplicationData(about);
    QApplication::setWindowIcon(QIcon::fromTheme(u"mediaplayer"_s, QIcon(u":/qt/qml/org/mediaplayer/ui/mediaplayer.svg"_s)));
    KCrash::initialize();
    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE")) {
        QQuickStyle::setStyle(u"org.kde.desktop"_s);
    }

    QCommandLineParser parser;
    about.setupCommandLine(&parser);
    parser.addPositionalArgument(u"films"_s, i18nc("@info:shell", "What to play: files, folders, lists or addresses"), u"[films…]"_s);
    const auto hidden = [](const QStringList &names, const QString &description, const QString &value) {
        QCommandLineOption option(names, description, value);
        option.setFlags(QCommandLineOption::HiddenFromHelp);
        return option;
    };
    parser.addOptions({
        {{u"o"_s, u"option"_s}, i18nc("@info:shell", "Option of mpv, over those of the settings"), u"name=value"_s},
        {u"fullscreen"_s, i18nc("@info:shell", "Start in full screen")},
        {u"new-window"_s, i18nc("@info:shell", "Do not use the window that is already open")},
        // For the tests.
        hidden({u"controls"_s}, u"auto, always or never."_s, u"when"_s),
        hidden({u"measure"_s}, u"Measure this many seconds and quit."_s, u"seconds"_s),
        hidden({u"to"_s}, u"File for --measure and --capture."_s, u"file"_s),
    });
    QCommandLineOption capture(u"capture"_s, u"Save the first frame and quit."_s);
    capture.setFlags(QCommandLineOption::HiddenFromHelp);
    parser.addOption(capture);
    parser.process(application);
    about.processCommandLine(&parser);

    const bool testing = parser.isSet(u"measure"_s) || parser.isSet(capture) || parser.isSet(u"controls"_s);
    KDBusService service(testing || parser.isSet(u"new-window"_s) ? KDBusService::Multiple : KDBusService::Unique);

    Window window;
    window.setTitle(about.displayName());
    window.restore();
    window.setBlack(!parser.positionalArguments().isEmpty());
    new Shadow(&window);
    if (parser.isSet(u"fullscreen"_s)) {
        window.showFullScreen();
    } else {
        window.show();
    }

    auto wayland = application.nativeInterface<QNativeInterface::QWaylandApplication>();
    auto native = window.nativeInterface<QNativeInterface::Private::QWaylandWindow>();
    if (!wayland || !native || !native->surface()) {
        qCritical("This needs a Wayland session.");
        return 1;
    }

    std::vector<std::pair<QString, QString>> options;
    for (const QString &option : parser.values(u"option"_s)) {
        const qsizetype eq = option.indexOf(u'=');
        if (eq >= 0) {
            options.emplace_back(option.left(eq), option.mid(eq + 1));
        } else {
            options.emplace_back(option, u"yes"_s);
        }
    }

    Film film;
    auto director = std::make_unique<Director>(
        wayland->display(),
        native->surface(),
        options,
        [&film](const QVariantMap &message) {
            film.tell(message);
        },
        [&film](const std::optional<std::filesystem::path> &file, const QImage &image) {
            takeThumbnail(&film, file, image);
        },
        [&window] {
            QMetaObject::invokeMethod(
                &window,
                [&window] {
                    window.requestUpdate();
                },
                Qt::QueuedConnection);
        });
    if (!director->valid()) {
        return 1;
    }
    film.setDirector(director.get());
    // Give mpv the window geometry before loadfile so Vulkan builds the swapchain once.
    {
        const QSize pixels = (QSizeF(window.size()) * window.devicePixelRatio()).toSize();
        director
            ->resize(window.width(), window.height(), pixels.width(), pixels.height(), window.visibility() == QWindow::FullScreen, window.isSquare() ? 0 : 8);
    }

    // Before the interface, which does not have to be there for the film to start.
    const auto open = [&](const QStringList &arguments, const QString &folder) {
        if (!arguments.isEmpty()) {
            film.insert(u"loaded"_s, true);
            film.ask({{u"do"_s, u"open"_s}, {u"paths"_s, paths(arguments, folder)}});
        }
    };
    open(parser.positionalArguments(), QDir::currentPath());
    // The interface takes a while, and the window does not have to wait for it to be seen.
    QElapsedTimer waited;
    waited.start();
    while (!window.isExposed() && !waited.hasExpired(60)) {
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents | QEventLoop::WaitForMoreEvents, 10);
    }

    qmlRegisterType<CaptionGlyph>("org.mediaplayer.core", 1, 0, "CaptionGlyph");
    QQuickView over;
    over.setParent(&window);
    // A click on it would take the keyboard away from the window.
    over.setFlag(Qt::WindowDoesNotAcceptFocus);
    over.setColor(Qt::transparent);
    over.setResizeMode(QQuickView::SizeRootObjectToView);
    KLocalization::setupLocalizedContext(over.engine());
    over.engine()->addImageProvider(u"thumbnail"_s, new Thumbnail(&film));
    over.engine()->addImageProvider(u"face"_s, new Face);
    over.rootContext()->setContextProperty(u"film"_s, &film);
    over.rootContext()->setContextProperty(u"host"_s, &window);
    over.rootContext()->setContextProperty(u"nightLight"_s, new NightLight(&film));

    listen(&film, parser);
    QObject::connect(&service, &KDBusService::activateRequested, &window, [&](const QStringList &arguments, const QString &folder) {
        open(arguments.mid(1), folder);
        window.raise();
        window.requestActivate();
    });

    over.loadFromModule("org.mediaplayer.ui", "Main");
    if (!over.rootObject()) {
        return 1;
    }
    if (parser.isSet(u"controls"_s) && parser.value(u"controls"_s) != "auto"_L1) {
        window.setAlways(parser.value(u"controls"_s) == "always"_L1);
    }
    window.setUp(director.get(), &over);
    new Mpris(&film, &window);
    QObject::connect(&window, &Window::closing, &film, [&] {
        film.setDirector(nullptr);
        director.reset();
    });
    QObject::connect(&film, &Film::told, &window, [&](const QVariantMap &changes) {
        if (changes.contains(u"videoParams"_s)) {
            const QVariantMap video = changes.value(u"videoParams"_s).toMap();
            window.setFilmSize({video.value(u"dw"_s).toInt(), video.value(u"dh"_s).toInt()});
        }
        if (changes.contains(u"loaded"_s)) {
            window.setBlack(film.value(u"loaded"_s).toBool());
        }
        if (changes.contains(u"title"_s) || changes.contains(u"loaded"_s)) {
            const QString title = film.value(u"title"_s).toString();
            const QString name = KAboutData::applicationData().displayName();
            window.setTitle(film.value(u"loaded"_s).toBool() && !title.isEmpty() ? u"%1 — %2"_s.arg(title, name) : name);
        }
    });
    film.start();
    const int result = application.exec();
    window.end();
    return result;
}

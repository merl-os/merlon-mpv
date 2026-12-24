// SPDX-License-Identifier: GPL-3.0-or-later
// The window of the proof of concept: black, with the film over it and the controls over the film.

#include "engine.h"

#include <QCommandLineParser>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QQmlContext>
#include <QQuickView>
#include <QRasterWindow>
#include <QTimer>
#include <qguiapplication_platform.h>
#include <qpa/qplatformwindow_p.h>

#include <clocale>

using namespace Qt::StringLiterals;

namespace
{
wl_surface *nativeSurface(QWindow *window)
{
    auto native = window->nativeInterface<QNativeInterface::Private::QWaylandWindow>();
    return native ? native->surface() : nullptr;
}

/** What QML knows of the film. */
class Film : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantMap state MEMBER state NOTIFY changed)

public:
    Q_INVOKABLE void command(const QStringList &arguments)
    {
        QList<QByteArray> texts;
        QList<const char *> pointers;
        for (const QString &argument : arguments) {
            texts.append(argument.toUtf8());
        }
        for (const QByteArray &text : std::as_const(texts)) {
            pointers.append(text.constData());
        }
        engine_command(engine, pointers.constData(), pointers.size());
    }

    void tell(const QByteArray &message)
    {
        const QVariantMap changes = QJsonDocument::fromJson(message).object().toVariantMap();
        for (auto it = changes.cbegin(); it != changes.cend(); ++it) {
            state.insert(it.key(), it.value());
        }
        Q_EMIT changed(changes);
    }

    Engine *engine = nullptr;
    QVariantMap state;

Q_SIGNALS:
    void changed(const QVariantMap &changes);
};

class Window : public QRasterWindow
{
    Q_OBJECT

public:
    Q_INVOKABLE void toggleFullScreen()
    {
        setVisibility(visibility() == FullScreen ? Windowed : FullScreen);
    }

Q_SIGNALS:
    void resized();
    void touched();
    void keyPressed(int key);

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter(this).fillRect(QRect(QPoint(), size()), Qt::black);
    }
    void resizeEvent(QResizeEvent *event) override
    {
        QRasterWindow::resizeEvent(event);
        Q_EMIT resized();
    }
    void mouseMoveEvent(QMouseEvent *) override
    {
        Q_EMIT touched();
    }
    void mouseDoubleClickEvent(QMouseEvent *) override
    {
        toggleFullScreen();
    }
    void keyPressEvent(QKeyEvent *event) override
    {
        Q_EMIT keyPressed(event->key());
    }
};
}

int main(int argc, char *argv[])
{
    QGuiApplication application(argc, argv);
    application.setApplicationName(u"mediaplayer"_s);
    // Qt sets the user's, and mpv does not read decimals with a comma.
    std::setlocale(LC_NUMERIC, "C");

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addPositionalArgument(u"film"_s, u"What to play."_s);
    parser.addOptions({
        {{u"o"_s, u"option"_s}, u"Option of mpv, as name=value."_s, u"option"_s},
        {u"fullscreen"_s, u"Start in full screen."_s},
        {u"size"_s, u"Of the window, in pixels."_s, u"WxH"_s},
        {u"controls"_s, u"auto, always or never."_s, u"when"_s, u"auto"_s},
        {u"measure"_s, u"Measure this many seconds and quit."_s, u"seconds"_s},
        {u"capture"_s, u"Save the frame in which it is paused and quit."_s},
        {u"to"_s, u"File for --measure and --capture."_s, u"file"_s, u"out"_s},
    });
    parser.process(application);

    Window window;
    window.setTitle(u"Reproductor multimedia"_s);
    window.resize(1280, 720);
    if (const QStringList size = parser.value(u"size"_s).split(u'x'); size.size() == 2) {
        window.resize((QSizeF(size[0].toInt(), size[1].toInt()) / window.devicePixelRatio()).toSize());
    }
    parser.isSet(u"fullscreen"_s) ? window.showFullScreen() : window.show();

    auto wayland = application.nativeInterface<QNativeInterface::QWaylandApplication>();
    wl_surface *parent = nativeSurface(&window);
    if (!wayland || !parent) {
        qCritical("This needs a Wayland session.");
        return 1;
    }
    QList<QByteArray> options;
    QList<const char *> pointers;
    for (const QString &option : parser.values(u"option"_s)) {
        options.append(option.toUtf8());
    }
    for (const QByteArray &option : std::as_const(options)) {
        pointers.append(option.constData());
    }
    Film film;
    const auto tell = [](void *data, const char *message) {
        auto film = static_cast<Film *>(data);
        QMetaObject::invokeMethod(
            film,
            [film, message = QByteArray(message)] {
                film->tell(message);
            },
            Qt::QueuedConnection);
    };
    film.engine = engine_create(wayland->display(), parent, pointers.constData(), pointers.size(), tell, &film);
    if (!film.engine) {
        return 1;
    }

    const auto resize = [&] {
        const QSize pixels = (QSizeF(window.size()) * window.devicePixelRatio()).toSize();
        engine_resize(film.engine, window.width(), window.height(), pixels.width(), pixels.height(), window.visibility() == QWindow::FullScreen);
    };
    QObject::connect(&window, &Window::resized, &film, resize);
    QObject::connect(&window, &QWindow::visibilityChanged, &film, resize);
    resize();

    // A window of its own, and not part of the film's: hidden, there is nothing to blend.
    QQuickView controls;
    controls.setParent(&window);
    controls.setColor(Qt::transparent);
    controls.setResizeMode(QQuickView::SizeRootObjectToView);
    controls.setInitialProperties({{u"film"_s, QVariant::fromValue(&film)}, {u"window"_s, QVariant::fromValue(&window)}});
    controls.loadFromModule("org.mediaplayer.ui", "Controls");
    const auto place = [&] {
        constexpr int height = 96;
        controls.setGeometry(0, window.height() - height, window.width(), height);
    };
    QObject::connect(&window, &Window::resized, &controls, place);
    place();
    const QString when = parser.value(u"controls"_s);
    QTimer idle;
    idle.setSingleShot(true);
    idle.setInterval(2500);
    QObject::connect(&idle, &QTimer::timeout, &controls, &QWindow::hide);
    const auto show = [&] {
        if (when == "never"_L1) {
            return;
        }
        if (!controls.isVisible()) {
            controls.show();
            engine_place_below(film.engine, nativeSurface(&controls));
            window.update();
        }
        if (when == "auto"_L1) {
            idle.start();
        }
    };
    QObject::connect(&window, &Window::touched, &controls, show);
    QObject::connect(&window, &Window::keyPressed, &film, [&](int key) {
        switch (key) {
        case Qt::Key_Space:
            film.command({u"cycle"_s, u"pause"_s});
            break;
        case Qt::Key_Left:
            film.command({u"seek"_s, u"-5"_s});
            break;
        case Qt::Key_Right:
            film.command({u"seek"_s, u"5"_s});
            break;
        case Qt::Key_F:
        case Qt::Key_F11:
            window.toggleFullScreen();
            break;
        case Qt::Key_Escape:
            window.showNormal();
            break;
        default:
            break;
        }
        show();
    });
    show();

    QObject::connect(&film, &Film::changed, &application, [&](const QVariantMap &changes) {
        for (const auto &name : {u"display"_s, u"output"_s, u"refreshRate"_s, u"hwdec-current"_s, u"colorRefused"_s, u"error"_s}) {
            if (changes.value(name).isValid() && !changes.value(name).isNull()) {
                qInfo().noquote() << name << QJsonDocument(QJsonObject::fromVariantMap({{name, changes.value(name)}})).toJson(QJsonDocument::Compact);
            }
        }
        if (changes.contains(u"measured"_s) || changes.contains(u"captured"_s)) {
            application.quit();
        } else if (changes.contains(u"output"_s) && parser.isSet(u"capture"_s)) {
            // The frame with the colour just agreed on.
            QTimer::singleShot(500, &film, [&] {
                engine_capture(film.engine, parser.value(u"to"_s).toUtf8().constData());
            });
        }
    });
    if (const QStringList films = parser.positionalArguments(); !films.isEmpty()) {
        engine_load(film.engine, films.first().toUtf8().constData());
        if (parser.isSet(u"measure"_s)) {
            engine_measure(film.engine, parser.value(u"measure"_s).toDouble(), parser.value(u"to"_s).toUtf8().constData());
        }
    }

    const int status = application.exec();
    engine_destroy(film.engine);
    return status;
}

#include "main.moc"

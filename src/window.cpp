// SPDX-License-Identifier: GPL-3.0-or-later
#include "window.h"

#include "engine/director.h"
#include "film.h"

#include <KUrlMimeData>

#include <QClipboard>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLocale>
#include <QMimeData>
#include <QPainter>
#include <QQuickItem>
#include <QScreen>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <qpa/qplatformwindow_p.h>

using namespace Qt::StringLiterals;

namespace
{
constexpr qreal s_radius = 8;
constexpr QSize s_usual(1200, 720);

/** Next to the history of the engine. */
QSettings state()
{
    return QSettings(QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + "/mediaplayer/window.ini"_L1, QSettings::IniFormat);
}

wl_surface *nativeSurface(QWindow *window)
{
    auto native = window->nativeInterface<QNativeInterface::Private::QWaylandWindow>();
    return native ? native->surface() : nullptr;
}
}

Window::Window()
{
    // For the round corners.
    QSurfaceFormat format = requestedFormat();
    format.setAlphaBufferSize(8);
    setFormat(format);
    // Its title bar goes over the film, and no decoration can do that.
    setFlags(Qt::Window | Qt::FramelessWindowHint);
    setMinimumSize({420, 260});
    connect(this, &QWindow::visibilityChanged, this, [this] {
        tellSize();
        update();
        Q_EMIT squareChanged();
    });
}

void Window::restore()
{
    const QSettings last = state();
    // Between a hint of a window and the whole screen, in case there was another one.
    const QSize available = screen()->availableSize();
    resize(last.value("size"_L1, s_usual).toSize().expandedTo(minimumSize()).boundedTo(available));
    if (last.value("maximized"_L1).toBool()) {
        setWindowStates(Qt::WindowMaximized);
    }
}

void Window::save() const
{
    QSettings last = state();
    last.setValue("maximized"_L1, visibility() == Maximized);
    if (visibility() == Windowed) {
        last.setValue("size"_L1, size());
    }
}

void Window::setUp(Director *director, QQuickView *over)
{
    m_director = director;
    m_over = over;
    over->installEventFilter(this);
    over->setGeometry(QRect(QPoint(), size()));
    connect(over->rootObject(), SIGNAL(neededChanged()), this, SLOT(showOrHide()));
    connect(over->rootObject(), SIGNAL(pointerHiddenChanged()), this, SLOT(showOrHide()));
    connect(over, &QWindow::focusObjectChanged, this, &QWindow::focusObjectChanged);
    // The keyboard is always of this window, and it passes on what it gets. The other one is not told when it goes:
    // Qt Quick would take the focus from its item, and only gives it back to the window that has the keyboard.
    QFocusEvent focus(QEvent::FocusIn);
    QCoreApplication::sendEvent(over, &focus);
    tellSize();
    showOrHide();
}

void Window::end()
{
    if (m_director) {
        save();
        m_over->hide();
        m_director->placeBelow(nullptr);
        m_director = nullptr;
        Q_EMIT closing();
    }
}

void Window::setAlways(bool shown)
{
    m_always = shown;
    m_never = !shown;
}

void Window::showOrHide()
{
    const bool needed = !m_never && (m_always || m_over->rootObject()->property("needed").toBool());
    setCursor(m_over->rootObject()->property("pointerHidden").toBool() ? Qt::BlankCursor : Qt::ArrowCursor);
    if (needed == m_over->isVisible()) {
        return;
    }
    m_over->setVisible(needed);
    if (m_director) {
        m_director->placeBelow(needed ? nativeSurface(m_over) : nullptr);
    }
    // The order of the ones inside changes when this one is painted.
    update();
}

bool Window::isSquare() const
{
    return visibility() == FullScreen || visibility() == Maximized;
}

/** So that what is written gets to the text fields, accents included. */
QObject *Window::focusObject() const
{
    return m_over && m_over->isVisible() ? m_over->focusObject() : QRasterWindow::focusObject();
}

void Window::toggleFullScreen()
{
    static bool wasMaximized = false;
    if (visibility() == FullScreen) {
        wasMaximized ? showMaximized() : showNormal();
    } else {
        wasMaximized = visibility() == Maximized;
        showFullScreen();
    }
}

void Window::toggleMaximized()
{
    visibility() == Maximized ? showNormal() : showMaximized();
}

void Window::setFilmSize(const QSize &pixels)
{
    const bool first = m_filmSize.isEmpty();
    m_filmSize = pixels;
    if (first && visibility() == Windowed && !pixels.isEmpty()) {
        // As wide as it is, without black bars.
        const QSize available = screen()->availableSize();
        m_wanted = QSizeF(pixels).scaled(width(), available.height() * 0.9, Qt::KeepAspectRatio).toSize();
        resize(m_wanted);
    }
}

void Window::fit(double scale)
{
    if (m_filmSize.isEmpty()) {
        return;
    }
    showNormal();
    const QSizeF wanted = QSizeF(m_filmSize) * scale / devicePixelRatio();
    const QSizeF available = screen()->availableSize();
    const bool fits = wanted.width() <= available.width() && wanted.height() <= available.height();
    resize((fits ? wanted : wanted.scaled(available, Qt::KeepAspectRatio)).toSize());
}

QString Window::keyOf(int key, int modifiers)
{
    switch (key) {
    case Qt::Key_Control:
    case Qt::Key_Shift:
    case Qt::Key_Alt:
    case Qt::Key_AltGr:
    case Qt::Key_Meta:
    case Qt::Key_unknown:
    case 0:
        return {};
    case Qt::Key_Enter:
        key = Qt::Key_Return;
        break;
    }
    // Of the numeric pad only those that are not anywhere else in the same way.
    const bool pad = key == Qt::Key_Plus || key == Qt::Key_Minus;
    const auto counted = Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier | (pad ? Qt::KeypadModifier : Qt::NoModifier);
    const auto held = Qt::KeyboardModifiers::fromInt(modifiers) & counted;
    return QKeySequence(QKeyCombination(held, Qt::Key(key))).toString(QKeySequence::PortableText);
}

QString Window::keyName(const QString &key)
{
    return QKeySequence(key, QKeySequence::PortableText).toString(QKeySequence::NativeText);
}

QString Window::languageName(const QString &code)
{
    // "es-419" is that of Latin America, and that has to be seen.
    const QString territory = code.contains(u'-') ? QLocale(QString(code).replace(u'-', u'_')).nativeTerritoryName() : QString();
    const QLocale::Language language = QLocale::codeToLanguage(code.section(u'-', 0, 0));
    if (language == QLocale::AnyLanguage || language == QLocale::C) {
        return {};
    }
    // Qt says of which country it is even if nobody has asked: "American English", "español de España".
    const QString name = language == QLocale::English ? u"English"_s : QLocale(language).nativeLanguageName().section(u' ', 0, 0);
    return territory.isEmpty() ? name : u"%1 (%2)"_s.arg(name, territory);
}

QString Window::path(const QUrl &url)
{
    return url.isLocalFile() ? url.toLocalFile() : url.toString(QUrl::FullyEncoded);
}

QUrl Window::url(const QString &path)
{
    return QUrl::fromLocalFile(path);
}

QUrl Window::folder(const QString &path)
{
    return path.startsWith(u'/') ? QUrl::fromLocalFile(path.section(u'/', 0, -2)) : QUrl();
}

void Window::copy(const QString &text)
{
    QGuiApplication::clipboard()->setText(text);
}

void Window::tellSize()
{
    if (!m_director) {
        return;
    }
    const QSize pixels = (QSizeF(size()) * devicePixelRatio()).toSize();
    m_director->resize(width(), height(), pixels.width(), pixels.height(), visibility() == FullScreen, isSquare() ? 0 : int(s_radius));
}

void Window::moved(const QPointF &position)
{
    // When something appears or goes from under it, the mouse comes in again without having moved.
    if ((position - m_pointer).manhattanLength() >= 1) {
        m_pointer = position;
        Q_EMIT touched();
    }
}

bool Window::dragged(QEvent *event)
{
    // The three are of the same family.
    auto drop = static_cast<QDropEvent *>(event);
    // What they are is only asked when they are dropped: it may take a question to another program.
    if (!drop->mimeData()->hasFormat("text/uri-list"_L1)) {
        return false;
    }
    drop->setDropAction(Qt::CopyAction);
    drop->accept();
    if (event->type() == QEvent::Drop) {
        QStringList paths;
        // Qt gives none if there is a file portal and it does not answer.
        const QList<QUrl> urls = KUrlMimeData::urlsFromMimeData(drop->mimeData(), KUrlMimeData::PreferLocalUrls);
        for (const QUrl &url : urls) {
            paths.append(path(url));
        }
        if (!paths.isEmpty()) {
            Q_EMIT dropped(paths);
        }
    }
    return true;
}

bool Window::event(QEvent *event)
{
    switch (event->type()) {
    case QEvent::MouseMove:
        moved(static_cast<QMouseEvent *>(event)->position());
        break;
    case QEvent::DragEnter:
    case QEvent::DragMove:
    case QEvent::Drop:
        return dragged(event) || QRasterWindow::event(event);
    case QEvent::Close:
        end();
        break;
    case QEvent::DevicePixelRatioChange:
        tellSize();
        break;
    default:
        break;
    }
    return QRasterWindow::event(event);
}

bool Window::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_over) {
        switch (event->type()) {
        case QEvent::MouseMove:
        case QEvent::MouseButtonPress:
            moved(static_cast<QMouseEvent *>(event)->position());
            break;
        case QEvent::DragEnter:
        case QEvent::DragMove:
        case QEvent::Drop:
            return dragged(event);
        default:
            break;
        }
    }
    return QRasterWindow::eventFilter(watched, event);
}

void Window::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    painter.fillRect(QRect(QPoint(), size()), isSquare() ? Qt::black : Qt::transparent);
    if (!isSquare()) {
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::black);
        painter.drawRoundedRect(QRectF(QPointF(), size()), s_radius, s_radius);
    }
}

void Window::resizeEvent(QResizeEvent *event)
{
    QRasterWindow::resizeEvent(event);
    // While it opens, the compositor may still be answering with the size that it had before.
    if (m_wanted.isValid() && size() != m_wanted && visibility() == Windowed) {
        QTimer::singleShot(0, this, [this, wanted = std::exchange(m_wanted, QSize())] {
            resize(wanted);
        });
    }
    if (m_over) {
        m_over->setGeometry(QRect(QPoint(), size()));
    }
    tellSize();
}

void Window::keyPressEvent(QKeyEvent *event)
{
    // Without anybody to give it to, it would come back as if it had been used.
    if (m_over && m_over->isVisible() && m_over->activeFocusItem()) {
        QCoreApplication::sendEvent(m_over, event);
        if (event->isAccepted()) {
            return;
        }
    }
    const QString name = keyOf(event->key(), event->modifiers().toInt());
    if (!m_director || name.isEmpty()) {
        return;
    }
    m_director->ask({{u"do"_s, u"key"_s}, {u"key"_s, name}, {u"again"_s, event->isAutoRepeat()}});
    event->accept();
}

void Window::keyReleaseEvent(QKeyEvent *event)
{
    if (m_over && m_over->isVisible()) {
        QCoreApplication::sendEvent(m_over, event);
    }
}

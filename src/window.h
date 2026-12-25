// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QPointer>
#include <QQuickView>
#include <QUrl>
#include <QWindow>

#include <memory>

class PlainPixel;
class Director;
class QBackingStore;

/**
 * The window of the program. It is black, and there are two more inside: that of the film, which is
 * mpv's Vulkan Wayland subsurface, and over it that of everything else, which is only there when needed.
 */
class Window : public QWindow
{
    Q_OBJECT
    /** It fills the screen, so its corners are not round. */
    Q_PROPERTY(bool square READ isSquare NOTIFY squareChanged)

public:
    Window();
    ~Window() override;

    /** @param over what goes over the film; its root says with `needed` when it has to be there */
    void setUp(Director *director, QQuickView *over);
    /** That it is not hidden, or that it is not shown. For the tests. */
    void setAlways(bool shown);

    bool isSquare() const;
    QObject *focusObject() const override;

    Q_INVOKABLE void toggleFullScreen();
    Q_INVOKABLE void toggleMaximized();
    /** The window as big as the film by `scale`, or what fits in the screen. */
    Q_INVOKABLE void fit(double scale);
    /** As the settings call it, or nothing if it is only a Ctrl. */
    Q_INVOKABLE static QString keyOf(int key, int modifiers);
    /** As people do. */
    Q_INVOKABLE static QString keyName(const QString &key);
    Q_INVOKABLE static QString languageName(const QString &code);
    Q_INVOKABLE static QString path(const QUrl &url);
    Q_INVOKABLE static QUrl url(const QString &path);
    /** Of a file. */
    Q_INVOKABLE static QUrl folder(const QString &path);
    Q_INVOKABLE static void copy(const QString &text);

    void setFilmSize(const QSize &pixels);
    /** Black under a film, and otherwise as the page that goes over it, for it not to be seen before that. */
    void setBlack(bool black);
    /** It lets go of the engine. By itself when it is closed, but the program may end without that. */
    void end();
    /** As it was the last time. */
    void restore();

Q_SIGNALS:
    void squareChanged();
    /** The mouse has moved. */
    void touched();
    /** Before its surface goes, and with it that of the film. */
    void closing();
    void dropped(const QStringList &paths);

protected:
    bool event(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;

private Q_SLOTS:
    void showOrHide();

private:
    void tellSize();
    void paint();
    void save() const;
    void moved(const QPointF &position);
    bool dragged(QEvent *event);

    Director *m_director = nullptr;
    QPointer<QQuickView> m_over;
    QPointF m_pointer;
    QSize m_filmSize;
    /** What has been asked for the film to fit, until it is so. */
    QSize m_wanted;
    bool m_always = false;
    bool m_never = false;
    QColor m_colour = Qt::black;
    std::unique_ptr<QBackingStore> m_store;
    std::unique_ptr<PlainPixel> m_pixel;
    /** What is painted in the store, in pixels. */
    QSize m_painted;
};

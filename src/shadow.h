// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>
#include <QWindow>

#include <memory>

class KWindowShadow;

/** That of a window without decoration, the same as that of PlasmaCenter's. There is none when it fills the screen. */
class Shadow : public QObject
{
    Q_OBJECT

public:
    explicit Shadow(QWindow *window);
    ~Shadow() override;

    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void update();

    QWindow *m_window;
    std::unique_ptr<KWindowShadow> m_current;
};

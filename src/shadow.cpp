// SPDX-License-Identifier: GPL-3.0-or-later
#include "shadow.h"

#include <KWindowShadow>
#include <QEvent>
#include <QImage>
#include <QMargins>
#include <QPainter>

#include <array>
#include <cmath>

namespace
{
constexpr qreal s_radius = 8;

struct Tiles {
    // Clockwise, from the top left corner.
    std::array<KWindowShadowTile::Ptr, 8> tiles;
    QMargins padding;
};

/** Soft shadow, a bit lower than the window: the figures are those of the decoration. */
Tiles makeTiles(bool active)
{
    const int reach = active ? 40 : 24;
    const int drop = active ? 10 : 5;
    const double strength = active ? 0.34 : 0.20;
    const int half = reach + int(s_radius) + drop;
    const int size = 2 * half + 1;
    const double inner = half - reach; // half of the side of the window that the picture stands for

    // Distance from a point to the window's outline: negative inside.
    const auto distance = [inner](double x, double y) {
        const double dx = std::abs(x) - inner + s_radius;
        const double dy = std::abs(y) - inner + s_radius;
        return std::hypot(std::max(dx, 0.0), std::max(dy, 0.0)) + std::min(std::max(dx, dy), 0.0) - s_radius;
    };
    QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < size; ++y) {
        const auto line = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < size; ++x) {
            const double away = std::clamp(distance(x - half, y - half) / reach, 0.0, 1.0);
            line[x] = qRgba(0, 0, 0, int(255 * strength * std::pow(1 - away, 2.6)));
        }
    }
    // Nothing under the window itself, whose corners are see-through. It is higher than its shadow.
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setCompositionMode(QPainter::CompositionMode_DestinationOut);
    painter.setBrush(Qt::black);
    painter.setPen(Qt::NoPen);
    painter.drawRoundedRect(QRectF(reach, reach - drop, 2 * inner + 1, 2 * inner + 1), s_radius, s_radius);
    painter.end();

    // The middle row and column are the ones that are stretched along the sides.
    const int top = half - drop;
    const int bottom = size - top - 1;
    const auto tile = [&image](int x, int y, int width, int height) {
        auto result = KWindowShadowTile::Ptr::create();
        result->setImage(image.copy(x, y, width, height));
        return result;
    };
    Tiles result;
    result.padding = QMargins(reach, reach - drop, reach, reach + drop);
    result.tiles = {
        tile(0, 0, half, top),
        tile(half, 0, 1, top),
        tile(half + 1, 0, half, top),
        tile(half + 1, top, half, 1),
        tile(half + 1, top + 1, half, bottom),
        tile(half, top + 1, 1, bottom),
        tile(0, top + 1, half, bottom),
        tile(0, top, half, 1),
    };
    return result;
}
}

Shadow::Shadow(QWindow *window)
    : QObject(window)
    , m_window(window)
{
    window->installEventFilter(this);
    connect(window, &QWindow::activeChanged, this, &Shadow::update);
    connect(window, &QWindow::visibilityChanged, this, &Shadow::update);
}

Shadow::~Shadow() = default;

void Shadow::update()
{
    if (m_window->visibility() != QWindow::Windowed) {
        m_current.reset();
        return;
    }
    static const Tiles inactive = makeTiles(false);
    static const Tiles active = makeTiles(true);
    const Tiles &tiles = m_window->isActive() ? active : inactive;
    auto shadow = std::make_unique<KWindowShadow>();
    shadow->setPadding(tiles.padding);
    shadow->setTopLeftTile(tiles.tiles[0]);
    shadow->setTopTile(tiles.tiles[1]);
    shadow->setTopRightTile(tiles.tiles[2]);
    shadow->setRightTile(tiles.tiles[3]);
    shadow->setBottomRightTile(tiles.tiles[4]);
    shadow->setBottomTile(tiles.tiles[5]);
    shadow->setBottomLeftTile(tiles.tiles[6]);
    shadow->setLeftTile(tiles.tiles[7]);
    shadow->setWindow(m_window);
    // The old one goes first: when it is destroyed it takes the window's shadow with it.
    m_current.reset();
    if (shadow->create()) {
        m_current = std::move(shadow);
        m_window->requestUpdate();
    }
}

bool Shadow::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::Expose && !m_current) {
        update();
    }
    return QObject::eventFilter(watched, event);
}

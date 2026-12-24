#include "captionglyph.h"

#include <QPainter>
#include <QPainterPath>
#include <QQuickWindow>

namespace
{
constexpr qreal s_size = 10;
}

CaptionGlyph::CaptionGlyph(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
    // With room for the lines that go along the edge.
    setImplicitSize(s_size + 4, s_size + 4);
}

void CaptionGlyph::setShape(Shape shape)
{
    m_shape = shape;
    update();
    Q_EMIT changed();
}

void CaptionGlyph::setColor(const QColor &color)
{
    m_color = color;
    update();
    Q_EMIT changed();
}

void CaptionGlyph::paint(QPainter *painter)
{
    const qreal scale = window() ? window()->effectiveDevicePixelRatio() : 1;
    const qreal pixel = std::max(1.0, std::round(scale)) / scale;
    const auto snap = [scale](qreal value) {
        return std::round(value * scale) / scale;
    };
    const qreal size = snap(s_size);
    const QRectF box = QRectF(snap((width() - size) / 2), snap((height() - size) / 2), size, size).adjusted(pixel / 2, pixel / 2, -pixel / 2, -pixel / 2);

    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(QPen(m_color, pixel, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
    switch (m_shape) {
    case Minimize: {
        const qreal y = std::floor(box.center().y() / pixel) * pixel + pixel / 2;
        painter->drawLine(QPointF(box.left() - pixel / 2, y), QPointF(box.right() + pixel / 2, y));
        break;
    }
    case Maximize:
        painter->drawRoundedRect(box, 1.2, 1.2);
        break;
    case Restore: {
        // Two sheets: the one behind only shows its top right corner.
        const qreal gap = 2 * pixel;
        painter->drawRoundedRect(box.adjusted(0, gap, -gap, 0), 1.2, 1.2);
        QPainterPath behind;
        behind.moveTo(box.left() + gap, box.top());
        behind.lineTo(box.right() - 2, box.top());
        behind.arcTo(QRectF(box.right() - 4, box.top(), 4, 4), 90, -90);
        behind.lineTo(box.right(), box.bottom() - gap);
        painter->drawPath(behind);
        break;
    }
    case Close:
        painter->setPen(QPen(m_color, pixel * 1.1, Qt::SolidLine, Qt::SquareCap));
        painter->drawLine(box.topLeft(), box.bottomRight());
        painter->drawLine(box.topRight(), box.bottomLeft());
        break;
    }
}

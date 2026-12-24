#pragma once

#include <QColor>
#include <QQuickPaintedItem>

/** The drawings of the window's buttons, line by line like those of PlasmaCenter's decoration. */
class CaptionGlyph : public QQuickPaintedItem
{
    Q_OBJECT
    Q_PROPERTY(Shape shape MEMBER m_shape WRITE setShape NOTIFY changed)
    Q_PROPERTY(QColor color MEMBER m_color WRITE setColor NOTIFY changed)
public:
    enum Shape {
        Minimize,
        Maximize,
        Restore,
        Close,
    };
    Q_ENUM(Shape)

    explicit CaptionGlyph(QQuickItem *parent = nullptr);
    void setShape(Shape shape);
    void setColor(const QColor &color);
    void paint(QPainter *painter) override;

Q_SIGNALS:
    void changed();

private:
    Shape m_shape = Close;
    QColor m_color;
};

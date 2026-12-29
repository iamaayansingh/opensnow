#include "windcompass.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <cmath>

namespace
{
constexpr double kPi = 3.14159265358979323846;
}

WindCompass::WindCompass(QWidget *parent)
    : QWidget(parent)
{
    setFixedSize(94, 94);
    setCursor(Qt::PointingHandCursor);
    setToolTip(QStringLiteral("Drag to set wind direction"));
}

void WindCompass::setAngleDegrees(double deg)
{
    double norm = std::fmod(deg, 360.0);
    if (norm < 0.0) {
        norm += 360.0;
    }
    if (std::abs(norm - m_angleDeg) > 0.1) {
        m_angleDeg = norm;
        update();
    }
}

void WindCompass::updateAngleFromPos(const QPointF &pos)
{
    QPointF c(width() * 0.5, height() * 0.5);
    double dx = pos.x() - c.x();
    double dy = pos.y() - c.y();
    if (dx * dx + dy * dy < 9.0) {
        return;
    }
    double deg = std::atan2(dy, dx) * (180.0 / kPi);
    if (deg < 0.0) {
        deg += 360.0;
    }
    m_angleDeg = deg;
    update();
    Q_EMIT angleChanged(m_angleDeg);
}

void WindCompass::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        updateAngleFromPos(event->position());
    }
}

void WindCompass::mouseMoveEvent(QMouseEvent *event)
{
    if (event->buttons() & Qt::LeftButton) {
        updateAngleFromPos(event->position());
    }
}

void WindCompass::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QPointF c(width() * 0.5, height() * 0.5);
    const double r = std::min(width(), height()) * 0.5 - 6.0;

    // Outer dial
    p.setPen(QPen(QColor(115, 185, 255, 130), 2.0));
    p.setBrush(QColor(16, 30, 48, 220));
    p.drawEllipse(c, r, r);

    // Crosshairs
    p.setPen(QPen(QColor(140, 190, 235, 45), 1.0));
    p.drawLine(QPointF(c.x() - r + 6, c.y()), QPointF(c.x() + r - 6, c.y()));
    p.drawLine(QPointF(c.x(), c.y() - r + 6), QPointF(c.x(), c.y() + r - 6));

    // Cardinal labels (W / E / N / S)
    p.setPen(QColor(170, 210, 245, 160));
    QFont f = font();
    f.setPointSize(7);
    f.setBold(true);
    p.setFont(f);
    p.drawText(QRectF(c.x() - 10, c.y() - r + 2, 20, 12), Qt::AlignCenter, QStringLiteral("N"));
    p.drawText(QRectF(c.x() - 10, c.y() + r - 14, 20, 12), Qt::AlignCenter, QStringLiteral("S"));
    p.drawText(QRectF(c.x() - r + 2, c.y() - 6, 12, 12), Qt::AlignCenter, QStringLiteral("W"));
    p.drawText(QRectF(c.x() + r - 14, c.y() - 6, 12, 12), Qt::AlignCenter, QStringLiteral("E"));

    // Direction arrow
    double rad = m_angleDeg * (kPi / 180.0);
    QPointF tip(c.x() + std::cos(rad) * (r - 12.0), c.y() + std::sin(rad) * (r - 12.0));
    QPointF tail(c.x() - std::cos(rad) * 10.0, c.y() - std::sin(rad) * 10.0);

    p.setPen(QPen(QColor(110, 210, 255), 3.0, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(tail, tip);

    // Arrowhead
    double headLen = 9.0;
    QPointF leftWing(tip.x() - headLen * std::cos(rad - 0.5),
                     tip.y() - headLen * std::sin(rad - 0.5));
    QPointF rightWing(tip.x() - headLen * std::cos(rad + 0.5),
                      tip.y() - headLen * std::sin(rad + 0.5));
    QPainterPath head;
    head.moveTo(tip);
    head.lineTo(leftWing);
    head.lineTo(rightWing);
    head.closeSubpath();
    p.fillPath(head, QColor(215, 244, 255));

    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255, 255, 255));
    p.drawEllipse(c, 3.5, 3.5);
}

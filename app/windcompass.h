#pragma once

#include <QWidget>

class WindCompass : public QWidget
{
    Q_OBJECT

public:
    explicit WindCompass(QWidget *parent = nullptr);

    double angleDegrees() const { return m_angleDeg; }
    void setAngleDegrees(double deg);

Q_SIGNALS:
    void angleChanged(double degrees);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;

private:
    void updateAngleFromPos(const QPointF &pos);
    double m_angleDeg = 15.0; // 0 = Right, 90 = Down, 180 = Left, 270 = Up
};

#pragma once

#include "snowphysics.h"
#include "snowrenderer.h"

#include <effect/effect.h>
#include <effect/effecthandler.h>

#include <QElapsedTimer>
#include <QSet>
#include <QVariantMap>
#include <memory>

namespace KWin
{

class SnowInputFilter;

class OpenSnowEffect : public Effect
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.opensnow.Effect")

public:
    OpenSnowEffect();
    ~OpenSnowEffect() override;

    void reconfigure(ReconfigureFlags flags) override;
    void prePaintScreen(ScreenPrePaintData &data) override;
    void paintScreen(const RenderTarget &renderTarget, const RenderViewport &viewport, int mask, const Region &deviceRegion, LogicalOutput *screen) override;
    void paintWindow(const RenderTarget &renderTarget, const RenderViewport &viewport, EffectWindow *w, int mask, const Region &deviceRegion, WindowPaintData &data) override;
    void postPaintScreen() override;

    bool isActive() const override;
    int requestedEffectChainPosition() const override { return 85; }
    bool blocksDirectScanout() const override { return false; }

    void pointerMotion(PointerMotionEvent *event) override;
    void pointerButton(PointerButtonEvent *event) override;
    void grabbedKeyboardEvent(QKeyEvent *e) override;

public Q_SLOTS:
    int apiVersion() const { return 5; }
    void setEnabled(bool enabled);
    bool isEnabled() const;

    void setFlowDirection(int dir); // +1 = Top->Bottom, -1 = Bottom->Top
    void setFallSpeed(double speed);

    void setWindSpeed(double speed);
    void setWindDirection(double degrees);
    void setDensity(double density);
    void setFlakeSize(double size);
    void setMeltRate(double rate);
    void setCursorWake(double wake);
    void setDepth3D(bool enabled);
    void setCollectDockSides(bool collect);
    void setSculptMode(bool sculpt);
    void setReduceWindowSnow(bool reduce);
    void setIgnoreFocusedWindow(bool ignore);
    void setCancelBottomSnow(bool cancel);

    void spawnBulldozer();
    void setBulldozerEnabled(bool enabled);
    bool isBulldozerActive() const;
    void steerBulldozer(double dir);
    void clearSnow();
    void clearSnowmen();
    void spawnChristmasTree();
    void spawnSanta();
    QVariantMap getSettings() const;

private Q_SLOTS:
    void slotWindowDeleted(KWin::EffectWindow *w);
    void slotMouseChanged(const QPointF &pos, const QPointF &oldpos,
                          Qt::MouseButtons buttons, Qt::MouseButtons oldbuttons,
                          Qt::KeyboardModifiers modifiers, Qt::KeyboardModifiers oldmodifiers);
    void slotToggleSculptShortcut();

private:
    void updateInputInterception();
    void emitRepaintIfActive();

    OpenSnow::SnowPhysics m_physics;
    OpenSnow::SnowRenderer m_renderer;

    QElapsedTimer m_frameTimer;
    bool m_timerStarted = false;
    bool m_interceptionActive = false;
    bool m_keyboardGrabbed = false;
    bool m_rightAltHeld = false;

    // Per-frame paint tracking for 3D depth interleaving
    bool m_paintedBackSnow = false;
    bool m_paintedMidSnow = false;
    int m_midSplitStackIdx = 0;
    std::vector<OpenSnow::WindowCollider> m_frameColliders;
    std::unique_ptr<SnowInputFilter> m_inputFilter;
};

} // namespace KWin

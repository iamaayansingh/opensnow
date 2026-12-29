#pragma once

#include "snowtypes.h"
#include <QPointF>
#include <QRectF>
#include <vector>

namespace OpenSnow
{

class SnowPhysics
{
public:
    SnowPhysics();

    void setSettings(const SnowSettings &s);
    const SnowSettings &settings() const { return m_settings; }
    SnowSettings &settingsMut() { return m_settings; }

    void step(float dt,
              const QRectF &virtualBounds,
              const std::vector<QRectF> &screens,
              const std::vector<WindowCollider> &colliders,
              bool fullscreenActive = false);

    void removeWindow(KWin::EffectWindow *w);

    // Cursor & sculpting interactions
    void updateCursor(const QPointF &pos, float dt);
    bool tryGrabInteractiveItem(const QPointF &pos);
    void moveInteractiveGrab(const QPointF &pos);
    void releaseInteractiveGrab(const QPointF &pos);
    bool hasInteractiveGrab() const;
    void setTempSculpt(bool active) { m_tempSculpt = active; }
    bool onPointerDown(const QPointF &pos, Qt::MouseButton button);
    void onPointerMove(const QPointF &pos);
    void onPointerUp(const QPointF &pos, Qt::MouseButton button);

    // Actions
    void spawnBulldozer();
    void setBulldozerEnabled(bool enabled);
    bool isBulldozerActive() const { return m_bulldozer.active; }
    void steerBulldozer(float dir); // -1 left, +1 right, 0 auto
    void clearSnow();
    void clearSnowmen();

    // Read-only access for renderer
    const std::vector<Snowflake> &flakes() const { return m_flakes; }
    const std::vector<SurfaceSnow> &surfaces() const { return m_surfaces; }
    const std::vector<Snowball> &snowballs() const { return m_snowballs; }
    const std::vector<Snowman> &snowmen() const { return m_snowmen; }
    const Bulldozer &bulldozer() const { return m_bulldozer; }

    const SurfaceSnow *surfaceForWindow(KWin::EffectWindow *w) const;

private:
    void syncSurfaces(const std::vector<QRectF> &screens,
                      const std::vector<WindowCollider> &colliders,
                      float dt);
    void spawnCascadeFromBins(const QRectF &geom, const std::vector<float> &bins, float initVy = 20.0f);
    void spawnFlake(const QRectF &virtualBounds, bool initialFill = false);
    void spawnBurst(float x, float y, int count, float speedScale = 1.0f, DepthBand band = DepthBand::Foreground);
    void updateFlakes(float dt, const QRectF &virtualBounds, const std::vector<WindowCollider> &colliders, bool fullscreenActive);
    void updateSurfaceRelaxation(float dt, const std::vector<WindowCollider> &colliders, bool fullscreenActive);
    void updateDockMagnificationBounce(float dt);
    void updateSnowballs(float dt, const QRectF &virtualBounds, const std::vector<WindowCollider> &colliders);
    void updateSnowmen(float dt, const QRectF &virtualBounds);
    void updateBulldozer(float dt, const QRectF &virtualBounds, const std::vector<QRectF> &screens, bool fullscreenActive);
    void tryMergeSnowballsIntoSnowman();

    bool isPointOccludedByHigherWindow(float x, float y, int myStackingOrder,
                                       const std::vector<WindowCollider> &colliders) const;
    SurfaceSnow *findFloorForX(float x, float y);
    float sampleSnowHeightAt(const SurfaceSnow &s, float x) const;
    float sampleSurfaceTopYAt(const SurfaceSnow &s, float x) const;
    float scoopSnowAt(float x, float y, float radius, float amount);
    float rand01();
    float randRange(float a, float b);

    SnowSettings m_settings;
    float m_time = 0.0f;
    float m_spawnAccum = 0.0f;
    uint32_t m_rngState = 0x12345678u;

    QPointF m_cursorPos{0.0, 0.0};
    QPointF m_prevCursorPos{0.0, 0.0};
    QPointF m_cursorVel{0.0, 0.0};
    bool m_hasCursor = false;

    int m_grabbedBallIdx = -1;
    QPointF m_grabLastPos{0.0, 0.0};
    float m_cursorRollAccum = 0.0f;
    KWin::EffectWindow *m_cursorRollWindow = nullptr;
    bool m_cursorRollIsFloor = false;
    float m_cursorRollCooldown = 0.0f;
    bool m_tempSculpt = false;

    std::vector<Snowflake> m_flakes;
    std::vector<SurfaceSnow> m_surfaces;
    std::vector<Snowball> m_snowballs;
    std::vector<Snowman> m_snowmen;
    Bulldozer m_bulldozer;
};

} // namespace OpenSnow

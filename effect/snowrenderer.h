#pragma once

#include "snowphysics.h"
#include <QRectF>
#include <QVector4D>
#include <array>
#include <memory>

namespace KWin
{
class GLTexture;
class RenderViewport;
} // namespace KWin

namespace OpenSnow
{

class SnowRenderer
{
public:
    SnowRenderer();
    ~SnowRenderer();

    void ensureInitialized();
    void cleanup();

    void renderFlakesBand(const KWin::RenderViewport &viewport,
                          const std::vector<Snowflake> &flakes,
                          DepthBand band,
                          const SnowSettings &settings = SnowSettings{},
                          const std::vector<WindowCollider> &colliders = {});

    void renderSurfaceSnow(const KWin::RenderViewport &viewport,
                           const SurfaceSnow &surface,
                           const QPointF &offset = QPointF());

    void renderSnowballs(const KWin::RenderViewport &viewport,
                         const std::vector<Snowball> &balls,
                         KWin::EffectWindow *attachedFilter,
                         bool floorOnly,
                         const QPointF &offset = QPointF());

    void renderSnowmen(const KWin::RenderViewport &viewport,
                       const std::vector<Snowman> &men,
                       KWin::EffectWindow *attachedFilter,
                       bool floorOnly,
                       const QPointF &offset = QPointF());

    void renderDroppedCaps(const KWin::RenderViewport &viewport,
                           const std::vector<DroppedCap> &caps,
                           KWin::EffectWindow *attachedFilter,
                           bool floorOnly,
                           const QPointF &offset = QPointF());

    void renderDeepSnow(const KWin::RenderViewport &viewport,
                        const DeepSnowGrid &deepSnow,
                        float time);

    void renderChristmasTrees(const KWin::RenderViewport &viewport,
                              const std::vector<ChristmasTree> &trees,
                              float time);

    void renderSanta(const KWin::RenderViewport &viewport,
                     const SantaFlyover &santa);

    void renderBulldozer(const KWin::RenderViewport &viewport,
                         const Bulldozer &dozer);

private:
    void drawColoredTriangles(const KWin::RenderViewport &viewport,
                              const std::vector<QPointF> &logicalVerts,
                              const QVector4D &premultColor);
    void drawDisc(const KWin::RenderViewport &viewport,
                  float cx, float cy, float r,
                  const QVector4D &premultColor,
                  bool shadedSphere = false);
    void drawRect(const KWin::RenderViewport &viewport,
                  float x, float y, float w, float h,
                  const QVector4D &premultColor);
    void drawRotatedQuad(std::vector<QPointF> &outTris,
                         float cx, float cy, float w, float h,
                         float angleRad, float dirSign = 1.0f);
    void drawTexturedSprite(const KWin::RenderViewport &viewport,
                            KWin::GLTexture *tex,
                            float anchorX, float anchorY,
                            float w, float h,
                            float angleRad,
                            bool flipX,
                            bool anchorBottom,
                            const QVector4D &premultTint = QVector4D(1.0f, 1.0f, 1.0f, 1.0f));

    bool m_initialized = false;
    std::unique_ptr<KWin::GLTexture> m_flakeTex;
    std::unique_ptr<KWin::GLTexture> m_sphereTex;
    std::unique_ptr<KWin::GLTexture> m_treeTex;
    std::array<std::unique_ptr<KWin::GLTexture>, 8> m_santaFrames;
    float m_treeAspect = 0.667f;
    float m_santaAspect = 3.37f;
};

} // namespace OpenSnow

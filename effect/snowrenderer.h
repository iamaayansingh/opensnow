#pragma once

#include "snowphysics.h"
#include <QRectF>
#include <QVector4D>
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
                          DepthBand band);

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


    bool m_initialized = false;
    std::unique_ptr<KWin::GLTexture> m_flakeTex;
    std::unique_ptr<KWin::GLTexture> m_sphereTex;
};

} // namespace OpenSnow

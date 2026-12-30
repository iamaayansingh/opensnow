#include "snowrenderer.h"

#include <core/renderviewport.h>
#include <opengl/glutils.h>

#include <QImage>
#include <QPainter>
#include <QRadialGradient>
#include <cmath>
#include <epoxy/gl.h>

namespace OpenSnow
{

namespace
{
QImage makeFlakeImage()
{
    constexpr int S = 64;
    QImage img(S, S, QImage::Format_RGBA8888_Premultiplied);
    img.fill(Qt::transparent);

    QRadialGradient grad(S * 0.5, S * 0.5, S * 0.48);
    grad.setColorAt(0.0, QColor(255, 255, 255, 255));
    grad.setColorAt(0.42, QColor(245, 251, 255, 230));
    grad.setColorAt(0.75, QColor(220, 240, 255, 95));
    grad.setColorAt(1.0, QColor(210, 235, 255, 0));

    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(grad);
    p.drawEllipse(QRectF(0, 0, S, S));
    return img;
}

QImage makeShadedSphereImage()
{
    constexpr int S = 96;
    QImage img(S, S, QImage::Format_RGBA8888_Premultiplied);
    img.fill(Qt::transparent);

    // Light from top-left for nice 3D snowball shading
    QRadialGradient grad(S * 0.38, S * 0.34, S * 0.58, S * 0.36, S * 0.32);
    grad.setColorAt(0.0, QColor(255, 255, 255, 255));
    grad.setColorAt(0.55, QColor(240, 247, 255, 255));
    grad.setColorAt(0.84, QColor(200, 218, 238, 255));
    grad.setColorAt(0.95, QColor(175, 198, 224, 210));
    grad.setColorAt(1.0, QColor(175, 198, 224, 0));

    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(grad);
    p.drawEllipse(QRectF(2, 2, S - 4, S - 4));
    return img;
}

// projectionMatrix() expects global logical coordinates multiplied by the
// output scale, with Y growing downwards. No offset and no flip.
inline QVector2D toDevice(const KWin::RenderViewport &vp, const QPointF &p)
{
    const double scale = vp.scale();
    return QVector2D(static_cast<float>(p.x() * scale), static_cast<float>(p.y() * scale));
}

inline void appendQuad(std::vector<KWin::GLVertex2D> &verts,
                       const KWin::RenderViewport &vp,
                       float x0, float y0, float x1, float y1)
{
    const QVector2D tl = toDevice(vp, QPointF(x0, y0));
    const QVector2D tr = toDevice(vp, QPointF(x1, y0));
    const QVector2D br = toDevice(vp, QPointF(x1, y1));
    const QVector2D bl = toDevice(vp, QPointF(x0, y1));

    verts.push_back({tl, QVector2D(0.0f, 0.0f)});
    verts.push_back({tr, QVector2D(1.0f, 0.0f)});
    verts.push_back({br, QVector2D(1.0f, 1.0f)});

    verts.push_back({tl, QVector2D(0.0f, 0.0f)});
    verts.push_back({br, QVector2D(1.0f, 1.0f)});
    verts.push_back({bl, QVector2D(0.0f, 1.0f)});
}
} // namespace

SnowRenderer::SnowRenderer() = default;
SnowRenderer::~SnowRenderer() = default;

void SnowRenderer::ensureInitialized()
{
    if (m_initialized) {
        return;
    }
    m_flakeTex = KWin::GLTexture::upload(makeFlakeImage());
    if (m_flakeTex) {
        m_flakeTex->setFilter(GL_LINEAR);
        m_flakeTex->setWrapMode(GL_CLAMP_TO_EDGE);
    }
    m_sphereTex = KWin::GLTexture::upload(makeShadedSphereImage());
    if (m_sphereTex) {
        m_sphereTex->setFilter(GL_LINEAR);
        m_sphereTex->setWrapMode(GL_CLAMP_TO_EDGE);
    }

    QImage treeImg(QStringLiteral(":/sprites/christmas-tree.png"));
    if (!treeImg.isNull()) {
        treeImg = treeImg.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
        m_treeAspect = static_cast<float>(treeImg.width()) / static_cast<float>(std::max(1, treeImg.height()));
        m_treeTex = KWin::GLTexture::upload(treeImg);
        if (m_treeTex) {
            m_treeTex->setFilter(GL_LINEAR);
            m_treeTex->setWrapMode(GL_CLAMP_TO_EDGE);
        }
    }

    QImage santaSheet(QStringLiteral(":/sprites/santa-sleigh.png"));
    if (!santaSheet.isNull() && santaSheet.width() >= 8) {
        const int frameW = santaSheet.width() / 8;
        const int frameH = santaSheet.height();
        m_santaAspect = static_cast<float>(frameW) / static_cast<float>(std::max(1, frameH));
        for (int i = 0; i < 8; ++i) {
            QImage frame = santaSheet.copy(i * frameW, 0, frameW, frameH)
                                     .convertToFormat(QImage::Format_RGBA8888_Premultiplied);
            m_santaFrames[i] = KWin::GLTexture::upload(frame);
            if (m_santaFrames[i]) {
                m_santaFrames[i]->setFilter(GL_LINEAR);
                m_santaFrames[i]->setWrapMode(GL_CLAMP_TO_EDGE);
            }
        }
    }

    m_initialized = true;
}

void SnowRenderer::cleanup()
{
    m_flakeTex.reset();
    m_sphereTex.reset();
    m_treeTex.reset();
    for (auto &f : m_santaFrames) {
        f.reset();
    }
    m_initialized = false;
}

void SnowRenderer::drawColoredTriangles(const KWin::RenderViewport &viewport,
                                        const std::vector<QPointF> &logicalVerts,
                                        const QVector4D &premultColor)
{
    if (logicalVerts.size() < 3) {
        return;
    }
    std::vector<KWin::GLVertex2D> vtx;
    vtx.reserve(logicalVerts.size());
    for (const QPointF &lp : logicalVerts) {
        vtx.push_back({toDevice(viewport, lp), QVector2D(0.0f, 0.0f)});
    }

    KWin::ShaderBinder binder(KWin::ShaderTrait::UniformColor);
    KWin::GLShader *shader = binder.shader();
    shader->setUniform(KWin::GLShader::Mat4Uniform::ModelViewProjectionMatrix, viewport.projectionMatrix());
    shader->setUniform(KWin::GLShader::ColorUniform::Color, premultColor);

    KWin::GLVertexBuffer *vbo = KWin::GLVertexBuffer::streamingBuffer();
    vbo->reset();
    vbo->setVertices(vtx);
    vbo->render(GL_TRIANGLES);
}

void SnowRenderer::drawRect(const KWin::RenderViewport &viewport,
                            float x, float y, float w, float h,
                            const QVector4D &premultColor)
{
    std::vector<QPointF> pts = {
        {x, y}, {x + w, y}, {x + w, y + h},
        {x, y}, {x + w, y + h}, {x, y + h},
    };
    drawColoredTriangles(viewport, pts, premultColor);
}

void SnowRenderer::drawDisc(const KWin::RenderViewport &viewport,
                            float cx, float cy, float r,
                            const QVector4D &premultColor,
                            bool shadedSphere)
{
    if (r <= 0.2f) {
        return;
    }
    if (shadedSphere && m_sphereTex) {
        std::vector<KWin::GLVertex2D> verts;
        verts.reserve(6);
        appendQuad(verts, viewport, cx - r, cy - r, cx + r, cy + r);

        KWin::ShaderBinder binder(KWin::ShaderTrait::MapTexture | KWin::ShaderTrait::Modulate);
        KWin::GLShader *shader = binder.shader();
        shader->setUniform(KWin::GLShader::Mat4Uniform::ModelViewProjectionMatrix, viewport.projectionMatrix());
        shader->setUniform(KWin::GLShader::Mat4Uniform::TextureMatrix, m_sphereTex->matrix(KWin::NormalizedCoordinates));
        shader->setUniform(KWin::GLShader::Vec4Uniform::ModulationConstant, premultColor);

        m_sphereTex->bind();
        KWin::GLVertexBuffer *vbo = KWin::GLVertexBuffer::streamingBuffer();
        vbo->reset();
        vbo->setVertices(verts);
        vbo->render(GL_TRIANGLES);
        m_sphereTex->unbind();
        return;
    }

    constexpr int kSegs = 16;
    std::vector<QPointF> pts;
    pts.reserve(kSegs * 3);
    for (int i = 0; i < kSegs; ++i) {
        float a0 = (2.0f * 3.14159265f * i) / kSegs;
        float a1 = (2.0f * 3.14159265f * (i + 1)) / kSegs;
        pts.emplace_back(cx, cy);
        pts.emplace_back(cx + std::cos(a0) * r, cy + std::sin(a0) * r);
        pts.emplace_back(cx + std::cos(a1) * r, cy + std::sin(a1) * r);
    }
    drawColoredTriangles(viewport, pts, premultColor);
}

void SnowRenderer::drawRotatedQuad(std::vector<QPointF> &outTris,
                                   float cx, float cy, float w, float h,
                                   float angleRad, float dirSign)
{
    const float hw = w * 0.5f;
    const float hh = h * 0.5f;
    const float c = std::cos(angleRad);
    const float s = std::sin(angleRad);

    auto xf = [&](float lx, float ly) -> QPointF {
        float sx = lx * dirSign;
        return QPointF(cx + sx * c - ly * s, cy + sx * s + ly * c);
    };

    QPointF p0 = xf(-hw, -hh);
    QPointF p1 = xf(hw, -hh);
    QPointF p2 = xf(hw, hh);
    QPointF p3 = xf(-hw, hh);

    outTris.push_back(p0);
    outTris.push_back(p1);
    outTris.push_back(p2);
    outTris.push_back(p0);
    outTris.push_back(p2);
    outTris.push_back(p3);
}

void SnowRenderer::drawTexturedSprite(const KWin::RenderViewport &viewport,
                                      KWin::GLTexture *tex,
                                      float anchorX, float anchorY,
                                      float w, float h,
                                      float angleRad,
                                      bool flipX,
                                      bool anchorBottom,
                                      const QVector4D &premultTint)
{
    if (!tex || w <= 0.5f || h <= 0.5f) {
        return;
    }

    const float hw = w * 0.5f;
    const float topY = anchorBottom ? -h : -h * 0.5f;
    const float botY = anchorBottom ? 0.0f : h * 0.5f;
    const float c = std::cos(angleRad);
    const float s = std::sin(angleRad);

    auto xf = [&](float lx, float ly) -> QVector2D {
        return toDevice(viewport, QPointF(anchorX + lx * c - ly * s, anchorY + lx * s + ly * c));
    };

    const QVector2D tl = xf(-hw, topY);
    const QVector2D tr = xf(hw, topY);
    const QVector2D br = xf(hw, botY);
    const QVector2D bl = xf(-hw, botY);

    const float u0 = flipX ? 1.0f : 0.0f;
    const float u1 = flipX ? 0.0f : 1.0f;

    std::vector<KWin::GLVertex2D> verts = {
        {tl, QVector2D(u0, 0.0f)}, {tr, QVector2D(u1, 0.0f)}, {br, QVector2D(u1, 1.0f)},
        {tl, QVector2D(u0, 0.0f)}, {br, QVector2D(u1, 1.0f)}, {bl, QVector2D(u0, 1.0f)},
    };

    KWin::ShaderBinder binder(KWin::ShaderTrait::MapTexture | KWin::ShaderTrait::Modulate);
    KWin::GLShader *shader = binder.shader();
    shader->setUniform(KWin::GLShader::Mat4Uniform::ModelViewProjectionMatrix, viewport.projectionMatrix());
    shader->setUniform(KWin::GLShader::Mat4Uniform::TextureMatrix, tex->matrix(KWin::NormalizedCoordinates));
    shader->setUniform(KWin::GLShader::Vec4Uniform::ModulationConstant, premultTint);

    tex->bind();
    KWin::GLVertexBuffer *vbo = KWin::GLVertexBuffer::streamingBuffer();
    vbo->reset();
    vbo->setVertices(verts);
    vbo->render(GL_TRIANGLES);
    tex->unbind();
}

void SnowRenderer::renderFlakesBand(const KWin::RenderViewport &viewport,
                                    const std::vector<Snowflake> &flakes,
                                    DepthBand band,
                                    const SnowSettings &settings,
                                    const std::vector<WindowCollider> &colliders)
{
    ensureInitialized();
    if (!m_flakeTex || flakes.empty()) {
        return;
    }

    const QRectF clip = viewport.renderRect().adjusted(-32.0, -32.0, 32.0, 32.0);
    const bool checkFocusFilter = (band != DepthBand::Background)
                               && (settings.ignoreFocusedWindow || settings.reduceWindowSnow)
                               && !colliders.empty();

    // 4 alpha buckets for crisp depth variation with minimal GL draw calls
    std::vector<KWin::GLVertex2D> buckets[4];
    for (int b = 0; b < 4; ++b) {
        buckets[b].reserve(flakes.size() * 2);
    }

    for (const auto &f : flakes) {
        if (!f.active || f.band != band) {
            continue;
        }
        const QPointF fp(f.x, f.y);
        if (!clip.contains(fp)) {
            continue;
        }
        if (checkFocusFilter) {
            bool inActiveWin = false;
            bool inAnyWin = false;
            bool inBottomDock = false;
            for (const auto &c : colliders) {
                if (c.isDock) {
                    if (c.geom.adjusted(-4.0, -18.0, 4.0, 18.0).contains(fp)) {
                        inBottomDock = true;
                    }
                    continue;
                }
                if (c.geom.adjusted(0.0, -6.0, 0.0, 0.0).contains(fp)) {
                    inAnyWin = true;
                    if (c.isActive) {
                        inActiveWin = true;
                    }
                }
            }
            if (settings.ignoreFocusedWindow && inActiveWin && !inBottomDock) {
                continue;
            }
            if (settings.reduceWindowSnow && inAnyWin && !inBottomDock) {
                const uint32_t h = static_cast<uint32_t>(std::abs(f.phase * 997.0f + f.z * 313.0f)) % 100u;
                if (h < (inActiveWin ? 20u : 12u)) {
                    continue;
                }
            }
        }
        int bucket = std::clamp(static_cast<int>(f.alpha * 3.99f), 0, 3);
        appendQuad(buckets[bucket], viewport,
                   f.x - f.radius, f.y - f.radius,
                   f.x + f.radius, f.y + f.radius);
    }

    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    KWin::ShaderBinder binder(KWin::ShaderTrait::MapTexture | KWin::ShaderTrait::Modulate);
    KWin::GLShader *shader = binder.shader();
    shader->setUniform(KWin::GLShader::Mat4Uniform::ModelViewProjectionMatrix, viewport.projectionMatrix());
    shader->setUniform(KWin::GLShader::Mat4Uniform::TextureMatrix, m_flakeTex->matrix(KWin::NormalizedCoordinates));

    m_flakeTex->bind();
    KWin::GLVertexBuffer *vbo = KWin::GLVertexBuffer::streamingBuffer();

    static constexpr float kBucketAlpha[4] = {0.42f, 0.62f, 0.80f, 0.96f};
    for (int b = 0; b < 4; ++b) {
        if (buckets[b].empty()) {
            continue;
        }
        float a = kBucketAlpha[b];
        if (band == DepthBand::Background) {
            a *= 0.72f;
        }
        shader->setUniform(KWin::GLShader::Vec4Uniform::ModulationConstant, QVector4D(a, a, a, a));
        vbo->reset();
        vbo->setVertices(buckets[b]);
        vbo->render(GL_TRIANGLES);
    }

    m_flakeTex->unbind();
}

void SnowRenderer::renderSurfaceSnow(const KWin::RenderViewport &viewport,
                                     const SurfaceSnow &surface,
                                     const QPointF &offset)
{
    if (surface.bins.empty()) {
        return;
    }

    const QRectF vr = viewport.renderRect();
    const QRectF shiftedGeom = surface.geom.translated(offset);
    if (!shiftedGeom.intersects(vr.adjusted(-10.0, -60.0, 10.0, 60.0))) {
        return;
    }

    const int n = surface.binCount();
    const float left = static_cast<float>(shiftedGeom.left());
    const float right = static_cast<float>(shiftedGeom.right());
    const float top = static_cast<float>(shiftedGeom.top()) + 1.0f;

    std::vector<QPointF> bodyTris;
    std::vector<QPointF> crestTris;
    bodyTris.reserve(static_cast<size_t>(n) * 6);
    crestTris.reserve(static_cast<size_t>(n) * 6);

    auto smoothH = [&](int idx) -> float {
        int i0 = std::max(0, idx - 1);
        int i1 = std::min(n - 1, idx + 1);
        return (surface.bins[i0] + 2.0f * surface.bins[idx] + surface.bins[i1]) * 0.25f;
    };
    auto getDrop = [&](int idx) -> float {
        if (idx >= 0 && idx < static_cast<int>(surface.baseDrop.size())) {
            return surface.baseDrop[idx];
        }
        return 0.0f;
    };
    auto getBounce = [&](int idx) -> float {
        if (idx >= 0 && idx < static_cast<int>(surface.bounceY.size())) {
            return surface.bounceY[idx];
        }
        return 0.0f;
    };

    for (int i = 0; i < n; ++i) {
        float h0 = smoothH(i);
        float h1 = (i + 1 < n) ? smoothH(i + 1) : h0 * 0.6f;
        if (h0 < 0.30f && h1 < 0.30f) {
            continue;
        }
        // Keep thin edges smoothly visible instead of breaking into sub-pixel dashes
        if (h0 >= 0.30f) {
            h0 = std::max(h0, 0.85f);
        }
        if (h1 >= 0.30f) {
            h1 = std::max(h1, 0.85f);
        }

        float x0 = left + i * SurfaceSnow::kBinWidth;
        float x1 = std::min(right, x0 + SurfaceSnow::kBinWidth);

        float base0 = top + getDrop(i) - getBounce(i);
        float base1 = top + ((i + 1 < n) ? getDrop(i + 1) : getDrop(i))
                          - ((i + 1 < n) ? getBounce(i + 1) : getBounce(i));

        float yTop0 = base0 - h0;
        float yTop1 = base1 - h1;

        // Main snow body
        bodyTris.emplace_back(x0, base0);
        bodyTris.emplace_back(x0, yTop0);
        bodyTris.emplace_back(x1, yTop1);

        bodyTris.emplace_back(x0, base0);
        bodyTris.emplace_back(x1, yTop1);
        bodyTris.emplace_back(x1, base1);

        // Bright highlighted upper rim (~2.8px)
        float c0 = std::min(h0, 2.8f);
        float c1 = std::min(h1, 2.8f);
        crestTris.emplace_back(x0, yTop0 + c0);
        crestTris.emplace_back(x0, yTop0);
        crestTris.emplace_back(x1, yTop1);

        crestTris.emplace_back(x0, yTop0 + c0);
        crestTris.emplace_back(x1, yTop1);
        crestTris.emplace_back(x1, yTop1 + c1);
    }

    if (bodyTris.empty()) {
        return;
    }

    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    // Subtle cool sky-tinted snow body + pure white crest
    drawColoredTriangles(viewport, bodyTris, QVector4D(0.84f, 0.90f, 0.97f, 0.94f));
    drawColoredTriangles(viewport, crestTris, QVector4D(0.98f, 0.99f, 1.0f, 0.98f));
}

void SnowRenderer::renderSnowballs(const KWin::RenderViewport &viewport,
                                   const std::vector<Snowball> &balls,
                                   KWin::EffectWindow *attachedFilter,
                                   bool floorOnly,
                                   const QPointF &offset)
{
    ensureInitialized();
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    const float ox = static_cast<float>(offset.x());
    const float oy = static_cast<float>(offset.y());

    for (const auto &b : balls) {
        if (floorOnly) {
            if (b.attachedWindow != nullptr) {
                continue;
            }
        } else if (b.attachedWindow != attachedFilter) {
            continue;
        }
        drawDisc(viewport, b.x + ox, b.y + oy, b.radius, QVector4D(1.0f, 1.0f, 1.0f, 1.0f), true);
    }
}

void SnowRenderer::renderSnowmen(const KWin::RenderViewport &viewport,
                                 const std::vector<Snowman> &men,
                                 KWin::EffectWindow *attachedFilter,
                                 bool floorOnly,
                                 const QPointF &offset)
{
    ensureInitialized();
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    const float ox = static_cast<float>(offset.x());
    const float oy = static_cast<float>(offset.y());

    for (const auto &sm : men) {
        if (floorOnly) {
            if (sm.attachedWindow != nullptr) {
                continue;
            }
        } else if (sm.attachedWindow != attachedFilter) {
            continue;
        }

        const float ang = sm.wobbleAngle;
        const float sinkY = sm.sinking ? sm.sinkDepth : 0.0f;
        const float floorLine = sm.y + oy;
        auto bodyPos = [&](float heightAboveBase) -> QPointF {
            return QPointF(sm.x + ox + std::sin(ang) * heightAboveBase,
                           sm.y + sinkY + oy - std::cos(ang) * heightAboveBase);
        };
        auto visiblePart = [&](const QPointF &center, float r) -> bool {
            return !sm.sinking || (center.y() - r < floorLine + 4.0f);
        };

        const QPointF baseC = bodyPos(sm.baseR * 0.92f);
        const QPointF midC = bodyPos(sm.baseR * 1.72f + sm.midR * 0.72f);
        const QPointF headC = bodyPos(sm.baseR * 1.72f + sm.midR * 1.48f + sm.headR * 0.78f);

        // 3 snow spheres
        if (visiblePart(baseC, sm.baseR)) {
            drawDisc(viewport, static_cast<float>(baseC.x()), static_cast<float>(baseC.y()), sm.baseR,
                     QVector4D(1.0f, 1.0f, 1.0f, 1.0f), true);
        }
        if (visiblePart(midC, sm.midR)) {
            drawDisc(viewport, static_cast<float>(midC.x()), static_cast<float>(midC.y()), sm.midR,
                     QVector4D(1.0f, 1.0f, 1.0f, 1.0f), true);

            // Stick twig arms extending from middle sphere
            const QVector4D wood(0.42f, 0.25f, 0.14f, 0.98f);
            std::vector<QPointF> arms;
            for (float side : {-1.0f, 1.0f}) {
                const float armCx = static_cast<float>(midC.x()) + side * (sm.midR * 1.28f);
                const float armCy = static_cast<float>(midC.y()) - sm.midR * 0.22f;
                drawRotatedQuad(arms, armCx, armCy, sm.midR * 1.05f, 2.0f, ang - side * 0.42f);
                drawRotatedQuad(arms, armCx + side * sm.midR * 0.42f, armCy - sm.midR * 0.34f,
                                sm.midR * 0.38f, 1.5f, ang - side * 0.95f);
            }
            drawColoredTriangles(viewport, arms, wood);

            // Cozy teal/mint striped winter scarf around neck
            const float neckY = static_cast<float>(midC.y() - sm.midR * 0.78f);
            const float neckX = static_cast<float>(midC.x());
            std::vector<QPointF> scarf;
            drawRotatedQuad(scarf, neckX, neckY, sm.headR * 1.78f, sm.headR * 0.46f, ang);
            drawRotatedQuad(scarf, neckX - sm.facing * sm.headR * 0.48f, neckY + sm.headR * 0.62f,
                            sm.headR * 0.46f, sm.headR * 1.12f, ang + 0.22f * sm.facing);
            drawColoredTriangles(viewport, scarf, QVector4D(0.14f, 0.62f, 0.65f, 0.98f));

            std::vector<QPointF> scarfStripe;
            drawRotatedQuad(scarfStripe, neckX, neckY, sm.headR * 1.78f, sm.headR * 0.16f, ang);
            drawRotatedQuad(scarfStripe, neckX - sm.facing * sm.headR * 0.48f, neckY + sm.headR * 0.75f,
                            sm.headR * 0.48f, sm.headR * 0.16f, ang + 0.22f * sm.facing);
            drawColoredTriangles(viewport, scarfStripe, QVector4D(0.95f, 0.98f, 1.0f, 0.98f));

            // Coal buttons on torso
            const QVector4D coal(0.10f, 0.12f, 0.15f, 0.98f);
            drawDisc(viewport, static_cast<float>(midC.x() + sm.facing * sm.midR * 0.18f),
                     static_cast<float>(midC.y() - sm.midR * 0.16f), 1.8f, coal);
            drawDisc(viewport, static_cast<float>(midC.x() + sm.facing * sm.midR * 0.20f),
                     static_cast<float>(midC.y() + sm.midR * 0.26f), 1.8f, coal);
        }

        // Head & cap
        if (visiblePart(headC, sm.headR * 1.6f)) {
            const QVector4D coal(0.10f, 0.12f, 0.15f, 0.98f);
            drawDisc(viewport, static_cast<float>(headC.x()), static_cast<float>(headC.y()), sm.headR,
                     QVector4D(1.0f, 1.0f, 1.0f, 1.0f), true);

            // Eyes
            const float eyeY = static_cast<float>(headC.y() - sm.headR * 0.20f);
            drawDisc(viewport, static_cast<float>(headC.x() + sm.facing * sm.headR * 0.10f), eyeY, 1.5f, coal);
            drawDisc(viewport, static_cast<float>(headC.x() + sm.facing * sm.headR * 0.46f), eyeY, 1.5f, coal);

            // Carrot nose
            const float noseX = static_cast<float>(headC.x() + sm.facing * sm.headR * 0.30f);
            const float noseY = static_cast<float>(headC.y() + sm.headR * 0.04f);
            std::vector<QPointF> carrot = {
                {noseX, noseY - 2.0f},
                {noseX, noseY + 2.0f},
                {noseX + sm.facing * (sm.headR * 0.88f), noseY + 0.6f},
            };
            drawColoredTriangles(viewport, carrot, QVector4D(0.96f, 0.44f, 0.08f, 0.98f));

            // Coal smile dots
            const float mouthY = static_cast<float>(headC.y() + sm.headR * 0.42f);
            drawDisc(viewport, static_cast<float>(headC.x() + sm.facing * sm.headR * 0.04f), mouthY - 0.6f, 1.0f, coal);
            drawDisc(viewport, static_cast<float>(headC.x() + sm.facing * sm.headR * 0.25f), mouthY, 1.0f, coal);
            drawDisc(viewport, static_cast<float>(headC.x() + sm.facing * sm.headR * 0.46f), mouthY - 0.7f, 1.0f, coal);

            // Red Santa / Winter cap with white fluffy trim & pom-pom
            const float hatBaseY = static_cast<float>(headC.y() - sm.headR * 0.78f);
            const float hx = static_cast<float>(headC.x());
            const float sAng = std::sin(ang);
            const float cAng = std::cos(ang);
            auto hatPt = [&](float lx, float ly) -> QPointF {
                return QPointF(hx + lx * cAng - ly * sAng, hatBaseY + lx * sAng + ly * cAng);
            };
            const float tipX = -sm.facing * sm.headR * 0.65f;
            const float tipY = -sm.headR * 1.18f;
            std::vector<QPointF> capBody = {
                hatPt(-sm.headR * 0.92f, 0.0f),
                hatPt(sm.headR * 0.92f, 0.0f),
                hatPt(tipX, tipY),
            };
            drawColoredTriangles(viewport, capBody, QVector4D(0.84f, 0.14f, 0.18f, 0.99f));

            std::vector<QPointF> capTrim;
            drawRotatedQuad(capTrim, hx, hatBaseY, sm.headR * 1.92f, 3.8f, ang);
            drawColoredTriangles(viewport, capTrim, QVector4D(0.97f, 0.98f, 1.0f, 0.99f));

            const QPointF pom = hatPt(tipX, tipY);
            drawDisc(viewport, static_cast<float>(pom.x()), static_cast<float>(pom.y()),
                     std::max(2.6f, sm.headR * 0.28f), QVector4D(0.98f, 0.99f, 1.0f, 1.0f), true);
        }

        // Soft snow drift collar when sinking into bottom screen
        if (sm.sinking && sinkY > 2.0f) {
            drawDisc(viewport, sm.x + ox - sm.baseR * 0.45f, floorLine - 2.0f, sm.baseR * 0.58f,
                     QVector4D(0.93f, 0.96f, 1.0f, 0.96f), true);
            drawDisc(viewport, sm.x + ox + sm.baseR * 0.45f, floorLine - 2.0f, sm.baseR * 0.55f,
                     QVector4D(0.95f, 0.98f, 1.0f, 0.96f), true);
        }
    }
}

void SnowRenderer::renderDroppedCaps(const KWin::RenderViewport &viewport,
                                     const std::vector<DroppedCap> &caps,
                                     KWin::EffectWindow *attachedFilter,
                                     bool floorOnly,
                                     const QPointF &offset)
{
    if (caps.empty()) {
        return;
    }
    ensureInitialized();
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    const float ox = static_cast<float>(offset.x());
    const float oy = static_cast<float>(offset.y());

    for (const auto &cap : caps) {
        if (floorOnly) {
            if (cap.attachedWindow != nullptr) {
                continue;
            }
        } else if (cap.attachedWindow != attachedFilter) {
            continue;
        }

        const float alpha = std::clamp(cap.life * 0.25f, 0.0f, 1.0f);
        const float hx = cap.x + ox;
        const float hy = cap.y + oy;
        const float sAng = std::sin(cap.angle);
        const float cAng = std::cos(cap.angle);
        auto pt = [&](float lx, float ly) -> QPointF {
            return QPointF(hx + lx * cAng - ly * sAng, hy + lx * sAng + ly * cAng);
        };
        const float tipX = -cap.facing * cap.radius * 0.65f;
        const float tipY = -cap.radius * 1.18f;
        std::vector<QPointF> capBody = {
            pt(-cap.radius * 0.95f, 0.0f),
            pt(cap.radius * 0.95f, 0.0f),
            pt(tipX, tipY),
        };
        drawColoredTriangles(viewport, capBody, QVector4D(0.84f * alpha, 0.14f * alpha, 0.18f * alpha, alpha));

        std::vector<QPointF> trim;
        drawRotatedQuad(trim, hx, hy, cap.radius * 1.95f, 3.8f, cap.angle);
        drawColoredTriangles(viewport, trim, QVector4D(0.97f * alpha, 0.98f * alpha, 1.0f * alpha, alpha));

        const QPointF pom = pt(tipX, tipY);
        drawDisc(viewport, static_cast<float>(pom.x()), static_cast<float>(pom.y()),
                 std::max(2.6f, cap.radius * 0.28f),
                 QVector4D(0.98f * alpha, 0.99f * alpha, 1.0f * alpha, alpha), true);
    }
}

void SnowRenderer::renderDeepSnow(const KWin::RenderViewport &viewport,
                                  const DeepSnowGrid &deepSnow,
                                  float time)
{
    if (deepSnow.cols <= 0 || deepSnow.rows <= 0 || deepSnow.maxHeight <= 1.0f) {
        return;
    }

    const QRectF vr = viewport.renderRect();
    if (!deepSnow.bounds.intersects(vr)) {
        return;
    }

    const float cell = DeepSnowGrid::kCellSize;
    const float bLeft = static_cast<float>(deepSnow.bounds.left());
    const float bBottom = static_cast<float>(deepSnow.bounds.bottom());
    const float bRight = static_cast<float>(deepSnow.bounds.right());

    std::vector<QPointF> bodyTris;
    std::vector<QPointF> ridgeTris;
    bodyTris.reserve(static_cast<size_t>(deepSnow.cols) * 24);
    ridgeTris.reserve(static_cast<size_t>(deepSnow.cols) * 12);

    for (int c = 0; c < deepSnow.cols; ++c) {
        const float colH = deepSnow.colHeight[c];
        if (colH <= 1.0f) {
            continue;
        }
        const float x0 = bLeft + c * cell;
        const float x1 = std::min(bRight, x0 + cell);
        const int maxR = std::min(deepSnow.rows - 1, static_cast<int>(std::floor(colH / cell)));

        for (int r = 0; r <= maxR; ++r) {
            if (deepSnow.carved[r * deepSnow.cols + c] != 0) {
                continue;
            }
            const float yBot = bBottom - r * cell;
            const float yTop = std::max(bBottom - colH, bBottom - (r + 1) * cell);
            if (yBot - yTop < 0.5f) {
                continue;
            }

            bodyTris.emplace_back(x0, yTop);
            bodyTris.emplace_back(x1, yTop);
            bodyTris.emplace_back(x1, yBot);
            bodyTris.emplace_back(x0, yTop);
            bodyTris.emplace_back(x1, yBot);
            bodyTris.emplace_back(x0, yBot);

            // Topmost uncarved edge gets a soft highlighted ridge
            const bool topEmpty = (r == maxR) || (r + 1 < deepSnow.rows && deepSnow.carved[(r + 1) * deepSnow.cols + c] != 0);
            if (topEmpty) {
                ridgeTris.emplace_back(x0, yTop);
                ridgeTris.emplace_back(x1, yTop);
                ridgeTris.emplace_back(x1, yTop + 3.0f);
                ridgeTris.emplace_back(x0, yTop);
                ridgeTris.emplace_back(x1, yTop + 3.0f);
                ridgeTris.emplace_back(x0, yTop + 3.0f);
            }
        }
    }

    if (bodyTris.empty()) {
        return;
    }

    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    drawColoredTriangles(viewport, bodyTris, QVector4D(0.90f, 0.92f, 0.95f, 0.96f));

    // Soft wavy drift strata lines across uncarved snow
    std::vector<QPointF> strataTris;
    strataTris.reserve(static_cast<size_t>(deepSnow.cols) * 18);
    const float maxScreenH = static_cast<float>(deepSnow.bounds.height());
    for (int layer = 1; layer <= 3; ++layer) {
        const float frac = layer * 0.25f;
        for (int c = 0; c + 1 < deepSnow.cols; ++c) {
            const float wave0 = std::sin(c * 0.14f + layer * 1.9f + time * 0.05f) * 11.0f;
            const float wave1 = std::sin((c + 1) * 0.14f + layer * 1.9f + time * 0.05f) * 11.0f;
            const float h0 = maxScreenH * frac + wave0;
            const float h1 = maxScreenH * frac + wave1;
            if (h0 >= deepSnow.colHeight[c] - 4.0f || h1 >= deepSnow.colHeight[c + 1] - 4.0f) {
                continue;
            }
            int r0 = std::clamp(static_cast<int>(h0 / cell), 0, deepSnow.rows - 1);
            int r1 = std::clamp(static_cast<int>(h1 / cell), 0, deepSnow.rows - 1);
            if (deepSnow.carved[r0 * deepSnow.cols + c] != 0 || deepSnow.carved[r1 * deepSnow.cols + (c + 1)] != 0) {
                continue;
            }
            float x0 = bLeft + c * cell;
            float x1 = std::min(bRight, x0 + cell);
            float y0 = bBottom - h0;
            float y1 = bBottom - h1;
            strataTris.emplace_back(x0, y0);
            strataTris.emplace_back(x1, y1);
            strataTris.emplace_back(x1, y1 + 2.5f);
            strataTris.emplace_back(x0, y0);
            strataTris.emplace_back(x1, y1 + 2.5f);
            strataTris.emplace_back(x0, y0 + 2.5f);
        }
    }
    if (!strataTris.empty()) {
        drawColoredTriangles(viewport, strataTris, QVector4D(0.76f, 0.81f, 0.88f, 0.48f));
    }
    if (!ridgeTris.empty()) {
        drawColoredTriangles(viewport, ridgeTris, QVector4D(0.98f, 0.99f, 1.0f, 0.98f));
    }
}

void SnowRenderer::renderChristmasTrees(const KWin::RenderViewport &viewport,
                                        const std::vector<ChristmasTree> &trees,
                                        float time)
{
    if (trees.empty()) {
        return;
    }
    ensureInitialized();
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    auto smooth = [](float edge0, float edge1, float x) -> float {
        float t = std::clamp((x - edge0) / std::max(0.0001f, edge1 - edge0), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    };

    for (const auto &t : trees) {
        const float a = std::clamp(t.fadeAlpha, 0.0f, 1.0f);
        if (t.growth <= 0.005f || a <= 0.01f) {
            continue;
        }
        const float g = std::clamp(t.growth, 0.0f, 1.0f);
        const float H = t.height;
        const float W = m_treeTex ? (t.height * m_treeAspect) : t.width;
        const float totalAngle = t.cutAngle + t.swayAngle;
        const float bx = t.cut ? (t.x + std::sin(t.cutAngle) * 5.0f) : t.x;
        const float by = t.cut ? (t.y - 6.0f) : t.y;
        const float sAng = std::sin(totalAngle);
        const float cAng = std::cos(totalAngle);

        auto pt = [&](float lx, float ly) -> QPointF {
            // ly <= 0 goes upward from tree base
            return QPointF(bx + lx * cAng - ly * sAng, by + lx * sAng + ly * cAng);
        };

        if (t.cut) {
            // Leave a small wooden stump at the original base while felled tree lies on the ground
            const float stW = std::max(7.0f, W * 0.13f);
            const float stH = 7.5f;
            drawRect(viewport, t.x - stW * 0.5f, t.y - stH, stW, stH,
                     QVector4D(0.38f * a, 0.22f * a, 0.11f * a, a));
            drawRect(viewport, t.x - stW * 0.45f, t.y - stH - 1.5f, stW * 0.9f, 2.2f,
                     QVector4D(0.86f * a, 0.72f * a, 0.50f * a, a));
        }

        const float spriteFade = m_treeTex ? smooth(0.72f, 0.96f, g) : 0.0f;
        const float stageFade = m_treeTex ? (1.0f - smooth(0.84f, 0.97f, g)) : 1.0f;
        const float stageA = a * stageFade;

        // Multi-stage botanical growth:
        // 1) Central wooden stem grows upward (0.00..0.34)
        // 2) Branch stems sprout left & right tier-by-tier bottom-up (0.12..0.62)
        // 3) Pine leaves unfurl along each stem inside-out (0.21..0.82)
        if (stageA > 0.01f) {
            const float stemGrow = smooth(0.00f, 0.34f, g);
            const float stemTopH = H * 0.86f * stemGrow;
            const float baseHalfW = std::max(2.6f, W * 0.080f) * smooth(0.00f, 0.22f, g);
            const float topHalfW = std::max(0.8f, baseHalfW * 0.16f);

            // Tapered central wooden stem
            std::vector<QPointF> mainStem = {
                pt(-baseHalfW, 0.0f), pt(baseHalfW, 0.0f), pt(topHalfW, -stemTopH),
                pt(-baseHalfW, 0.0f), pt(topHalfW, -stemTopH), pt(-topHalfW, -stemTopH),
            };
            drawColoredTriangles(viewport, mainStem,
                                 QVector4D(0.49f * stageA, 0.27f * stageA, 0.06f * stageA, stageA));

            // Subtle bark highlight along stem center
            std::vector<QPointF> stemCore = {
                pt(-baseHalfW * 0.35f, 0.0f), pt(baseHalfW * 0.35f, 0.0f), pt(topHalfW * 0.4f, -stemTopH * 0.92f),
                pt(-baseHalfW * 0.35f, 0.0f), pt(topHalfW * 0.4f, -stemTopH * 0.92f), pt(-topHalfW * 0.4f, -stemTopH * 0.92f),
            };
            drawColoredTriangles(viewport, stemCore,
                                 QVector4D(0.66f * stageA, 0.39f * stageA, 0.12f * stageA, stageA));

            struct BranchSpec {
                float yFrac;
                float spanFrac;
                float dropFrac;
                float stemStart;
            };
            static constexpr BranchSpec kBranches[5] = {
                {0.21f, 0.44f, 0.07f, 0.12f},
                {0.35f, 0.37f, 0.06f, 0.20f},
                {0.49f, 0.30f, 0.05f, 0.28f},
                {0.63f, 0.22f, 0.04f, 0.36f},
                {0.76f, 0.14f, 0.03f, 0.44f},
            };

            std::vector<QPointF> twigStems;
            std::vector<QPointF> leafDark;
            std::vector<QPointF> leafLight;

            for (int k = 0; k < 5; ++k) {
                const auto &br = kBranches[k];
                const float branchT = smooth(br.stemStart, br.stemStart + 0.20f, g);
                if (branchT <= 0.01f) {
                    continue;
                }
                const float rootY = -H * br.yFrac;
                const float span = W * br.spanFrac * branchT;
                const float drop = H * br.dropFrac * branchT;
                const float twigHalf = std::max(1.1f, (2.5f - k * 0.28f) * branchT);

                for (int side : {-1, 1}) {
                    const float sx = static_cast<float>(side);
                    const QPointF p0 = pt(0.0f, rootY - twigHalf);
                    const QPointF p1 = pt(0.0f, rootY + twigHalf);
                    const QPointF tip = pt(sx * span, rootY + drop);
                    twigStems.push_back(p0);
                    twigStems.push_back(p1);
                    twigStems.push_back(tip);

                    // Slowly bloom pine leaves along this stem from trunk outward to tip
                    const float leafTierT = smooth(br.stemStart + 0.09f, br.stemStart + 0.36f, g);
                    if (leafTierT > 0.01f) {
                        for (int seg = 0; seg < 3; ++seg) {
                            const float segStart = seg * 0.24f;
                            const float segT = std::clamp((leafTierT - segStart) / 0.52f, 0.0f, 1.0f);
                            if (segT <= 0.02f) {
                                continue;
                            }
                            const float along = (0.28f + seg * 0.34f);
                            const float cxL = sx * span * along;
                            const float cyL = rootY + drop * along;
                            const float frondW = W * (0.14f - k * 0.015f) * segT;
                            const float frondH = H * (0.11f - k * 0.012f) * segT;

                            // Outer scalloped dark green leaf frond
                            leafDark.push_back(pt(cxL - sx * frondW * 0.55f, cyL - frondH * 0.45f));
                            leafDark.push_back(pt(cxL + sx * frondW * 0.75f, cyL + frondH * 0.35f));
                            leafDark.push_back(pt(cxL - sx * frondW * 0.25f, cyL + frondH * 0.72f));

                            leafDark.push_back(pt(cxL, cyL - frondH * 0.30f));
                            leafDark.push_back(pt(cxL + sx * frondW * 0.95f, cyL + frondH * 0.15f));
                            leafDark.push_back(pt(cxL + sx * frondW * 0.25f, cyL + frondH * 0.80f));

                            // Sunlit mid-green inner leaf needles
                            leafLight.push_back(pt(cxL - sx * frondW * 0.25f, cyL - frondH * 0.35f));
                            leafLight.push_back(pt(cxL + sx * frondW * 0.70f, cyL + frondH * 0.10f));
                            leafLight.push_back(pt(cxL + sx * frondW * 0.05f, cyL + frondH * 0.52f));
                        }
                    }
                }
            }

            // Crown leaf sprout near top of central stem
            const float crownT = smooth(0.54f, 0.78f, g);
            if (crownT > 0.02f) {
                const float cH = H * 0.16f * crownT;
                const float cW = W * 0.13f * crownT;
                const float topY = -H * 0.86f;
                leafDark.push_back(pt(-cW, topY + cH * 0.75f));
                leafDark.push_back(pt(cW, topY + cH * 0.75f));
                leafDark.push_back(pt(0.0f, topY - cH * 0.15f));

                leafLight.push_back(pt(-cW * 0.58f, topY + cH * 0.58f));
                leafLight.push_back(pt(cW * 0.58f, topY + cH * 0.58f));
                leafLight.push_back(pt(0.0f, topY - cH * 0.08f));
            }

            if (!twigStems.empty()) {
                drawColoredTriangles(viewport, twigStems,
                                     QVector4D(0.45f * stageA, 0.25f * stageA, 0.06f * stageA, stageA));
            }
            if (!leafDark.empty()) {
                drawColoredTriangles(viewport, leafDark,
                                     QVector4D(0.22f * stageA, 0.44f * stageA, 0.20f * stageA, stageA));
            }
            if (!leafLight.empty()) {
                drawColoredTriangles(viewport, leafLight,
                                     QVector4D(0.33f * stageA, 0.56f * stageA, 0.28f * stageA, stageA));
            }
        }

        if (m_treeTex) {
            if (spriteFade > 0.01f) {
                // Smoothly reveal the full 2D illustrated Christmas tree over grown stems & leaves
                const float spScale = 0.94f + 0.06f * smooth(0.72f, 1.0f, g);
                const float sa = a * spriteFade;
                const QVector4D tint(sa, sa, sa, sa);
                drawTexturedSprite(viewport, m_treeTex.get(), bx, by,
                                   W * spScale, H * spScale, totalAngle, (t.seed % 2 == 1), true, tint);
            }

            // Twinkling warm starlight & fairy-light aura once decorations bloom
            if (g > 0.78f) {
                static const QPointF lightLocal[6] = {
                    {0.0f, -0.94f}, {-0.08f, -0.66f}, {0.14f, -0.52f},
                    {-0.22f, -0.35f}, {0.06f, -0.38f}, {0.26f, -0.25f},
                };
                static const QVector4D lightCols[3] = {
                    {1.0f, 0.86f, 0.34f, 1.0f},
                    {0.48f, 0.86f, 1.0f, 1.0f},
                    {1.0f, 0.42f, 0.48f, 1.0f},
                };
                const float lVis = smooth(0.78f, 0.98f, g) * a;
                for (int li = 0; li < 6; ++li) {
                    const float pulse = 0.55f + 0.45f * std::sin(time * 4.2f + static_cast<float>(t.seed + li * 17));
                    const QPointF lp = pt(static_cast<float>(lightLocal[li].x()) * W,
                                          static_cast<float>(lightLocal[li].y()) * H);
                    const auto &c = lightCols[(li + t.seed) % 3];
                    const float glowA = 0.28f * pulse * lVis;
                    drawDisc(viewport, static_cast<float>(lp.x()), static_cast<float>(lp.y()),
                             4.8f * pulse, QVector4D(c.x() * glowA, c.y() * glowA, c.z() * glowA, glowA));
                    const float coreA = 0.88f * pulse * lVis;
                    drawDisc(viewport, static_cast<float>(lp.x()), static_cast<float>(lp.y()),
                             1.7f, QVector4D(c.x() * coreA, c.y() * coreA, c.z() * coreA, coreA));
                }
            }
            continue;
        }

        // Fallback procedural tree if sprite failed to load

        // Trunk
        const float trunkH = H * 0.18f;
        const float trunkW = W * 0.16f;
        std::vector<QPointF> trunk = {
            pt(-trunkW * 0.5f, 0.0f), pt(trunkW * 0.5f, 0.0f), pt(trunkW * 0.5f, -trunkH),
            pt(-trunkW * 0.5f, 0.0f), pt(trunkW * 0.5f, -trunkH), pt(-trunkW * 0.5f, -trunkH),
        };
        drawColoredTriangles(viewport, trunk, QVector4D(0.36f, 0.21f, 0.11f, 0.99f));

        // 3 layered evergreen tiers with snow caps
        struct Tier {
            float yBot;
            float yTop;
            float halfW;
        };
        const Tier tiers[3] = {
            {-trunkH * 0.85f, -H * 0.52f, W * 0.52f},
            {-H * 0.36f, -H * 0.78f, W * 0.40f},
            {-H * 0.64f, -H * 1.00f, W * 0.27f},
        };

        std::vector<QPointF> pineDark;
        std::vector<QPointF> pineLight;
        std::vector<QPointF> snowCaps;
        for (int i = 0; i < 3; ++i) {
            const auto &tr = tiers[i];
            pineDark.push_back(pt(-tr.halfW, tr.yBot));
            pineDark.push_back(pt(tr.halfW, tr.yBot));
            pineDark.push_back(pt(0.0f, tr.yTop));

            pineLight.push_back(pt(-tr.halfW * 0.7f, tr.yBot));
            pineLight.push_back(pt(0.0f, tr.yBot));
            pineLight.push_back(pt(0.0f, tr.yTop));

            // Soft snow frosting along the top edges of each bough
            const float capDrop = (tr.yBot - tr.yTop) * 0.34f;
            snowCaps.push_back(pt(-tr.halfW * 0.42f, tr.yTop + capDrop));
            snowCaps.push_back(pt(tr.halfW * 0.42f, tr.yTop + capDrop));
            snowCaps.push_back(pt(0.0f, tr.yTop));
        }
        drawColoredTriangles(viewport, pineDark, QVector4D(0.09f, 0.36f, 0.20f, 0.99f));
        drawColoredTriangles(viewport, pineLight, QVector4D(0.14f, 0.46f, 0.26f, 0.99f));
        drawColoredTriangles(viewport, snowCaps, QVector4D(0.95f, 0.98f, 1.0f, 0.96f));

        // Glowing colorful ornaments
        static const QVector4D ornamentColors[4] = {
            {0.94f, 0.18f, 0.22f, 0.98f},
            {0.98f, 0.80f, 0.16f, 0.98f},
            {0.25f, 0.68f, 0.98f, 0.98f},
            {0.92f, 0.30f, 0.72f, 0.98f},
        };
        const QPointF ornLocal[5] = {
            {-W * 0.22f, -H * 0.28f},
            {W * 0.20f, -H * 0.32f},
            {-W * 0.14f, -H * 0.54f},
            {W * 0.15f, -H * 0.58f},
            {0.0f, -H * 0.76f},
        };
        for (int i = 0; i < 5; ++i) {
            const QPointF op = pt(static_cast<float>(ornLocal[i].x()), static_cast<float>(ornLocal[i].y()));
            const auto &col = ornamentColors[(i + t.seed) % 4];
            drawDisc(viewport, static_cast<float>(op.x()), static_cast<float>(op.y()),
                     std::max(1.8f, 2.8f * g), col);
        }

        // Golden star on top (subtle twinkle)
        const QPointF starC = pt(0.0f, -H - 2.0f * g);
        const float twinkle = 0.82f + 0.18f * std::sin(time * 5.0f + static_cast<float>(t.seed));
        const float sr = std::max(2.5f, 4.5f * g * twinkle);
        drawDisc(viewport, static_cast<float>(starC.x()), static_cast<float>(starC.y()),
                 sr * 1.45f, QVector4D(1.0f * 0.35f, 0.85f * 0.35f, 0.20f * 0.35f, 0.35f));
        drawDisc(viewport, static_cast<float>(starC.x()), static_cast<float>(starC.y()),
                 sr, QVector4D(1.0f, 0.88f, 0.24f, 0.99f));
    }
}

void SnowRenderer::renderSanta(const KWin::RenderViewport &viewport,
                               const SantaFlyover &santa)
{
    ensureInitialized();
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    // Sparkle stardust trail
    for (const auto &sp : santa.sparkles) {
        float a = std::clamp(sp.life, 0.0f, 1.0f);
        QVector4D col = sp.gold
            ? QVector4D(1.0f * a, 0.86f * a, 0.32f * a, a)
            : QVector4D(0.95f * a, 0.98f * a, 1.0f * a, a);
        drawDisc(viewport, sp.x, sp.y, sp.radius, col);
    }

    if (!santa.active) {
        return;
    }

    const float dir = santa.direction;
    const float cx = santa.x;
    const float cy = santa.y;
    const float bob = std::sin(santa.phase * 2.2f) * 3.0f;

    const int animFrame = static_cast<int>(santa.phase * 13.0f) % 8;
    if (m_santaFrames[animFrame]) {
        const float sprH = 66.0f;
        const float sprW = sprH * m_santaAspect; // ~222 px wide with full 6-reindeer sleigh team
        const float glidePitch = dir * std::cos(santa.phase * 1.6f) * 0.055f;

        // Subtle warm Rudolph nose & magic sleigh glow
        const float noseX = cx + dir * (sprW * 0.485f);
        const float noseY = cy + bob - sprH * 0.14f;
        drawDisc(viewport, noseX, noseY, 5.2f, QVector4D(1.0f * 0.28f, 0.20f * 0.28f, 0.16f * 0.28f, 0.28f));

        drawTexturedSprite(viewport, m_santaFrames[animFrame].get(),
                           cx, cy + bob, sprW, sprH,
                           glidePitch, (dir < 0.0f), false);
        return;
    }

    auto pt = [&](float lx, float ly) -> QPointF {
        return QPointF(cx + lx * dir, cy + ly + bob);
    };

    // 1. Sleigh runners (gold)
    std::vector<QPointF> runners;
    drawRotatedQuad(runners, static_cast<float>(pt(-18.0f, 10.0f).x()), static_cast<float>(pt(-18.0f, 10.0f).y()),
                    36.0f, 2.4f, 0.0f);
    drawRotatedQuad(runners, static_cast<float>(pt(-2.0f, 7.0f).x()), static_cast<float>(pt(-2.0f, 7.0f).y()),
                    8.0f, 2.2f, -dir * 0.65f);
    drawColoredTriangles(viewport, runners, QVector4D(0.96f, 0.78f, 0.20f, 0.99f));

    // 2. Crimson Sleigh Body + Gift Sack
    const QPointF sackP = pt(-26.0f, -5.0f);
    drawDisc(viewport, static_cast<float>(sackP.x()), static_cast<float>(sackP.y()), 7.5f,
             QVector4D(0.62f, 0.36f, 0.16f, 0.99f));

    std::vector<QPointF> sleigh = {
        pt(-34.0f, 7.0f), pt(-4.0f, 7.0f), pt(-2.0f, -5.0f),
        pt(-34.0f, 7.0f), pt(-2.0f, -5.0f), pt(-32.0f, -7.0f),
    };
    drawColoredTriangles(viewport, sleigh, QVector4D(0.82f, 0.12f, 0.16f, 0.99f));

    // Gold trim along sleigh rim
    std::vector<QPointF> sleighTrim = {
        pt(-32.5f, -7.0f), pt(-2.0f, -5.0f), pt(-2.0f, -3.0f),
        pt(-32.5f, -7.0f), pt(-2.0f, -3.0f), pt(-32.5f, -5.0f),
    };
    drawColoredTriangles(viewport, sleighTrim, QVector4D(0.98f, 0.80f, 0.22f, 0.99f));

    // 3. Santa Claus in Sleigh
    const QPointF santaTorso = pt(-16.0f, -7.0f);
    drawDisc(viewport, static_cast<float>(santaTorso.x()), static_cast<float>(santaTorso.y()), 6.5f,
             QVector4D(0.88f, 0.14f, 0.18f, 0.99f));
    const QPointF santaHead = pt(-15.0f, -15.5f);
    drawDisc(viewport, static_cast<float>(santaHead.x()), static_cast<float>(santaHead.y()), 4.5f,
             QVector4D(0.99f, 0.82f, 0.72f, 0.99f));
    // White beard
    const QPointF beard = pt(-14.0f, -12.5f);
    drawDisc(viewport, static_cast<float>(beard.x()), static_cast<float>(beard.y()), 4.2f,
             QVector4D(0.98f, 0.99f, 1.0f, 0.99f));
    // Santa hat
    std::vector<QPointF> santaHat = {
        pt(-19.5f, -17.5f), pt(-10.5f, -17.5f), pt(-21.0f, -24.5f),
    };
    drawColoredTriangles(viewport, santaHat, QVector4D(0.86f, 0.14f, 0.18f, 0.99f));
    drawDisc(viewport, static_cast<float>(pt(-21.0f, -24.5f).x()), static_cast<float>(pt(-21.0f, -24.5f).y()),
             2.0f, QVector4D(0.98f, 0.99f, 1.0f, 1.0f));

    // 4. Golden Reins
    std::vector<QPointF> reins = {
        pt(-4.0f, -4.0f), pt(54.0f, -3.0f), pt(54.0f, -1.6f),
        pt(-4.0f, -4.0f), pt(54.0f, -1.6f), pt(-4.0f, -2.6f),
    };
    drawColoredTriangles(viewport, reins, QVector4D(0.95f, 0.78f, 0.25f, 0.80f));

    // 5. Two Galloping Reindeer (with Rudolph's glowing red nose on the lead reindeer!)
    for (int r = 0; r < 2; ++r) {
        const float rx = 24.0f + r * 28.0f;
        const float ry = -2.0f + std::sin(santa.phase * 4.0f + r * 1.4f) * 2.5f;
        const float legSwing = std::sin(santa.phase * 11.0f + r * 1.6f) * 0.55f;

        // Reindeer legs
        std::vector<QPointF> legs;
        drawRotatedQuad(legs, static_cast<float>(pt(rx - 5.0f, ry + 6.0f).x()),
                        static_cast<float>(pt(rx - 5.0f, ry + 6.0f).y()), 2.4f, 8.5f, legSwing);
        drawRotatedQuad(legs, static_cast<float>(pt(rx + 5.0f, ry + 6.0f).x()),
                        static_cast<float>(pt(rx + 5.0f, ry + 6.0f).y()), 2.4f, 8.5f, -legSwing);
        drawColoredTriangles(viewport, legs, QVector4D(0.46f, 0.28f, 0.14f, 0.99f));

        // Body & Neck & Head
        std::vector<QPointF> deerBody;
        drawRotatedQuad(deerBody, static_cast<float>(pt(rx, ry).x()),
                        static_cast<float>(pt(rx, ry).y()), 14.0f, 6.5f, 0.0f);
        drawRotatedQuad(deerBody, static_cast<float>(pt(rx + 6.5f, ry - 4.5f).x()),
                        static_cast<float>(pt(rx + 6.5f, ry - 4.5f).y()), 4.5f, 7.5f, -dir * 0.35f);
        drawColoredTriangles(viewport, deerBody, QVector4D(0.54f, 0.34f, 0.18f, 0.99f));

        const QPointF headP = pt(rx + 9.0f, ry - 8.5f);
        drawDisc(viewport, static_cast<float>(headP.x()), static_cast<float>(headP.y()), 3.6f,
                 QVector4D(0.56f, 0.36f, 0.20f, 0.99f));

        // Antlers
        std::vector<QPointF> antlers;
        drawRotatedQuad(antlers, static_cast<float>(pt(rx + 7.5f, ry - 13.5f).x()),
                        static_cast<float>(pt(rx + 7.5f, ry - 13.5f).y()), 1.5f, 6.0f, -dir * 0.28f);
        drawColoredTriangles(viewport, antlers, QVector4D(0.76f, 0.62f, 0.44f, 0.98f));

        // Lead reindeer = Rudolph's glowing red nose!
        if (r == 1) {
            const QPointF noseP = pt(rx + 12.6f, ry - 8.0f);
            drawDisc(viewport, static_cast<float>(noseP.x()), static_cast<float>(noseP.y()), 4.2f,
                     QVector4D(0.95f * 0.35f, 0.12f * 0.35f, 0.12f * 0.35f, 0.35f));
            drawDisc(viewport, static_cast<float>(noseP.x()), static_cast<float>(noseP.y()), 2.2f,
                     QVector4D(1.0f, 0.16f, 0.16f, 1.0f));
        }
    }
}

void SnowRenderer::renderBulldozer(const KWin::RenderViewport &viewport,
                                   const Bulldozer &dozer)
{
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    // Draw exhaust smoke puffs even during exit fade
    for (const auto &p : dozer.smoke) {
        float a = std::clamp(p.life, 0.0f, 1.0f) * 0.48f;
        drawDisc(viewport, p.x, p.y, p.radius, QVector4D(0.75f * a, 0.80f * a, 0.85f * a, a));
    }

    if (!dozer.active) {
        return;
    }

    const float dir = dozer.direction;
    const float cx = dozer.x;
    const float by = dozer.y; // bottom center of treads
    const float w = dozer.width;
    const float h = dozer.height;
    const float pitch = dozer.pitchAngle;
    const float cp = std::cos(pitch);
    const float sp = std::sin(pitch);

    // Local coordinates (lx forward along +dir, ly upward as negative) rotated by pitch around (cx, by)
    auto toWorld = [&](float lx, float ly) -> QPointF {
        return QPointF(cx + lx * cp - ly * sp, by + lx * sp + ly * cp);
    };
    auto drawLocalRect = [&](float lx0, float ly0, float rw, float rh, const QVector4D &color) {
        std::vector<QPointF> tris = {
            toWorld(lx0, ly0), toWorld(lx0 + rw, ly0), toWorld(lx0 + rw, ly0 + rh),
            toWorld(lx0, ly0), toWorld(lx0 + rw, ly0 + rh), toWorld(lx0, ly0 + rh),
        };
        drawColoredTriangles(viewport, tris, color);
    };

    const float s = w / 76.0f; // scale relative to reference geometry (~0.63x for compact 48x28 dozer)

    // 1. Pushed snow wave in front of blade
    if (dozer.snowWave > 1.0f) {
        const float waveR = std::clamp(dozer.snowWave * 0.42f, 3.5f, 14.5f);
        const QPointF w1 = toWorld(dir * (w * 0.48f + waveR * 0.55f), -waveR * 0.72f);
        const QPointF w2 = toWorld(dir * (w * 0.48f + waveR * 1.05f), -waveR * 0.42f);
        drawDisc(viewport, static_cast<float>(w1.x()), static_cast<float>(w1.y()), waveR,
                 QVector4D(0.95f, 0.98f, 1.0f, 0.98f), true);
        drawDisc(viewport, static_cast<float>(w2.x()), static_cast<float>(w2.y()), waveR * 0.65f,
                 QVector4D(0.92f, 0.96f, 1.0f, 0.96f), true);
    }

    // 2. Dark treads / track bed
    const float trackW = w * 0.68f;
    const float trackH = 8.0f * (h / 28.0f);
    const float trackLx = -dir * 2.5f;
    drawLocalRect(trackLx - trackW * 0.5f, -trackH, trackW, trackH,
                  QVector4D(0.16f, 0.17f, 0.20f, 0.98f));

    // Wheels inside treads
    for (int i = -2; i <= 2; ++i) {
        const QPointF wc = toWorld(trackLx + i * (trackW * 0.21f), -trackH * 0.5f);
        const float wx = static_cast<float>(wc.x());
        const float wy = static_cast<float>(wc.y());
        drawDisc(viewport, wx, wy, 3.0f * s / 0.63f, QVector4D(0.88f, 0.68f, 0.12f, 0.98f));
        drawDisc(viewport, wx + std::cos(dozer.wheelPhase + i) * 1.1f,
                 wy + std::sin(dozer.wheelPhase + i) * 1.1f, 1.0f,
                 QVector4D(0.20f, 0.20f, 0.22f, 0.98f));
    }

    // 3. Yellow engine hood + body
    const QVector4D catYellow(0.95f, 0.72f, 0.10f, 0.99f);
    const QVector4D darkYellow(0.80f, 0.56f, 0.06f, 0.99f);
    const float hoodH = 8.5f;
    drawLocalRect(trackLx - trackW * 0.46f, -trackH - hoodH, trackW * 0.94f, hoodH + 0.5f, catYellow);

    // Cab (rear half)
    float cabW = trackW * 0.48f;
    float cabH = 10.0f;
    float cabLeft = (dir > 0) ? (trackLx - trackW * 0.42f) : (trackLx - trackW * 0.06f);
    drawLocalRect(cabLeft, -trackH - hoodH - cabH, cabW, cabH, catYellow);

    // Cab roof
    drawLocalRect(cabLeft - 1.5f, -trackH - hoodH - cabH - 2.2f, cabW + 3.0f, 2.4f, darkYellow);

    // Cab window
    drawLocalRect(cabLeft + 2.2f, -trackH - hoodH - cabH + 2.0f, cabW - 4.4f, cabH - 4.0f,
                  QVector4D(0.45f, 0.70f, 0.88f, 0.90f));

    // Exhaust stack
    float exX = trackLx + dir * (trackW * 0.18f);
    drawLocalRect(exX - 1.4f, -h - 1.5f, 2.8f, 9.5f, QVector4D(0.22f, 0.23f, 0.26f, 0.98f));

    // Hydraulic push arm
    float armStartX = trackLx;
    float armEndX = dir * (w * 0.44f);
    drawLocalRect(std::min(armStartX, armEndX), -8.0f, std::abs(armEndX - armStartX), 2.8f, darkYellow);

    // 4. Curved steel dozer blade
    const float bx = dir * (w * 0.44f);
    std::vector<QPointF> blade = {
        toWorld(bx, -0.8f),
        toWorld(bx + dir * 4.5f, -0.8f),
        toWorld(bx + dir * 6.5f, -9.0f),
        toWorld(bx, -0.8f),
        toWorld(bx + dir * 6.5f, -9.0f),
        toWorld(bx + dir * 2.0f, -9.0f),

        toWorld(bx + dir * 2.0f, -9.0f),
        toWorld(bx + dir * 6.5f, -9.0f),
        toWorld(bx + dir * 3.2f, -16.5f),
        toWorld(bx + dir * 2.0f, -9.0f),
        toWorld(bx + dir * 3.2f, -16.5f),
        toWorld(bx - dir * 0.8f, -15.8f),
    };
    drawColoredTriangles(viewport, blade, QVector4D(0.76f, 0.80f, 0.86f, 0.99f));

    // Warm headlight glow
    const QPointF hl = toWorld(dir * (w * 0.30f), -14.0f);
    drawDisc(viewport, static_cast<float>(hl.x()), static_cast<float>(hl.y()), 2.1f,
             QVector4D(1.0f, 0.96f, 0.65f, 0.98f));
}

} // namespace OpenSnow

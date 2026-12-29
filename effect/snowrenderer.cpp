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
    m_initialized = true;
}

void SnowRenderer::cleanup()
{
    m_flakeTex.reset();
    m_sphereTex.reset();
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

void SnowRenderer::renderFlakesBand(const KWin::RenderViewport &viewport,
                                    const std::vector<Snowflake> &flakes,
                                    DepthBand band)
{
    ensureInitialized();
    if (!m_flakeTex || flakes.empty()) {
        return;
    }

    const QRectF clip = viewport.renderRect().adjusted(-32.0, -32.0, 32.0, 32.0);

    // 4 alpha buckets for crisp depth variation with minimal GL draw calls
    std::vector<KWin::GLVertex2D> buckets[4];
    for (int b = 0; b < 4; ++b) {
        buckets[b].reserve(flakes.size() * 2);
    }

    for (const auto &f : flakes) {
        if (!f.active || f.band != band) {
            continue;
        }
        if (!clip.contains(QPointF(f.x, f.y))) {
            continue;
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
        auto bodyPos = [&](float heightAboveBase) -> QPointF {
            return QPointF(sm.x + ox + std::sin(ang) * heightAboveBase,
                           sm.y + oy - std::cos(ang) * heightAboveBase);
        };

        const QPointF baseC = bodyPos(sm.baseR * 0.92f);
        const QPointF midC = bodyPos(sm.baseR * 1.72f + sm.midR * 0.72f);
        const QPointF headC = bodyPos(sm.baseR * 1.72f + sm.midR * 1.48f + sm.headR * 0.78f);

        // 3 snow spheres
        drawDisc(viewport, static_cast<float>(baseC.x()), static_cast<float>(baseC.y()), sm.baseR,
                 QVector4D(1.0f, 1.0f, 1.0f, 1.0f), true);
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

        // Head
        drawDisc(viewport, static_cast<float>(headC.x()), static_cast<float>(headC.y()), sm.headR,
                 QVector4D(1.0f, 1.0f, 1.0f, 1.0f), true);

        // Coal buttons on torso
        const QVector4D coal(0.10f, 0.12f, 0.15f, 0.98f);
        drawDisc(viewport, static_cast<float>(midC.x() + sm.facing * sm.midR * 0.18f),
                 static_cast<float>(midC.y() - sm.midR * 0.16f), 1.8f, coal);
        drawDisc(viewport, static_cast<float>(midC.x() + sm.facing * sm.midR * 0.20f),
                 static_cast<float>(midC.y() + sm.midR * 0.26f), 1.8f, coal);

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

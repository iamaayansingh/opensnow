#include "snowphysics.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace OpenSnow
{

namespace
{
constexpr float kPi = 3.14159265358979323846f;
constexpr float kGravity = 260.0f;
constexpr float kMaxAngleDropPerBin = 2.1f; // controls angle of repose
constexpr float kEdgeMaxHeight = 4.5f;
constexpr size_t kMaxFlakes = 6500;
} // namespace

SnowPhysics::SnowPhysics()
{
    m_flakes.reserve(kMaxFlakes);
}

float SnowPhysics::rand01()
{
    // xorshift32
    uint32_t x = m_rngState;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    m_rngState = x;
    return static_cast<float>(x & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
}

float SnowPhysics::randRange(float a, float b)
{
    return a + (b - a) * rand01();
}

void SnowPhysics::setSettings(const SnowSettings &s)
{
    m_settings = s;
}

const SurfaceSnow *SnowPhysics::surfaceForWindow(KWin::EffectWindow *w) const
{
    for (const auto &s : m_surfaces) {
        if (s.window == w) {
            return &s;
        }
    }
    return nullptr;
}

void SnowPhysics::removeWindow(KWin::EffectWindow *w)
{
    for (auto it = m_surfaces.begin(); it != m_surfaces.end();) {
        if (it->window == w) {
            spawnCascadeFromBins(it->geom, it->bins, 25.0f);
            it = m_surfaces.erase(it);
        } else {
            ++it;
        }
    }

    for (auto &b : m_snowballs) {
        if (b.attachedWindow == w) {
            b.attachedWindow = nullptr;
            b.grounded = false;
        }
    }
    for (auto &sm : m_snowmen) {
        if (sm.attachedWindow == w) {
            sm.attachedWindow = nullptr;
        }
    }
    if (m_bulldozer.targetDock == w) {
        m_bulldozer.targetDock = nullptr;
        if (m_bulldozer.active && (m_bulldozer.mode == DozerMode::OnDock || m_bulldozer.mode == DozerMode::Climbing)) {
            m_bulldozer.mode = DozerMode::Falling;
            m_bulldozer.onDock = false;
            m_bulldozer.vy = 0.0f;
        }
    }
    if (m_bulldozer.attachedWindow == w) {
        m_bulldozer.attachedWindow = nullptr;
        if (m_bulldozer.active && m_bulldozer.mode == DozerMode::OnWindow) {
            m_bulldozer.mode = DozerMode::Falling;
            m_bulldozer.vy = 0.0f;
        }
    }
    for (auto &cap : m_droppedCaps) {
        if (cap.attachedWindow == w) {
            cap.attachedWindow = nullptr;
            cap.grounded = false;
        }
    }
    if (m_cursorRollWindow == w) {
        m_cursorRollWindow = nullptr;
        m_cursorRollAccum = 0.0f;
    }
}

void SnowPhysics::clearSnow()
{
    m_flakes.clear();
    for (auto &s : m_surfaces) {
        std::fill(s.bins.begin(), s.bins.end(), 0.0f);
    }
    m_snowballs.clear();
    m_droppedCaps.clear();
    m_trees.clear();
    std::fill(m_deepSnow.colHeight.begin(), m_deepSnow.colHeight.end(), 0.0f);
    std::fill(m_deepSnow.carved.begin(), m_deepSnow.carved.end(), 0);
    m_deepSnow.maxHeight = 0.0f;
    m_grabbedBallIdx = -1;
}

void SnowPhysics::clearSnowmen()
{
    for (const auto &sm : m_snowmen) {
        spawnBurst(sm.x, sm.y - sm.baseR, 28, 1.3f, DepthBand::Foreground);
    }
    m_snowmen.clear();
    m_droppedCaps.clear();
    m_grabbedSnowmanIdx = -1;
}

void SnowPhysics::spawnCascadeFromBins(const QRectF &geom, const std::vector<float> &bins, float initVy)
{
    if (bins.empty() || geom.width() <= 1.0) {
        return;
    }
    for (size_t i = 0; i < bins.size(); ++i) {
        float h = bins[i];
        if (h < 1.2f) {
            continue;
        }
        int count = std::clamp(static_cast<int>(h * 0.25f), 1, 4);
        float bx = static_cast<float>(geom.left()) + (static_cast<float>(i) + 0.5f) * SurfaceSnow::kBinWidth;
        float by = static_cast<float>(geom.top()) - h * 0.5f;
        for (int c = 0; c < count; ++c) {
            if (m_flakes.size() >= kMaxFlakes) {
                return;
            }
            Snowflake f;
            f.x = bx + randRange(-2.0f, 2.0f);
            f.y = by + randRange(-h * 0.4f, 2.0f);
            f.vx = randRange(-28.0f, 28.0f);
            f.vy = initVy + randRange(10.0f, 55.0f);
            f.z = randRange(0.55f, 0.95f);
            f.band = DepthBand::Foreground;
            f.radius = randRange(2.0f, 3.8f) * m_settings.flakeSize;
            f.phase = randRange(0.0f, 2.0f * kPi);
            f.flutterFreq = randRange(1.5f, 3.5f);
            f.alpha = randRange(0.75f, 0.95f);
            f.rotation = randRange(0.0f, 2.0f * kPi);
            f.rotSpeed = randRange(-2.0f, 2.0f);
            m_flakes.push_back(f);
        }
    }
}

void SnowPhysics::spawnBurst(float x, float y, int count, float speedScale, DepthBand band)
{
    for (int i = 0; i < count; ++i) {
        if (m_flakes.size() >= kMaxFlakes) {
            break;
        }
        float ang = randRange(0.0f, 2.0f * kPi);
        float spd = randRange(20.0f, 110.0f) * speedScale;
        Snowflake f;
        f.x = x + randRange(-6.0f, 6.0f);
        f.y = y + randRange(-6.0f, 6.0f);
        f.vx = std::cos(ang) * spd;
        f.vy = std::sin(ang) * spd - 35.0f * speedScale;
        f.z = (band == DepthBand::Foreground) ? randRange(0.72f, 0.98f) : randRange(0.4f, 0.68f);
        f.band = band;
        f.radius = randRange(1.8f, 3.8f) * m_settings.flakeSize;
        f.phase = randRange(0.0f, 2.0f * kPi);
        f.flutterFreq = randRange(1.5f, 3.5f);
        f.alpha = randRange(0.7f, 0.95f);
        f.rotation = randRange(0.0f, 2.0f * kPi);
        f.rotSpeed = randRange(-2.5f, 2.5f);
        m_flakes.push_back(f);
    }
}

void SnowPhysics::spawnFlake(const QRectF &virtualBounds, bool initialFill)
{
    if (m_flakes.size() >= kMaxFlakes) {
        return;
    }
    Snowflake f;
    f.z = rand01();
    if (!m_settings.depth3D) {
        f.band = DepthBand::Foreground;
        f.z = randRange(0.32f, 1.0f);
    } else if (f.z < 0.32f) {
        f.band = DepthBand::Background;
    } else if (f.z < 0.68f) {
        f.band = DepthBand::Midground;
    } else {
        f.band = DepthBand::Foreground;
    }

    const float dirSign = (m_settings.flowDirection < 0) ? -1.0f : 1.0f;
    const float rad = m_settings.windDirectionDeg * (kPi / 180.0f);
    const float windX = m_settings.windSpeed * std::cos(rad);
    const float windY = m_settings.windSpeed * std::sin(rad);

    const float w = static_cast<float>(virtualBounds.width());
    const float h = static_cast<float>(virtualBounds.height());
    const float left = static_cast<float>(virtualBounds.left());
    const float top = static_cast<float>(virtualBounds.top());
    const float bottom = static_cast<float>(virtualBounds.bottom());

    if (initialFill) {
        f.x = left + randRange(0.0f, w);
        f.y = top + randRange(0.0f, h);
    } else {
        // Spawn along top (Top->Bottom) or bottom (Bottom->Top), plus windward side edge
        const float sideChance = std::clamp(std::abs(windX) / 260.0f, 0.0f, 0.45f);
        if (rand01() < sideChance) {
            f.x = (windX >= 0.0f) ? (left - 6.0f) : (left + w + 6.0f);
            f.y = top + randRange(0.0f, h * 0.85f);
        } else {
            f.x = left + randRange(-40.0f, w + 40.0f);
            f.y = (dirSign > 0.0f) ? (top - randRange(4.0f, 18.0f)) : (bottom + randRange(4.0f, 18.0f));
        }
    }

    const float depthScale = 0.45f + 0.75f * f.z;
    const float baseVertical = m_settings.fallSpeed * (0.55f + 0.65f * f.z);
    f.radius = randRange(1.8f, 4.2f) * depthScale * m_settings.flakeSize;
    f.vx = windX * (0.65f + 0.45f * f.z) + randRange(-12.0f, 12.0f);
    f.vy = dirSign * std::max(18.0f, baseVertical + dirSign * windY * 0.35f + randRange(-8.0f, 12.0f));
    f.phase = randRange(0.0f, 2.0f * kPi);
    f.flutterFreq = randRange(1.4f, 3.6f);
    f.alpha = (0.45f + 0.50f * f.z) * randRange(0.85f, 1.0f);
    f.rotation = randRange(0.0f, 2.0f * kPi);
    f.rotSpeed = randRange(-1.8f, 1.8f);
    f.active = true;
    m_flakes.push_back(f);
}

void SnowPhysics::syncSurfaces(const std::vector<QRectF> &screens,
                               const std::vector<WindowCollider> &colliders,
                               float dt)
{
    const float safeDt = std::max(dt, 0.001f);

    // Mark existing window surfaces for prune if disappeared/minimized
    std::vector<bool> seen(m_surfaces.size(), false);

    // 1. Sync floor surfaces (1 per screen)
    for (int sIdx = 0; sIdx < static_cast<int>(screens.size()); ++sIdx) {
        const QRectF &scr = screens[sIdx];
        QRectF floorGeom(scr.left(), scr.bottom() - 1.0, scr.width(), 2.0);
        int found = -1;
        for (size_t i = 0; i < m_surfaces.size(); ++i) {
            if (m_surfaces[i].isFloor && m_surfaces[i].screenIndex == sIdx) {
                found = static_cast<int>(i);
                break;
            }
        }
        if (found < 0) {
            SurfaceSnow floorSurf;
            floorSurf.isFloor = true;
            floorSurf.screenIndex = sIdx;
            floorSurf.geom = floorGeom;
            floorSurf.prevGeom = floorGeom;
            floorSurf.footprintGeom = floorGeom;
            floorSurf.stackingOrder = 100000;
            int n = std::max(1, static_cast<int>(std::ceil(floorGeom.width() / SurfaceSnow::kBinWidth)));
            floorSurf.bins.assign(n, 0.0f);
            m_surfaces.push_back(std::move(floorSurf));
            seen.push_back(true);
        } else {
            seen[found] = true;
            auto &fs = m_surfaces[found];
            fs.prevGeom = fs.geom;
            fs.geom = floorGeom;
            int n = std::max(1, static_cast<int>(std::ceil(floorGeom.width() / SurfaceSnow::kBinWidth)));
            if (static_cast<int>(fs.bins.size()) != n) {
                fs.bins.resize(n, 0.0f);
            }
        }
    }

    // 2. Sync window & dock colliders
    for (const auto &col : colliders) {
        if (col.geom.width() < 24.0 || col.geom.height() < 12.0) {
            continue;
        }
        int found = -1;
        for (size_t i = 0; i < m_surfaces.size(); ++i) {
            if (!m_surfaces[i].isFloor && m_surfaces[i].window == col.window) {
                found = static_cast<int>(i);
                break;
            }
        }

        const int targetBins = std::max(1, static_cast<int>(std::ceil(col.geom.width() / SurfaceSnow::kBinWidth)));

        if (found < 0) {
            SurfaceSnow s;
            s.window = col.window;
            s.isDock = col.isDock;
            s.isActive = col.isActive;
            s.geom = col.geom;
            s.prevGeom = col.geom;
            s.footprintGeom = col.footprintGeom.isNull() ? col.geom : col.footprintGeom;
            s.stackingOrder = col.stackingOrder;
            s.bins.assign(targetBins, 0.0f);
            s.baseDrop = col.baseDrop;
            if (static_cast<int>(s.baseDrop.size()) != targetBins) {
                s.baseDrop.resize(targetBins, 0.0f);
            }
            s.bounceY.assign(targetBins, 0.0f);
            s.bounceVy.assign(targetBins, 0.0f);
            m_surfaces.push_back(std::move(s));
            seen.push_back(true);
        } else {
            seen[found] = true;
            auto &s = m_surfaces[found];
            s.prevGeom = s.geom;
            s.geom = col.geom;
            s.footprintGeom = col.footprintGeom.isNull() ? col.geom : col.footprintGeom;
            s.isDock = col.isDock;
            s.isActive = col.isActive;
            s.stackingOrder = col.stackingOrder;
            s.baseDrop = col.baseDrop;
            if (static_cast<int>(s.baseDrop.size()) != targetBins) {
                s.baseDrop.resize(targetBins, 0.0f);
            }

            const float dx = static_cast<float>(s.geom.left() - s.prevGeom.left());
            const float dy = static_cast<float>(s.geom.top() - s.prevGeom.top());
            s.vx = dx / safeDt;
            s.vy = dy / safeDt;

            // Resize bins while preserving snow from left-to-right
            if (static_cast<int>(s.bins.size()) != targetBins) {
                if (targetBins < static_cast<int>(s.bins.size())) {
                    // Window shrank: shed removed tail into falling snow
                    std::vector<float> lost(s.bins.begin() + targetBins, s.bins.end());
                    QRectF lostGeom(s.geom.left() + targetBins * SurfaceSnow::kBinWidth,
                                    s.geom.top(),
                                    lost.size() * SurfaceSnow::kBinWidth,
                                    10.0);
                    spawnCascadeFromBins(lostGeom, lost, 10.0f);
                }
                s.bins.resize(targetBins, 0.0f);
            }
            if (static_cast<int>(s.bounceY.size()) != targetBins) {
                s.bounceY.resize(targetBins, 0.0f);
                s.bounceVy.resize(targetBins, 0.0f);
            }

            // Horizontal inertial slip when dragging a window sideways (skip when a centered dock simply resizes)
            const bool dockResized = s.isDock && std::abs(s.geom.width() - s.prevGeom.width()) > 1.0;
            if (!dockResized && std::abs(dx) > 0.5f && !s.bins.empty()) {
                const float shiftBinsFloat = -dx * 0.35f / SurfaceSnow::kBinWidth;
                const int shift = static_cast<int>(std::round(shiftBinsFloat));
                if (shift != 0) {
                    std::vector<float> next(s.bins.size(), 0.0f);
                    for (int i = 0; i < s.binCount(); ++i) {
                        int dst = i + shift;
                        if (dst >= 0 && dst < s.binCount()) {
                            next[dst] += s.bins[i];
                        } else if (s.bins[i] > 1.2f) {
                            // Spilled off trailing edge!
                            float ex = (dst < 0) ? static_cast<float>(s.geom.left())
                                                 : static_cast<float>(s.geom.right());
                            spawnBurst(ex, static_cast<float>(s.geom.top()) - s.bins[i] * 0.5f,
                                       std::clamp(static_cast<int>(s.bins[i] * 0.35f), 1, 5), 0.7f);
                        }
                    }
                    for (float &v : next) {
                        v = std::min(v, SurfaceSnow::kMaxThickness);
                    }
                    s.bins = std::move(next);
                }
            }

            // Fast downward move detaches some snow
            if (s.vy > 220.0f) {
                for (int i = 0; i < s.binCount(); ++i) {
                    if (s.bins[i] > 2.5f && rand01() < 0.18f) {
                        float shed = s.bins[i] * 0.45f;
                        s.bins[i] -= shed;
                        float fx = static_cast<float>(s.geom.left()) + (i + 0.5f) * SurfaceSnow::kBinWidth;
                        spawnBurst(fx, static_cast<float>(s.prevGeom.top()) - s.bins[i], 1, 0.4f);
                    }
                }
            }

            // Upward push (e.g., dock growing taller on hover!) puffs snow lightly
            if (s.vy < -65.0f) {
                for (int i = 0; i < s.binCount(); ++i) {
                    if (s.bins[i] > 3.0f && rand01() < 0.14f) {
                        float puff = std::min(s.bins[i] * 0.25f, 2.5f);
                        s.bins[i] -= puff;
                        float fx = static_cast<float>(s.geom.left()) + (i + 0.5f) * SurfaceSnow::kBinWidth;
                        if (m_flakes.size() < kMaxFlakes) {
                            Snowflake f;
                            f.x = fx;
                            f.y = static_cast<float>(s.geom.top()) - s.bins[i] - 2.0f;
                            f.vx = randRange(-45.0f, 45.0f);
                            f.vy = s.vy * 0.45f - randRange(25.0f, 70.0f);
                            f.z = randRange(0.75f, 0.98f);
                            f.band = DepthBand::Foreground;
                            f.radius = randRange(2.0f, 3.6f) * m_settings.flakeSize;
                            f.phase = randRange(0.0f, 2.0f * kPi);
                            f.flutterFreq = randRange(1.8f, 3.8f);
                            f.alpha = 0.85f;
                            m_flakes.push_back(f);
                        }
                    }
                }
            }
        }
    }

    // Prune closed/minimized windows and drop their snow
    for (int i = static_cast<int>(m_surfaces.size()) - 1; i >= 0; --i) {
        if (!seen[i]) {
            spawnCascadeFromBins(m_surfaces[i].geom, m_surfaces[i].bins, 20.0f);
            m_surfaces.erase(m_surfaces.begin() + i);
        }
    }
}

bool SnowPhysics::isPointOccludedByHigherWindow(float x, float y, int myStackingOrder,
                                                const std::vector<WindowCollider> &colliders) const
{
    for (const auto &c : colliders) {
        if (c.stackingOrder > myStackingOrder) {
            // If higher window covers (x, y) horizontally and overlaps vertically past y
            // (strictly < bottom - 1 so windows tiled/maximized flush below a window or top bar still collect snow)
            if (x >= c.geom.left() && x <= c.geom.right() &&
                y >= c.geom.top() - 2.0 && y < c.geom.bottom() - 1.0) {
                return true;
            }
        }
    }
    return false;
}

SurfaceSnow *SnowPhysics::findFloorForX(float x, float y)
{
    SurfaceSnow *best = nullptr;
    float bestDist = 1e9f;
    for (auto &s : m_surfaces) {
        if (!s.isFloor) {
            continue;
        }
        if (x >= s.geom.left() && x <= s.geom.right()) {
            float d = std::abs(static_cast<float>(s.geom.top()) - y);
            if (d < bestDist) {
                bestDist = d;
                best = &s;
            }
        }
    }
    return best;
}

float SnowPhysics::sampleSnowHeightAt(const SurfaceSnow &s, float x) const
{
    if (s.bins.empty()) {
        return 0.0f;
    }
    int idx = static_cast<int>((x - static_cast<float>(s.geom.left())) / SurfaceSnow::kBinWidth);
    if (idx < 0 || idx >= s.binCount()) {
        return 0.0f;
    }
    return s.bins[idx];
}

float SnowPhysics::sampleSurfaceTopYAt(const SurfaceSnow &s, float x) const
{
    float topY = static_cast<float>(s.geom.top());
    if (s.bins.empty()) {
        return topY;
    }
    int idx = std::clamp(static_cast<int>((x - static_cast<float>(s.geom.left())) / SurfaceSnow::kBinWidth),
                         0, s.binCount() - 1);
    if (idx < static_cast<int>(s.baseDrop.size())) {
        topY += s.baseDrop[idx];
    }
    if (idx < static_cast<int>(s.bounceY.size())) {
        topY -= s.bounceY[idx];
    }
    return topY;
}

void SnowPhysics::updateFlakes(float dt, const QRectF &virtualBounds,
                               const std::vector<WindowCollider> &colliders,
                               bool fullscreenActive)
{
    const float dirSign = (m_settings.flowDirection < 0) ? -1.0f : 1.0f;
    const float rad = m_settings.windDirectionDeg * (kPi / 180.0f);
    const float windX = m_settings.windSpeed * std::cos(rad);
    const float windY = m_settings.windSpeed * std::sin(rad);

    const float vLeft = static_cast<float>(virtualBounds.left());
    const float vRight = static_cast<float>(virtualBounds.right());
    const float vTop = static_cast<float>(virtualBounds.top());
    const float vBottom = static_cast<float>(virtualBounds.bottom());

    // Sort window surface indices top-to-bottom by stackingOrder so upper windows catch snow first
    std::vector<SurfaceSnow *> sortedSurfaces;
    sortedSurfaces.reserve(m_surfaces.size());
    for (auto &s : m_surfaces) {
        if (!s.isFloor) {
            sortedSurfaces.push_back(&s);
        }
    }
    std::sort(sortedSurfaces.begin(), sortedSurfaces.end(), [](const SurfaceSnow *a, const SurfaceSnow *b) {
        return a->stackingOrder > b->stackingOrder;
    });

    for (size_t i = 0; i < m_flakes.size(); ++i) {
        auto &f = m_flakes[i];
        if (!f.active) {
            continue;
        }

        // Gust + flutter
        const float gust = std::sin(m_time * 0.75f + f.y * 0.004f) * (0.22f * m_settings.windSpeed);
        const float targetVx = (windX + gust) * (0.65f + 0.45f * f.z)
                             + std::sin(m_time * f.flutterFreq + f.phase) * (24.0f + 10.0f * f.z);
        const float baseVertical = m_settings.fallSpeed * (0.55f + 0.65f * f.z);
        const float targetVy = dirSign * std::max(18.0f, baseVertical + dirSign * windY * 0.35f);

        // Air drag towards wind/terminal velocity
        const float drag = 2.4f;
        f.vx += (targetVx - f.vx) * std::min(1.0f, drag * dt);
        f.vy += (targetVy - f.vy) * std::min(1.0f, drag * dt);

        // Cursor wake repulsion
        if (m_hasCursor && m_settings.cursorWake > 0.01f) {
            float dx = f.x - static_cast<float>(m_cursorPos.x());
            float dy = f.y - static_cast<float>(m_cursorPos.y());
            float distSq = dx * dx + dy * dy;
            constexpr float wakeR = 72.0f;
            if (distSq < wakeR * wakeR && distSq > 1.0f) {
                float dist = std::sqrt(distSq);
                float falloff = 1.0f - dist / wakeR;
                float cursorSpeed = std::hypot(static_cast<float>(m_cursorVel.x()),
                                               static_cast<float>(m_cursorVel.y()));
                float impulse = (65.0f + cursorSpeed * 0.45f) * falloff * m_settings.cursorWake;
                f.vx += (dx / dist) * impulse * dt * 8.0f + static_cast<float>(m_cursorVel.x()) * falloff * 0.35f * dt * 8.0f;
                f.vy += (dy / dist) * impulse * dt * 8.0f + static_cast<float>(m_cursorVel.y()) * falloff * 0.35f * dt * 8.0f;
            }
        }

        const float prevY = f.y;
        f.x += f.vx * dt;
        f.y += f.vy * dt;
        f.rotation += f.rotSpeed * dt;

        // Horizontal wrap across virtual workspace
        if (f.x < vLeft - 24.0f) {
            f.x = vRight + 20.0f;
        } else if (f.x > vRight + 24.0f) {
            f.x = vLeft - 20.0f;
        }

        // Only Midground & Foreground flakes collide with window tops / dock
        bool landed = false;
        if (f.band != DepthBand::Background && f.vy > 0.0f) {
            const bool cancelBottom = m_settings.ignoreFocusedWindow && m_settings.cancelBottomSnow;
            for (SurfaceSnow *surf : sortedSurfaces) {
                if (m_settings.ignoreFocusedWindow && !surf->isDock && surf->isActive) {
                    continue;
                }
                if (cancelBottom && surf->isDock) {
                    continue;
                }
                const float sLeft = static_cast<float>(surf->geom.left());
                const float sRight = static_cast<float>(surf->geom.right());
                if (f.x < sLeft || f.x > sRight) {
                    continue;
                }
                const float sTop = sampleSurfaceTopYAt(*surf, f.x);
                const float snowH = sampleSnowHeightAt(*surf, f.x);
                const float hitY = sTop - snowH * 0.85f;
                if (prevY <= hitY + 4.0f && f.y >= hitY - 2.0f) {
                    // Depth-aware catch: back windows only catch deeper Z-slices where a
                    // higher-stacked window sits below them at f.x, so foreground windows
                    // and the dock below are never starved of snow.
                    float maxCatchZ = 0.90f;
                    if (!surf->isDock) {
                        int higherFrontCount = 0;
                        for (const auto &c : colliders) {
                            if (!c.isDock && c.stackingOrder > surf->stackingOrder &&
                                f.x >= c.geom.left() && f.x <= c.geom.right() &&
                                c.geom.bottom() > sTop + 1.0) {
                                ++higherFrontCount;
                            }
                        }
                        if (higherFrontCount == 0) {
                            maxCatchZ = 0.74f;
                        } else if (higherFrontCount == 1) {
                            maxCatchZ = 0.50f;
                        } else {
                            maxCatchZ = 0.42f;
                        }
                    }
                    if (f.z <= maxCatchZ &&
                        !isPointOccludedByHigherWindow(f.x, sTop, surf->stackingOrder, colliders)) {
                        int bin = static_cast<int>((f.x - sLeft) / SurfaceSnow::kBinWidth);
                        if (bin >= 0 && bin < surf->binCount()) {
                            float scale = 1.0f;
                            float maxCap = SurfaceSnow::kMaxThickness;
                            if (m_settings.reduceWindowSnow && !surf->isDock) {
                                scale = surf->isActive ? 0.80f : 0.88f;
                                maxCap = SurfaceSnow::kMaxThickness * scale;
                            }
                            float add = 0.85f * (0.6f + 0.4f * m_settings.flakeSize) * scale;
                            surf->bins[bin] = std::min(maxCap, surf->bins[bin] + add);
                            if (bin > 0) {
                                surf->bins[bin - 1] = std::min(maxCap, surf->bins[bin - 1] + add * 0.5f);
                            }
                            if (bin + 1 < surf->binCount()) {
                                surf->bins[bin + 1] = std::min(maxCap, surf->bins[bin + 1] + add * 0.5f);
                            }
                            landed = true;
                            f.active = false;
                            break;
                        }
                    }
                }
            }
        }

        if (landed) {
            continue;
        }

        // Floor collision (sides of dock vs Void mode; full floor when fullscreen covers dock)
        const bool allowFloorPile = !(m_settings.ignoreFocusedWindow && m_settings.cancelBottomSnow);
        if (allowFloorPile && f.band != DepthBand::Background && f.vy > 0.0f) {
            SurfaceSnow *floorSurf = findFloorForX(f.x, f.y);
            if (floorSurf && f.y >= static_cast<float>(floorSurf->geom.top()) - 50.0f) {
                // Check if this x is occupied by any visible bottom dock
                bool underDock = false;
                if (!fullscreenActive) {
                    for (const auto *surf : sortedSurfaces) {
                        if (surf->isDock && surf->geom.bottom() >= floorSurf->geom.top() - 100.0) {
                            const QRectF &fp = surf->footprintGeom.isNull() ? surf->geom : surf->footprintGeom;
                            if (f.x >= fp.left() && f.x <= fp.right()) {
                                underDock = true;
                                break;
                            }
                        }
                    }
                }

                if (m_settings.collectDockSides && !underDock) {
                    const float floorTop = static_cast<float>(floorSurf->geom.top());
                    const float snowH = sampleSnowHeightAt(*floorSurf, f.x);
                    const float hitY = floorTop - snowH * 0.85f;
                    if (f.y >= hitY - 1.5f) {
                        int bin = static_cast<int>((f.x - static_cast<float>(floorSurf->geom.left())) / SurfaceSnow::kBinWidth);
                        if (bin >= 0 && bin < floorSurf->binCount()) {
                            float add = 0.90f * (0.6f + 0.4f * m_settings.flakeSize);
                            floorSurf->bins[bin] = std::min(SurfaceSnow::kMaxThickness, floorSurf->bins[bin] + add);
                            if (bin > 0) {
                                floorSurf->bins[bin - 1] = std::min(SurfaceSnow::kMaxThickness, floorSurf->bins[bin - 1] + add * 0.5f);
                            }
                            if (bin + 1 < floorSurf->binCount()) {
                                floorSurf->bins[bin + 1] = std::min(SurfaceSnow::kMaxThickness, floorSurf->bins[bin + 1] + add * 0.5f);
                            }
                            f.active = false;
                            continue;
                        }
                    }
                }
            }
        }

        if (f.y > vBottom + 18.0f || f.y < vTop - 24.0f) {
            f.active = false;
        }
    }

    // Compact inactive flakes
    m_flakes.erase(std::remove_if(m_flakes.begin(), m_flakes.end(),
                                  [](const Snowflake &f) { return !f.active; }),
                   m_flakes.end());
}

void SnowPhysics::updateDockMagnificationBounce(float dt)
{
    if (m_surfaces.empty()) {
        return;
    }
    const float cx = static_cast<float>(m_cursorPos.x());
    const float cy = static_cast<float>(m_cursorPos.y());

    for (auto &s : m_surfaces) {
        if (!s.isDock || s.bins.empty()) {
            continue;
        }
        if (static_cast<int>(s.bounceY.size()) != s.binCount()) {
            s.bounceY.assign(s.binCount(), 0.0f);
            s.bounceVy.assign(s.binCount(), 0.0f);
        }

        const QRectF &fp = s.footprintGeom.isNull() ? s.geom : s.footprintGeom;
        const bool hoveringDock = m_hasCursor
            && cx >= static_cast<float>(fp.left()) - 8.0f
            && cx <= static_cast<float>(fp.right()) + 8.0f
            && cy >= static_cast<float>(s.geom.top()) - 38.0f
            && cy <= static_cast<float>(fp.bottom()) + 10.0f;

        const bool cursorMoved = hoveringDock && (!s.wasHovered || std::abs(cx - s.prevHoverX) > 4.0f);
        const float sLeft = static_cast<float>(s.geom.left());
        constexpr float kReach = 76.0f;

        for (int i = 0; i < s.binCount(); ++i) {
            const float bx = sLeft + (i + 0.5f) * SurfaceSnow::kBinWidth;
            const float dist = std::abs(bx - cx);
            float targetLift = 0.0f;

            if (hoveringDock && dist < kReach) {
                const float w = 0.5f * (1.0f + std::cos(kPi * dist / kReach));
                targetLift = 13.0f * w;

                if (cursorMoved) {
                    s.bounceVy[i] += w * 115.0f;

                    // Bounce/part snow right above the magnifying icon
                    if (s.bins[i] > 1.4f && rand01() < 0.18f * w && m_flakes.size() < kMaxFlakes) {
                        float pop = std::min(s.bins[i] * 0.22f, 0.45f);
                        s.bins[i] -= pop;
                        Snowflake f;
                        f.x = bx + randRange(-2.0f, 2.0f);
                        f.y = sampleSurfaceTopYAt(s, bx) - s.bins[i] - 2.0f;
                        f.vx = std::clamp((bx - cx) * 0.9f, -55.0f, 55.0f) + randRange(-22.0f, 22.0f);
                        f.vy = -randRange(38.0f, 95.0f);
                        f.z = randRange(0.76f, 0.96f);
                        f.band = DepthBand::Foreground;
                        f.radius = randRange(1.8f, 3.2f) * m_settings.flakeSize;
                        f.phase = randRange(0.0f, 2.0f * kPi);
                        f.flutterFreq = randRange(1.8f, 3.6f);
                        f.alpha = 0.88f;
                        f.rotation = randRange(0.0f, 2.0f * kPi);
                        f.rotSpeed = randRange(-2.0f, 2.0f);
                        m_flakes.push_back(f);
                    }

                    // Gently slide snow outward from the center of the magnified icon
                    if (s.bins[i] > 1.2f && dist > 3.0f) {
                        int outward = (bx < cx) ? (i - 1) : (i + 1);
                        if (outward >= 0 && outward < s.binCount()) {
                            float slide = std::min(s.bins[i] * 0.09f * w, 0.35f);
                            s.bins[i] -= slide;
                            s.bins[outward] = std::min(SurfaceSnow::kMaxThickness, s.bins[outward] + slide);
                        }
                    }
                }
            }

            const float accel = (targetLift - s.bounceY[i]) * 185.0f - s.bounceVy[i] * 13.5f;
            s.bounceVy[i] += accel * dt;
            s.bounceY[i] = std::clamp(s.bounceY[i] + s.bounceVy[i] * dt, -3.5f, 22.0f);
        }

        s.wasHovered = hoveringDock;
        if (hoveringDock) {
            s.prevHoverX = cx;
        }
    }
}

void SnowPhysics::updateSurfaceRelaxation(float dt, const std::vector<WindowCollider> &colliders, bool fullscreenActive)
{
    const float melt = m_settings.meltRate * 0.95f * dt;

    for (auto &s : m_surfaces) {
        if (s.bins.empty()) {
            continue;
        }

        // In Void mode or when bottom snow piling is cancelled, clear bottom snow
        const bool cancelBottom = m_settings.ignoreFocusedWindow && m_settings.cancelBottomSnow;
        if ((s.isFloor && !m_settings.collectDockSides) || (cancelBottom && (s.isFloor || s.isDock))) {
            for (int i = 0; i < s.binCount(); ++i) {
                if (s.bins[i] > 0.0f) {
                    s.bins[i] = std::max(0.0f, s.bins[i] - 60.0f * dt);
                }
            }
            continue;
        }

        // When ignoring focused window snow, clear bins on active window
        if (m_settings.ignoreFocusedWindow && !s.isFloor && !s.isDock && s.isActive) {
            std::fill(s.bins.begin(), s.bins.end(), 0.0f);
            continue;
        }

        // Melting
        if (melt > 0.0f) {
            for (float &h : s.bins) {
                h = std::max(0.0f, h - melt);
            }
        }

        // On floor surfaces, keep snow strictly on the sides of any visible bottom dock (never underneath it)
        std::vector<bool> blockedFloorBins;
        if (s.isFloor && !fullscreenActive) {
            blockedFloorBins.assign(s.bins.size(), false);
            const float sLeft = static_cast<float>(s.geom.left());
            const float floorTop = static_cast<float>(s.geom.top());
            for (const auto &c : colliders) {
                if (c.isDock && c.geom.bottom() >= floorTop - 100.0) {
                    const QRectF &fp = c.footprintGeom.isNull() ? c.geom : c.footprintGeom;
                    int b0 = std::max(0, static_cast<int>(std::floor((fp.left() - sLeft) / SurfaceSnow::kBinWidth)));
                    int b1 = std::min(s.binCount() - 1, static_cast<int>(std::floor((fp.right() - sLeft) / SurfaceSnow::kBinWidth)));
                    for (int b = b0; b <= b1; ++b) {
                        blockedFloorBins[b] = true;
                        s.bins[b] = 0.0f;
                    }
                }
            }
        }

        // If a higher window slides directly on top of an existing snow pile, push/shed covered snow
        if (!s.isFloor) {
            const float sTop = static_cast<float>(s.geom.top());
            const float sLeft = static_cast<float>(s.geom.left());
            for (int i = 0; i < s.binCount(); ++i) {
                if (s.bins[i] > 2.0f) {
                    float bx = sLeft + (i + 0.5f) * SurfaceSnow::kBinWidth;
                    if (isPointOccludedByHigherWindow(bx, sTop - 2.0f, s.stackingOrder, colliders)) {
                        s.bins[i] = std::max(0.0f, s.bins[i] - 28.0f * dt);
                    }
                }
            }
        }

        auto baseDropAt = [&](int idx) -> float {
            if (idx >= 0 && idx < static_cast<int>(s.baseDrop.size())) {
                return s.baseDrop[idx];
            }
            return 0.0f;
        };

        // Cellular avalanche / angle of repose along surface elevation (includes rounded dock curves)
        for (int pass = 0; pass < 2; ++pass) {
            for (int i = 0; i + 1 < s.binCount(); ++i) {
                if (!blockedFloorBins.empty() && (blockedFloorBins[i] || blockedFloorBins[i + 1])) {
                    continue;
                }
                const float elevA = s.bins[i] - baseDropAt(i);
                const float elevB = s.bins[i + 1] - baseDropAt(i + 1);
                const float diff = elevA - elevB;
                if (diff > kMaxAngleDropPerBin && s.bins[i] > 0.0f) {
                    float move = std::min(s.bins[i], (diff - kMaxAngleDropPerBin) * 0.44f);
                    s.bins[i] -= move;
                    s.bins[i + 1] += move;
                } else if (-diff > kMaxAngleDropPerBin && s.bins[i + 1] > 0.0f) {
                    float move = std::min(s.bins[i + 1], (-diff - kMaxAngleDropPerBin) * 0.44f);
                    s.bins[i + 1] -= move;
                    s.bins[i] += move;
                }
            }
        }

        // Slide & shed snow off curved dock corners and left/right window edges
        if (!s.isFloor) {
            const int n = s.binCount();
            const float sLeft = static_cast<float>(s.geom.left());
            const float sTop = static_cast<float>(s.geom.top());

            for (int i = 0; i < n; ++i) {
                const float drop = baseDropAt(i);
                const bool isExtremeEdge = (i == 0 || i == n - 1);
                if (!isExtremeEdge && drop <= 2.5f) {
                    continue;
                }
                const float maxHold = (drop > 6.0f) ? 1.2f : ((drop > 2.5f) ? 2.6f : kEdgeMaxHeight);
                if (s.bins[i] > maxHold) {
                    const float spill = s.bins[i] - maxHold;
                    s.bins[i] = maxHold;
                    if (spill > 0.35f && m_flakes.size() < kMaxFlakes) {
                        if (m_settings.reduceWindowSnow && !s.isDock && rand01() < (s.isActive ? 0.20f : 0.12f)) {
                            continue;
                        }
                        const float bx = sLeft + (i + 0.5f) * SurfaceSnow::kBinWidth;
                        const float outDir = (i < n / 2) ? -1.0f : 1.0f;
                        Snowflake f;
                        f.x = bx + outDir * 2.0f;
                        f.y = sTop + drop - 1.0f;
                        f.vx = outDir * randRange(16.0f, 42.0f);
                        f.vy = randRange(22.0f, 65.0f);
                        f.z = randRange(0.75f, 0.94f);
                        f.band = DepthBand::Foreground;
                        f.radius = randRange(1.8f, 3.3f) * m_settings.flakeSize;
                        f.phase = randRange(0.0f, 2.0f * kPi);
                        f.flutterFreq = randRange(1.5f, 3.4f);
                        f.alpha = 0.88f;
                        f.rotation = randRange(0.0f, 2.0f * kPi);
                        f.rotSpeed = randRange(-2.0f, 2.0f);
                        m_flakes.push_back(f);
                    }
                }
            }
        }
    }
}

float SnowPhysics::scoopSnowAt(float x, float y, float radius, float amount)
{
    float scooped = 0.0f;
    for (auto &s : m_surfaces) {
        if (s.isFloor && !m_settings.collectDockSides) {
            continue;
        }
        if (x < s.geom.left() - radius || x > s.geom.right() + radius) {
            continue;
        }
        float topY = static_cast<float>(s.geom.top());
        if (std::abs(y - topY) > radius + SurfaceSnow::kMaxThickness) {
            continue;
        }
        int minBin = std::max(0, static_cast<int>((x - radius - static_cast<float>(s.geom.left())) / SurfaceSnow::kBinWidth));
        int maxBin = std::min(s.binCount() - 1, static_cast<int>((x + radius - static_cast<float>(s.geom.left())) / SurfaceSnow::kBinWidth));
        for (int b = minBin; b <= maxBin; ++b) {
            float take = std::min(s.bins[b], amount);
            if (take > 0.0f) {
                s.bins[b] -= take;
                scooped += take;
            }
        }
    }
    return scooped;
}

void SnowPhysics::updateCursor(const QPointF &pos, float dt)
{
    m_cursorRollCooldown = std::max(0.0f, m_cursorRollCooldown - dt);

    if (!m_hasCursor) {
        m_cursorPos = pos;
        m_prevCursorPos = pos;
        m_hasCursor = true;
        return;
    }
    m_prevCursorPos = m_cursorPos;
    m_cursorPos = pos;
    float safeDt = std::max(dt, 0.001f);
    QPointF instantVel = (m_cursorPos - m_prevCursorPos) / safeDt;
    m_cursorVel = m_cursorVel * 0.65 + instantVel * 0.35;

    float speed = std::hypot(static_cast<float>(m_cursorVel.x()), static_cast<float>(m_cursorVel.y()));
    float cx = static_cast<float>(pos.x());
    float cy = static_cast<float>(pos.y());

    // Gentle cursor graze kicks up snow puffs from piled surfaces
    if (speed > 180.0f && m_settings.cursorWake > 0.05f && rand01() < 0.45f) {
        for (auto &s : m_surfaces) {
            if (cx >= s.geom.left() && cx <= s.geom.right()) {
                float h = sampleSnowHeightAt(s, cx);
                float surfY = sampleSurfaceTopYAt(s, cx) - h;
                if (h > 2.5f && std::abs(cy - surfY) < 16.0f) {
                    int bin = static_cast<int>((cx - static_cast<float>(s.geom.left())) / SurfaceSnow::kBinWidth);
                    if (bin >= 0 && bin < s.binCount()) {
                        float kicked = std::min(s.bins[bin] * 0.25f, 1.8f);
                        s.bins[bin] -= kicked;
                        spawnBurst(cx, surfY, 2, 0.5f * m_settings.cursorWake);
                    }
                    break;
                }
            }
        }
    }

    // Moving cursor through piling snow (on bottom floor OR above any window) forms round snowballs!
    if (m_grabbedBallIdx < 0 && !m_bulldozer.grabbed && !m_settings.sculptMode && speed > 70.0f) {
        bool inSnowPile = false;
        for (auto &s : m_surfaces) {
            if (s.isFloor && (!m_settings.collectDockSides || (m_settings.ignoreFocusedWindow && m_settings.cancelBottomSnow))) {
                continue;
            }
            if (m_settings.ignoreFocusedWindow && !s.isFloor && !s.isDock && s.isActive) {
                continue;
            }
            if (m_settings.ignoreFocusedWindow && m_settings.cancelBottomSnow && s.isDock) {
                continue;
            }
            if (cx < s.geom.left() + 8.0 || cx > s.geom.right() - 8.0) {
                continue;
            }
            const float h = sampleSnowHeightAt(s, cx);
            const float topY = sampleSurfaceTopYAt(s, cx);
            const float snowTop = topY - h;
            if (h >= 3.2f && cy >= snowTop - 16.0f && cy <= topY + 14.0f) {
                inSnowPile = true;
                if (m_cursorRollWindow != s.window || m_cursorRollIsFloor != s.isFloor) {
                    m_cursorRollWindow = s.window;
                    m_cursorRollIsFloor = s.isFloor;
                    m_cursorRollAccum = 0.0f;
                }
                const float moveDist = static_cast<float>(std::hypot(m_cursorPos.x() - m_prevCursorPos.x(),
                                                                      m_cursorPos.y() - m_prevCursorPos.y()));
                m_cursorRollAccum += moveDist * 0.14f;

                if (m_cursorRollAccum >= 13.0f && m_cursorRollCooldown <= 0.0f) {
                    // If near an existing unstacked snowball on this surface, roll it bigger; else form a new round snowball
                    Snowball *nearBall = nullptr;
                    for (auto &b : m_snowballs) {
                        if (!b.grabbed && b.attachedWindow == s.window && std::hypot(cx - b.x, topY - b.y) <= 32.0f) {
                            nearBall = &b;
                            break;
                        }
                    }
                    if (nearBall) {
                        float scooped = scoopSnowAt(cx, topY, 16.0f, 1.5f);
                        nearBall->radius = std::min(24.0f, nearBall->radius + std::max(0.8f, scooped * 0.12f));
                        if (nearBall->localY > -nearBall->radius) {
                            nearBall->localY = -nearBall->radius + 1.5f;
                        }
                        m_cursorRollAccum = 0.0f;
                        m_cursorRollCooldown = 0.25f;
                    } else if (m_snowballs.size() < 14) {
                        float scooped = scoopSnowAt(cx, topY, 16.0f, 2.2f);
                        Snowball nb;
                        nb.radius = std::clamp(8.5f + scooped * 0.22f, 9.5f, 16.5f);
                        nb.x = cx;
                        nb.y = topY - nb.radius + 1.5f;
                        nb.vx = std::clamp(static_cast<float>(m_cursorVel.x()) * 0.10f, -45.0f, 45.0f);
                        nb.vy = 0.0f;
                        nb.grounded = true;
                        nb.attachedWindow = s.window;
                        nb.localX = cx - static_cast<float>(s.geom.left());
                        nb.localY = topY - static_cast<float>(s.geom.top()) - nb.radius + 1.5f;
                        m_snowballs.push_back(nb);
                        m_cursorRollAccum = 0.0f;
                        m_cursorRollCooldown = 0.38f;
                    }
                }
                break;
            }
        }
        if (!inSnowPile) {
            m_cursorRollAccum = std::max(0.0f, m_cursorRollAccum - 25.0f * dt);
        }
    }
}

void SnowPhysics::depositSnowPileAt(SurfaceSnow &s, float x, float radius, float totalMass)
{
    if (s.bins.empty() || totalMass <= 0.0f) {
        return;
    }
    const float left = static_cast<float>(s.geom.left());
    const int minB = std::max(0, static_cast<int>((x - radius - left) / SurfaceSnow::kBinWidth));
    const int maxB = std::min(s.binCount() - 1, static_cast<int>((x + radius - left) / SurfaceSnow::kBinWidth));
    if (minB > maxB) {
        return;
    }
    float weightSum = 0.0f;
    for (int b = minB; b <= maxB; ++b) {
        float bx = left + (b + 0.5f) * SurfaceSnow::kBinWidth;
        float t = std::max(0.0f, 1.0f - std::abs(bx - x) / std::max(radius, 1.0f));
        weightSum += t * t;
    }
    if (weightSum <= 0.001f) {
        return;
    }
    for (int b = minB; b <= maxB; ++b) {
        float bx = left + (b + 0.5f) * SurfaceSnow::kBinWidth;
        float t = std::max(0.0f, 1.0f - std::abs(bx - x) / std::max(radius, 1.0f));
        float add = totalMass * (t * t) / weightSum;
        s.bins[b] = std::min(SurfaceSnow::kMaxThickness, s.bins[b] + add);
    }
}

bool SnowPhysics::tryGrabInteractiveItem(const QPointF &pos)
{
    if (!m_settings.enabled) {
        return false;
    }
    const float px = static_cast<float>(pos.x());
    const float py = static_cast<float>(pos.y());

    // 1. Check bulldozer hitbox first
    if (m_bulldozer.active) {
        if (std::abs(px - m_bulldozer.x) <= m_bulldozer.width * 0.65f &&
            py >= m_bulldozer.y - m_bulldozer.height - 8.0f &&
            py <= m_bulldozer.y + 8.0f) {
            m_bulldozer.grabbed = true;
            m_bulldozer.grabOffsetX = m_bulldozer.x - px;
            m_bulldozer.grabOffsetY = m_bulldozer.y - py;
            m_bulldozer.attachedWindow = nullptr;
            m_bulldozer.onDock = false;
            m_bulldozer.hasTarget = false;
            m_bulldozer.vy = 0.0f;
            m_grabLastPos = pos;
            return true;
        }
    }

    // 2. Check existing snowmen (grab & drag anywhere!)
    for (int i = static_cast<int>(m_snowmen.size()) - 1; i >= 0; --i) {
        auto &sm = m_snowmen[i];
        const float totalH = sm.baseR * 1.72f + sm.midR * 1.48f + sm.headR * 2.0f;
        if (std::abs(px - sm.x) <= sm.baseR * 1.35f &&
            py >= sm.y - totalH - 10.0f &&
            py <= sm.y + 8.0f) {
            sm.grabbed = true;
            sm.attachedWindow = nullptr;
            sm.onFloor = false;
            sm.sinking = false;
            sm.sinkDepth = 0.0f;
            sm.vy = 0.0f;
            sm.vx = 0.0f;
            sm.peakY = sm.y;
            sm.grabOffsetX = sm.x - px;
            sm.grabOffsetY = sm.y - py;
            m_grabbedSnowmanIdx = i;
            m_grabLastPos = pos;
            return true;
        }
    }

    // 3. Check existing snowballs
    for (int i = static_cast<int>(m_snowballs.size()) - 1; i >= 0; --i) {
        auto &b = m_snowballs[i];
        if (std::hypot(px - b.x, py - b.y) <= b.radius + 12.0f) {
            b.grabbed = true;
            b.grounded = false;
            b.attachedWindow = nullptr;
            b.peakY = b.y;
            m_grabbedBallIdx = i;
            m_grabLastPos = pos;
            return true;
        }
    }

    return false;
}

void SnowPhysics::moveInteractiveGrab(const QPointF &pos)
{
    if (m_bulldozer.grabbed) {
        const float px = static_cast<float>(pos.x());
        const float py = static_cast<float>(pos.y());
        const float dx = px - static_cast<float>(m_grabLastPos.x());
        m_bulldozer.x = px + m_bulldozer.grabOffsetX;
        m_bulldozer.y = py + m_bulldozer.grabOffsetY;
        m_bulldozer.vx = std::clamp(dx * 35.0f, -240.0f, 240.0f);
        if (std::abs(dx) > 2.5f) {
            m_bulldozer.direction = (dx > 0.0f) ? 1.0f : -1.0f;
        }
        m_bulldozer.pitchAngle = std::clamp(-m_bulldozer.vx * 0.0014f, -0.35f, 0.35f);
        m_grabLastPos = pos;
        return;
    }

    if (m_grabbedSnowmanIdx >= 0 && m_grabbedSnowmanIdx < static_cast<int>(m_snowmen.size())) {
        auto &sm = m_snowmen[m_grabbedSnowmanIdx];
        const float px = static_cast<float>(pos.x());
        const float py = static_cast<float>(pos.y());
        const float dx = px - static_cast<float>(m_grabLastPos.x());
        sm.x = px + sm.grabOffsetX;
        sm.y = py + sm.grabOffsetY;
        sm.peakY = std::min(sm.peakY, sm.y);
        sm.wobbleAngle = std::clamp(-dx * 0.015f, -0.28f, 0.28f);
        m_grabLastPos = pos;
        return;
    }

    if (m_grabbedBallIdx >= 0) {
        onPointerMove(pos);
    }
}

void SnowPhysics::releaseInteractiveGrab(const QPointF &pos)
{
    if (m_bulldozer.grabbed) {
        m_bulldozer.grabbed = false;
        m_bulldozer.x = static_cast<float>(pos.x()) + m_bulldozer.grabOffsetX;
        m_bulldozer.y = static_cast<float>(pos.y()) + m_bulldozer.grabOffsetY;
        m_bulldozer.vx = std::clamp(static_cast<float>(m_cursorVel.x()) * 0.30f, -220.0f, 220.0f);
        m_bulldozer.vy = std::clamp(static_cast<float>(m_cursorVel.y()) * 0.30f, -180.0f, 180.0f);
        m_bulldozer.mode = DozerMode::Falling;
        m_bulldozer.onDock = false;
        m_bulldozer.attachedWindow = nullptr;
        m_bulldozer.hasTarget = false;
        return;
    }

    if (m_grabbedSnowmanIdx >= 0 && m_grabbedSnowmanIdx < static_cast<int>(m_snowmen.size())) {
        auto &sm = m_snowmen[m_grabbedSnowmanIdx];
        sm.grabbed = false;
        sm.x = static_cast<float>(pos.x()) + sm.grabOffsetX;
        sm.y = static_cast<float>(pos.y()) + sm.grabOffsetY;
        sm.peakY = sm.y;
        sm.vx = std::clamp(static_cast<float>(m_cursorVel.x()) * 0.22f, -200.0f, 200.0f);
        sm.vy = std::clamp(static_cast<float>(m_cursorVel.y()) * 0.22f, -160.0f, 200.0f);
        m_grabbedSnowmanIdx = -1;
        return;
    }

    if (m_grabbedBallIdx >= 0) {
        onPointerUp(pos, Qt::LeftButton);
    }
}

bool SnowPhysics::hasInteractiveGrab() const
{
    return m_bulldozer.grabbed
        || (m_grabbedSnowmanIdx >= 0 && m_grabbedSnowmanIdx < static_cast<int>(m_snowmen.size()))
        || (m_grabbedBallIdx >= 0 && m_grabbedBallIdx < static_cast<int>(m_snowballs.size()));
}

bool SnowPhysics::onPointerDown(const QPointF &pos, Qt::MouseButton button)
{
    if (!(m_settings.sculptMode || m_tempSculpt) || !m_settings.enabled) {
        return false;
    }

    const float px = static_cast<float>(pos.x());
    const float py = static_cast<float>(pos.y());

    // Right click in Sculpt Mode removes nearby snowman or snowball
    if (button == Qt::RightButton) {
        for (int i = static_cast<int>(m_snowmen.size()) - 1; i >= 0; --i) {
            const auto &sm = m_snowmen[i];
            if (std::abs(px - sm.x) <= sm.baseR * 1.4f && py >= sm.y - (sm.baseR * 2 + sm.midR * 2 + sm.headR * 2) - 12.0f && py <= sm.y + 12.0f) {
                spawnBurst(sm.x, sm.y - sm.baseR, 30, 1.3f);
                m_snowmen.erase(m_snowmen.begin() + i);
                return true;
            }
        }
        for (int i = static_cast<int>(m_snowballs.size()) - 1; i >= 0; --i) {
            const auto &b = m_snowballs[i];
            if (std::hypot(px - b.x, py - b.y) <= b.radius + 10.0f) {
                spawnBurst(b.x, b.y, 14, 1.0f);
                m_snowballs.erase(m_snowballs.begin() + i);
                return true;
            }
        }
        return false;
    }

    if (button != Qt::LeftButton) {
        return false;
    }

    // 0. Check if clicking a standing Christmas tree to chop it down
    if (tryCutTreeAt(pos)) {
        return true;
    }

    // 1. Check if grabbing the bulldozer, snowman, or an existing snowball
    if (tryGrabInteractiveItem(pos)) {
        return true;
    }

    // 2. Otherwise start a new rolling snowball (scoops snow as you drag!)
    float initialScoop = scoopSnowAt(px, py, 26.0f, 3.0f);
    Snowball nb;
    nb.x = px;
    nb.y = py;
    nb.peakY = py;
    nb.radius = (initialScoop > 0.5f) ? std::clamp(8.0f + initialScoop * 0.45f, 8.0f, 18.0f) : 9.0f;
    nb.grabbed = true;
    m_snowballs.push_back(nb);
    m_grabbedBallIdx = static_cast<int>(m_snowballs.size()) - 1;
    m_grabLastPos = pos;
    return true;
}

void SnowPhysics::onPointerMove(const QPointF &pos)
{
    if (m_bulldozer.grabbed || m_grabbedSnowmanIdx >= 0) {
        moveInteractiveGrab(pos);
        return;
    }
    if (m_grabbedBallIdx < 0 || m_grabbedBallIdx >= static_cast<int>(m_snowballs.size())) {
        return;
    }
    auto &b = m_snowballs[m_grabbedBallIdx];
    const float px = static_cast<float>(pos.x());
    const float py = static_cast<float>(pos.y());
    const float dx = px - static_cast<float>(m_grabLastPos.x());
    const float dy = py - static_cast<float>(m_grabLastPos.y());
    const float moveDist = std::hypot(dx, dy);

    b.x = px;
    b.y = py;
    b.peakY = std::min(b.peakY, py);
    b.rotation += dx * 0.06f;

    if (moveDist > 2.0f) {
        // Scoop snow along drag path to grow the snowball!
        float scooped = scoopSnowAt(px, py + b.radius * 0.4f, b.radius + 14.0f, 2.2f);
        if (scooped > 0.1f) {
            b.radius = std::min(30.0f, b.radius + scooped * 0.16f);
        } else {
            // Even rolling lightly packs ambient snow slowly
            b.radius = std::min(26.0f, b.radius + moveDist * 0.008f);
        }
    }
    m_grabLastPos = pos;
}

void SnowPhysics::onPointerUp(const QPointF &pos, Qt::MouseButton button)
{
    if (button != Qt::LeftButton) {
        return;
    }
    if (m_bulldozer.grabbed || m_grabbedSnowmanIdx >= 0) {
        releaseInteractiveGrab(pos);
        return;
    }
    if (m_grabbedBallIdx < 0 || m_grabbedBallIdx >= static_cast<int>(m_snowballs.size())) {
        return;
    }
    auto &b = m_snowballs[m_grabbedBallIdx];
    b.grabbed = false;
    b.x = static_cast<float>(pos.x());
    b.y = static_cast<float>(pos.y());
    b.peakY = b.y;
    b.vx = std::clamp(static_cast<float>(m_cursorVel.x()) * 0.25f, -260.0f, 260.0f);
    b.vy = std::clamp(static_cast<float>(m_cursorVel.y()) * 0.25f, -260.0f, 260.0f);
    m_grabbedBallIdx = -1;
}

void SnowPhysics::updateSnowballs(float dt, const QRectF &virtualBounds,
                                  const std::vector<WindowCollider> &colliders)
{
    const float vBottom = static_cast<float>(virtualBounds.bottom());

    for (size_t i = 0; i < m_snowballs.size(); ++i) {
        auto &b = m_snowballs[i];
        if (b.grabbed) {
            continue;
        }

        if (b.attachedWindow) {
            const SurfaceSnow *surf = surfaceForWindow(b.attachedWindow);
            if (surf) {
                b.x = static_cast<float>(surf->geom.left()) + b.localX;
                b.y = static_cast<float>(surf->geom.top()) + b.localY;
                // Fall off if rolled off edge or window moved quickly
                if (b.x < surf->geom.left() - b.radius * 0.3f || b.x > surf->geom.right() + b.radius * 0.3f || surf->vy > 260.0f) {
                    b.attachedWindow = nullptr;
                    b.grounded = false;
                }
                continue;
            } else {
                b.attachedWindow = nullptr;
                b.grounded = false;
            }
        }

        if (b.grounded && !b.attachedWindow) {
            bool onBall = false;
            for (size_t j = 0; j < m_snowballs.size(); ++j) {
                if (j == i || m_snowballs[j].grabbed || !m_snowballs[j].grounded) {
                    continue;
                }
                const auto &other = m_snowballs[j];
                if (std::abs(b.x - other.x) <= (b.radius + other.radius) * 0.95f &&
                    std::abs((b.y + b.radius) - (other.y - other.radius)) <= b.radius * 0.6f + 6.0f) {
                    onBall = true;
                    break;
                }
            }
            const bool onFloor = (b.y + b.radius >= vBottom - 4.0f);
            if (onBall || onFloor) {
                if (!onBall && onFloor) {
                    b.y = vBottom - b.radius + 1.0f;
                }
                if (std::abs(b.vx) > 0.5f) {
                    b.vx *= std::max(0.0f, 1.0f - 4.5f * dt);
                    b.x = std::clamp(b.x + b.vx * dt,
                                     static_cast<float>(virtualBounds.left()) + b.radius,
                                     static_cast<float>(virtualBounds.right()) - b.radius);
                    b.rotation += b.vx * dt * 0.04f;
                } else {
                    b.vx = 0.0f;
                }
                b.vy = 0.0f;
                b.peakY = b.y;
                continue;
            }
            b.grounded = false;
        }

        b.vy += kGravity * dt;
        b.vx *= std::max(0.0f, 1.0f - 1.5f * dt);
        const float prevBottom = b.y + b.radius;
        b.x += b.vx * dt;
        b.y += b.vy * dt;
        b.peakY = std::min(b.peakY, b.y);
        b.rotation += b.vx * dt * 0.04f;

        // Stack cleanly on top of another grounded snowball (floor OR window!)
        if (b.vy >= 0.0f) {
            for (size_t j = 0; j < m_snowballs.size(); ++j) {
                if (j == i) {
                    continue;
                }
                const auto &other = m_snowballs[j];
                if (other.grabbed || !other.grounded) {
                    continue;
                }
                const float otherTop = other.y - other.radius;
                if (std::abs(b.x - other.x) <= (b.radius + other.radius) * 0.90f &&
                    prevBottom <= otherTop + 12.0f &&
                    b.y + b.radius >= otherTop - 2.0f) {
                    b.x = other.x;
                    b.y = other.y - other.radius - b.radius * 0.78f;
                    b.vy = 0.0f;
                    b.vx = 0.0f;
                    b.grounded = true;
                    b.attachedWindow = other.attachedWindow;
                    b.localX = other.localX;
                    b.localY = other.localY - other.radius - b.radius * 0.78f;
                    break;
                }
            }
        }

        // Land or shatter on window/dock tops (sorted frontmost-first)
        if (!b.grounded && b.vy > 0.0f) {
            for (int ci = static_cast<int>(colliders.size()) - 1; ci >= 0; --ci) {
                const auto &c = colliders[ci];
                if (b.x >= c.geom.left() && b.x <= c.geom.right()) {
                    float topY = static_cast<float>(c.geom.top());
                    if (prevBottom <= topY + 6.0f && b.y + b.radius >= topY) {
                        const float fallDist = (topY - b.radius) - b.peakY;
                        if (fallDist >= 110.0f || b.vy >= 230.0f) {
                            // Dropped from high up -> shatter on window/dock and spread snow!
                            for (auto &surf : m_surfaces) {
                                if (!surf.isFloor && surf.window == c.window) {
                                    depositSnowPileAt(surf, b.x, b.radius * 2.6f, b.radius * 4.5f);
                                    break;
                                }
                            }
                            spawnBurst(b.x, topY - 4.0f, std::clamp(static_cast<int>(b.radius * 1.8f), 14, 34), 1.35f);
                            b.radius = -1.0f;
                        } else {
                            b.y = topY - b.radius + 1.5f;
                            b.vy = 0.0f;
                            b.vx *= 0.4f;
                            b.grounded = true;
                            b.attachedWindow = c.window;
                            b.localX = b.x - static_cast<float>(c.geom.left());
                            b.localY = -b.radius + 1.5f;
                        }
                        break;
                    }
                }
            }
        }

        // Land or shatter on floor (if collectDockSides is enabled)
        if (b.radius > 0.0f && !b.grounded && b.y + b.radius >= vBottom) {
            if (m_settings.collectDockSides) {
                const float fallDist = (vBottom - b.radius) - b.peakY;
                if (fallDist >= 130.0f || b.vy >= 250.0f) {
                    if (SurfaceSnow *fs = findFloorForX(b.x, vBottom)) {
                        depositSnowPileAt(*fs, b.x, b.radius * 2.6f, b.radius * 4.5f);
                    }
                    spawnBurst(b.x, vBottom - 4.0f, std::clamp(static_cast<int>(b.radius * 1.8f), 14, 34), 1.35f);
                    b.radius = -1.0f;
                } else {
                    b.y = vBottom - b.radius + 1.0f;
                    b.vy = 0.0f;
                    b.vx *= 0.5f;
                    b.grounded = true;
                }
            } else if (b.y - b.radius > vBottom + 30.0f) {
                // Fell into void
                b.radius = -1.0f;
            }
        }
    }

    m_snowballs.erase(std::remove_if(m_snowballs.begin(), m_snowballs.end(),
                                     [](const Snowball &b) { return b.radius < 0.0f; }),
                      m_snowballs.end());

    tryMergeSnowballsIntoSnowman();
}

void SnowPhysics::tryMergeSnowballsIntoSnowman()
{
    if (m_snowballs.size() < 3) {
        return;
    }

    auto touches = [](const Snowball &a, const Snowball &b) -> bool {
        const float dx = std::abs(a.x - b.x);
        const float dy = std::abs(a.y - b.y);
        const float rSum = a.radius + b.radius;
        return dx <= rSum * 1.15f && dy <= rSum + 12.0f;
    };

    const size_t n = m_snowballs.size();
    for (size_t i = 0; i < n; ++i) {
        if (m_snowballs[i].grabbed) {
            continue;
        }
        for (size_t j = i + 1; j < n; ++j) {
            if (m_snowballs[j].grabbed) {
                continue;
            }
            for (size_t k = j + 1; k < n; ++k) {
                if (m_snowballs[k].grabbed) {
                    continue;
                }
                const auto &a = m_snowballs[i];
                const auto &b = m_snowballs[j];
                const auto &c = m_snowballs[k];
                if (!a.grounded && !b.grounded && !c.grounded) {
                    continue;
                }
                // Connected cluster of 3 snowballs stacked/joined together
                const bool ab = touches(a, b);
                const bool bc = touches(b, c);
                const bool ac = touches(a, c);
                if ((ab && bc) || (ab && ac) || (bc && ac)) {
                    std::array<const Snowball *, 3> ordered = {&a, &b, &c};
                    std::sort(ordered.begin(), ordered.end(), [](const Snowball *p, const Snowball *q) {
                        return p->y > q->y; // largest y = bottom
                    });
                    const Snowball &bottom = *ordered[0];
                    const Snowball &mid = *ordered[1];
                    const Snowball &top = *ordered[2];

                    Snowman sm;
                    sm.baseR = std::clamp(std::max(bottom.radius, 14.0f), 14.0f, 26.0f);
                    sm.midR = std::clamp(std::min(mid.radius, sm.baseR * 0.80f), 10.5f, sm.baseR * 0.80f);
                    sm.headR = std::clamp(std::min(top.radius, sm.midR * 0.78f), 8.0f, sm.midR * 0.78f);
                    sm.x = bottom.x;
                    sm.y = bottom.y + bottom.radius;
                    sm.attachedWindow = bottom.attachedWindow;
                    sm.localX = bottom.localX;
                    sm.onFloor = (bottom.attachedWindow == nullptr);
                    sm.facing = (m_cursorPos.x() >= sm.x) ? 1.0f : -1.0f;
                    sm.wobbleVel = 3.8f;
                    m_snowmen.push_back(sm);

                    spawnBurst(sm.x, sm.y - sm.baseR * 1.8f, 22, 0.9f);

                    // Erase largest index first
                    m_snowballs.erase(m_snowballs.begin() + static_cast<long>(k));
                    m_snowballs.erase(m_snowballs.begin() + static_cast<long>(j));
                    m_snowballs.erase(m_snowballs.begin() + static_cast<long>(i));
                    m_grabbedBallIdx = -1;
                    return;
                }
            }
        }
    }
}

void SnowPhysics::updateSnowmen(float dt, const QRectF &virtualBounds,
                                  const std::vector<WindowCollider> &colliders)
{
    const float vBottom = static_cast<float>(virtualBounds.bottom());
    const float rad = m_settings.windDirectionDeg * (kPi / 180.0f);
    const float windPush = (m_settings.windSpeed * std::cos(rad)) * 0.0012f;

    for (int idx = static_cast<int>(m_snowmen.size()) - 1; idx >= 0; --idx) {
        auto &sm = m_snowmen[idx];
        if (sm.grabbed) {
            continue;
        }

        if (sm.sinking) {
            sm.sinkDepth += 38.0f * dt;
            if (rand01() < 0.25f) {
                spawnBurst(sm.x + randRange(-sm.baseR * 0.5f, sm.baseR * 0.5f), sm.y - 2.0f, 1, 0.35f);
            }
            const float fullH = sm.baseR * 1.72f + sm.midR * 1.48f + sm.headR * 2.2f + 10.0f;
            if (sm.sinkDepth >= fullH) {
                m_snowmen.erase(m_snowmen.begin() + idx);
                if (m_grabbedSnowmanIdx > idx) {
                    --m_grabbedSnowmanIdx;
                }
            }
            continue;
        }

        if (sm.attachedWindow) {
            const SurfaceSnow *surf = surfaceForWindow(sm.attachedWindow);
            if (surf) {
                sm.x = static_cast<float>(surf->geom.left()) + sm.localX;
                sm.y = static_cast<float>(surf->geom.top()) + 1.5f;
                if (sm.x < surf->geom.left() || sm.x > surf->geom.right()) {
                    sm.attachedWindow = nullptr;
                    sm.onFloor = false;
                    sm.peakY = sm.y;
                }
            } else {
                sm.attachedWindow = nullptr;
                sm.onFloor = false;
                sm.peakY = sm.y;
            }
        } else if (!sm.onFloor) {
            sm.vy += kGravity * dt;
            sm.vx *= std::max(0.0f, 1.0f - 1.2f * dt);
            const float prevY = sm.y;
            sm.x += sm.vx * dt;
            sm.y += sm.vy * dt;
            sm.peakY = std::min(sm.peakY, sm.y);

            // Check landing / shatter on window or dock tops
            bool handled = false;
            if (sm.vy > 0.0f) {
                for (int ci = static_cast<int>(colliders.size()) - 1; ci >= 0; --ci) {
                    const auto &c = colliders[ci];
                    if (sm.x >= c.geom.left() && sm.x <= c.geom.right()) {
                        const float topY = static_cast<float>(c.geom.top());
                        if (prevY <= topY + 8.0f && sm.y >= topY) {
                            const float fallDist = topY - sm.peakY;
                            if (fallDist >= 120.0f || sm.vy >= 240.0f) {
                                // High fall on window/dock -> snowman shatters, spreads snow, and leaves Santa cap behind!
                                for (auto &surf : m_surfaces) {
                                    if (!surf.isFloor && surf.window == c.window) {
                                        depositSnowPileAt(surf, sm.x, sm.baseR * 2.5f, sm.baseR * 6.0f);
                                        break;
                                    }
                                }
                                spawnBurst(sm.x, topY - sm.baseR * 0.8f, 34, 1.4f);

                                DroppedCap cap;
                                cap.x = sm.x;
                                cap.y = topY - 1.0f;
                                cap.vx = randRange(-25.0f, 25.0f);
                                cap.vy = -30.0f;
                                cap.angle = randRange(-0.22f, 0.22f);
                                cap.radius = sm.headR;
                                cap.facing = sm.facing;
                                cap.attachedWindow = c.window;
                                cap.localX = sm.x - static_cast<float>(c.geom.left());
                                cap.grounded = true;
                                m_droppedCaps.push_back(cap);

                                m_snowmen.erase(m_snowmen.begin() + idx);
                                if (m_grabbedSnowmanIdx > idx) {
                                    --m_grabbedSnowmanIdx;
                                }
                                handled = true;
                            } else {
                                sm.y = topY + 1.5f;
                                sm.vy = 0.0f;
                                sm.vx = 0.0f;
                                sm.attachedWindow = c.window;
                                sm.localX = sm.x - static_cast<float>(c.geom.left());
                                sm.wobbleVel = 4.5f;
                            }
                            break;
                        }
                    }
                }
            }
            if (handled) {
                continue;
            }

            // Bottom screen floor: sink down into the bottom snow!
            if (!sm.attachedWindow && sm.y >= vBottom) {
                const float fallDist = vBottom - sm.peakY;
                sm.y = vBottom;
                sm.vy = 0.0f;
                sm.vx = 0.0f;
                sm.onFloor = true;
                if (fallDist >= 75.0f || !m_settings.collectDockSides) {
                    sm.sinking = true;
                    sm.sinkDepth = 0.0f;
                    spawnBurst(sm.x, vBottom - 4.0f, 16, 0.8f);
                }
            }
        }

        // Spring-damper wobble in the wind
        float targetAngle = std::clamp(windPush, -0.18f, 0.18f);
        float accel = (targetAngle - sm.wobbleAngle) * 38.0f - sm.wobbleVel * 5.2f;
        sm.wobbleVel += accel * dt;
        sm.wobbleAngle += sm.wobbleVel * dt;
    }

    m_snowmen.erase(std::remove_if(m_snowmen.begin(), m_snowmen.end(),
                                   [vBottom](const Snowman &sm) { return !sm.grabbed && sm.y > vBottom + 120.0f; }),
                    m_snowmen.end());
}

void SnowPhysics::updateDroppedCaps(float dt, const QRectF &virtualBounds,
                                    const std::vector<WindowCollider> &colliders)
{
    const float vBottom = static_cast<float>(virtualBounds.bottom());
    for (auto &cap : m_droppedCaps) {
        cap.life -= dt;
        if (cap.attachedWindow) {
            const SurfaceSnow *surf = surfaceForWindow(cap.attachedWindow);
            if (surf) {
                cap.x = static_cast<float>(surf->geom.left()) + cap.localX;
                cap.y = static_cast<float>(surf->geom.top()) + 1.0f;
                if (cap.x < surf->geom.left() || cap.x > surf->geom.right()) {
                    cap.attachedWindow = nullptr;
                    cap.grounded = false;
                }
                continue;
            }
            cap.attachedWindow = nullptr;
            cap.grounded = false;
        }
        if (!cap.grounded) {
            cap.vy += kGravity * dt;
            const float prevY = cap.y;
            cap.x += cap.vx * dt;
            cap.y += cap.vy * dt;
            cap.angle += cap.vx * dt * 0.03f;
            if (cap.vy > 0.0f) {
                for (int ci = static_cast<int>(colliders.size()) - 1; ci >= 0; --ci) {
                    const auto &c = colliders[ci];
                    if (cap.x >= c.geom.left() && cap.x <= c.geom.right()) {
                        const float topY = static_cast<float>(c.geom.top());
                        if (prevY <= topY + 6.0f && cap.y >= topY) {
                            cap.y = topY + 1.0f;
                            cap.vy = 0.0f;
                            cap.vx = 0.0f;
                            cap.grounded = true;
                            cap.attachedWindow = c.window;
                            cap.localX = cap.x - static_cast<float>(c.geom.left());
                            break;
                        }
                    }
                }
            }
            if (!cap.grounded && cap.y >= vBottom) {
                cap.y = vBottom;
                cap.vy = 0.0f;
                cap.vx = 0.0f;
                cap.grounded = true;
            }
        }
    }
    m_droppedCaps.erase(std::remove_if(m_droppedCaps.begin(), m_droppedCaps.end(),
                                       [vBottom](const DroppedCap &c) { return c.life <= 0.0f || c.y > vBottom + 60.0f; }),
                        m_droppedCaps.end());
}

void SnowPhysics::carveDeepSnow(float cx, float cy, float rx, float ry)
{
    if (m_deepSnow.cols <= 0 || m_deepSnow.rows <= 0) {
        return;
    }
    const float cell = DeepSnowGrid::kCellSize;
    const float bLeft = static_cast<float>(m_deepSnow.bounds.left());
    const float bBottom = static_cast<float>(m_deepSnow.bounds.bottom());

    int c0 = std::max(0, static_cast<int>(std::floor((cx - rx - bLeft) / cell)));
    int c1 = std::min(m_deepSnow.cols - 1, static_cast<int>(std::floor((cx + rx - bLeft) / cell)));
    int r0 = std::max(0, static_cast<int>(std::floor((bBottom - (cy + ry)) / cell)));
    int r1 = std::min(m_deepSnow.rows - 1, static_cast<int>(std::floor((bBottom - (cy - ry)) / cell)));

    for (int c = c0; c <= c1; ++c) {
        float cellX = bLeft + (c + 0.5f) * cell;
        float nx = (cellX - cx) / std::max(rx, 1.0f);
        for (int r = r0; r <= r1; ++r) {
            float cellY = bBottom - (r + 0.5f) * cell;
            float ny = (cellY - cy) / std::max(ry, 1.0f);
            if (nx * nx + ny * ny <= 1.05f) {
                m_deepSnow.carved[r * m_deepSnow.cols + c] = 1;
            }
        }
    }
}

void SnowPhysics::updateDeepSnow(float dt, const QRectF &virtualBounds, const std::vector<QRectF> &screens)
{
    const QRectF bounds = screens.empty() ? virtualBounds : screens.front();
    const float cell = DeepSnowGrid::kCellSize;
    const int wantCols = std::max(1, static_cast<int>(std::ceil(bounds.width() / cell)));
    const int wantRows = std::max(1, static_cast<int>(std::ceil(bounds.height() / cell)));

    if (m_deepSnow.cols != wantCols || m_deepSnow.rows != wantRows || m_deepSnow.bounds != bounds) {
        m_deepSnow.cols = wantCols;
        m_deepSnow.rows = wantRows;
        m_deepSnow.bounds = bounds;
        m_deepSnow.colHeight.assign(wantCols, 0.0f);
        m_deepSnow.carved.assign(static_cast<size_t>(wantCols) * wantRows, 0);
        m_deepSnow.maxHeight = 0.0f;
    }

    const float maxH = static_cast<float>(bounds.height());
    const bool cancelBottom = m_settings.ignoreFocusedWindow && m_settings.cancelBottomSnow;
    if (m_settings.meltRate <= 0.005f && !cancelBottom) {
        // Melt == 0: snow gradually rises from bottom to cover the screen!
        const float baseRise = (12.0f + 26.0f * m_settings.density) * dt;
        for (int c = 0; c < m_deepSnow.cols; ++c) {
            const float waveMod = 0.85f + 0.25f * std::sin(c * 0.16f + m_time * 0.35f);
            m_deepSnow.colHeight[c] = std::min(maxH, m_deepSnow.colHeight[c] + baseRise * waveMod);
        }
        // Smooth columns gently
        for (int c = 0; c + 1 < m_deepSnow.cols; ++c) {
            float diff = m_deepSnow.colHeight[c] - m_deepSnow.colHeight[c + 1];
            if (std::abs(diff) > 6.0f) {
                float mv = diff * 0.22f;
                m_deepSnow.colHeight[c] -= mv;
                m_deepSnow.colHeight[c + 1] += mv;
            }
        }
    } else if (m_deepSnow.maxHeight > 0.0f) {
        // Melt > 0: quickly melt deep snow away
        const float meltDrop = (45.0f + 95.0f * m_settings.meltRate) * dt;
        for (int c = 0; c < m_deepSnow.cols; ++c) {
            m_deepSnow.colHeight[c] = std::max(0.0f, m_deepSnow.colHeight[c] - meltDrop);
            const int maxAliveR = static_cast<int>(std::floor(m_deepSnow.colHeight[c] / cell));
            for (int r = std::max(0, maxAliveR + 1); r < m_deepSnow.rows; ++r) {
                m_deepSnow.carved[r * m_deepSnow.cols + c] = 0;
            }
        }
    }

    float bestH = 0.0f;
    for (float h : m_deepSnow.colHeight) {
        bestH = std::max(bestH, h);
    }
    m_deepSnow.maxHeight = bestH;
}

bool SnowPhysics::tryCutTreeAt(const QPointF &pos)
{
    if (!m_settings.enabled) {
        return false;
    }
    const float px = static_cast<float>(pos.x());
    const float py = static_cast<float>(pos.y());
    for (int i = static_cast<int>(m_trees.size()) - 1; i >= 0; --i) {
        auto &t = m_trees[i];
        if (t.cut || t.growth < 0.20f) {
            continue;
        }
        const float visH = t.height * t.growth;
        const float visW = t.width * t.growth;
        if (std::abs(px - t.x) <= visW * 0.55f &&
            py >= t.y - visH - 8.0f &&
            py <= t.y + 8.0f) {
            t.cut = true;
            t.fallenOnGround = false;
            t.groundRestTimer = 5.0f;
            t.fadeAlpha = 1.0f;
            // Fall away from the clicked side (or inward if near screen edge)
            if (t.x < 100.0f) {
                t.fallDir = 1.0f;
            } else {
                t.fallDir = (px <= t.x) ? 1.0f : -1.0f;
            }
            t.cutAngle = t.fallDir * 0.06f;
            t.cutAngVel = t.fallDir * 0.65f;
            spawnBurst(t.x, t.y - 10.0f, 22, 1.25f);
            return true;
        }
    }
    return false;
}

void SnowPhysics::spawnTreeNow()
{
    m_settings.collectDockSides = true;
    m_forceSpawnTree = true;
}

void SnowPhysics::spawnSantaNow()
{
    m_forceSpawnSanta = true;
}

void SnowPhysics::updateTrees(float dt, const std::vector<QRectF> &screens, const std::vector<WindowCollider> &colliders)
{
    if (!m_settings.collectDockSides) {
        m_trees.clear();
        m_forceSpawnTree = false;
        return;
    }

    const float rad = m_settings.windDirectionDeg * (kPi / 180.0f);
    const float windPush = (m_settings.windSpeed * std::cos(rad)) * 0.0008f;

    for (int i = static_cast<int>(m_trees.size()) - 1; i >= 0; --i) {
        auto &t = m_trees[i];
        if (t.cut) {
            if (!t.fallenOnGround) {
                constexpr float kFallStopAngle = 1.50f; // ~86 deg resting flat on floor
                t.cutAngVel += t.fallDir * (std::sin(std::abs(t.cutAngle)) * 7.8f + 1.8f) * dt;
                t.cutAngle += t.cutAngVel * dt;
                if (std::abs(t.cutAngle) >= kFallStopAngle) {
                    t.cutAngle = t.fallDir * kFallStopAngle;
                    t.cutAngVel = 0.0f;
                    t.fallenOnGround = true;
                    t.groundRestTimer = 5.0f;
                    t.swayVel = -t.fallDir * 1.4f;
                    // Snow & pine needle impact puff where tree lands
                    spawnBurst(t.x + t.fallDir * t.height * 0.42f, t.y - 8.0f, 16, 1.15f);
                    spawnBurst(t.x + t.fallDir * t.height * 0.72f, t.y - 8.0f, 14, 1.10f);
                }
            } else {
                // Impact bounce damping on ground
                float bounceAcc = -t.swayAngle * 38.0f - t.swayVel * 9.0f;
                t.swayVel += bounceAcc * dt;
                t.swayAngle += t.swayVel * dt;

                if (t.groundRestTimer > 0.0f) {
                    t.groundRestTimer = std::max(0.0f, t.groundRestTimer - dt);
                    t.fadeAlpha = 1.0f;
                } else {
                    t.fadeAlpha -= dt * 0.65f;
                    if (t.fadeAlpha <= 0.0f) {
                        m_trees.erase(m_trees.begin() + i);
                    }
                }
            }
            continue;
        }

        if (t.life > 4.0f) {
            const float prevG = t.growth;
            t.growth = std::min(1.0f, t.growth + dt * 0.13f);
            if (prevG < 0.96f && rand01() < dt * 4.5f) {
                spawnBurst(t.x + randRange(-t.width * 0.25f, t.width * 0.25f),
                           t.y - t.height * t.growth * 0.72f, 1, 0.35f);
            }
            t.fadeAlpha = 1.0f;
        } else {
            t.fadeAlpha = std::clamp(t.life / 4.0f, 0.0f, 1.0f);
            t.growth = std::max(0.0f, t.growth - dt * 0.22f);
        }
        t.life -= dt;

        // Wind sway spring
        float accel = (windPush - t.swayAngle) * 28.0f - t.swayVel * 4.5f;
        t.swayVel += accel * dt;
        t.swayAngle += t.swayVel * dt;

        if (t.life <= 0.0f) {
            m_trees.erase(m_trees.begin() + i);
        }
    }

    // Periodically or explicitly grow a festive Christmas tree on the left or right side of the dock
    const bool forced = m_forceSpawnTree;
    m_forceSpawnTree = false;
    m_treeSpawnTimer -= dt;
    if ((forced || (m_treeSpawnTimer <= 0.0f && m_trees.size() < 2)) && !screens.empty()) {
        m_treeSpawnTimer = randRange(18.0f, 34.0f);
        if (forced && m_trees.size() >= 2) {
            m_trees.erase(m_trees.begin());
        }

        QRectF scr = screens.front();
        const WindowCollider *dockCol = nullptr;
        for (const auto &sRect : screens) {
            for (const auto &c : colliders) {
                if (c.isDock && c.geom.bottom() >= sRect.bottom() - 100.0 && sRect.intersects(c.geom)) {
                    dockCol = &c;
                    scr = sRect;
                    break;
                }
            }
            if (dockCol) {
                break;
            }
        }

        bool hasLeft = false;
        bool hasRight = false;
        for (const auto &t : m_trees) {
            if (!t.cut) {
                if (t.onLeftSide) hasLeft = true;
                else hasRight = true;
            }
        }

        auto addTree = [&](bool pickLeft, float tx, float th) {
            ChristmasTree tree;
            tree.onLeftSide = pickLeft;
            tree.height = th;
            tree.width = th * 0.58f;
            tree.x = tx;
            tree.y = static_cast<float>(scr.bottom());
            tree.growth = 0.01f;
            tree.life = randRange(70.0f, 100.0f);
            tree.fadeAlpha = 1.0f;
            tree.seed = static_cast<uint32_t>(rand01() * 1000.0f);
            m_trees.push_back(tree);
        };

        const float th = randRange(92.0f, 126.0f);
        const float tw = th * 0.58f;

        if (dockCol) {
            const QRectF &fp = dockCol->footprintGeom.isNull() ? dockCol->geom : dockCol->footprintGeom;
            const float leftSpace = static_cast<float>(fp.left() - scr.left());
            const float rightSpace = static_cast<float>(scr.right() - fp.right());

            std::vector<bool> candidates;
            if (!hasLeft && leftSpace >= 48.0f) candidates.push_back(true);
            if (!hasRight && rightSpace >= 48.0f) candidates.push_back(false);
            if (forced && candidates.empty()) {
                if (leftSpace >= 48.0f) candidates.push_back(true);
                if (rightSpace >= 48.0f) candidates.push_back(false);
            }

            if (!candidates.empty()) {
                bool pickLeft = candidates[static_cast<size_t>(rand01() * candidates.size()) % candidates.size()];
                float tx = 0.0f;
                if (pickLeft) {
                    float minX = static_cast<float>(scr.left()) + tw * 0.52f;
                    float maxX = static_cast<float>(fp.left()) - tw * 0.52f;
                    tx = randRange(minX, std::max(minX, maxX));
                } else {
                    float minX = static_cast<float>(fp.right()) + tw * 0.52f;
                    float maxX = static_cast<float>(scr.right()) - tw * 0.52f;
                    tx = randRange(minX, std::max(minX, maxX));
                }
                addTree(pickLeft, tx, th);
            } else if (forced) {
                bool pickLeft = !hasLeft || (hasRight && rand01() < 0.5f);
                float tx = pickLeft
                    ? (static_cast<float>(scr.left()) + tw * 0.56f)
                    : (static_cast<float>(scr.right()) - tw * 0.56f);
                addTree(pickLeft, tx, th);
            }
        } else if (forced) {
            bool pickLeft = !hasLeft || (hasRight && rand01() < 0.5f);
            float tx = pickLeft
                ? randRange(static_cast<float>(scr.left()) + 56.0f, static_cast<float>(scr.left()) + std::max(56.0f, static_cast<float>(scr.width()) * 0.25f))
                : randRange(static_cast<float>(scr.right()) - std::max(56.0f, static_cast<float>(scr.width()) * 0.25f), static_cast<float>(scr.right()) - 56.0f);
            addTree(pickLeft, tx, th);
        }
    }
}

void SnowPhysics::updateSanta(float dt, const QRectF &virtualBounds)
{
    for (auto &sp : m_santa.sparkles) {
        sp.x += sp.vx * dt;
        sp.y += sp.vy * dt;
        sp.life -= 1.25f * dt;
    }
    m_santa.sparkles.erase(std::remove_if(m_santa.sparkles.begin(), m_santa.sparkles.end(),
                                          [](const SantaSparkle &s) { return s.life <= 0.0f; }),
                           m_santa.sparkles.end());

    const bool forced = m_forceSpawnSanta;
    m_forceSpawnSanta = false;

    if (forced || (!m_santa.active && (m_santaTimer -= dt) <= 0.0f)) {
        m_santa.active = true;
        m_santa.direction = (rand01() < 0.5f) ? 1.0f : -1.0f;
        m_santa.baseY = static_cast<float>(virtualBounds.top())
                      + static_cast<float>(virtualBounds.height()) * randRange(0.12f, 0.34f);
        m_santa.y = m_santa.baseY;
        m_santa.x = (m_santa.direction > 0.0f)
            ? (static_cast<float>(virtualBounds.left()) - 120.0f)
            : (static_cast<float>(virtualBounds.right()) + 120.0f);
        m_santa.vx = m_santa.direction * randRange(150.0f, 200.0f);
        m_santa.phase = 0.0f;
        m_santaTimer = randRange(32.0f, 55.0f);
        return;
    }

    if (m_santa.active) {
        m_santa.phase += dt;
        m_santa.x += m_santa.vx * dt;
        m_santa.y = m_santa.baseY + std::sin(m_santa.phase * 1.6f) * 14.0f;

        m_santa.sparkleTimer += dt;
        if (m_santa.sparkleTimer >= 0.035f) {
            m_santa.sparkleTimer = 0.0f;
            SantaSparkle sp;
            sp.x = m_santa.x - m_santa.direction * 92.0f + randRange(-5.0f, 5.0f);
            sp.y = m_santa.y + randRange(6.0f, 18.0f);
            sp.vx = -m_santa.direction * randRange(12.0f, 32.0f);
            sp.vy = randRange(-12.0f, 18.0f);
            sp.radius = randRange(1.8f, 3.6f);
            sp.life = 1.0f;
            sp.gold = (rand01() < 0.65f);
            m_santa.sparkles.push_back(sp);
        }

        if ((m_santa.direction > 0.0f && m_santa.x > virtualBounds.right() + 160.0) ||
            (m_santa.direction < 0.0f && m_santa.x < virtualBounds.left() - 160.0)) {
            m_santa.active = false;
            m_santaTimer = randRange(32.0f, 55.0f);
        }
    }
}

void SnowPhysics::spawnBulldozer()
{
    // Prefer the bottommost dock (or widest dock)
    const SurfaceSnow *bestDock = nullptr;
    const SurfaceSnow *primaryFloor = nullptr;
    for (const auto &s : m_surfaces) {
        if (s.isDock) {
            if (!bestDock || s.geom.bottom() > bestDock->geom.bottom() ||
                (std::abs(s.geom.bottom() - bestDock->geom.bottom()) < 10.0 && s.geom.width() > bestDock->geom.width())) {
                bestDock = &s;
            }
        } else if (s.isFloor && !primaryFloor) {
            primaryFloor = &s;
        }
    }

    m_bulldozer = Bulldozer{};
    m_bulldozer.active = true;
    m_bulldozer.manualControl = false;
    m_bulldozer.floorY = primaryFloor ? static_cast<float>(primaryFloor->geom.top()) + 1.0f : 865.0f;

    if (bestDock) {
        m_bulldozer.mode = DozerMode::OnDock;
        m_bulldozer.onDock = true;
        m_bulldozer.targetDock = bestDock->window;
        m_bulldozer.minX = static_cast<float>(bestDock->geom.left());
        m_bulldozer.maxX = static_cast<float>(bestDock->geom.right());
        m_bulldozer.dockTopY = static_cast<float>(bestDock->geom.top()) + 1.0f;
        m_bulldozer.x = m_bulldozer.minX + 24.0f;
        m_bulldozer.y = m_bulldozer.dockTopY;
        m_bulldozer.direction = 1.0f;
        m_bulldozer.vx = 125.0f;
    } else if (primaryFloor) {
        m_bulldozer.mode = DozerMode::OnFloor;
        m_bulldozer.onDock = false;
        m_bulldozer.targetDock = nullptr;
        m_bulldozer.minX = static_cast<float>(primaryFloor->geom.left());
        m_bulldozer.maxX = static_cast<float>(primaryFloor->geom.right());
        m_bulldozer.x = m_bulldozer.minX + 40.0f;
        m_bulldozer.y = m_bulldozer.floorY;
        m_bulldozer.direction = 1.0f;
        m_bulldozer.vx = 150.0f;
    }
}

void SnowPhysics::setBulldozerEnabled(bool enabled)
{
    if (enabled) {
        if (!m_bulldozer.active) {
            spawnBulldozer();
        }
    } else {
        m_bulldozer.active = false;
        m_bulldozer.manualControl = false;
        m_bulldozer.snowWave = 0.0f;
    }
}

void SnowPhysics::steerBulldozer(float dir)
{
    if (!m_bulldozer.active) {
        return;
    }
    if (std::abs(dir) < 0.1f) {
        m_bulldozer.manualControl = false;
        return;
    }
    m_bulldozer.manualControl = true;
    m_bulldozer.idleTimer = 0.0f;
    m_bulldozer.direction = (dir > 0.0f) ? 1.0f : -1.0f;
    m_bulldozer.vx = m_bulldozer.direction * 210.0f;
}

void SnowPhysics::updateBulldozer(float dt,
                                  const QRectF &virtualBounds,
                                  const std::vector<QRectF> & /*screens*/,
                                  bool fullscreenActive)
{
    // Always update smoke puffs even if bulldozer exits
    for (auto &p : m_bulldozer.smoke) {
        p.x += p.vx * dt;
        p.y += p.vy * dt;
        p.radius += 7.0f * dt;
        p.life -= 1.1f * dt;
    }
    m_bulldozer.smoke.erase(std::remove_if(m_bulldozer.smoke.begin(), m_bulldozer.smoke.end(),
                                           [](const SmokePuff &p) { return p.life <= 0.0f; }),
                            m_bulldozer.smoke.end());

    if (!m_bulldozer.active) {
        return;
    }

    // Locate dock surface and floor surface
    SurfaceSnow *dockSurf = nullptr;
    for (auto &s : m_surfaces) {
        if (s.isDock && s.window == m_bulldozer.targetDock) {
            dockSurf = &s;
            break;
        }
    }
    if (!dockSurf) {
        for (auto &s : m_surfaces) {
            if (s.isDock) {
                if (!dockSurf || s.geom.bottom() > dockSurf->geom.bottom()) {
                    dockSurf = &s;
                }
            }
        }
        if (dockSurf) {
            m_bulldozer.targetDock = dockSurf->window;
        }
    }

    SurfaceSnow *floorSurf = findFloorForX(m_bulldozer.x, m_bulldozer.y);
    if (!floorSurf) {
        for (auto &s : m_surfaces) {
            if (s.isFloor) {
                floorSurf = &s;
                break;
            }
        }
    }

    const float floorLeft = floorSurf ? static_cast<float>(floorSurf->geom.left()) : static_cast<float>(virtualBounds.left());
    const float floorRight = floorSurf ? static_cast<float>(floorSurf->geom.right()) : static_cast<float>(virtualBounds.right());
    m_bulldozer.floorY = floorSurf ? static_cast<float>(floorSurf->geom.top()) + 1.0f : static_cast<float>(virtualBounds.bottom()) + 1.0f;

    const bool dockVisible = (dockSurf != nullptr && !fullscreenActive);
    if (dockSurf) {
        m_bulldozer.minX = static_cast<float>(dockSurf->geom.left());
        m_bulldozer.maxX = static_cast<float>(dockSurf->geom.right());
        m_bulldozer.dockTopY = static_cast<float>(dockSurf->geom.top()) + 1.0f;
    }

    auto findDeepestPile = [](const SurfaceSnow *surf, float &outX, float &outAvg) {
        outX = 0.0f;
        outAvg = 0.0f;
        if (!surf || surf->bins.empty()) {
            return;
        }
        const int n = surf->binCount();
        const int win = std::min(10, n);
        const float left = static_cast<float>(surf->geom.left());
        for (int i = 0; i <= n - win; i += 2) {
            float sum = 0.0f;
            for (int k = 0; k < win; ++k) {
                sum += surf->bins[i + k];
            }
            float avg = sum / static_cast<float>(win);
            if (avg > outAvg) {
                outAvg = avg;
                outX = left + (i + win * 0.5f) * SurfaceSnow::kBinWidth;
            }
        }
    };

    auto dumpWaveOffEdge = [&](float edgeX, float yPos, float outDir) {
        if (m_bulldozer.snowWave <= 1.0f) {
            return;
        }
        int spillCount = std::clamp(static_cast<int>(m_bulldozer.snowWave * 1.4f), 4, 30);
        for (int k = 0; k < spillCount && m_flakes.size() < kMaxFlakes; ++k) {
            Snowflake f;
            f.x = edgeX + outDir * randRange(2.0f, 10.0f);
            f.y = yPos - randRange(4.0f, 16.0f);
            f.vx = outDir * randRange(28.0f, 82.0f);
            f.vy = randRange(-24.0f, 35.0f);
            f.z = randRange(0.76f, 0.94f);
            f.band = DepthBand::Foreground;
            f.radius = randRange(2.0f, 3.6f) * m_settings.flakeSize;
            f.phase = randRange(0.0f, 2.0f * kPi);
            f.flutterFreq = randRange(1.6f, 3.4f);
            f.alpha = 0.92f;
            f.rotation = randRange(0.0f, 2.0f * kPi);
            f.rotSpeed = randRange(-2.5f, 2.5f);
            m_flakes.push_back(f);
        }
        m_bulldozer.snowWave = 0.0f;
    };

    SurfaceSnow *activeScoopSurf = nullptr;

    if (m_bulldozer.grabbed) {
        // Carried by the user's cursor; skip autonomous movement
        m_bulldozer.smokeTimer += dt;
        if (m_bulldozer.smokeTimer >= 0.16f) {
            m_bulldozer.smokeTimer = 0.0f;
            SmokePuff p;
            p.x = m_bulldozer.x - m_bulldozer.direction * (m_bulldozer.width * 0.18f);
            p.y = m_bulldozer.y - m_bulldozer.height - 2.0f;
            p.vx = randRange(-12.0f, 12.0f);
            p.vy = -30.0f;
            p.radius = 2.8f;
            p.life = 1.0f;
            m_bulldozer.smoke.push_back(p);
        }
        return;
    }

    switch (m_bulldozer.mode) {
    case DozerMode::ClearingDeep: {
        m_bulldozer.onDock = false;
        if (m_deepSnow.maxHeight <= 45.0f || m_deepSnow.cols <= 0) {
            m_bulldozer.mode = DozerMode::Falling;
            m_bulldozer.vy = 0.0f;
            m_bulldozer.hasTarget = false;
            break;
        }

        const float cell = DeepSnowGrid::kCellSize;
        const float bLeft = static_cast<float>(m_deepSnow.bounds.left());
        const float bBottom = static_cast<float>(m_deepSnow.bounds.bottom());

        // Scan for uncarved snow in the deep snow wall if we need a target
        if (!m_bulldozer.manualControl) {
            m_bulldozer.scanTimer -= dt;
            if (!m_bulldozer.hasTarget || m_bulldozer.scanTimer <= 0.0f) {
                m_bulldozer.scanTimer = 0.5f;
                float bestScore = -1.0f;
                float bestX = m_bulldozer.x;
                float bestY = m_bulldozer.y;
                for (int r = 2; r < m_deepSnow.rows - 1; r += 2) {
                    const float rowY = bBottom - (r + 0.5f) * cell;
                    for (int c = 2; c < m_deepSnow.cols - 2; c += 3) {
                        if (m_deepSnow.colHeight[c] > (r + 1) * cell &&
                            m_deepSnow.carved[r * m_deepSnow.cols + c] == 0) {
                            // Prefer nearby horizontal runs at current or higher uncarved bands
                            float cx = bLeft + (c + 0.5f) * cell;
                            float dist = std::hypot(cx - m_bulldozer.x, (rowY - m_bulldozer.y) * 2.2f);
                            float score = 500.0f - dist + r * 3.0f;
                            if (score > bestScore) {
                                bestScore = score;
                                bestX = cx;
                                bestY = rowY;
                            }
                        }
                    }
                }
                if (bestScore > 0.0f) {
                    m_bulldozer.targetX = std::clamp(bestX, floorLeft + 30.0f, floorRight - 30.0f);
                    m_bulldozer.targetY = std::clamp(bestY, static_cast<float>(m_deepSnow.bounds.top()) + 34.0f, m_bulldozer.floorY);
                    m_bulldozer.hasTarget = true;
                }
            }

            const float dx = m_bulldozer.targetX - m_bulldozer.x;
            const float dy = m_bulldozer.targetY - m_bulldozer.y;
            const float dist = std::hypot(dx, dy);
            if (dist <= 18.0f) {
                m_bulldozer.hasTarget = false;
            } else {
                const float spd = 155.0f;
                m_bulldozer.vx = (dx / dist) * spd;
                m_bulldozer.vy = (dy / dist) * spd;
                if (std::abs(dx) > 4.0f) {
                    m_bulldozer.direction = (dx >= 0.0f) ? 1.0f : -1.0f;
                }
                m_bulldozer.x += m_bulldozer.vx * dt;
                m_bulldozer.y += m_bulldozer.vy * dt;
                const float targetPitch = std::clamp(m_bulldozer.vy * 0.004f * m_bulldozer.direction, -0.55f, 0.55f);
                m_bulldozer.pitchAngle += (targetPitch - m_bulldozer.pitchAngle) * std::min(1.0f, 8.0f * dt);
            }
        } else {
            m_bulldozer.x = std::clamp(m_bulldozer.x + m_bulldozer.vx * dt, floorLeft + 24.0f, floorRight - 24.0f);
        }

        // Carve a clean corridor through the deep snow wall around the bulldozer!
        carveDeepSnow(m_bulldozer.x + m_bulldozer.direction * 6.0f,
                      m_bulldozer.y - m_bulldozer.height * 0.55f,
                      m_bulldozer.width * 0.78f,
                      m_bulldozer.height * 0.85f);
        m_bulldozer.snowWave = std::min(36.0f, m_bulldozer.snowWave + 18.0f * dt);
        if (rand01() < 0.35f) {
            spawnBurst(m_bulldozer.x + m_bulldozer.direction * (m_bulldozer.width * 0.52f),
                       m_bulldozer.y - 10.0f, 1, 0.85f);
        }
        break;
    }

    case DozerMode::OnDock: {
        if (m_deepSnow.maxHeight > 85.0f && !m_bulldozer.manualControl) {
            m_bulldozer.mode = DozerMode::ClearingDeep;
            m_bulldozer.hasTarget = false;
            break;
        }
        if (!dockVisible) {
            m_bulldozer.mode = DozerMode::Falling;
            m_bulldozer.onDock = false;
            m_bulldozer.vy = 0.0f;
            m_bulldozer.vx = m_bulldozer.direction * 45.0f;
            m_bulldozer.hasTarget = false;
            break;
        }
        m_bulldozer.onDock = true;
        activeScoopSurf = dockSurf;
        m_bulldozer.y = sampleSurfaceTopYAt(*dockSurf, m_bulldozer.x) + 1.0f;
        m_bulldozer.pitchAngle += (0.0f - m_bulldozer.pitchAngle) * std::min(1.0f, 10.0f * dt);

        if (!m_bulldozer.manualControl) {
            m_bulldozer.scanTimer -= dt;
            float dockPileX = 0.0f;
            float dockPileAvg = 0.0f;
            float floorPileX = 0.0f;
            float floorPileAvg = 0.0f;
            findDeepestPile(dockSurf, dockPileX, dockPileAvg);
            if (m_settings.collectDockSides && floorSurf) {
                findDeepestPile(floorSurf, floorPileX, floorPileAvg);
            }

            const float safeMin = m_bulldozer.minX + 12.0f;
            const float safeMax = m_bulldozer.maxX - 12.0f;

            // If dock is almost clear and floor below/beside dock has much thicker snow, drive off to clear below dock!
            if (dockPileAvg < 2.2f && floorPileAvg > 5.5f && floorPileAvg > dockPileAvg * 1.8f && m_settings.collectDockSides) {
                const bool goLeft = (floorPileX < (m_bulldozer.minX + m_bulldozer.maxX) * 0.5f);
                const float edgeDriveX = goLeft ? (m_bulldozer.minX - 12.0f) : (m_bulldozer.maxX + 12.0f);
                m_bulldozer.direction = (edgeDriveX >= m_bulldozer.x) ? 1.0f : -1.0f;
                m_bulldozer.vx = m_bulldozer.direction * 135.0f;
                m_bulldozer.x += m_bulldozer.vx * dt;
                if ((goLeft && m_bulldozer.x <= m_bulldozer.minX - 6.0f) ||
                    (!goLeft && m_bulldozer.x >= m_bulldozer.maxX + 6.0f)) {
                    m_bulldozer.mode = DozerMode::Falling;
                    m_bulldozer.onDock = false;
                    m_bulldozer.vy = 0.0f;
                    m_bulldozer.vx = (goLeft ? -1.0f : 1.0f) * 95.0f;
                    m_bulldozer.hasTarget = false;
                }
                break;
            }

            if (!m_bulldozer.hasTarget || m_bulldozer.scanTimer <= 0.0f) {
                m_bulldozer.scanTimer = 0.35f;
                // Check if any loose snowball sits on the dock
                float dockBallX = -1.0f;
                for (const auto &b : m_snowballs) {
                    if (!b.grabbed && b.attachedWindow == dockSurf->window && b.grounded) {
                        dockBallX = b.x;
                        break;
                    }
                }
                if (dockPileAvg >= 1.8f) {
                    if (std::abs(dockPileX - m_bulldozer.x) < 42.0f) {
                        // Push straight through pile toward the nearest edge without stopping
                        const float mid = (m_bulldozer.minX + m_bulldozer.maxX) * 0.5f;
                        m_bulldozer.targetX = (dockPileX < mid) ? safeMin : safeMax;
                    } else {
                        m_bulldozer.targetX = std::clamp(dockPileX, safeMin, safeMax);
                    }
                    m_bulldozer.hasTarget = true;
                } else if (dockBallX >= 0.0f) {
                    m_bulldozer.targetX = std::clamp(dockBallX, safeMin, safeMax);
                    m_bulldozer.hasTarget = true;
                } else if (!m_bulldozer.hasTarget) {
                    // Continuous patrol back and forth (never stops at any end!)
                    m_bulldozer.targetX = (m_bulldozer.direction > 0.0f) ? safeMax : safeMin;
                    m_bulldozer.hasTarget = true;
                }
            }

            const float dxTarget = m_bulldozer.targetX - m_bulldozer.x;
            if (std::abs(dxTarget) <= 12.0f) {
                const bool atEdge = (m_bulldozer.targetX <= safeMin + 6.0f || m_bulldozer.targetX >= safeMax - 6.0f);
                if (atEdge) {
                    dumpWaveOffEdge(m_bulldozer.x + m_bulldozer.direction * (m_bulldozer.width * 0.52f),
                                    m_bulldozer.y, m_bulldozer.direction);
                    m_bulldozer.direction = (m_bulldozer.targetX <= safeMin + 6.0f) ? 1.0f : -1.0f;
                    m_bulldozer.targetX = (m_bulldozer.direction > 0.0f) ? safeMax : safeMin;
                    m_bulldozer.hasTarget = true;
                } else {
                    const float mid = (m_bulldozer.minX + m_bulldozer.maxX) * 0.5f;
                    m_bulldozer.targetX = (m_bulldozer.x < mid) ? safeMin : safeMax;
                }
            } else {
                m_bulldozer.direction = (dxTarget >= 0.0f) ? 1.0f : -1.0f;
                m_bulldozer.vx = m_bulldozer.direction * 120.0f;
            }
        }
        m_bulldozer.x += m_bulldozer.vx * dt;
        m_bulldozer.x = std::clamp(m_bulldozer.x, m_bulldozer.minX - 6.0f, m_bulldozer.maxX + 6.0f);
        break;
    }

    case DozerMode::OnWindow: {
        m_bulldozer.onDock = false;
        SurfaceSnow *winSurf = nullptr;
        for (auto &s : m_surfaces) {
            if (!s.isFloor && !s.isDock && s.window == m_bulldozer.attachedWindow) {
                winSurf = &s;
                break;
            }
        }
        if (!winSurf) {
            m_bulldozer.attachedWindow = nullptr;
            m_bulldozer.mode = DozerMode::Falling;
            m_bulldozer.vy = 0.0f;
            break;
        }
        activeScoopSurf = winSurf;
        const float wMin = static_cast<float>(winSurf->geom.left());
        const float wMax = static_cast<float>(winSurf->geom.right());
        m_bulldozer.y = static_cast<float>(winSurf->geom.top()) + 1.0f;
        m_bulldozer.pitchAngle += (0.0f - m_bulldozer.pitchAngle) * std::min(1.0f, 10.0f * dt);

        if (!m_bulldozer.manualControl) {
            m_bulldozer.vx = m_bulldozer.direction * 115.0f;
            m_bulldozer.x += m_bulldozer.vx * dt;
            if (m_bulldozer.x <= wMin + 14.0f) {
                m_bulldozer.x = wMin + 14.0f;
                dumpWaveOffEdge(wMin, m_bulldozer.y, -1.0f);
                m_bulldozer.direction = 1.0f;
            } else if (m_bulldozer.x >= wMax - 14.0f) {
                m_bulldozer.x = wMax - 14.0f;
                dumpWaveOffEdge(wMax, m_bulldozer.y, 1.0f);
                m_bulldozer.direction = -1.0f;
            }
        } else {
            m_bulldozer.x += m_bulldozer.vx * dt;
            if (m_bulldozer.x < wMin - 8.0f || m_bulldozer.x > wMax + 8.0f) {
                m_bulldozer.attachedWindow = nullptr;
                m_bulldozer.mode = DozerMode::Falling;
                m_bulldozer.vy = 0.0f;
            }
        }
        break;
    }

    case DozerMode::Falling: {
        m_bulldozer.onDock = false;
        m_bulldozer.vy += kGravity * 1.45f * dt;
        m_bulldozer.vx *= std::max(0.0f, 1.0f - 0.8f * dt);
        const float prevY = m_bulldozer.y;
        m_bulldozer.x = std::clamp(m_bulldozer.x + m_bulldozer.vx * dt, floorLeft + 28.0f, floorRight - 28.0f);
        m_bulldozer.y += m_bulldozer.vy * dt;
        m_bulldozer.pitchAngle = m_bulldozer.direction * 0.22f;

        // Land on any window or dock below while falling!
        bool landedSurface = false;
        if (m_bulldozer.vy > 0.0f) {
            // Sort highest-stacked first so frontmost window catches it
            SurfaceSnow *bestHit = nullptr;
            for (auto &s : m_surfaces) {
                if (s.isFloor) {
                    continue;
                }
                if (s.isDock && fullscreenActive) {
                    continue;
                }
                if (m_bulldozer.x >= s.geom.left() && m_bulldozer.x <= s.geom.right()) {
                    const float topY = sampleSurfaceTopYAt(s, m_bulldozer.x) + 1.0f;
                    if (prevY <= topY + 8.0f && m_bulldozer.y >= topY) {
                        if (!bestHit || s.stackingOrder > bestHit->stackingOrder) {
                            bestHit = &s;
                        }
                    }
                }
            }
            if (bestHit) {
                m_bulldozer.y = sampleSurfaceTopYAt(*bestHit, m_bulldozer.x) + 1.0f;
                m_bulldozer.vy = 0.0f;
                m_bulldozer.pitchAngle = 0.0f;
                spawnBurst(m_bulldozer.x, m_bulldozer.y - 3.0f, 10, 0.7f);
                if (bestHit->isDock) {
                    m_bulldozer.mode = DozerMode::OnDock;
                    m_bulldozer.onDock = true;
                    m_bulldozer.targetDock = bestHit->window;
                    m_bulldozer.attachedWindow = nullptr;
                } else {
                    m_bulldozer.mode = DozerMode::OnWindow;
                    m_bulldozer.attachedWindow = bestHit->window;
                }
                m_bulldozer.hasTarget = false;
                landedSurface = true;
            }
        }

        if (!landedSurface && m_bulldozer.y >= m_bulldozer.floorY) {
            m_bulldozer.y = m_bulldozer.floorY;
            m_bulldozer.vy = 0.0f;
            m_bulldozer.pitchAngle = 0.0f;
            spawnBurst(m_bulldozer.x, m_bulldozer.floorY - 4.0f, 12, 0.85f);
            m_bulldozer.mode = DozerMode::OnFloor;
            m_bulldozer.hasTarget = false;
            m_bulldozer.idleTimer = 0.15f;
            m_bulldozer.floorClearTimer = dockVisible ? 1.8f : 0.0f;
        }
        break;
    }

    case DozerMode::OnFloor: {
        m_bulldozer.onDock = false;
        activeScoopSurf = floorSurf;
        m_bulldozer.y = m_bulldozer.floorY;
        m_bulldozer.pitchAngle += (0.0f - m_bulldozer.pitchAngle) * std::min(1.0f, 10.0f * dt);

        if (m_bulldozer.floorClearTimer > 0.0f) {
            m_bulldozer.floorClearTimer -= dt;
        }

        float floorPileX = 0.0f;
        float floorPileAvg = 0.0f;
        float dockPileX = 0.0f;
        float dockPileAvg = 0.0f;
        if (floorSurf) {
            // When dock is visible, only consider floor snow on the side of the dock we are currently on
            if (dockVisible && !floorSurf->bins.empty()) {
                const float fLeft = static_cast<float>(floorSurf->geom.left());
                const bool onLeftSide = (m_bulldozer.x < (m_bulldozer.minX + m_bulldozer.maxX) * 0.5f);
                const int bStart = onLeftSide ? 0 : std::clamp(static_cast<int>((m_bulldozer.maxX - fLeft) / SurfaceSnow::kBinWidth), 0, floorSurf->binCount());
                const int bEnd = onLeftSide ? std::clamp(static_cast<int>((m_bulldozer.minX - fLeft) / SurfaceSnow::kBinWidth), 0, floorSurf->binCount()) : floorSurf->binCount();
                const int win = std::min(10, std::max(0, bEnd - bStart));
                for (int i = bStart; i + win <= bEnd; i += 2) {
                    float sum = 0.0f;
                    for (int k = 0; k < win; ++k) {
                        sum += floorSurf->bins[i + k];
                    }
                    float avg = sum / static_cast<float>(win);
                    if (avg > floorPileAvg) {
                        floorPileAvg = avg;
                        floorPileX = fLeft + (i + win * 0.5f) * SurfaceSnow::kBinWidth;
                    }
                }
            } else {
                findDeepestPile(floorSurf, floorPileX, floorPileAvg);
            }
        }
        if (dockSurf) {
            findDeepestPile(dockSurf, dockPileX, dockPileAvg);
        }

        if (m_deepSnow.maxHeight > 85.0f && !m_bulldozer.manualControl) {
            m_bulldozer.mode = DozerMode::ClearingDeep;
            m_bulldozer.hasTarget = false;
            break;
        }

        const bool underDockNow = dockVisible && (m_bulldozer.x >= m_bulldozer.minX && m_bulldozer.x <= m_bulldozer.maxX);
        if (dockVisible && !m_bulldozer.manualControl &&
            (underDockNow || (m_bulldozer.floorClearTimer <= 0.0f && (floorPileAvg < 2.5f || dockPileAvg > floorPileAvg)))) {
            m_bulldozer.mode = DozerMode::Climbing;
            m_bulldozer.climbPhase = 0;
            m_bulldozer.hasTarget = false;
            break;
        }

        if (!m_bulldozer.manualControl) {
            float safeMin = floorLeft + 26.0f;
            float safeMax = floorRight - 26.0f;
            if (dockVisible) {
                if (m_bulldozer.x < m_bulldozer.minX) {
                    safeMax = std::max(safeMin, m_bulldozer.minX - 18.0f);
                } else if (m_bulldozer.x > m_bulldozer.maxX) {
                    safeMin = std::min(safeMax, m_bulldozer.maxX + 18.0f);
                }
            }
            if (floorPileAvg >= 2.2f) {
                const float dxPile = floorPileX - m_bulldozer.x;
                if (std::abs(dxPile) > 12.0f) {
                    m_bulldozer.direction = (dxPile >= 0.0f) ? 1.0f : -1.0f;
                }
            } else {
                // Steer toward any loose floor snowball on the same floor side
                for (const auto &b : m_snowballs) {
                    if (!b.grabbed && !b.attachedWindow && b.grounded && b.x >= safeMin - 20.0f && b.x <= safeMax + 20.0f) {
                        const float dxBall = b.x - m_bulldozer.x;
                        if (std::abs(dxBall) > 8.0f) {
                            m_bulldozer.direction = (dxBall >= 0.0f) ? 1.0f : -1.0f;
                        }
                        break;
                    }
                }
            }
            m_bulldozer.vx = m_bulldozer.direction * 145.0f;
            m_bulldozer.x += m_bulldozer.vx * dt;
            if (m_bulldozer.x <= safeMin) {
                m_bulldozer.x = safeMin;
                dumpWaveOffEdge(m_bulldozer.x - m_bulldozer.width * 0.5f, m_bulldozer.y, -1.0f);
                m_bulldozer.direction = 1.0f;
            } else if (m_bulldozer.x >= safeMax) {
                m_bulldozer.x = safeMax;
                dumpWaveOffEdge(m_bulldozer.x + m_bulldozer.width * 0.5f, m_bulldozer.y, 1.0f);
                m_bulldozer.direction = -1.0f;
            }
        } else {
            m_bulldozer.x = std::clamp(m_bulldozer.x + m_bulldozer.vx * dt, floorLeft - 30.0f, floorRight + 30.0f);
        }
        break;
    }

    case DozerMode::Climbing: {
        m_bulldozer.onDock = false;
        if (!dockVisible) {
            m_bulldozer.mode = DozerMode::Falling;
            m_bulldozer.vy = 0.0f;
            m_bulldozer.climbPhase = 0;
            break;
        }

        const float approachOffset = m_bulldozer.width * 0.34f;
        const float climbLeftApproach = m_bulldozer.minX - approachOffset;
        const float climbRightApproach = m_bulldozer.maxX + approachOffset;
        const bool useLeft = (std::abs(m_bulldozer.x - climbLeftApproach) <= std::abs(m_bulldozer.x - climbRightApproach));
        const float approachX = useLeft ? climbLeftApproach : climbRightApproach;
        const float wallContactX = useLeft ? (m_bulldozer.minX + 1.0f) : (m_bulldozer.maxX - 1.0f);
        const float climbDir = useLeft ? 1.0f : -1.0f;

        if (m_bulldozer.climbPhase == 0) {
            // Phase 1: drive along bottom screen until front makes physical contact with dock side
            activeScoopSurf = floorSurf;
            m_bulldozer.direction = (approachX >= m_bulldozer.x) ? 1.0f : -1.0f;
            m_bulldozer.vx = m_bulldozer.direction * 165.0f;
            m_bulldozer.x += m_bulldozer.vx * dt;
            m_bulldozer.y = m_bulldozer.floorY;
            m_bulldozer.pitchAngle += (0.0f - m_bulldozer.pitchAngle) * std::min(1.0f, 10.0f * dt);
            if (std::abs(m_bulldozer.x - approachX) <= 5.0f) {
                m_bulldozer.x = approachX;
                m_bulldozer.direction = climbDir;
                m_bulldozer.vx = 0.0f;
                m_bulldozer.climbPhase = 1;
            }
        } else if (m_bulldozer.climbPhase == 1) {
            // Phase 2: plant treads flush against the dock side wall (no flying gap!) and crawl straight up
            m_bulldozer.direction = climbDir;
            m_bulldozer.vx = 0.0f;
            m_bulldozer.x += (wallContactX - m_bulldozer.x) * std::min(1.0f, 14.0f * dt);
            const float targetPitch = -climbDir * 1.46f;
            m_bulldozer.pitchAngle += (targetPitch - m_bulldozer.pitchAngle) * std::min(1.0f, 14.0f * dt);
            m_bulldozer.y = std::max(m_bulldozer.dockTopY + 10.0f, m_bulldozer.y - 88.0f * dt);
            m_bulldozer.wheelPhase += 135.0f * dt * 0.12f;

            if (m_bulldozer.y <= m_bulldozer.dockTopY + 10.5f && std::abs(m_bulldozer.x - wallContactX) <= 2.5f) {
                m_bulldozer.x = wallContactX;
                m_bulldozer.climbPhase = 2;
            }
        } else {
            // Phase 3: roll smoothly over the top edge onto the dock surface
            m_bulldozer.direction = climbDir;
            const float targetOnDockX = useLeft ? (m_bulldozer.minX + 22.0f) : (m_bulldozer.maxX - 22.0f);
            m_bulldozer.vx = climbDir * 95.0f;
            m_bulldozer.x += m_bulldozer.vx * dt;
            m_bulldozer.y = sampleSurfaceTopYAt(*dockSurf, std::clamp(m_bulldozer.x, m_bulldozer.minX, m_bulldozer.maxX)) + 1.0f;
            m_bulldozer.pitchAngle += (0.0f - m_bulldozer.pitchAngle) * std::min(1.0f, 9.0f * dt);

            if ((useLeft && m_bulldozer.x >= targetOnDockX) || (!useLeft && m_bulldozer.x <= targetOnDockX)) {
                m_bulldozer.x = targetOnDockX;
                m_bulldozer.y = sampleSurfaceTopYAt(*dockSurf, m_bulldozer.x) + 1.0f;
                m_bulldozer.pitchAngle = 0.0f;
                m_bulldozer.climbPhase = 0;
                m_bulldozer.mode = DozerMode::OnDock;
                m_bulldozer.onDock = true;
                m_bulldozer.hasTarget = false;
            }
        }
        break;
    }
    }

    m_bulldozer.wheelPhase += std::abs(m_bulldozer.vx) * dt * 0.12f;

    // Exhaust smoke puffs
    m_bulldozer.smokeTimer += dt;
    if (m_bulldozer.smokeTimer >= 0.14f) {
        m_bulldozer.smokeTimer = 0.0f;
        SmokePuff p;
        p.x = m_bulldozer.x - m_bulldozer.direction * (m_bulldozer.width * 0.18f);
        p.y = m_bulldozer.y - m_bulldozer.height - 2.0f;
        p.vx = -m_bulldozer.direction * 18.0f + randRange(-8.0f, 8.0f);
        p.vy = -34.0f;
        p.radius = 2.8f;
        p.life = 1.0f;
        m_bulldozer.smoke.push_back(p);
    }

    // Blade position scoops snow strictly in front of the blade so snow can keep piling behind it
    const float bladeX = m_bulldozer.x + m_bulldozer.direction * (m_bulldozer.width * 0.52f);
    if (activeScoopSurf && !activeScoopSurf->bins.empty() && std::abs(m_bulldozer.vx) > 5.0f) {
        const float surfLeft = static_cast<float>(activeScoopSurf->geom.left());
        int bCenter = static_cast<int>((bladeX - surfLeft) / SurfaceSnow::kBinWidth);
        for (int off = -2; off <= 2; ++off) {
            int b = bCenter + off;
            if (b >= 0 && b < activeScoopSurf->binCount()) {
                if (activeScoopSurf->bins[b] > 0.25f) {
                    m_bulldozer.snowWave = std::min(38.0f, m_bulldozer.snowWave + activeScoopSurf->bins[b] * 0.45f);
                    activeScoopSurf->bins[b] = 0.0f;
                    if (rand01() < 0.25f) {
                        spawnBurst(bladeX, m_bulldozer.y - 8.0f, 1, 0.65f);
                    }
                }
            }
        }
    }

    // Clean up cursor-formed or loose snowballs in the bulldozer's path
    for (int i = static_cast<int>(m_snowballs.size()) - 1; i >= 0; --i) {
        const auto &b = m_snowballs[i];
        if (b.grabbed) {
            continue;
        }
        const bool hitBlade = std::abs(b.x - bladeX) <= b.radius + 14.0f || std::abs(b.x - m_bulldozer.x) <= m_bulldozer.width * 0.55f + b.radius;
        if (hitBlade && std::abs((b.y + b.radius) - m_bulldozer.y) <= b.radius * 2.0f + 22.0f) {
            m_bulldozer.snowWave = std::min(38.0f, m_bulldozer.snowWave + b.radius * 0.85f);
            spawnBurst(b.x, b.y, std::clamp(static_cast<int>(b.radius * 1.4f), 10, 24), 1.15f);
            m_snowballs.erase(m_snowballs.begin() + i);
            if (m_grabbedBallIdx == i) {
                m_grabbedBallIdx = -1;
            } else if (m_grabbedBallIdx > i) {
                --m_grabbedBallIdx;
            }
        }
    }

    // Crumble any snowmen hit by the bulldozer!
    for (int i = static_cast<int>(m_snowmen.size()) - 1; i >= 0; --i) {
        const auto &sm = m_snowmen[i];
        if (std::abs(sm.x - bladeX) < sm.baseR + 14.0f && std::abs(sm.y - m_bulldozer.y) < 30.0f) {
            spawnBurst(sm.x, sm.y - sm.baseR, 32, 1.4f);
            m_snowmen.erase(m_snowmen.begin() + i);
        }
    }

    // Spill pushed snow wave when reaching edge of active surface
    if (activeScoopSurf && m_bulldozer.snowWave > 1.5f) {
        const float sMin = static_cast<float>(activeScoopSurf->geom.left());
        const float sMax = static_cast<float>(activeScoopSurf->geom.right());
        if (bladeX >= sMax - 6.0f) {
            dumpWaveOffEdge(sMax, m_bulldozer.y, 1.0f);
        } else if (bladeX <= sMin + 6.0f) {
            dumpWaveOffEdge(sMin, m_bulldozer.y, -1.0f);
        }
    }
}

void SnowPhysics::step(float dt,
                       const QRectF &virtualBounds,
                       const std::vector<QRectF> &screens,
                       const std::vector<WindowCollider> &colliders,
                       bool fullscreenActive)
{
    if (!m_settings.enabled) {
        return;
    }

    const float clampedDt = std::clamp(dt, 0.001f, 0.05f);
    m_time += clampedDt;

    syncSurfaces(screens, colliders, clampedDt);

    // Maintain flake population proportional to density & screen width
    const float targetFlakes = (240.0f + 2200.0f * m_settings.density)
                             * std::max(1.0f, static_cast<float>(virtualBounds.width()) / 1920.0f);
    if (m_flakes.empty()) {
        // Quick initial soft sprinkle at top
        int initCount = std::min(80, static_cast<int>(targetFlakes * 0.15f));
        for (int i = 0; i < initCount; ++i) {
            spawnFlake(virtualBounds, false);
        }
    }

    const float spawnRate = (targetFlakes / 4.5f); // flakes/sec
    m_spawnAccum += spawnRate * clampedDt;
    while (m_spawnAccum >= 1.0f && m_flakes.size() < static_cast<size_t>(targetFlakes) && m_flakes.size() < kMaxFlakes) {
        spawnFlake(virtualBounds, false);
        m_spawnAccum -= 1.0f;
    }
    if (m_flakes.size() >= static_cast<size_t>(targetFlakes)) {
        m_spawnAccum = 0.0f;
    }

    updateDockMagnificationBounce(clampedDt);
    updateFlakes(clampedDt, virtualBounds, colliders, fullscreenActive);
    updateSurfaceRelaxation(clampedDt, colliders, fullscreenActive);
    updateDeepSnow(clampedDt, virtualBounds, screens);
    updateTrees(clampedDt, screens, colliders);
    updateSanta(clampedDt, virtualBounds);
    updateSnowballs(clampedDt, virtualBounds, colliders);
    updateSnowmen(clampedDt, virtualBounds, colliders);
    updateDroppedCaps(clampedDt, virtualBounds, colliders);
    updateBulldozer(clampedDt, virtualBounds, screens, fullscreenActive);
}

} // namespace OpenSnow

#include "snoweffect.h"

#include <core/output.h>
#include <core/renderviewport.h>
#include <input.h>
#include <input_event.h>
#include <wayland/surface.h>

#include <QAction>
#include <QDBusConnection>
#include <QKeyEvent>
#include <algorithm>
#include <cmath>

namespace KWin
{

namespace
{
inline QRectF toQRectF(const RectF &r)
{
    return QRectF(r.x(), r.y(), r.width(), r.height());
}

void effectiveDockBounds(EffectWindow *w,
                         QRectF &outTopGeom,
                         QRectF &outFootprintGeom,
                         std::vector<float> &outBaseDrop)
{
    const QRectF fg = toQRectF(w->frameGeometry());
    outTopGeom = fg;
    outFootprintGeom = fg;
    outBaseDrop.clear();

    if (!w->isDock()) {
        return;
    }

    SurfaceInterface *surf = w->surface();
    if (!surf) {
        return;
    }

    const QPointF origin = toQRectF(w->clientGeometry()).topLeft();
    auto sampleRegion = [&](const RegionF &reg) -> bool {
        if (reg.isEmpty()) {
            return false;
        }
        const QRectF br = toQRectF(reg.boundingRect());
        const QRectF world = br.translated(origin).intersected(fg);
        if (world.width() < 24.0 || world.height() < 12.0) {
            return false;
        }
        outTopGeom = world;
        outFootprintGeom = world;

        const auto rects = reg.rects();
        if (rects.size() > 1) {
            const int nBins = std::max(1, static_cast<int>(std::ceil(world.width() / OpenSnow::SurfaceSnow::kBinWidth)));
            const float sentinel = static_cast<float>(world.height()) + 1.0f;
            outBaseDrop.assign(nBins, sentinel);
            const double maxSampleY = world.top() + world.height() * 0.55;
            for (const RectF &rr : rects) {
                const QRectF wr = toQRectF(rr).translated(origin).intersected(fg);
                if (wr.isEmpty() || wr.top() > maxSampleY) {
                    continue;
                }
                const float drop = static_cast<float>(std::max(0.0, wr.top() - world.top()));
                int b0 = std::max(0, static_cast<int>(std::floor((wr.left() - world.left()) / OpenSnow::SurfaceSnow::kBinWidth)));
                int b1 = std::min(nBins - 1, static_cast<int>(std::floor((wr.right() - world.left()) / OpenSnow::SurfaceSnow::kBinWidth)));
                for (int b = b0; b <= b1; ++b) {
                    outBaseDrop[b] = std::min(outBaseDrop[b], drop);
                }
            }
            for (float &d : outBaseDrop) {
                if (d >= sentinel - 0.5f) {
                    d = 0.0f;
                }
            }
        }
        return true;
    };

    if (sampleRegion(surf->blurRegion())) {
        return;
    }
    if (sampleRegion(surf->opaque())) {
        return;
    }
    sampleRegion(surf->input());
}
} // namespace

class SnowInputFilter : public InputEventFilter
{
public:
    SnowInputFilter(OpenSnow::SnowPhysics &physics,
                    bool &interceptionActive,
                    bool &rightAltHeld,
                    std::function<void()> onRightAltChanged)
        : InputEventFilter(InputFilterOrder::GlobalShortcut)
        , m_physics(physics)
        , m_interceptionActive(interceptionActive)
        , m_rightAltHeld(rightAltHeld)
        , m_onRightAltChanged(std::move(onRightAltChanged))
    {
    }

    bool keyboardKey(KeyboardKeyEvent *event) override
    {
        if (!event || !m_physics.settings().enabled) {
            return false;
        }
        const bool isRightAlt = (event->nativeVirtualKey == 0xffea)   // XKB_KEY_Alt_R
                             || (event->nativeVirtualKey == 0xfe03)   // XKB_KEY_ISO_Level3_Shift
                             || (event->nativeScanCode == 100)        // evdev KEY_RIGHTALT
                             || (event->nativeScanCode == 108)        // XKB KEY_RIGHTALT + 8
                             || (event->key == Qt::Key_AltGr);
        if (!isRightAlt) {
            return false;
        }
        if (event->state == KeyboardKeyState::Pressed && !m_rightAltHeld) {
            m_rightAltHeld = true;
            m_onRightAltChanged();
        } else if (event->state == KeyboardKeyState::Released && m_rightAltHeld) {
            m_rightAltHeld = false;
            m_onRightAltChanged();
        }
        return false;
    }

    bool pointerButton(PointerButtonEvent *event) override
    {
        if (!event || !m_physics.settings().enabled || m_interceptionActive) {
            return false;
        }
        if (event->button != Qt::LeftButton) {
            return false;
        }
        if (event->state == PointerButtonState::Pressed) {
            if (m_physics.tryCutTreeAt(event->position)) {
                effects->addRepaintFull();
                return true;
            }
            if (m_physics.tryGrabInteractiveItem(event->position)) {
                effects->addRepaintFull();
                return true;
            }
            return false;
        }
        if (m_physics.hasInteractiveGrab()) {
            m_physics.releaseInteractiveGrab(event->position);
            effects->addRepaintFull();
            return true;
        }
        return false;
    }

    bool pointerMotion(PointerMotionEvent *event) override
    {
        if (!event || !m_physics.settings().enabled || m_interceptionActive) {
            return false;
        }
        if (m_physics.hasInteractiveGrab()) {
            m_physics.updateCursor(event->position, 0.016f);
            m_physics.moveInteractiveGrab(event->position);
            effects->addRepaintFull();
            return true;
        }
        return false;
    }

private:
    OpenSnow::SnowPhysics &m_physics;
    bool &m_interceptionActive;
    bool &m_rightAltHeld;
    std::function<void()> m_onRightAltChanged;
};

KWIN_EFFECT_FACTORY(OpenSnowEffect, "opensnow.json")

OpenSnowEffect::OpenSnowEffect()
{
    // Register DBus interface so opensnow-app can live-control everything
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.registerObject(QStringLiteral("/OpenSnow"), this, QDBusConnection::ExportAllSlots);
    bus.registerService(QStringLiteral("org.opensnow.Effect"));

    connect(effects, &EffectsHandler::windowDeleted, this, &OpenSnowEffect::slotWindowDeleted);
    connect(effects, &EffectsHandler::mouseChanged, this, &OpenSnowEffect::slotMouseChanged);

    m_inputFilter = std::make_unique<SnowInputFilter>(
        m_physics, m_interceptionActive, m_rightAltHeld, [this]() {
            m_physics.setTempSculpt(m_rightAltHeld);
            if (!m_rightAltHeld && m_physics.hasInteractiveGrab()) {
                m_physics.releaseInteractiveGrab(effects->cursorPos());
            }
            updateInputInterception();
            effects->addRepaintFull();
        });
    if (KWin::input()) {
        KWin::input()->installInputEventFilter(m_inputFilter.get());
    }

    // Global safety shortcut (Meta+Shift+S) to toggle Sculpt Mode quickly
    auto *sculptAction = new QAction(this);
    sculptAction->setObjectName(QStringLiteral("OpenSnowToggleSculpt"));
    sculptAction->setText(QStringLiteral("OpenSnow: Toggle Sculpt Mode"));
    connect(sculptAction, &QAction::triggered, this, &OpenSnowEffect::slotToggleSculptShortcut);

    reconfigure(ReconfigureAll);
    emitRepaintIfActive();
}

OpenSnowEffect::~OpenSnowEffect()
{
    if (KWin::input() && m_inputFilter) {
        KWin::input()->uninstallInputEventFilter(m_inputFilter.get());
    }
    m_inputFilter.reset();
    if (m_interceptionActive) {
        effects->stopMouseInterception(this);
        m_interceptionActive = false;
    }
    if (m_keyboardGrabbed) {
        effects->ungrabKeyboard();
        m_keyboardGrabbed = false;
    }
    effects->makeOpenGLContextCurrent();
    m_renderer.cleanup();
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.unregisterObject(QStringLiteral("/OpenSnow"));
    bus.unregisterService(QStringLiteral("org.opensnow.Effect"));
}

void OpenSnowEffect::reconfigure(ReconfigureFlags /*flags*/)
{
    emitRepaintIfActive();
}

void OpenSnowEffect::emitRepaintIfActive()
{
    if (m_physics.settings().enabled) {
        effects->addRepaintFull();
    }
}

void OpenSnowEffect::updateInputInterception()
{
    const bool manualSculpt = m_physics.settings().enabled && m_physics.settings().sculptMode;
    const bool wantIntercept = m_physics.settings().enabled && (manualSculpt || m_rightAltHeld);
    if (wantIntercept && !m_interceptionActive) {
        effects->startMouseInterception(this, Qt::OpenHandCursor);
        m_interceptionActive = true;
    } else if (!wantIntercept && m_interceptionActive) {
        effects->stopMouseInterception(this);
        m_interceptionActive = false;
    }

    if (manualSculpt && !m_keyboardGrabbed) {
        m_keyboardGrabbed = effects->grabKeyboard(this);
    } else if (!manualSculpt && m_keyboardGrabbed) {
        effects->ungrabKeyboard();
        m_keyboardGrabbed = false;
    }
}

bool OpenSnowEffect::isActive() const
{
    return m_physics.settings().enabled;
}

void OpenSnowEffect::prePaintScreen(ScreenPrePaintData &data)
{
    if (!m_physics.settings().enabled) {
        effects->prePaintScreen(data);
        return;
    }

    float dt = 0.016f;
    if (!m_timerStarted) {
        m_frameTimer.start();
        m_timerStarted = true;
    } else {
        qint64 ns = m_frameTimer.nsecsElapsed();
        // Avoid double-stepping physics on multi-output compositing passes within the same frame
        if (ns >= 4'000'000) {
            m_frameTimer.restart();
            dt = static_cast<float>(static_cast<double>(ns) / 1'000'000'000.0);

            std::vector<QRectF> screenRects;
            const auto screens = effects->screens();
            screenRects.reserve(static_cast<size_t>(screens.size()));
            for (LogicalOutput *scr : screens) {
                screenRects.push_back(toQRectF(scr->geometryF()));
            }

            m_frameColliders.clear();
            const auto windows = effects->stackingOrder();
            EffectWindow *activeWin = effects->activeWindow();
            std::vector<QRectF> fullscreenRects;
            int stackIdx = 0;
            int maxNormalStack = 0;
            for (EffectWindow *w : windows) {
                if (!w || w->isDeleted() || w->isDesktop() || w->isMinimized() || w->isHidden()
                    || w->isHiddenByShowDesktop() || !w->isOnCurrentDesktop() || !w->isOnCurrentActivity()
                    || w->isTooltip() || w->isPopupMenu() || w->isDropdownMenu() || w->isComboBox()
                    || w->isDNDIcon() || w->isOutline() || w->opacity() < 0.05) {
                    continue;
                }
                if (w->isFullScreen()) {
                    fullscreenRects.push_back(toQRectF(w->frameGeometry()));
                    continue;
                }
                QRectF geom;
                QRectF footprint;
                std::vector<float> baseDrop;
                effectiveDockBounds(w, geom, footprint, baseDrop);
                if (geom.width() < 24.0 || geom.height() < 12.0) {
                    continue;
                }
                if (w->isDock()) {
                    QRectF scrGeom;
                    if (w->screen()) {
                        scrGeom = toQRectF(w->screen()->geometryF());
                    }
                    // Top-edge menu bars/panels have no visible space above them and would
                    // swallow entering snow and occlude maximized windows sitting flush below.
                    const bool isTopEdgePanel = !scrGeom.isNull()
                        && geom.top() <= scrGeom.top() + 4.0
                        && geom.height() < scrGeom.height() * 0.35;
                    if (isTopEdgePanel) {
                        continue;
                    }
                }
                OpenSnow::WindowCollider col;
                col.window = w;
                col.geom = geom;
                col.footprintGeom = footprint;
                col.baseDrop = std::move(baseDrop);
                col.isDock = w->isDock();
                col.isActive = (w == activeWin && !col.isDock);
                col.stackingOrder = stackIdx;
                if (!col.isDock) {
                    maxNormalStack = stackIdx;
                }
                m_frameColliders.push_back(std::move(col));
                ++stackIdx;
            }
            m_midSplitStackIdx = maxNormalStack / 2;

            bool fullscreenActive = false;
            if (!fullscreenRects.empty()) {
                bool anyDockVisible = false;
                for (const auto &c : m_frameColliders) {
                    if (c.isDock) {
                        anyDockVisible = true;
                        for (const QRectF &fs : fullscreenRects) {
                            if (fs.intersects(c.footprintGeom)) {
                                fullscreenActive = true;
                                break;
                            }
                        }
                    }
                }
                if (!anyDockVisible) {
                    fullscreenActive = true;
                }
            }

            m_physics.updateCursor(effects->cursorPos(), dt);
            m_physics.step(dt, QRectF(effects->virtualScreenGeometry()), screenRects, m_frameColliders, fullscreenActive);
        }
    }

    effects->prePaintScreen(data);
}

void OpenSnowEffect::paintScreen(const RenderTarget &renderTarget,
                                 const RenderViewport &viewport,
                                 int mask,
                                 const Region &deviceRegion,
                                 LogicalOutput *screen)
{
    m_paintedBackSnow = false;
    m_paintedMidSnow = false;

    effects->paintScreen(renderTarget, viewport, mask, deviceRegion, screen);

    if (!m_physics.settings().enabled || !effects->isOpenGLCompositing()) {
        return;
    }

    if (!m_paintedBackSnow) {
        m_renderer.renderFlakesBand(viewport, m_physics.flakes(), OpenSnow::DepthBand::Background);
        m_paintedBackSnow = true;
    }
    if (!m_paintedMidSnow && m_physics.settings().depth3D) {
        m_renderer.renderFlakesBand(viewport, m_physics.flakes(), OpenSnow::DepthBand::Midground,
                                    m_physics.settings(), m_frameColliders);
        m_paintedMidSnow = true;
    }

    // Christmas trees on dock sides & floor snow
    m_renderer.renderChristmasTrees(viewport, m_physics.trees(), m_physics.time());

    const bool cancelBottom = m_physics.settings().ignoreFocusedWindow && m_physics.settings().cancelBottomSnow;
    if (!cancelBottom) {
        for (const auto &surf : m_physics.surfaces()) {
            if (surf.isFloor) {
                m_renderer.renderSurfaceSnow(viewport, surf);
            }
        }
    }

    // Floor snowballs, snowmen, and dropped Santa caps
    m_renderer.renderSnowballs(viewport, m_physics.snowballs(), nullptr, true);
    m_renderer.renderSnowmen(viewport, m_physics.snowmen(), nullptr, true);
    m_renderer.renderDroppedCaps(viewport, m_physics.droppedCaps(), nullptr, true);

    // Deep full-screen snow drift wall (grows when Melt Speed == 0; bulldozer carves tunnels through it)
    if (!cancelBottom) {
        m_renderer.renderDeepSnow(viewport, m_physics.deepSnow(), m_physics.time());
    }

    // Bulldozer on top of dock/floor/deep snow
    m_renderer.renderBulldozer(viewport, m_physics.bulldozer());

    // Santa Claus & sleigh flying across the sky
    m_renderer.renderSanta(viewport, m_physics.santa());

    // Foreground flakes in front of all windows & dock
    m_renderer.renderFlakesBand(viewport, m_physics.flakes(), OpenSnow::DepthBand::Foreground,
                                m_physics.settings(), m_frameColliders);
}

void OpenSnowEffect::paintWindow(const RenderTarget &renderTarget,
                                 const RenderViewport &viewport,
                                 EffectWindow *w,
                                 int mask,
                                 const Region &deviceRegion,
                                 WindowPaintData &data)
{
    effects->paintWindow(renderTarget, viewport, w, mask, deviceRegion, data);

    if (!m_physics.settings().enabled || !effects->isOpenGLCompositing() || !w) {
        return;
    }

    // 1. Background snow directly above wallpaper (behind all windows)
    if (w->isDesktop() && !m_paintedBackSnow) {
        m_renderer.renderFlakesBand(viewport, m_physics.flakes(), OpenSnow::DepthBand::Background);
        m_paintedBackSnow = true;
        return;
    }

    // 2. Check if this window is one of our snow-collecting surfaces
    int myStack = -1;
    bool isTracked = false;
    bool isFocusedWin = false;
    bool isDockWin = false;
    for (const auto &c : m_frameColliders) {
        if (c.window == w) {
            myStack = c.stackingOrder;
            isFocusedWin = c.isActive;
            isDockWin = c.isDock;
            isTracked = true;
            break;
        }
    }

    if (!isTracked) {
        return;
    }

    // Draw Midground flakes halfway through the window stack for true 3D interleaving
    if (m_physics.settings().depth3D && !m_paintedMidSnow && myStack >= m_midSplitStackIdx) {
        m_renderer.renderFlakesBand(viewport, m_physics.flakes(), OpenSnow::DepthBand::Midground,
                                    m_physics.settings(), m_frameColliders);
        m_paintedMidSnow = true;
    }

    if (m_physics.settings().ignoreFocusedWindow && isFocusedWin && !isDockWin) {
        return;
    }
    if (m_physics.settings().ignoreFocusedWindow && m_physics.settings().cancelBottomSnow && isDockWin) {
        return;
    }

    // Draw snow cap, snowballs, and snowmen attached to this window right after painting it,
    // so windows stacked above it naturally occlude it!
    QPointF winOffset;
    if (std::abs(data.xScale() - 1.0) < 0.02 && std::abs(data.yScale() - 1.0) < 0.02) {
        winOffset = QPointF(data.xTranslation(), data.yTranslation());
    }
    if (const OpenSnow::SurfaceSnow *surf = m_physics.surfaceForWindow(w)) {
        m_renderer.renderSurfaceSnow(viewport, *surf, winOffset);
    }
    m_renderer.renderSnowballs(viewport, m_physics.snowballs(), w, false, winOffset);
    m_renderer.renderSnowmen(viewport, m_physics.snowmen(), w, false, winOffset);
    m_renderer.renderDroppedCaps(viewport, m_physics.droppedCaps(), w, false, winOffset);
}

void OpenSnowEffect::postPaintScreen()
{
    effects->postPaintScreen();
    if (m_physics.settings().enabled) {
        effects->addRepaintFull();
    }
}

void OpenSnowEffect::slotWindowDeleted(EffectWindow *w)
{
    m_physics.removeWindow(w);
}

void OpenSnowEffect::slotMouseChanged(const QPointF &pos,
                                      const QPointF & /*oldpos*/,
                                      Qt::MouseButtons /*buttons*/,
                                      Qt::MouseButtons /*oldbuttons*/,
                                      Qt::KeyboardModifiers /*modifiers*/,
                                      Qt::KeyboardModifiers /*oldmodifiers*/)
{
    if (!m_physics.settings().enabled) {
        return;
    }
    m_physics.updateCursor(pos, 0.016f);
}

void OpenSnowEffect::pointerMotion(PointerMotionEvent *event)
{
    if (!event) {
        return;
    }
    m_physics.updateCursor(event->position, 0.016f);
    if (m_interceptionActive) {
        m_physics.onPointerMove(event->position);
        effects->addRepaintFull();
    }
}

void OpenSnowEffect::pointerButton(PointerButtonEvent *event)
{
    if (!event || !m_interceptionActive) {
        return;
    }
    if (event->state == PointerButtonState::Pressed) {
        m_physics.onPointerDown(event->position, event->button);
    } else {
        m_physics.onPointerUp(event->position, event->button);
    }
    effects->addRepaintFull();
}

void OpenSnowEffect::grabbedKeyboardEvent(QKeyEvent *e)
{
    if (!e) {
        return;
    }
    if (e->type() == QEvent::KeyPress) {
        if (e->key() == Qt::Key_Escape && m_physics.settings().sculptMode) {
            setSculptMode(false);
        } else if (e->key() == Qt::Key_Left) {
            m_physics.steerBulldozer(-1.0f);
        } else if (e->key() == Qt::Key_Right) {
            m_physics.steerBulldozer(1.0f);
        }
    } else if (e->type() == QEvent::KeyRelease) {
        if (e->key() == Qt::Key_Left || e->key() == Qt::Key_Right) {
            m_physics.steerBulldozer(0.0f);
        }
    }
}

void OpenSnowEffect::slotToggleSculptShortcut()
{
    setSculptMode(!m_physics.settings().sculptMode);
}

// --- DBus Slots ---

void OpenSnowEffect::setEnabled(bool enabled)
{
    m_physics.settingsMut().enabled = enabled;
    updateInputInterception();
    if (enabled) {
        m_timerStarted = false;
        effects->addRepaintFull();
    } else {
        effects->addRepaintFull();
    }
}

bool OpenSnowEffect::isEnabled() const
{
    return m_physics.settings().enabled;
}

void OpenSnowEffect::setFlowDirection(int dir)
{
    m_physics.settingsMut().flowDirection = (dir < 0) ? -1 : 1;
}

void OpenSnowEffect::setFallSpeed(double speed)
{
    m_physics.settingsMut().fallSpeed = std::clamp(static_cast<float>(speed), 15.0f, 350.0f);
}

void OpenSnowEffect::setWindSpeed(double speed)
{
    m_physics.settingsMut().windSpeed = std::clamp(static_cast<float>(speed), 0.0f, 300.0f);
}

void OpenSnowEffect::setWindDirection(double degrees)
{
    m_physics.settingsMut().windDirectionDeg = static_cast<float>(degrees);
}

void OpenSnowEffect::setDensity(double density)
{
    m_physics.settingsMut().density = std::clamp(static_cast<float>(density), 0.05f, 1.0f);
}

void OpenSnowEffect::setFlakeSize(double size)
{
    m_physics.settingsMut().flakeSize = std::clamp(static_cast<float>(size), 0.4f, 3.0f);
}

void OpenSnowEffect::setMeltRate(double rate)
{
    m_physics.settingsMut().meltRate = std::clamp(static_cast<float>(rate), 0.0f, 1.0f);
}

void OpenSnowEffect::setCursorWake(double wake)
{
    m_physics.settingsMut().cursorWake = std::clamp(static_cast<float>(wake), 0.0f, 2.5f);
}

void OpenSnowEffect::setDepth3D(bool enabled)
{
    m_physics.settingsMut().depth3D = enabled;
}

void OpenSnowEffect::setCollectDockSides(bool collect)
{
    m_physics.settingsMut().collectDockSides = collect;
}

void OpenSnowEffect::setSculptMode(bool sculpt)
{
    m_physics.settingsMut().sculptMode = sculpt;
    updateInputInterception();
}

void OpenSnowEffect::setReduceWindowSnow(bool reduce)
{
    m_physics.settingsMut().reduceWindowSnow = reduce;
    effects->addRepaintFull();
}

void OpenSnowEffect::setIgnoreFocusedWindow(bool ignore)
{
    m_physics.settingsMut().ignoreFocusedWindow = ignore;
    effects->addRepaintFull();
}

void OpenSnowEffect::setCancelBottomSnow(bool cancel)
{
    m_physics.settingsMut().cancelBottomSnow = cancel;
    effects->addRepaintFull();
}

void OpenSnowEffect::spawnBulldozer()
{
    if (!m_physics.settings().enabled) {
        setEnabled(true);
    }
    m_physics.spawnBulldozer();
    effects->addRepaintFull();
}

void OpenSnowEffect::setBulldozerEnabled(bool enabled)
{
    if (enabled && !m_physics.settings().enabled) {
        setEnabled(true);
    }
    m_physics.setBulldozerEnabled(enabled);
    effects->addRepaintFull();
}

bool OpenSnowEffect::isBulldozerActive() const
{
    return m_physics.isBulldozerActive();
}

void OpenSnowEffect::steerBulldozer(double dir)
{
    m_physics.steerBulldozer(static_cast<float>(dir));
}

void OpenSnowEffect::clearSnow()
{
    m_physics.clearSnow();
    effects->addRepaintFull();
}

void OpenSnowEffect::clearSnowmen()
{
    m_physics.clearSnowmen();
    effects->addRepaintFull();
}

void OpenSnowEffect::spawnChristmasTree()
{
    if (!m_physics.settings().enabled) {
        setEnabled(true);
    }
    if (!m_physics.settings().collectDockSides) {
        setCollectDockSides(true);
    }
    m_physics.spawnTreeNow();
    effects->addRepaintFull();
}

void OpenSnowEffect::spawnSanta()
{
    if (!m_physics.settings().enabled) {
        setEnabled(true);
    }
    m_physics.spawnSantaNow();
    effects->addRepaintFull();
}

QVariantMap OpenSnowEffect::getSettings() const
{
    const auto &s = m_physics.settings();
    return QVariantMap{
        {QStringLiteral("apiVersion"), 5},
        {QStringLiteral("enabled"), s.enabled},
        {QStringLiteral("flowDirection"), s.flowDirection},
        {QStringLiteral("fallSpeed"), static_cast<double>(s.fallSpeed)},
        {QStringLiteral("windSpeed"), static_cast<double>(s.windSpeed)},
        {QStringLiteral("windDirection"), static_cast<double>(s.windDirectionDeg)},
        {QStringLiteral("density"), static_cast<double>(s.density)},
        {QStringLiteral("flakeSize"), static_cast<double>(s.flakeSize)},
        {QStringLiteral("meltRate"), static_cast<double>(s.meltRate)},
        {QStringLiteral("cursorWake"), static_cast<double>(s.cursorWake)},
        {QStringLiteral("depth3D"), s.depth3D},
        {QStringLiteral("collectDockSides"), s.collectDockSides},
        {QStringLiteral("sculptMode"), s.sculptMode},
        {QStringLiteral("reduceWindowSnow"), s.reduceWindowSnow},
        {QStringLiteral("ignoreFocusedWindow"), s.ignoreFocusedWindow},
        {QStringLiteral("cancelBottomSnow"), s.cancelBottomSnow},
    };
}

} // namespace KWin

#include "snoweffect.moc"

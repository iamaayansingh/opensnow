#pragma once

#include <QPointF>
#include <QRectF>
#include <cstdint>
#include <vector>

namespace KWin
{
class EffectWindow;
}

namespace OpenSnow
{

struct SnowSettings {
    bool enabled = true;
    int flowDirection = 1;         // +1 = Top -> Bottom, -1 = Bottom -> Top
    float fallSpeed = 95.0f;       // base vertical speed (px/s)
    float windSpeed = 35.0f;       // px/s directional push (0..300)
    float windDirectionDeg = 15.0f; // 0 = right, 90 = down, 180 = left, 270 = up
    float density = 0.55f;         // 0.1..1.0
    float flakeSize = 1.0f;        // 0.5..2.5
    float meltRate = 0.15f;        // 0.0..1.0
    float cursorWake = 1.0f;       // 0.0..2.0
    bool depth3D = true;           // behind / mid / front window layering
    bool collectDockSides = true;  // true = pile on screen floor beside dock, false = void
    bool sculptMode = false;       // true = click-drag scoops snowballs to build snowmen
    bool reduceWindowSnow = false; // ~10-20% less snow on/falling from windows (especially focused)
    bool ignoreFocusedWindow = false; // hide snow on active/focused window while bottom still piles
    bool cancelBottomSnow = false; // when ignoring focused window, also stop bottom piling
};

enum class DepthBand : uint8_t {
    Background = 0, // Behind all normal windows
    Midground = 1,  // Interleaved between windows
    Foreground = 2, // In front of windows & dock
};

struct Snowflake {
    float x = 0.0f;
    float y = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    float z = 0.5f;         // 0.0 (far) .. 1.0 (near)
    float radius = 3.0f;
    float phase = 0.0f;
    float flutterFreq = 2.0f;
    float alpha = 0.85f;
    float rotation = 0.0f;
    float rotSpeed = 0.0f;
    DepthBand band = DepthBand::Foreground;
    bool active = true;
};

struct WindowCollider {
    KWin::EffectWindow *window = nullptr;
    QRectF geom;
    QRectF footprintGeom;
    std::vector<float> baseDrop; // downward curve per kBinWidth column (e.g. rounded dock corners)
    bool isDock = false;
    bool isActive = false;
    int stackingOrder = 0; // higher = closer to viewer (top)
};

struct SurfaceSnow {
    static constexpr float kBinWidth = 4.0f;
    static constexpr float kMaxThickness = 46.0f;

    KWin::EffectWindow *window = nullptr; // nullptr for screen floor
    int screenIndex = -1;
    QRectF prevGeom;
    QRectF geom;
    QRectF footprintGeom;
    bool isDock = false;
    bool isFloor = false;
    bool isActive = false;
    int stackingOrder = 0;
    float vx = 0.0f;
    float vy = 0.0f;
    std::vector<float> bins;     // snow height (px) per kBinWidth column
    std::vector<float> baseDrop; // px below geom.top() per column (for rounded dock corners)
    std::vector<float> bounceY;  // upward bounce displacement (px) when dock icon magnifies
    std::vector<float> bounceVy; // vertical bounce velocity (px/s)
    float prevHoverX = -1.0f;
    bool wasHovered = false;

    int binCount() const { return static_cast<int>(bins.size()); }
};

struct Snowball {
    float x = 0.0f;
    float y = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    float peakY = 0.0f; // highest (smallest Y) reached since release/grab for shatter check
    float radius = 8.0f;
    float rotation = 0.0f;
    bool grabbed = false;
    bool grounded = false;
    KWin::EffectWindow *attachedWindow = nullptr;
    float localX = 0.0f; // offset from attachedWindow left if attached
    float localY = 0.0f; // offset from attachedWindow top (negative = above top)
};

struct Snowman {
    float x = 0.0f;
    float y = 0.0f; // bottom of base sphere
    float vx = 0.0f;
    float vy = 0.0f;
    float peakY = 0.0f;
    float baseR = 20.0f;
    float midR = 14.0f;
    float headR = 10.0f;
    float wobbleAngle = 0.0f;
    float wobbleVel = 0.0f;
    float facing = 1.0f;
    bool grabbed = false;
    float grabOffsetX = 0.0f;
    float grabOffsetY = 0.0f;
    bool sinking = false;
    float sinkDepth = 0.0f;
    KWin::EffectWindow *attachedWindow = nullptr;
    float localX = 0.0f;
    bool onFloor = false;
    int screenIndex = 0;
};

struct DroppedCap {
    float x = 0.0f;
    float y = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    float angle = 0.0f;
    float radius = 10.0f;
    float facing = 1.0f;
    float life = 45.0f;
    bool grounded = false;
    KWin::EffectWindow *attachedWindow = nullptr;
    float localX = 0.0f;
};

struct ChristmasTree {
    float x = 0.0f;
    float y = 0.0f; // bottom of trunk/stump on screen floor
    float height = 74.0f;
    float width = 46.0f;
    float growth = 0.0f; // 0..1 sprout animation
    float life = 55.0f;
    float swayAngle = 0.0f;
    float swayVel = 0.0f;
    bool cut = false;
    bool fallenOnGround = false;
    float fallDir = 1.0f;         // +1 falls right, -1 falls left
    float cutAngle = 0.0f;        // radians tilt as felled tree topples onto ground
    float cutAngVel = 0.0f;
    float groundRestTimer = 5.0f; // stays on ground for 5s before disappearing
    float fadeAlpha = 1.0f;       // fades 1 -> 0 after groundRestTimer expires
    bool onLeftSide = true;
    uint32_t seed = 1;
};

struct SantaSparkle {
    float x = 0.0f;
    float y = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    float radius = 2.5f;
    float life = 1.0f;
    bool gold = true;
};

struct SantaFlyover {
    bool active = false;
    float x = 0.0f;
    float y = 0.0f;
    float baseY = 140.0f;
    float vx = 0.0f;
    float direction = 1.0f;
    float phase = 0.0f;
    float sparkleTimer = 0.0f;
    std::vector<SantaSparkle> sparkles;
};

struct DeepSnowGrid {
    static constexpr float kCellSize = 12.0f;
    int cols = 0;
    int rows = 0;
    QRectF bounds;
    std::vector<float> colHeight; // snow height (px from bounds.bottom() upward) per column
    std::vector<uint8_t> carved;  // 0 = solid snow, 1 = carved/cleared by bulldozer
    float maxHeight = 0.0f;
};

struct SmokePuff {
    float x = 0.0f;
    float y = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    float radius = 4.0f;
    float life = 1.0f;
};

enum class DozerMode : uint8_t {
    OnDock = 0,
    Falling = 1,
    OnFloor = 2,
    Climbing = 3,
    OnWindow = 4,
    ClearingDeep = 5,
};

struct Bulldozer {
    bool active = false;
    DozerMode mode = DozerMode::OnDock;
    float x = 0.0f;
    float y = 0.0f; // bottom of treads resting on dock/floor/window
    float vx = 0.0f;
    float vy = 0.0f;
    float pitchAngle = 0.0f; // tilt in radians (e.g. climbing onto dock or falling)
    float width = 48.0f;
    float height = 28.0f;
    float direction = 1.0f; // +1 right, -1 left
    float wheelPhase = 0.0f;
    float snowWave = 0.0f;  // snow currently pushed in front of blade
    float smokeTimer = 0.0f;
    float idleTimer = 0.0f;
    float scanTimer = 0.0f;
    float floorClearTimer = 0.0f;
    float targetX = 0.0f;
    bool hasTarget = false;
    bool grabbed = false;
    float grabOffsetX = 0.0f;
    float grabOffsetY = 0.0f;
    uint8_t climbPhase = 0; // 0 = approach side wall, 1 = climb side wall, 2 = crest onto dock
    bool manualControl = false;
    bool onDock = true;
    KWin::EffectWindow *targetDock = nullptr;
    KWin::EffectWindow *attachedWindow = nullptr;
    float minX = 0.0f;
    float maxX = 1920.0f;
    float dockTopY = 780.0f;
    float floorY = 864.0f;
    float targetY = 0.0f;
    float startX = 0.0f;
    bool sweptFirstPass = false;
    std::vector<SmokePuff> smoke;
};

} // namespace OpenSnow

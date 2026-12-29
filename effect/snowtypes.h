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
    float baseR = 20.0f;
    float midR = 14.0f;
    float headR = 10.0f;
    float wobbleAngle = 0.0f;
    float wobbleVel = 0.0f;
    float facing = 1.0f;
    KWin::EffectWindow *attachedWindow = nullptr;
    float localX = 0.0f;
    bool onFloor = false;
    int screenIndex = 0;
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
    float startX = 0.0f;
    bool sweptFirstPass = false;
    std::vector<SmokePuff> smoke;
};

} // namespace OpenSnow

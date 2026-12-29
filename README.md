# OpenSnow — 3D Physics Snowfall Theme for KDE Plasma 6 (Wayland)

OpenSnow is a native **KWin 6 C++ Effect** + **Top-Bar System Tray Control App** + **GUI Installer** designed specifically for KDE Plasma 6 on Wayland.

## Features
- **Realistic 3D Snowfall**: Three depth bands (`Background`, `Midground`, `Foreground`) rendered across window stacking order so snow falls both behind and in front of windows and the dock.
- **Window & Dock Accumulation**: Snow collects on top of windows and docks using a smooth heightfield with angle-of-repose avalanching.
- **Moving Window Physics**: Dragging windows sideways creates inertial snow slip & edge spills; closing/shrinking/moving windows drops snow onto lower windows or the dock below; dock hover expansion pushes & puffs resting snow.
- **Dock Sides (Collect vs Void)**: Toggle whether snow collects on the screen floor beside the dock or falls off into the void.
- **Cursor Wake & Snowman Sculpting**: Moving your cursor parts falling snow and puffs resting piles. Enable **Sculpt Mode** (drag across snow to roll growing snowballs and stack them into a **Snowman**; press `Esc` anytime to exit).
- **Dock Bulldozer**: Spawn an animated bulldozer on the dock to push snow waves off the edge and clear snowmen.
- **Top-Bar Snow Icon & Desktop Launcher**: Adjust wind speed, 360° wind direction, density, flake size, melt rate, toggles, or quit cleanly from the top panel snow icon.

## Easy GUI Installation
Double-click **`Install-OpenSnow.desktop`** inside `/home/windows/Desktop/opensnow` (or run `python3 installer/opensnow-installer.py`).
- Click **Build & Install OpenSnow** (prompts once via KDE's password dialog).
- Creates the **`OpenSnow`** icon on your Desktop — double-click it anytime to start snowfall and place the snow icon in your top bar.
- Click **Quit OpenSnow** from the top-bar snow icon menu to cleanly stop snow, unload the KWin effect, and exit.

## Safe Nested Testing (Before Live Install)
```bash
./scripts/test-nested.sh
```

## Asset Credits
- `assets/santa-sleigh.png`: 8-frame animated Santa & reindeer sleigh sprite sheet from [dsideb/snowdrift-windows](https://github.com/dsideb/snowdrift-windows) (originally drawn for `snowdrift-gnome`, licensed under GNU GPL v3+).
- `assets/christmas-tree.png`: 2D illustrated snow-capped Christmas tree sprite bundled with OpenSnow (GNU GPL v3+).

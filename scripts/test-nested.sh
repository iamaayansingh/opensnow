#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="$ROOT_DIR/build"

if [[ ! -f "$BUILD_DIR/bin/kwin/effects/plugins/opensnow.so" ]]; then
    echo "Building OpenSnow first..."
    cmake -B "$BUILD_DIR" -S "$ROOT_DIR" -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build "$BUILD_DIR" -j"$(nproc)"
fi

echo "Launching isolated nested KWin Wayland session with OpenSnow..."
dbus-run-session -- bash -c "
  export QT_PLUGIN_PATH=\"$BUILD_DIR/bin:\$(qtpaths6 --plugin-dir)\"
  export PATH=\"$BUILD_DIR/bin:\$PATH\"
  kwin_wayland --xwayland --width 1280 --height 800 --exit-with-session=\"bash -c 'sleep 1; opensnow-app --start-snow --show'\"
"

#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
MANIFEST="$HOME/.cache/opensnow-build/install_manifest.txt"

echo "Stopping OpenSnow and unloading KWin effect..."
pkill -f opensnow-app || true
if command -v qdbus6 >/dev/null 2>&1; then
    qdbus6 org.kde.KWin /Effects org.kde.kwin.Effects.unloadEffect opensnow || true
fi

FILES=()
if [[ -f "$MANIFEST" ]]; then
    while IFS= read -r line; do
        [[ -n "$line" && -e "$line" ]] && FILES+=("$line")
    done < "$MANIFEST"
else
    for f in /usr/bin/opensnow-app /usr/share/icons/hicolor/scalable/apps/opensnow.svg /usr/lib/x86_64-linux-gnu/qt6/plugins/kwin/effects/plugins/opensnow.so; do
        [[ -e "$f" ]] && FILES+=("$f")
    done
fi

if [[ ${#FILES[@]} -gt 0 ]]; then
    echo "Removing installed system files..."
    pkexec rm -f "${FILES[@]}"
fi

rm -f "$HOME/Desktop/OpenSnow.desktop" "$HOME/Desktop/OpenSnow-Manager.desktop" "$HOME/.local/share/applications/opensnow.desktop" "$HOME/.local/share/applications/opensnow-manager.desktop"
echo "OpenSnow uninstalled cleanly."

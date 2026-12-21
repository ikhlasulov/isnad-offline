#!/usr/bin/env bash
# Run core tests and a GUI smoke test under a locally available 32-bit Wine
# (system package or portable Kron4ek Wine). No container images required.
set -euo pipefail

cd "$(dirname "$0")"

command -v wine >/dev/null 2>&1 || {
    echo "wine not found in PATH (set PATH to a portable Wine build)." >&2
    exit 1
}
command -v xvfb-run >/dev/null 2>&1 || {
    echo "xvfb-run not found." >&2
    exit 1
}

make build/test_isnad.exe dist/Isnad.exe >/dev/null

TMPROOT="$(mktemp -d)"
trap 'rm -rf "$TMPROOT"' EXIT
export WINEPREFIX="${WINEPREFIX:-$TMPROOT/prefix}"
export WINEDEBUG="${WINEDEBUG:--all}"
export WINEDLLOVERRIDES="${WINEDLLOVERRIDES:-mscoree,mshtml=}"
export WINEDLLPATH="${WINEDLLPATH:-}"
if [ ! -d "$WINEPREFIX" ]; then
    xvfb-run -a wineboot --init >/dev/null 2>&1 || true
    wineserver -w || true
fi

echo "== unit tests =="
(cd build && xvfb-run -a wine test_isnad.exe)

if ! command -v xdotool >/dev/null 2>&1; then
    echo "xdotool not found; skipping GUI smoke test."
    exit 0
fi

echo "== app smoke =="
mkdir -p tests/out
DATA="$TMPROOT/data"
mkdir -p "$DATA"
export ISNAD_OFFLINE_DATA_DIR="Z:$(echo "$DATA" | sed 's#/#\\\\#g')"
xvfb-run -a -s "-screen 0 1280x900x24" bash -lc '
    set -e
    shot() {
        if command -v import >/dev/null 2>&1; then
            import -window root "$1" 2>/dev/null || true
        elif command -v ffmpeg >/dev/null 2>&1; then
            ffmpeg -loglevel error -f x11grab -video_size 1280x900 \
                -i "$DISPLAY" -frames:v 1 -y "$1" 2>/dev/null || true
        fi
    }
    wine dist/Isnad.exe &
    APP_PID=$!
    for i in $(seq 1 40); do
        sleep 0.5
        if xdotool search --name "Иснад" >/dev/null 2>&1; then break; fi
    done
    sleep 2
    shot tests/out/app.png
    # Open search tab via Ctrl+F, type a query and press Enter.
    WID=$(xdotool search --name "Иснад" | head -n 1 || true)
    if [ -n "$WID" ]; then
        xdotool windowactivate --sync "$WID" 2>/dev/null || true
        xdotool key --window "$WID" ctrl+f 2>/dev/null || true
        sleep 0.5
        xdotool type --window "$WID" --delay 20 "Аллах" 2>/dev/null || true
        xdotool key --window "$WID" Return 2>/dev/null || true
        sleep 4
        shot tests/out/search.png
    fi
    kill $APP_PID 2>/dev/null || true
    sleep 1
'
wineserver -k 2>/dev/null || true
echo "Screenshots: tests/out/app.png tests/out/search.png"

#!/usr/bin/env bash
#
# 7번 HTTP 서버의 웹 페이지를 Windows Edge headless로 캡처한다.
# (WSL2에서 실행, Windows Edge 사용)
#
set -u

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT/c"

LOG=/tmp/lab3_http_web.log
./bin/07_http_server 8080 www >"$LOG" 2>&1 &
SERVER_PID=$!
trap 'kill "$SERVER_PID" 2>/dev/null || true' EXIT

sleep 1
if ! curl -s -o /dev/null http://127.0.0.1:8080/; then
    echo "HTTP 서버가 시작되지 않았습니다."
    cat "$LOG"
    exit 1
fi

URL="http://localhost:8080/"
EDGE="/mnt/c/Program Files (x86)/Microsoft/Edge/Application/msedge.exe"
if [ ! -x "$EDGE" ]; then
    EDGE="/mnt/c/Program Files/Microsoft/Edge/Application/msedge.exe"
fi
if [ ! -x "$EDGE" ]; then
    echo "Edge를 찾지 못했습니다."
    exit 1
fi

WIN_ROOT=$(wslpath -w "$ROOT")
PROFILE_DIR="${WIN_ROOT}\\.edge-profile"
SCREENSHOT="${WIN_ROOT}\\docs\\screenshots\\07_http_web.png"
mkdir -p "$ROOT/.edge-profile"

"$EDGE" --headless=new --disable-gpu --hide-scrollbars --no-first-run \
    --run-all-compositor-stages-before-draw \
    --user-data-dir="$PROFILE_DIR" \
    --window-size=1280,1000 \
    --screenshot="$SCREENSHOT" \
    "$URL" >/tmp/lab3_edge.log 2>&1

if [ -f "$ROOT/docs/screenshots/07_http_web.png" ]; then
    echo "saved: 07_http_web.png"
else
    echo "웹 페이지 캡처에 실패했습니다."
    cat /tmp/lab3_edge.log
    exit 1
fi

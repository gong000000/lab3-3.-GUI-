#!/usr/bin/env bash
# 9번 GTK 편집기의 파일 열기/수정/저장 동작 확인 (Xvfb + xdotool)
set -u

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT/c"
WORK=$(mktemp -d)
FILE="$WORK/editor_test.txt"
printf 'first line\n' >"$FILE"

export NO_AT_BRIDGE=1
export GTK_A11Y=none
export GDK_BACKEND=x11

xvfb-run -a -s "-screen 0 1280x900x24" bash -s -- "$FILE" <<'EOS'
set -u
FILE="$1"

./bin/09_gtk_editor "$FILE" >/tmp/editor_test.log 2>&1 &
APP_PID=$!

WINDOW_ID=""
for _ in $(seq 1 60); do
    WINDOW_ID=$(xdotool search --name "GTK 편집기" 2>/dev/null | head -1 || true)
    if [ -n "$WINDOW_ID" ]; then
        break
    fi
    sleep 0.1
done

if [ -z "$WINDOW_ID" ]; then
    echo "편집기 창을 찾지 못했습니다."
    cat /tmp/editor_test.log
    kill "$APP_PID" 2>/dev/null || true
    exit 1
fi

sleep 0.8
xdotool windowfocus --sync "$WINDOW_ID" 2>/dev/null || true
xdotool mousemove --window "$WINDOW_ID" 400 200 click 1 2>/dev/null || true
sleep 0.2
xdotool key --clearmodifiers ctrl+End 2>/dev/null || true
xdotool type --delay 30 'APPENDED_LINE' 2>/dev/null || true
sleep 0.3
xdotool key --clearmodifiers ctrl+f 2>/dev/null || true
sleep 0.5
xdotool type --delay 30 'APPENDED' 2>/dev/null || true
xdotool key Return 2>/dev/null || true
sleep 0.4
xdotool key Escape 2>/dev/null || true
sleep 0.3
xdotool key --clearmodifiers ctrl+s 2>/dev/null || true
sleep 1

kill "$APP_PID" 2>/dev/null || true
wait "$APP_PID" 2>/dev/null || true
cat /tmp/editor_test.log
EOS

echo "--- saved file ---"
cat "$FILE"
echo "------------------"

grep -q 'first line' "$FILE" && grep -q 'APPENDED_LINE' "$FILE"
STATUS=$?
rm -rf "$WORK"
exit "$STATUS"

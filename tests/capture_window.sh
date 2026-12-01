#!/usr/bin/env bash
# Xvfb 안에서 GTK 프로그램을 실행하고 창 스크린샷을 저장한다.
set -u

APP="$1"
TITLE="$2"
OUTPUT="$3"
shift 3

export NO_AT_BRIDGE=1
export GTK_A11Y=none
export GDK_BACKEND=x11

"$APP" "$@" >/tmp/gtk_capture.log 2>&1 &
PID=$!

WINDOW_ID=""
for _ in $(seq 1 60); do
    WINDOW_ID=$(xdotool search --name "$TITLE" 2>/dev/null | head -1 || true)
    if [ -n "$WINDOW_ID" ]; then
        break
    fi
    sleep 0.1
done

sleep 1

if [ -n "$WINDOW_ID" ]; then
    if [ "${CAPTURE_ACTION:-}" = "greet" ]; then
        xdotool windowfocus --sync "$WINDOW_ID" 2>/dev/null || true
        xdotool mousemove --window "$WINDOW_ID" 235 192 click 1 2>/dev/null || true
        sleep 0.6
    fi
    import -window "$WINDOW_ID" "$OUTPUT"
    echo "saved: $OUTPUT"
else
    echo "창을 찾지 못했습니다: $TITLE"
    cat /tmp/gtk_capture.log
    kill "$PID" 2>/dev/null || true
    exit 1
fi

kill "$PID" 2>/dev/null || true
wait "$PID" 2>/dev/null || true
cat /tmp/gtk_capture.log

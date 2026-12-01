#!/usr/bin/env bash
# 5번 TCP 에코 서버/클라이언트 동작 확인
set -u

cd "$(dirname "$0")/../c"
PORT=5505
WORK=$(mktemp -d)
SERVER_PID=""

cleanup() {
    if [ -n "$SERVER_PID" ]; then
        kill -TERM "$SERVER_PID" 2>/dev/null || true
        wait "$SERVER_PID" 2>/dev/null || true
    fi
    rm -rf "$WORK"
}
trap cleanup EXIT

./bin/05_socket_basic server "$PORT" >"$WORK/server.log" 2>&1 &
SERVER_PID=$!
sleep 0.4

printf 'hello\nworld\n' | timeout 5 ./bin/05_socket_basic client 127.0.0.1 "$PORT" >"$WORK/client.log" 2>&1
CLIENT_RC=$?

kill -TERM "$SERVER_PID" 2>/dev/null || true
wait "$SERVER_PID" 2>/dev/null || true
SERVER_PID=""

echo "--- server ---"
cat "$WORK/server.log"
echo "--- client ---"
cat "$WORK/client.log"
echo "----------------"

[ "$CLIENT_RC" -eq 0 ] && grep -q 'hello' "$WORK/client.log" && grep -q 'world' "$WORK/client.log"

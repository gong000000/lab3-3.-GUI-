#!/usr/bin/env bash
# 6번 epoll 채팅 서버/클라이언트 동작 확인 (3명 동시 접속)
set -u

cd "$(dirname "$0")/../c"
PORT=5700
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

./bin/06_chat_server "$PORT" >"$WORK/server.log" 2>&1 &
SERVER_PID=$!
sleep 0.4

(
    sleep 0.3
    printf '안녕하세요, alice입니다.\n'; sleep 0.5
    printf '/list\n'; sleep 0.5
    printf '/me 채팅 테스트 중\n'; sleep 0.5
    printf '/nick 앨리스\n'; sleep 0.5
    printf '/quit\n'
) | timeout 12 ./bin/06_chat_client 127.0.0.1 "$PORT" alice >"$WORK/alice.log" 2>&1 &
ALICE=$!

(
    sleep 0.3
    printf '반갑습니다, bob입니다.\n'; sleep 0.6
    printf '/list\n'; sleep 0.6
    printf '앨리스 님 반가워요.\n'; sleep 1.2
    printf '/quit\n'
) | timeout 12 ./bin/06_chat_client 127.0.0.1 "$PORT" bob >"$WORK/bob.log" 2>&1 &
BOB=$!

(
    sleep 0.4
    printf '세 번째 접속자입니다.\n'; sleep 0.5
    printf '/list\n'; sleep 0.5
    printf '/quit\n'
) | timeout 12 ./bin/06_chat_client 127.0.0.1 "$PORT" carol >"$WORK/carol.log" 2>&1 &
CAROL=$!

wait "$ALICE"; ALICE_RC=$?
wait "$BOB"; BOB_RC=$?
wait "$CAROL"; CAROL_RC=$?

kill -TERM "$SERVER_PID" 2>/dev/null || true
wait "$SERVER_PID" 2>/dev/null || true
SERVER_PID=""

echo "--- server ---"
cat "$WORK/server.log"
echo "--- alice ---"
cat "$WORK/alice.log"
echo "--- bob ---"
cat "$WORK/bob.log"
echo "--- carol ---"
cat "$WORK/carol.log"
echo "----------------"
echo "exit codes: alice=$ALICE_RC bob=$BOB_RC carol=$CAROL_RC"

fail() {
    echo "CHECK FAILED: $1"
    exit 1
}

[ "$ALICE_RC" -eq 0 ] || fail "alice exit code"
[ "$BOB_RC" -eq 0 ] || fail "bob exit code"
[ "$CAROL_RC" -eq 0 ] || fail "carol exit code"
grep -qF '환영합니다' "$WORK/alice.log" || fail "alice welcome"
grep -qF '님이 입장했습니다' "$WORK/alice.log" ||
    grep -qF '님이 입장했습니다' "$WORK/bob.log" || fail "join notification"
grep -qF 'carol 님이 입장했습니다' "$WORK/bob.log" || fail "bob sees carol join"
grep -qF '접속자 3명' "$WORK/carol.log" || fail "carol 3 users"
grep -qF '[서버] 접속자 3명:' "$WORK/carol.log" || fail "carol /list"
grep -qF '채팅 테스트 중' "$WORK/bob.log" || fail "bob /me"
grep -qF '닉네임을 변경했습니다' "$WORK/bob.log" || fail "bob sees nick change"
grep -qF "'앨리스'로 변경했습니다" "$WORK/alice.log" || fail "alice nick confirmation"

echo "모든 채팅 확인 항목을 통과했습니다."
exit 0

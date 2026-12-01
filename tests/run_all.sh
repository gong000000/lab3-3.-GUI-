#!/usr/bin/env bash
# Lab 3 전체 테스트 (GUI 제외, GUI는 tests/editor_test.sh)
set -u

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

echo "### 빌드 ###"
make -s || exit 1

FAILED=0

run_test() {
    local name="$1"
    echo
    echo "########## $name ##########"
    if bash "tests/$name"; then
        echo "[PASS] $name"
    else
        echo "[FAIL] $name"
        FAILED=1
    fi
}

run_test thread_test.sh
run_test socket_test.sh
run_test chat_test.sh
run_test http_test.sh

if [ -x c/bin/09_gtk_editor ] &&
    command -v xvfb-run >/dev/null 2>&1 && command -v xdotool >/dev/null 2>&1; then
    run_test editor_test.sh
else
    echo
    echo "[SKIP] GTK 편집기 테스트 (GTK+ 3 개발 패키지/xvfb-run/xdotool 필요)"
fi

echo
if [ "$FAILED" -eq 0 ]; then
    echo "모든 테스트를 통과했습니다."
else
    echo "실패한 테스트가 있습니다."
fi
exit "$FAILED"

#!/usr/bin/env bash
# 2, 3, 4번 쓰레드 프로그램 동작 확인
set -u

cd "$(dirname "$0")/../c"
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

echo "=== 02_thread_basic ==="
./bin/02_thread_basic 4 1000000 | tee "$WORK/02.log"
grep -q '결과         : 일치' "$WORK/02.log"

echo
echo "=== 03_bounded_buffer (버퍼 2칸, 생산자 3명, 소비자 3명) ==="
./bin/03_bounded_buffer -p 3 -c 3 -b 2 -n 4 | tee "$WORK/03.log"
grep -q '결과         : 성공' "$WORK/03.log"

echo
echo "=== 04_hello_threads (각 2회) ==="
./bin/04_hello_threads 2 | tee "$WORK/04.log"
grep -q 'hello parent' "$WORK/04.log" &&
    grep -q 'hello child' "$WORK/04.log" &&
    [ "$(grep -c 'hello parent' "$WORK/04.log")" -eq 2 ] &&
    [ "$(grep -c 'hello child' "$WORK/04.log")" -eq 2 ] &&
    [ "$(grep -oE 'hello (parent|child)' "$WORK/04.log" | tr '\n' ' ')" = \
      "hello parent hello child hello parent hello child " ]

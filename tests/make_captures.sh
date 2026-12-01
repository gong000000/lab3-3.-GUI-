#!/usr/bin/env bash
#
# 2~9번 실행 결과와 부록용 화면을 캡처한다.
# 필요한 패키지: xvfb, xterm, xdotool, imagemagick
#
# 사용법: bash tests/make_captures.sh
#
set -u

# Xvfb 안에서 실행한다. (WSLg의 DISPLAY=:0과 충돌하지 않도록 마커 사용)
if [ -z "${LAB3_XVFB:-}" ]; then
    export LAB3_XVFB=1
    exec xvfb-run -a -s "-screen 0 1800x1100x24" bash "$0" "$@"
fi

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
export ROOT
cd "$ROOT/c"

OUT="$ROOT/docs/screenshots"
mkdir -p "$OUT"

TMP=$(mktemp -d)
export TMP
PIDS=()

cleanup() {
    for pid in "${PIDS[@]:-}"; do
        kill "$pid" 2>/dev/null || true
    done
    pkill -f "05_socket_basic server 5005" 2>/dev/null || true
    pkill -f "06_chat_server 9000" 2>/dev/null || true
    pkill -f "07_http_server 8080" 2>/dev/null || true
    rm -rf "$TMP"
}
trap cleanup EXIT

XTERM=(xterm -fa "D2Coding ligature" -fs 10
       -bg "#0b1220" -fg "#e5e7eb" -cr "#fbbf24" -b 10)

start_term() { # title geometry script
    local title="$1"
    local geometry="$2"
    local script="$3"
    "${XTERM[@]}" -T "$title" -geometry "$geometry" -hold -e bash "$script" &
    PIDS+=($!)
}

window_id() { # title
    local title="$1"
    local wid=""
    for _ in $(seq 1 60); do
        wid=$(xdotool search --onlyvisible --name "^${title}$" 2>/dev/null | head -1 || true)
        if [ -n "$wid" ]; then
            echo "$wid"
            return 0
        fi
        sleep 0.1
    done
    return 1
}

shot_window() { # title output-file [destination-directory]
    local title="$1"
    local output="$2"
    local dest="${3:-$OUT}"
    local wid
    if ! wid=$(window_id "$title"); then
        echo "창을 찾지 못했습니다: $title" >&2
        return 1
    fi
    sleep 1.5
    import -window "$wid" "$dest/$output"
    echo "saved: $output"
}

trim_terminal() { # output-file
    local output="$1"
    convert "$OUT/$output" -trim +repage \
        -bordercolor "#0b1220" -border 16 "$OUT/$output"
}

make_vertical_composite() { # output-file image1 image2 ...
    local output="$1"
    shift
    local images=("$@")
    local resized=()

    for image in "${images[@]}"; do
        convert "$image" -shave 10x10 -trim +repage \
            -bordercolor "#0b1220" -border 8 -resize 1600x "$image"
        resized+=("$image")
    done

    convert -background "#0b1220" "${resized[@]}" -append "$OUT/$output"
    convert "$OUT/$output" -bordercolor "#334155" -border 1 "$OUT/$output"
    echo "saved: $output"
}

close_terms() {
    for pid in "${PIDS[@]:-}"; do
        kill "$pid" 2>/dev/null || true
    done
    PIDS=()
    sleep 0.4
}

# ---------------------------------------------------------------- 2번
cat >"$TMP/02.sh" <<'EOS'
cd "$ROOT/c"
printf '\033[1;32m$\033[0m ./bin/02_thread_basic 4 1000000\n\n'
./bin/02_thread_basic 4 1000000
EOS
start_term "lab3_02" "100x18+0+0" "$TMP/02.sh"
sleep 4
shot_window "lab3_02" "02_thread_basic.png"
trim_terminal "02_thread_basic.png"
close_terms

# ---------------------------------------------------------------- 3번
cat >"$TMP/03.sh" <<'EOS'
cd "$ROOT/c"
printf '\033[1;32m$\033[0m ./bin/03_bounded_buffer -p 3 -c 3 -b 2 -n 4\n\n'
./bin/03_bounded_buffer -p 3 -c 3 -b 2 -n 4
EOS
start_term "lab3_03" "120x42+0+0" "$TMP/03.sh"
sleep 7
shot_window "lab3_03" "03_bounded_buffer.png"
close_terms

# ---------------------------------------------------------------- 4번
cat >"$TMP/04.sh" <<'EOS'
cd "$ROOT/c"
printf '\033[1;32m$\033[0m ./bin/04_hello_threads 3\n\n'
./bin/04_hello_threads 3
EOS
start_term "lab3_04" "100x14+0+0" "$TMP/04.sh"
sleep 8
shot_window "lab3_04" "04_hello_threads.png"
trim_terminal "04_hello_threads.png"
close_terms

# ---------------------------------------------------------------- 5번
cat >"$TMP/05_server.sh" <<'EOS'
cd "$ROOT/c"
printf '\033[1;36m=== 5번: TCP 에코 서버 ===\033[0m\n\n'
printf '\033[1;32m$\033[0m ./bin/05_socket_basic server 5005\n\n'
exec ./bin/05_socket_basic server 5005
EOS
cat >"$TMP/05_client.sh" <<'EOS'
cd "$ROOT/c"
sleep 1
printf '\033[1;36m=== 5번: TCP 에코 클라이언트 ===\033[0m\n\n'
printf '\033[1;32m$\033[0m printf "hello\\nworld\\n" | \\\n'
printf '    ./bin/05_socket_basic client 127.0.0.1 5005\n\n'
printf 'hello\nworld\n' | ./bin/05_socket_basic client 127.0.0.1 5005
EOS
start_term "lab3_05_server" "90x14+0+0" "$TMP/05_server.sh"
sleep 1.5
start_term "lab3_05_client" "90x14+950+0" "$TMP/05_client.sh"
sleep 3
pkill -TERM -f "05_socket_basic server 5005" 2>/dev/null || true
sleep 0.7
shot_window "lab3_05_server" "05_server_tmp.png" "$TMP"
shot_window "lab3_05_client" "05_client_tmp.png" "$TMP"
make_vertical_composite "05_socket_basic.png" \
    "$TMP/05_server_tmp.png" "$TMP/05_client_tmp.png"
close_terms

# ---------------------------------------------------------------- 6번
cat >"$TMP/06_server.sh" <<'EOS'
cd "$ROOT/c"
printf '\033[1;36m=== 6번: epoll 채팅 서버 (9000) ===\033[0m\n\n'
printf '\033[1;32m$\033[0m ./bin/06_chat_server 9000\n\n'
exec ./bin/06_chat_server 9000
EOS
cat >"$TMP/06_alice.sh" <<'EOS'
cd "$ROOT/c"
printf '\033[1;36m=== 6번: alice ===\033[0m\n\n'
(
    sleep 0.4
    printf '안녕하세요, alice입니다.\n'; sleep 0.5
    printf '/list\n'; sleep 0.5
    printf '/me 채팅 테스트 중\n'; sleep 0.5
    printf '/nick 앨리스\n'; sleep 0.5
    printf '/quit\n'
) | ./bin/06_chat_client 127.0.0.1 9000 alice
EOS
cat >"$TMP/06_bob.sh" <<'EOS'
cd "$ROOT/c"
printf '\033[1;36m=== 6번: bob ===\033[0m\n\n'
(
    sleep 0.4
    printf '반갑습니다, bob입니다.\n'; sleep 0.6
    printf '/list\n'; sleep 0.6
    printf '앨리스 님 반가워요.\n'; sleep 0.7
    printf '/quit\n'
) | ./bin/06_chat_client 127.0.0.1 9000 bob
EOS
cat >"$TMP/06_carol.sh" <<'EOS'
cd "$ROOT/c"
printf '\033[1;36m=== 6번: carol ===\033[0m\n\n'
(
    sleep 0.5
    printf '세 번째 접속자입니다.\n'; sleep 0.6
    printf '/list\n'; sleep 0.5
    printf '/quit\n'
) | ./bin/06_chat_client 127.0.0.1 9000 carol
EOS
start_term "lab3_06_server" "80x30+0+0" "$TMP/06_server.sh"
sleep 1.2
start_term "lab3_06_alice" "80x30+850+0" "$TMP/06_alice.sh"
start_term "lab3_06_bob" "80x30+0+540" "$TMP/06_bob.sh"
start_term "lab3_06_carol" "80x30+850+540" "$TMP/06_carol.sh"
sleep 5
shot_window "lab3_06_server" "06_server_tmp.png" "$TMP"
shot_window "lab3_06_alice" "06_alice_tmp.png" "$TMP"
shot_window "lab3_06_bob" "06_bob_tmp.png" "$TMP"
shot_window "lab3_06_carol" "06_carol_tmp.png" "$TMP"
make_vertical_composite "06_chat_server_alice.png" \
    "$TMP/06_server_tmp.png" "$TMP/06_alice_tmp.png"
make_vertical_composite "06_chat_bob_carol.png" \
    "$TMP/06_bob_tmp.png" "$TMP/06_carol_tmp.png"
close_terms
pkill -TERM -f "06_chat_server 9000" 2>/dev/null || true

# ---------------------------------------------------------------- 7번 (터미널)
cat >"$TMP/07.sh" <<'EOS'
cd "$ROOT/c"
./bin/07_http_server 8080 www >/tmp/lab3_http_capture.log 2>&1 &
SERVER_PID=$!
trap 'kill $SERVER_PID 2>/dev/null' EXIT
sleep 1

printf '\033[1;36m=== 7번: HTTP GET / CGI / POST ===\033[0m\n\n'
printf '\033[1;32m$\033[0m curl -s -D - -o /dev/null http://localhost:8080/\n'
curl -s -D - -o /dev/null http://127.0.0.1:8080/ | sed -n '1,7p'
printf '\n\033[1;32m$\033[0m curl -s "http://localhost:8080/cgi-bin/echo.cgi?name=류동엽&message=hello+world"\n'
printf '  -> '
curl -s "http://127.0.0.1:8080/cgi-bin/echo.cgi?name=%EB%A5%98%EB%8F%99%EC%97%BD&message=hello+world" |
    grep -o '류동엽\|hello world' | tr '\n' ' '
printf '\n\n\033[1;32m$\033[0m curl -s -X POST -d "name=류동엽&message=POST 테스트" ...\n'
printf '  -> '
curl -s -X POST --data-urlencode 'name=류동엽' --data-urlencode 'message=POST 테스트' \
    http://127.0.0.1:8080/cgi-bin/echo.cgi |
    grep -o 'POST 테스트' | tr '\n' ' '
printf '\n\n\033[1;36m=== 상태 코드 / Range / keep-alive ===\033[0m\n'
printf 'GET  /                  -> %s\n' "$(curl -s -o /dev/null -w '%{http_code}' http://127.0.0.1:8080/)"
printf 'GET  /style.css         -> %s\n' "$(curl -s -o /dev/null -w '%{http_code}' http://127.0.0.1:8080/style.css)"
printf 'GET  /not-found         -> %s\n' "$(curl -s -o /dev/null -w '%{http_code}' http://127.0.0.1:8080/not-found)"
printf 'POST /                  -> %s\n' "$(curl -s -o /dev/null -w '%{http_code}' -X POST -d 'x=1' http://127.0.0.1:8080/)"
printf 'GET  /../Makefile       -> %s\n' "$(curl -s --path-as-is -o /dev/null -w '%{http_code}' http://127.0.0.1:8080/../Makefile)"
printf 'GET  /cgi-bin/no-such   -> %s\n' "$(curl -s -o /dev/null -w '%{http_code}' http://127.0.0.1:8080/cgi-bin/no-such.cgi)"
printf 'GET  /style.css (0-9)   -> %s (%s bytes)\n' \
    "$(curl -s -r 0-9 -o /dev/null -w '%{http_code}' http://127.0.0.1:8080/style.css)" \
    "$(curl -s -r 0-9 http://127.0.0.1:8080/style.css | wc -c)"
printf 'GET  /style.css (-5)    -> %s (%s bytes)\n' \
    "$(curl -s -r -5 -o /dev/null -w '%{http_code}' http://127.0.0.1:8080/style.css)" \
    "$(curl -s -r -5 http://127.0.0.1:8080/style.css | wc -c)"
printf 'GET  /style.css (99999-) -> %s\n' \
    "$(curl -s -r 99999- -o /dev/null -w '%{http_code}' http://127.0.0.1:8080/style.css)"
printf 'Connection              -> %s\n' \
    "$(curl -s -D - -o /dev/null http://127.0.0.1:8080/ | awk -F': ' 'tolower($1)=="connection"{print $2}' | tr -d '\r')"
EOS
start_term "lab3_07" "100x32+0+0" "$TMP/07.sh"
sleep 4
pkill -TERM -f "07_http_server 8080" 2>/dev/null || true
sleep 0.5
shot_window "lab3_07" "07_http_cgi.png"
trim_terminal "07_http_cgi.png"
close_terms

# ---------------------------------------------------------------- 8, 9번 GTK
bash "$ROOT/tests/gtk_screenshot.sh"

# ---------------------------------------------------------------- 부록: 전체 테스트
cat >"$TMP/11.sh" <<'EOS'
cd "$ROOT/c"
printf '\033[1;36m=== Lab 3 전체 자동 테스트 ===\033[0m\n\n'
printf '\033[1;32m$\033[0m make test\n\n'
make test >/tmp/lab3_all_tests.log 2>&1
grep '\[PASS\]' /tmp/lab3_all_tests.log
tail -2 /tmp/lab3_all_tests.log
EOS
start_term "lab3_11" "100x14+0+0" "$TMP/11.sh"
sleep 25
shot_window "lab3_11" "11_all_tests.png"
trim_terminal "11_all_tests.png"
close_terms

echo "모든 캡처를 완료했습니다."

#!/usr/bin/env bash
# 7번 HTTP 서버의 GET/POST/CGI/오류 처리 확인
set -u

cd "$(dirname "$0")/../c"
PORT=5800
BASE="http://127.0.0.1:$PORT"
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

./bin/07_http_server "$PORT" www >"$WORK/server.log" 2>&1 &
SERVER_PID=$!

READY=0
for _ in $(seq 1 30); do
    if curl -s -o /dev/null "$BASE/"; then
        READY=1
        break
    fi
    sleep 0.1
done
if [ "$READY" -ne 1 ]; then
    echo "서버가 시작되지 않았습니다."
    cat "$WORK/server.log"
    exit 1
fi

STATUS_INDEX=$(curl -s -o "$WORK/index.html" -w '%{http_code}' "$BASE/")
STATUS_CSS=$(curl -s -o "$WORK/style.css" -w '%{http_code}' "$BASE/style.css")
STATUS_FORM=$(curl -s -o "$WORK/form.html" -w '%{http_code}' "$BASE/form.html")
STATUS_GET_CGI=$(curl -s -o "$WORK/get_cgi.html" -w '%{http_code}' \
    "$BASE/cgi-bin/echo.cgi?name=%EB%A5%98%EB%8F%99%EC%97%BD&message=hello+world")
STATUS_POST_CGI=$(curl -s -o "$WORK/post_cgi.html" -w '%{http_code}' \
    -X POST --data-urlencode 'name=류동엽' --data-urlencode 'message=POST 테스트' \
    "$BASE/cgi-bin/echo.cgi")
STATUS_NOTFOUND=$(curl -s -o "$WORK/notfound.html" -w '%{http_code}' "$BASE/not-found")
STATUS_METHOD=$(curl -s -o "$WORK/method.html" -w '%{http_code}' \
    -X POST --data 'x=1' "$BASE/")
STATUS_HEAD=$(curl -s -I -o "$WORK/head.txt" -w '%{http_code}' "$BASE/")
STATUS_TRAVERSAL=$(curl -s --path-as-is -o "$WORK/traversal.html" -w '%{http_code}' \
    "$BASE/../Makefile")
STATUS_CGI_404=$(curl -s -o "$WORK/cgi404.html" -w '%{http_code}' \
    "$BASE/cgi-bin/no-such.cgi")
STATUS_RANGE=$(curl -s -r 0-9 -D "$WORK/range_header.txt" -o "$WORK/range.bin" \
    -w '%{http_code}' "$BASE/style.css")
RANGE_BYTES=$(wc -c <"$WORK/range.bin")
STATUS_SUFFIX=$(curl -s -r -5 -o "$WORK/suffix.bin" -w '%{http_code}' "$BASE/style.css")
SUFFIX_BYTES=$(wc -c <"$WORK/suffix.bin")
STATUS_BAD_RANGE=$(curl -s -r 999999- -o "$WORK/bad_range.html" -w '%{http_code}' \
    "$BASE/style.css")

# 100KB 본문을 CGI로 보내 파이프 교착이 없는지 확인한다.
dd if=/dev/zero bs=1024 count=100 2>/dev/null | tr '\0' 'A' >"$WORK/big.txt"
STATUS_BIG_POST=$(curl -s -o "$WORK/big_out.html" -w '%{http_code}' \
    -X POST --data-binary @"$WORK/big.txt" "$BASE/cgi-bin/echo.cgi")

python3 ../tests/http_keepalive_test.py "$PORT"
KEEPALIVE_RC=$?

kill -TERM "$SERVER_PID" 2>/dev/null || true
wait "$SERVER_PID" 2>/dev/null || true
SERVER_PID=""

echo "GET /                     -> $STATUS_INDEX"
echo "GET /style.css            -> $STATUS_CSS"
echo "GET /form.html            -> $STATUS_FORM"
echo "GET /cgi-bin/echo.cgi     -> $STATUS_GET_CGI"
echo "POST /cgi-bin/echo.cgi    -> $STATUS_POST_CGI"
echo "GET /not-found            -> $STATUS_NOTFOUND"
echo "POST / (정적 경로)        -> $STATUS_METHOD"
echo "HEAD /                    -> $STATUS_HEAD"
echo "GET /../Makefile          -> $STATUS_TRAVERSAL"
echo "GET /cgi-bin/no-such.cgi  -> $STATUS_CGI_404"
echo "GET /style.css (0-9)      -> $STATUS_RANGE ($RANGE_BYTES bytes)"
echo "GET /style.css (-5)       -> $STATUS_SUFFIX ($SUFFIX_BYTES bytes)"
echo "GET /style.css (잘못된 범위) -> $STATUS_BAD_RANGE"
echo "POST 100KB CGI 본문       -> $STATUS_BIG_POST"
echo "keep-alive 테스트          -> $KEEPALIVE_RC"
echo "--- server log ---"
cat "$WORK/server.log"
echo "------------------"

[ "$STATUS_INDEX" = "200" ] &&
    grep -q 'Lab 3 HTTP' "$WORK/index.html" &&
    [ "$STATUS_CSS" = "200" ] &&
    grep -q -- '--accent' "$WORK/style.css" &&
    [ "$STATUS_FORM" = "200" ] &&
    [ "$STATUS_GET_CGI" = "200" ] &&
    grep -q '류동엽' "$WORK/get_cgi.html" &&
    grep -q 'hello world' "$WORK/get_cgi.html" &&
    [ "$STATUS_POST_CGI" = "200" ] &&
    grep -q 'POST 테스트' "$WORK/post_cgi.html" &&
    [ "$STATUS_NOTFOUND" = "404" ] &&
    [ "$STATUS_METHOD" = "405" ] &&
    [ "$STATUS_HEAD" = "200" ] &&
    grep -qi '^Content-Length:' "$WORK/head.txt" &&
    [ "$STATUS_TRAVERSAL" = "403" ] &&
    [ "$STATUS_CGI_404" = "404" ] &&
    [ "$STATUS_RANGE" = "206" ] &&
    [ "$RANGE_BYTES" = "10" ] &&
    grep -qi '^Content-Range: bytes 0-9/' "$WORK/range_header.txt" &&
    [ "$STATUS_SUFFIX" = "206" ] &&
    [ "$SUFFIX_BYTES" = "5" ] &&
    [ "$STATUS_BAD_RANGE" = "416" ] &&
    [ "$STATUS_BIG_POST" = "200" ] &&
    grep -q 'AAAA' "$WORK/big_out.html" &&
    [ "$KEEPALIVE_RC" = "0" ]

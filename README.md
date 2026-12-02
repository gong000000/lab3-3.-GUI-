# Lab 3 — 쓰레드, 소켓 및 GUI 프로그래밍

**류동엽** · 20223154 · 컴퓨터소프트웨어공학과

리눅스 시스템 프로그래밍 실습 3의 개인 과제(1~9번)를 구현한 저장소입니다.
쓰레드 동기화, 제한 버퍼, 소켓, epoll 채팅, HTTP/CGI 서버, GTK+ 3 GUI를
C 언어로 작성했습니다.

실습 보고서: [PDF](docs/REPORT.pdf) · [DOCX](docs/REPORT.docx) · [Markdown](docs/REPORT.md)

> 10번(GUI 메신저)은 **팀 과제**이므로 이 저장소에는 포함하지 않았습니다.

---

## 1. 구성

| 번호 | 주제 | 파일 | 설명 |
|---|---|---|---|
| 1 | GitHub 저장소 구성 | 저장소 전체 | 소스·문서·테스트·실행 화면 업로드 |
| 2 | 쓰레드 함수 연습 | [`c/02_thread_basic.c`](c/02_thread_basic.c) | `pthread_create/join`, 뮤텍스, `pthread_once`로 1~N 합 계산 |
| 3 | 생산자-소비자 | [`c/03_bounded_buffer.c`](c/03_bounded_buffer.c) | 뮤텍스 + 조건변수 2개로 제한 버퍼 구현 (생산자/소비자 각 2명 이상) |
| 4 | 부모/자식 쓰레드 | [`c/04_hello_threads.c`](c/04_hello_threads.c) | 이진 플래그 1개 + 뮤텍스 + 조건변수로 1초마다 번갈아 출력 |
| 5 | 소켓 연습 | [`c/05_socket_basic.c`](c/05_socket_basic.c) | TCP 에코 서버/클라이언트 (`socket/bind/listen/accept/connect`) |
| 6 | 다중 클라이언트 채팅 | [`c/06_chat_server.c`](c/06_chat_server.c), [`c/06_chat_client.c`](c/06_chat_client.c) | 논블로킹 소켓 + `epoll` 채팅 서버, 닉네임 등록/명령어 지원 |
| 7 | HTTP 서버 + CGI | [`c/07_http_server.c`](c/07_http_server.c), [`cgi/echo.c`](cgi/echo.c) | 워커 풀, GET/POST/HEAD, keep-alive, Range, CGI |
| 8 | GTK+ 함수 연습 | [`c/08_gtk_basic.c`](c/08_gtk_basic.c) | GTK+ 3 위젯과 시그널, CSS, 진행표시줄 |
| 9 | GTK 파일 편집기 | [`c/09_gtk_editor.c`](c/09_gtk_editor.c) | 열기/저장, 찾기/바꾸기, CP949 변환 |

```
.
├── Makefile                 # 최상위 빌드 (c/로 위임)
├── c/
│   ├── Makefile
│   ├── 02_thread_basic.c
│   ├── 03_bounded_buffer.c
│   ├── 04_hello_threads.c
│   ├── 05_socket_basic.c
│   ├── 06_chat_server.c
│   ├── 06_chat_client.c
│   ├── 07_http_server.c
│   ├── 08_gtk_basic.c
│   ├── 09_gtk_editor.c
│   └── www/                 # HTTP 서버 문서 루트
│       ├── index.html
│       ├── form.html
│       ├── style.css
│       └── cgi-bin/echo.cgi # make cgi 로 생성
├── cgi/echo.c               # CGI 예제 소스
├── docs/
│   ├── REPORT.md            # 실습 보고서 원고
│   ├── REPORT.docx          # 보고서 DOCX
│   ├── REPORT.pdf           # 보고서 PDF
│   ├── make_report.py       # Markdown → DOCX → PDF 생성
│   └── screenshots/         # 1~9번 실행 화면 및 테스트 결과
└── tests/                   # 자동 테스트·캡처 스크립트
```

---

## 2. 빌드 환경

- Ubuntu 22.04/24.04 (WSL2 Ubuntu 24.04에서 테스트)
- `gcc`, `make`, `pthread`
- GTK+ 3 개발 패키지 (`libgtk-3-dev`)
- 선택: `xvfb`, `xdotool`, ImageMagick (`make screenshots`, GUI 자동 테스트)

```bash
sudo apt update
sudo apt install -y build-essential libgtk-3-dev
```

### 빌드

```bash
make            # 코어 프로그램 + CGI + GTK (GTK가 설치된 경우)
make core       # 2~7번
make cgi        # www/cgi-bin/echo.cgi
make gtk        # 8, 9번
make test       # 자동 테스트
make clean
```

실행 파일은 `c/bin/`에, CGI는 `c/www/cgi-bin/echo.cgi`에 생성됩니다.
`make`는 `-Wall -Wextra -Werror`로 빌드합니다.

### 보고서 PDF / DOCX

`docs/REPORT.docx`와 `docs/REPORT.pdf`는 `docs/REPORT.md`에서 생성한
보고서입니다. 과제 안내 PDF와 동일한 **1. 실습의 목표 / 2. 기초 지식 /
3. 장비 / 4. 준비 사항 / 5. 실습 순서 / 6. 검토** 구성으로 작성하며,
그림·표 캡션과 실제 소스 발췌를 포함합니다.

```bash
pip install python-docx pymupdf pillow
python docs/make_report.py
```

PDF 변환에는 LibreOffice가 필요합니다. GUI 실행 화면을 다시 캡처하려면
Xvfb·xterm·xdotool·ImageMagick 설치 후 다음을 실행합니다.

```bash
bash tests/make_captures.sh
```

---

## 3. 실행 방법

모든 명령은 `c/` 디렉토리에서 실행합니다.

### 2번 — 쓰레드 기본

```bash
cd c
./bin/02_thread_basic 4 1000000
```

4개의 쓰레드가 1~1,000,000을 나누어 더하고, 뮤텍스로 공유 합계를 보호합니다.
`pthread_once()`로 공용 초기화가 한 번만 실행되는 것도 확인할 수 있습니다.

### 3번 — 생산자/소비자 (Bounded Buffer)

```bash
./bin/03_bounded_buffer -p 3 -c 3 -b 2 -n 4
```

- `-p`: 생산자 수 (2 이상)
- `-c`: 소비자 수 (2 이상)
- `-b`: 버퍼 크기
- `-n`: 생산자당 항목 수

원형 큐, 뮤텍스 1개, 조건변수 `not_full`/`not_empty` 2개를 사용합니다.
생산자는 버퍼가 가득 차면, 소비자는 버퍼가 비면 조건변수에서 대기합니다.

### 4번 — 부모/자식 쓰레드 번갈아 출력

```bash
./bin/04_hello_threads 3
```

메인 쓰레드(부모)와 자식 쓰레드가 **하나의 이진 플래그 `turn`** 을 공유하고,
뮤텍스와 조건변수로 1초마다 번갈아 `hello parent` / `hello child`를 출력합니다.

### 5번 — TCP 에코 서버/클라이언트

```bash
# 터미널 1
./bin/05_socket_basic server 5005

# 터미널 2
./bin/05_socket_basic client 127.0.0.1 5005
```

클라이언트에서 입력한 줄을 서버가 그대로 되돌려 줍니다.
`socket()`, `bind()`, `listen()`, `accept()`, `connect()`, `send()`, `recv()`의
기본 흐름을 연습하기 위한 프로그램입니다.

### 6번 — epoll 다중 클라이언트 채팅

```bash
# 터미널 1
./bin/06_chat_server 9000

# 터미널 2, 3, 4
./bin/06_chat_client 127.0.0.1 9000 alice
./bin/06_chat_client 127.0.0.1 9000 bob
./bin/06_chat_client 127.0.0.1 9000 carol
```

서버는 논블로킹 소켓과 `epoll`(레벨 트리거)로 최대 64명을 동시에 처리합니다.
클라이언트별 입력/출력 버퍼를 두어 한 줄이 여러 번에 나뉘어 도착해도 처리합니다.

| 명령어 | 설명 |
|---|---|
| `/list` | 접속자 목록 |
| `/nick 새이름` | 닉네임 변경 |
| `/me 내용` | 동작 표현 (`* 닉네임 내용`) |
| `/help` | 도움말 |
| `/quit` | 종료 |

### 7번 — HTTP GET/POST/CGI 서버

```bash
./bin/07_http_server 8080 www 4
```

브라우저에서 <http://localhost:8080/> 을 열거나 `curl`로 테스트합니다.

```bash
# 정적 파일 (GET)
curl -i http://localhost:8080/

# CGI (GET, 쿼리 문자열)
curl -i "http://localhost:8080/cgi-bin/echo.cgi?name=%EB%A5%98%EB%8F%99%EC%97%BD&message=hello"

# CGI (POST, form-urlencoded)
curl -i -X POST \
     --data-urlencode "name=류동엽" \
     --data-urlencode "message=POST 테스트" \
     http://localhost:8080/cgi-bin/echo.cgi

# 오류 확인
curl -i http://localhost:8080/not-found          # 404
curl -i -X POST -d "x=1" http://localhost:8080/  # 405

# Range 요청
curl -i -r 0-9 http://localhost:8080/style.css   # 206
```

구현 내용:

- 서버 시작 시 워커 프로세스 풀(기본 4개)을 생성해 접속을 분담
- HTTP/1.1 keep-alive와 `Connection: close` 처리
- 정적 파일의 Range 요청(206/416)과 `Accept-Ranges` 헤더
- 요청 라인/헤더 파싱, `Content-Length` 기반 POST 본문 읽기
- 문서 루트 기준 `realpath()` 검사로 `../` 경로 탈출 차단
- 확장자별 MIME 타입, `HEAD` 요청 지원
- CGI는 `fork()` + 파이프로 표준입출력을 연결하고,
  `REQUEST_METHOD`, `QUERY_STRING`, `CONTENT_LENGTH`, `CONTENT_TYPE` 등을 환경변수로 전달
- CGI 요청 본문 쓰기와 출력 읽기를 `poll()`로 동시에 처리
- CGI가 출력한 헤더를 파싱해 `Status:`와 `Content-Type:`을 반영

### 8번 — GTK+ 3 위젯 연습

```bash
./bin/08_gtk_basic
```

엔트리, 버튼, 체크 버튼, 콤보 박스, 진행표시줄, 정보 대화상자를 사용합니다.
`clicked`, `activate`, `toggled`, `changed` 시그널을 각각 콜백에 연결했습니다.

![GTK 실습](docs/screenshots/08_gtk_basic.png)

### 9번 — GTK+ 3 파일 편집기

```bash
./bin/09_gtk_editor
./bin/09_gtk_editor 파일.txt
```

- 파일 메뉴: 새로 만들기, 열기, 저장, 다른 이름으로 저장, 종료
- 편집 메뉴: 잘라내기, 복사, 붙여넣기, 모두 선택, 찾기(Ctrl+F), 바꾸기(Ctrl+H)
- 보기 메뉴: 줄 바꿈 on/off
- 상태 표시줄: 줄/열, 파일 이름, 인코딩
- CP949, EUC-KR, ISO-8859-1 파일을 UTF-8로 변환하여 열기
- 제목 표시줄의 `*`로 저장하지 않은 변경 사항 표시
- 종료/새로 만들기/열기 전에 저장 여부 확인

![GTK 편집기](docs/screenshots/09_gtk_editor.png)

---

## 4. 실행 결과

자동 테스트는 `make test`로 실행합니다.

```text
thread_test.sh   PASS
socket_test.sh   PASS
chat_test.sh     PASS
http_test.sh     PASS
editor_test.sh   PASS
```

### 실행 결과 캡처

| 번호 | 내용 | 파일 |
|---|---|---|
| 1 | GitHub 저장소 | [`01_github.png`](docs/screenshots/01_github.png) |
| 2 | 쓰레드 합계 | [`02_thread_basic.png`](docs/screenshots/02_thread_basic.png) |
| 3 | 생산자-소비자 | [`03_bounded_buffer.png`](docs/screenshots/03_bounded_buffer.png) |
| 4 | 부모/자식 쓰레드 | [`04_hello_threads.png`](docs/screenshots/04_hello_threads.png) |
| 5 | TCP 에코 | [`05_socket_basic.png`](docs/screenshots/05_socket_basic.png) |
| 6 | epoll 채팅 (서버+alice) | [`06_chat_server_alice.png`](docs/screenshots/06_chat_server_alice.png) |
| 6 | epoll 채팅 (bob+carol) | [`06_chat_bob_carol.png`](docs/screenshots/06_chat_bob_carol.png) |
| 7 | HTTP/CGI 터미널 | [`07_http_cgi.png`](docs/screenshots/07_http_cgi.png) |
| 7 | HTTP 웹 페이지 | [`07_http_web.png`](docs/screenshots/07_http_web.png) |
| 8 | GTK+ 위젯 | [`08_gtk_basic.png`](docs/screenshots/08_gtk_basic.png) |
| 9 | GTK+ 편집기 | [`09_gtk_editor.png`](docs/screenshots/09_gtk_editor.png) |
| - | 전체 자동 테스트 | [`11_all_tests.png`](docs/screenshots/11_all_tests.png) |

### 2번

```text
[once] 공용 자원 초기화를 한 번만 수행했습니다. (thread=...)
[thread 2] id=..., 250001..500000, 부분합=93750125000
...
쓰레드 합계  : 500000500000
예상 값      : 500000500000
결과         : 일치
```

### 3번

버퍼 2칸, 생산자 3명, 소비자 3명, 생산자당 4개로 실행한 결과입니다.

```text
[생산자 1] 항목 1 생성 (value=1001)  버퍼 1/2
[생산자 2] 항목 1 생성 (value=2001)  버퍼 2/2
  [소비자 1] 항목 소비 (생산자 1, 1번째, value=1001)  버퍼 1/2
...
생산 항목 수 : 12
소비 항목 수 : 12 (소비자별 합계 12)
남은 항목 수 : 0
결과         : 성공 (모든 항목을 생산하고 소비함)
```

### 4번

```text
[  1.00초] hello parent
[  2.00초] hello child
[  3.00초] hello parent
[  4.00초] hello child
```

### 5번

```text
[서버] 받은 데이터(12바이트): hello
world
[서버] 클라이언트가 연결을 종료했습니다.
[클라이언트] [에코] hello
world
```

### 6번

```text
[16:12:56] alice(127.0.0.1:...) 입장 (접속자 2명)
[16:12:56] carol(127.0.0.1:...) 입장 (접속자 3명)
[16:12:57] alice -> 앨리스 닉네임 변경
...
*** alice 님이 앨리스 님으로 닉네임을 변경했습니다. ***
```

### 7번

| 요청 | 결과 |
|---|---|
| `GET /` | 200 OK |
| `GET /style.css` | 200 OK |
| `GET /cgi-bin/echo.cgi?...` | 200 OK, 쿼리 값 표시 |
| `POST /cgi-bin/echo.cgi` | 200 OK, 본문 값 표시 |
| `GET /not-found` | 404 Not Found |
| `POST /` | 405 Method Not Allowed |
| `HEAD /` | 200 OK, 본문 없음 |
| `GET /../Makefile` | 403 Forbidden |
| `GET /cgi-bin/no-such.cgi` | 404 Not Found |
| `GET /style.css` (`Range: bytes=0-9`) | 206 Partial Content |
| `GET /style.css` (`Range: bytes=-5`) | 206 Partial Content |
| `GET /style.css` (범위 초과) | 416 Range Not Satisfiable |
| 같은 연결에서 GET 2회 | keep-alive 동작 |

---

## 5. 구현 검토

- **쓰레드 동기화**: 공유 변수는 항상 뮤텍스로 보호했고, 조건변수는
  `while` 루프 안에서 기다리도록 작성해 가짜 기상(spurious wakeup)에 대비했습니다.
- **제한 버퍼**: 생산자/소비자가 각각 2명 이상인 경우에도 항목의 생산·소비
  횟수를 모두 검증하여 유실이나 중복이 없음을 확인했습니다.
- **부모/자식 쓰레드**: 요구사항대로 이진 플래그 하나만 사용했고,
  조건변수는 하나를 `broadcast`로 공유했습니다.
- **채팅 서버**: 논블로킹 소켓과 `epoll`을 사용해 한 쓰레드로 다중 클라이언트를
  처리합니다. 클라이언트별 출력 큐를 두어 느린 수신자 때문에 서버 전체가
  멈추지 않도록 했습니다.
- **HTTP 서버**: 미리 생성한 워커 프로세스 풀로 동시 요청을 처리하고,
  HTTP/1.1 keep-alive와 Range 요청을 지원합니다. CGI는 `poll()`로 요청
  본문과 출력을 동시에 처리하며, 정적 파일 serving 시 `realpath()`로 문서
  루트 밖 접근을 차단했습니다.
- **GTK**: GTK+ 3 API만 사용했고, `-Werror` 환경에서 경고 없이 빌드됩니다.
  편집기는 찾기/바꾸기와 CP949·EUC-KR → UTF-8 변환을 지원합니다.

---

## 6. 참고

- MDN, [HTTP POST 메소드](https://developer.mozilla.org/ko/docs/Web/HTTP/Methods/POST)
- `man 7 pthreads`, `man 2 epoll`, `man 7 epoll`, `man 3 exec`, `man 7 cgi`
- GTK+ 3 Reference Manual
- 수업 자료: 10장 쓰레드, 11장 시스템 관리/소켓 프로그래밍, 13장 GTK/Qt 프로그래밍

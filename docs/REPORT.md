# 실습 3. 쓰레드, 소켓 및 GUI 프로그래밍 — 결과 보고서

| 항목 | 내용 |
|---|---|
| 이름 | 류동엽 |
| 학번 | 20223154 |
| 전공 | 컴퓨터소프트웨어공학과 |
| 실습 | Lab 3. 쓰레드, 소켓 및 GUI 프로그래밍 |
| 저장소 | <https://github.com/gong000000/lab3-3.-GUI-.git> |

---

## 1. 실습 목표

리눅스 환경에서 쓰레드, 소켓, GUI 프로그래밍의 기본 개념을 익히고,
다음 프로그램을 직접 작성하여 동작을 확인하는 것이 목표이다.

1. 쓰레드 생성/종료와 동기화 함수의 사용
2. 생산자-소비자 문제를 제한 버퍼(Bounded Buffer)로 해결
3. 부모/자식 쓰레드의 번갈아 실행과 조건변수 동기화
4. TCP 소켓의 기본 함수 사용
5. `epoll`을 이용한 다중 클라이언트 채팅
6. TCP 기반 HTTP GET/POST 및 CGI 웹 서버
7. GTK+ 3를 이용한 GUI 프로그램과 파일 편집기

---

## 2. 실습 환경

| 구분 | 내용 |
|---|---|
| OS | Ubuntu 24.04 LTS (WSL2) |
| 컴파일러 | gcc 15.2.0 |
| 빌드 도구 | GNU Make 4.4.1 |
| 쓰레드 | POSIX Threads (pthread) |
| GUI | GTK+ 3.24 |
| 테스트 | curl, Xvfb, xdotool, ImageMagick |

빌드:

```bash
sudo apt install -y build-essential libgtk-3-dev
make
```

`-Wall -Wextra -Werror` 옵션을 사용하여 경고를 오류로 처리했다.

---

## 3. 구현 내용

### 3.1 쓰레드 (2~4번)

#### 2번 — 쓰레드 함수 연습

`pthread_create()`로 4개의 작업 쓰레드를 만들고, 1~1,000,000을 구간별로
나누어 합을 계산한 뒤 `pthread_join()`으로 결과를 모은다. 공유 합계
`total_sum`은 `pthread_mutex_t`로 보호했고, `pthread_once()`를 사용해
공용 초기화가 쓰레드 중 단 한 번만 실행되도록 했다.

```c
pthread_once(&once_control, init_once);
...
pthread_mutex_lock(&sum_lock);
total_sum += sum;
pthread_mutex_unlock(&sum_lock);
```

#### 3번 — 생산자/소비자와 제한 버퍼

크기가 고정된 원형 큐를 두고, 생산자와 소비자를 각각 2명 이상 만들 수
있도록 했다. 동기화에는 뮤텍스 1개와 조건변수 2개를 사용했다.

- `not_full`: 버퍼가 가득 찼을 때 생산자가 대기
- `not_empty`: 버퍼가 비었을 때 소비자가 대기

```c
while (buffer->count == buffer->capacity) {
    pthread_cond_wait(&buffer->not_full, &buffer->lock);
}
...
while (buffer->count == 0 && !buffer->producers_done) {
    pthread_cond_wait(&buffer->not_empty, &buffer->lock);
}
```

마지막 생산자가 종료되면 `producers_done`을 설정하고 `not_empty`를
broadcast하여 소비자들이 남은 항목을 모두 소비한 뒤 종료하도록 했다.
실행이 끝나면 생산 수, 소비 수, 남은 항목 수를 검증한다.

#### 4번 — 부모/자식 쓰레드 번갈아 출력

메인 쓰레드를 부모, 새로 만든 쓰레드를 자식으로 두고 **하나의 이진 플래그
`turn`** 을 공유한다. 뮤텍스와 조건변수 1개를 사용하며, 차례가 바뀔 때마다
`pthread_cond_broadcast()`로 상대 쓰레드를 깨운다.

```c
typedef struct {
    pthread_mutex_t lock;
    pthread_cond_t cond;
    int turn;       /* 0 = parent, 1 = child */
    int rounds;
} shared_state_t;
```

각 쓰레드는 자신의 차례가 되면 1초 잠든 뒤 `hello parent` 또는
`hello child`를 출력하고, 플래그를 바꿔 상대에게 차례를 넘긴다.
따라서 메시지가 정확히 1초 간격으로 번갈아 출력된다.

### 3.2 소켓 (5~6번)

#### 5번 — TCP 에코 서버/클라이언트

`socket() → bind() → listen() → accept()` 순서의 서버와
`socket() → connect()` 순서의 클라이언트를 한 파일에 구현했다.
서버는 접속한 클라이언트가 보낸 데이터를 그대로 되돌려 주고,
클라이언트는 `poll()`로 표준입력과 소켓을 동시에 감시한다.

#### 6번 — epoll 다중 클라이언트 채팅

서버는 논블로킹 소켓과 `epoll`(레벨 트리거)을 사용한다.

- `accept4(..., SOCK_NONBLOCK)`으로 클라이언트 소켓을 논블로킹으로 생성
- 클라이언트마다 입력 버퍼와 출력 버퍼를 유지
- 한 줄이 여러 패킷으로 나뉘어 도착해도 `\n` 단위로 조립
- 출력이 밀린 클라이언트는 `EPOLLOUT`으로 처리하고, 큐가 넘치면 연결 종료
- 첫 줄로 닉네임을 등록하고 중복 닉네임을 검사
- `/list`, `/nick`, `/me`, `/help`, `/quit` 명령어 지원
- `SIGINT`/`SIGTERM`으로 정상 종료

클라이언트는 `poll()`로 표준입력과 서버 소켓을 함께 처리한다.

### 3.3 HTTP 서버와 CGI (7번)

TCP 소켓으로 HTTP/1.1 요청을 파싱하는 간단한 웹 서버를 구현했다.

- `fork()`로 요청마다 자식 프로세스를 만들어 동시 요청 처리
- 요청 라인, 헤더, `Content-Length` 기반 본문 파싱
- GET/HEAD: 문서 루트의 정적 파일 서빙 (MIME 타입, `Last-Modified`)
- POST: `/cgi-bin/` 아래 CGI 프로그램으로 본문 전달
- CGI: `fork()` + `pipe()`로 표준입출력을 연결하고,
  `REQUEST_METHOD`, `QUERY_STRING`, `CONTENT_TYPE`, `CONTENT_LENGTH`,
  `SCRIPT_NAME`, `REMOTE_ADDR` 등을 환경변수로 설정
- CGI가 출력한 `Status:`, `Content-Type:` 헤더를 파싱해 응답에 반영
- `realpath()` 결과가 문서 루트 안에 있는지 확인하여 `../` 경로 탈출 차단
- 400/403/404/405/411/413/431/500 등의 오류 응답 구현

CGI 예제 `cgi/echo.c`는 GET 쿼리와 POST 폼 데이터를 URL 디코딩하여
HTML 표로 출력한다.

### 3.4 GTK+ 3 GUI (8~9번)

#### 8번 — GTK 위젯 연습

`GtkWindow`, `GtkBox`, `GtkEntry`, `GtkButton`, `GtkCheckButton`,
`GtkComboBoxText`, `GtkProgressBar`, `GtkAboutDialog`를 사용했다.
`clicked`, `activate`, `toggled`, `changed` 시그널을 각각 연결했고,
CSS provider로 제목/카드/상태 표시줄 스타일을 적용했다.

#### 9번 — 파일 편집기

`GtkTextView`와 `GtkTextBuffer`, `GtkFileChooserDialog`를 사용했다.

- 새로 만들기 / 열기 / 저장 / 다른 이름으로 저장
- 잘라내기 / 복사 / 붙여넣기 / 모두 선택 (클립보드 API)
- 줄 바꿈 보기 전환
- 상태 표시줄에 줄/열, 파일 이름, UTF-8 표시
- 버퍼의 modified 플래그로 제목에 `*` 표시
- 저장하지 않은 변경이 있으면 종료/새로 만들기/열기 전에 확인
- UTF-8이 아닌 파일은 오류 메시지로 거부

---

## 4. 실행 결과

### 4.1 자동 테스트

```text
thread_test.sh   PASS
socket_test.sh   PASS
chat_test.sh     PASS
http_test.sh     PASS
editor_test.sh   PASS
```

`editor_test.sh`는 Xvfb에서 편집기를 실행한 뒤 xdotool로 텍스트를 입력하고
Ctrl+S로 저장하여 파일 내용이 실제로 바뀌었는지 확인한다.

### 4.2 2번 — 쓰레드 합계

```text
1..1000000 합계를 쓰레드 4개로 계산합니다.
[once] 공용 자원 초기화를 한 번만 수행했습니다.
[thread 1] id=..., 1..250000, 부분합=31250125000
[thread 2] id=..., 250001..500000, 부분합=93750125000
[thread 3] id=..., 500001..750000, 부분합=156250125000
[thread 4] id=..., 750001..1000000, 부분합=218750125000
쓰레드 합계  : 500000500000
예상 값      : 500000500000
결과         : 일치
```

### 4.3 3번 — 생산자/소비자

버퍼 2칸, 생산자 3명, 소비자 3명, 생산자당 4개 항목으로 실행했다.

```text
[생산자 1] 항목 1 생성 (value=1001)  버퍼 1/2
[생산자 2] 항목 1 생성 (value=2001)  버퍼 2/2
  [소비자 1] 항목 소비 (생산자 1, 1번째, value=1001)  버퍼 1/2
  [소비자 2] 항목 소비 (생산자 2, 1번째, value=2001)  버퍼 0/2
...
생산 항목 수 : 12
소비 항목 수 : 12 (소비자별 합계 12)
남은 항목 수 : 0
결과         : 성공 (모든 항목을 생산하고 소비함)
```

### 4.4 4번 — 부모/자식 번갈아 출력

```text
부모/자식 쓰레드가 1초마다 번갈아 출력합니다. (각 2회)
[  1.00초] hello parent
[  2.00초] hello child
[  3.00초] hello parent
[  4.00초] hello child
총 2회씩 번갈아 출력하고 종료합니다.
```

### 4.5 5번 — 소켓 에코

```text
[서버] 5005번 포트에서 접속을 기다립니다.
[서버] 클라이언트 접속: 127.0.0.1:41398
[서버] 받은 데이터(12바이트): hello
world
[서버] 클라이언트가 연결을 종료했습니다.
```

### 4.6 6번 — 다중 클라이언트 채팅

3명이 동시에 접속하여 입장/퇴장 알림, `/list`, `/me`, `/nick` 명령을
확인했다.

```text
[16:12:56] alice(127.0.0.1:51254) 입장 (접속자 2명)
[16:12:56] carol(127.0.0.1:51240) 입장 (접속자 3명)
[16:12:57] alice -> 앨리스 닉네임 변경
...
*** alice 님이 앨리스 님으로 닉네임을 변경했습니다. ***
```

### 4.7 7번 — HTTP/CGI

| 요청 | 상태 코드 | 확인 내용 |
|---|---|---|
| `GET /` | 200 | HTML 문서 |
| `GET /style.css` | 200 | CSS 파일 |
| `GET /cgi-bin/echo.cgi?name=...` | 200 | 쿼리 디코딩, `류동엽` 표시 |
| `POST /cgi-bin/echo.cgi` | 200 | 본문 디코딩, `POST 테스트` 표시 |
| `GET /not-found` | 404 | 오류 페이지 |
| `POST /` | 405 | Method Not Allowed |
| `HEAD /` | 200 | `Content-Length` 헤더, 본문 없음 |
| `GET /../Makefile` | 403 | 문서 루트 밖 접근 차단 |
| `GET /cgi-bin/no-such.cgi` | 404 | CGI 없음 |

### 4.8 8, 9번 — GTK GUI

8번 실행 화면:

![GTK 실습](screenshots/08_gtk_basic.png)

9번 실행 화면:

![GTK 편집기](screenshots/09_gtk_editor.png)

---

## 5. 검토 및 고찰

### 5.1 구현상의 요점

- 공유 자원은 항상 뮤텍스로 보호했고, 조건변수 대기는 `while` 문으로
  감싸 가짜 기상에 대비했다.
- 제한 버퍼는 생산/소비 총량과 남은 항목 수를 마지막에 검증하여
  유실·중복이 없음을 확인했다.
- 채팅 서버는 클라이언트별 출력 버퍼를 두어 느린 클라이언트가
  다른 클라이언트의 통신을 막지 않도록 했다.
- HTTP 서버는 `realpath()`를 이용해 경로 탈출을 막았고, CGI 실행 시
  환경변수와 표준입출력을 CGI 규약에 맞게 연결했다.
- GTK 코드는 GTK+ 3 API만 사용하여 `-Werror`에서도 경고 없이 빌드된다.

### 5.2 문제 해결

1. **파이프 입력에서 클라이언트가 100% CPU를 사용하는 문제**
   - `fgets()`가 표준입력의 내용을 미리 FILE 버퍼로 읽어 가면서,
     커널 파이프에는 데이터가 없고 EOF만 남았다.
   - `poll()`은 `POLLHUP`만 반환하는데 코드는 `POLLIN`만 검사해
     `fgets()`를 다시 호출하지 못하고 무한 루프에 빠졌다.
   - 표준입력 검사에 `POLLHUP | POLLERR`를 포함하여 해결했다.

2. **SIGTERM을 보내도 서버가 종료되지 않는 문제**
   - `signal()`이 `SA_RESTART`로 동작해 `accept()`가 시그널 후 다시
     시작되었다.
   - `sigaction()`에 `sa_flags = 0`을 주어 `accept()`가 `EINTR`로
     돌아오게 하고, 루프에서 종료 플래그를 확인하도록 수정했다.

3. **정적 파일 404**
   - 서버의 문서 루트(`c/www`)와 실제 HTML 파일 위치(`www/`)가 달라
     발생했다. 웹 자산을 `c/www`로 통합하고 Makefile의 CGI 출력 위치와
     일치시켰다.

### 5.3 한계와 개선 방향

- HTTP 서버는 요청마다 프로세스를 생성하므로 접속이 많아지면
  프로세스 생성 비용이 크다. `epoll` 기반으로 바꾸거나
  미리 생성한 워커 풀을 사용하면 개선할 수 있다.
- HTTP/1.0 스타일로 응답 후 연결을 닫으며, keep-alive, TLS, Range 요청은
  지원하지 않는다.
- 채팅 서버는 닉네임 외 인증이 없고, 욕설 필터/방 관리 기능이 없다.
- CGI는 요청 본문을 모두 파이프에 쓴 뒤 출력을 읽으므로, 아주 큰 본문과
  많은 CGI 출력이 동시에 발생하면 파이프 교착 가능성이 있다.
  `poll()`로 입출력을 동시에 처리하면 해결할 수 있다.
- 파일 전송과 채팅방 관리는 10번 팀 과제 범위이므로 개인 과제에서는
  구현하지 않았다.

### 5.4 팀 과제(10번)

10번은 채팅방 구성, 사용자 등록, GUI 클라이언트, 파일 전송을 포함하는
**팀 과제**이다. 이 저장소는 개인 과제(2~9번)를 대상으로 하며,
팀 과제는 별도 저장소에서 진행한다.

---

## 6. 참고 문헌

- Linux man pages: `pthreads(7)`, `pthread_create(3)`, `pthread_cond_wait(3)`,
  `epoll(7)`, `epoll_wait(2)`, `socket(2)`, `accept(2)`, `exec(3)`, `cgi(7)`
- MDN Web Docs, “HTTP POST 메소드”,
  <https://developer.mozilla.org/ko/docs/Web/HTTP/Methods/POST>
- GTK+ 3 Reference Manual, <https://docs.gtk.org/gtk3/>
- 수업 자료: 10장 쓰레드, 11장 시스템 관리/소켓 프로그래밍,
  13장 GTK/Qt 프로그래밍

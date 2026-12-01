# 실습 3. 쓰레드, 소켓 및 GUI 프로그래밍

## 결과 보고서

| 이름 | 류동엽 |
| 학번 | 20223154 |
| 전공 | 컴퓨터소프트웨어공학과 |
| 과목 | 시스템 프로그래밍 |
| 제출일 | 2026. 12. 01. |
| 저장소 | https://github.com/gong000000/lab3-3.-GUI-.git |

---

## 요약

본 보고서는 리눅스 시스템 프로그래밍 실습 3의 개인 과제(1~9번)를 대상으로 한다.
POSIX 쓰레드의 생성과 동기화, 생산자-소비자 문제의 제한 버퍼 구현, 부모/자식
쓰레드의 교대 실행, TCP 소켓 프로그래밍, `epoll` 기반 다중 클라이언트 채팅,
HTTP GET/POST와 CGI를 지원하는 웹 서버, GTK+ 3 기반 GUI 프로그램 및 파일
편집기를 구현하였다.

모든 프로그램은 `-Wall -Wextra -Werror` 옵션으로 빌드되며, 쓰레드·소켓·채팅·
HTTP·GUI 편집기의 자동 테스트를 모두 통과하였다. 특히 제한 버퍼에서는 생산과
소비의 총량을 검증하여 유실이나 중복이 없음을 확인하였고, HTTP 서버에서는
`realpath()` 기반 경로 검사를 통해 문서 루트 밖 접근을 차단하였다. 또한
워커 프로세스 풀, HTTP/1.1 keep-alive, Range 요청, CGI 동시 입출력,
GTK 편집기의 찾기/바꾸기와 CP949 변환을 추가로 구현하였다. 본문에서는
각 과제의 설계와 구현, 실행 화면, 시험 결과, 구현 중 발생한 문제와 해결 과정을
순서대로 기술한다.

**키워드:** pthread, mutex, condition variable, bounded buffer, TCP socket,
epoll, HTTP, CGI, GTK+ 3

---

## 1. 서론

### 1.1 실습 배경

리눅스는 프로세스, 쓰레드, 파일 디스크립터, 소켓 등 운영체제의 핵심 개념을
직접 다룰 수 있는 환경을 제공한다. 시스템 프로그래밍 역량을 갖추기 위해서는
라이브러리 함수의 사용법을 아는 것에 그치지 않고, 동시성과 자원 공유,
네트워크 프로토콜, GUI 이벤트 처리 모델을 이해해야 한다.

본 실습은 이러한 개념을 하나의 저장소에 단계적으로 구현하는 것을 목표로 한다.
쓰레드 동기화에서 시작하여 프로세스 간 통신, 소켓 기반 서버, HTTP/CGI,
GUI 클라이언트로 범위를 확장하며, 각 단계의 결과를 실행 화면과 시험 결과로
검증한다.

### 1.2 실습 목표

1. POSIX 쓰레드의 생성·종료·동기화 함수를 사용할 수 있다.
2. 뮤텍스와 조건변수로 생산자-소비자 문제를 해결할 수 있다.
3. 이진 플래그와 조건변수로 두 쓰레드의 실행 순서를 제어할 수 있다.
4. TCP 소켓의 서버/클라이언트 구조를 구현할 수 있다.
5. `epoll`을 이용해 다중 클라이언트를 처리하는 서버를 구현할 수 있다.
6. HTTP 요청을 파싱하고 CGI 프로그램을 실행하는 웹 서버를 구현할 수 있다.
7. GTK+ 3 위젯과 시그널을 이용해 GUI 응용 프로그램을 작성할 수 있다.

### 1.3 보고서 구성

2장에서는 쓰레드, 소켓, HTTP/CGI, GUI 툴킷에 대한 이론적 배경을 정리한다.
3장에서는 개발 환경과 저장소 구조, 구현 범위, 자동 테스트 방법을 설명한다.
4장에서는 1번부터 9번까지의 구현 내용과 실행 결과를 번호 순서대로 제시한다.
5장에서는 요구사항 충족도와 동작을 분석하고, 구현 중 발생한 문제와 해결
과정을 논의한다. 6장에서 결론을 맺고, 부록에서 전체 테스트 결과와 실행 방법을
정리한다.

---

## 2. 이론적 배경

### 2.1 프로세스와 쓰레드

프로세스는 운영체제가 자원을 할당하는 단위로, 독립된 가상 주소 공간과 파일
디스크립터 테이블을 가진다. 쓰레드는 프로세스 내부의 실행 흐름으로, 같은 주소
공간과 자원을 공유하므로 생성과 문맥 전환 비용이 프로세스보다 작다. 반면 공유
데이터에 여러 쓰레드가 동시에 접근하면 경쟁 조건(race condition)이 발생할 수
있으므로 동기화가 필수적이다.

리눅스의 POSIX 쓰레드는 glibc의 NPTL(Native POSIX Thread Library)로 구현되며,
사용자 쓰레드와 커널 쓰레드가 1:1로 대응한다. 쓰레드마다 별도의 스택, 레지스터
집합, `pthread_t` 식별자, 시그널 마스크를 가지며, 힙·전역 변수·파일
디스크립터는 공유한다.

**표 1. 프로세스와 쓰레드의 비교**

| 구분 | 프로세스 | 쓰레드 |
|---|---|---|
| 주소 공간 | 독립 | 공유 |
| 생성 비용 | 비교적 큼 (`fork`) | 비교적 작음 (`pthread_create`) |
| 통신 | IPC 필요 | 전역 변수/힙 직접 접근 |
| 안정성 | 한 프로세스 오류가 다른 프로세스에 영향 없음 | 한 쓰레드 오류가 전체 프로세스에 영향 |
| 동기화 | IPC 수단 | 뮤텍스/조건변수/세마포어 등 |

### 2.2 쓰레드 동기화 기법

공유 자원에 접근하는 임계 구역(critical section)은 한 번에 하나의 쓰레드만
실행하도록 보호해야 한다. POSIX가 제공하는 주요 동기화 기법은 다음과 같다.

**표 2. POSIX 동기화 기법**

| 기법 | 목적 | 특징 |
|---|---|---|
| 뮤텍스 (`pthread_mutex_t`) | 상호 배제 | 소유권 개념, lock/unlock |
| 조건변수 (`pthread_cond_t`) | 조건이 만족될 때까지 대기 | 뮤텍스와 함께 사용, `while`로 재검사 |
| 세마포어 (`sem_t`) | 카운팅 기반 자원 관리 | 값이 0이면 대기, `sem_wait/sem_post` |
| 읽기-쓰기 락 | 읽기 병행, 쓰기 배타 | 읽기 위주의 자료에 유리 |
| 스핀락 | 짧은 임계 구역 | 바쁜 대기, 커널 전환 비용 없음 |
| 배리어 (`pthread_barrier_t`) | 모든 쓰레드의 도착 지점 동기화 | 단계별 병렬 처리 |
| 원자적 연산 | 단일 변수 조작 | `stdatomic.h`, lock-free 자료 구조 |
| futex | 사용자 공간 동기화의 기반 | 리눅스 커널의 빠른 대기/깨우기 |

조건변수를 사용할 때는 반드시 뮤텍스를 잠근 상태에서
`pthread_cond_wait()`를 호출하고, 깨어난 뒤에도 조건을 다시 검사해야 한다.
이는 가짜 기상(spurious wakeup)과 다른 쓰레드의 선점을 모두 대비하기
위해서이다.

```c
pthread_mutex_lock(&lock);
while (!condition) {
    pthread_cond_wait(&cond, &lock);
}
/* condition이 참인 상태에서 임계 구역 수행 */
pthread_mutex_unlock(&lock);
```

이번 실습에서는 3번에서 뮤텍스 1개와 조건변수 2개(`not_full`, `not_empty`)를,
4번에서 뮤텍스 1개, 조건변수 1개, 이진 플래그 1개를 사용한다.

### 2.3 소켓과 I/O 다중화

소켓은 응용 프로그램이 네트워크 통신을 수행하기 위한 인터페이스이다. TCP는
연결 지향적이고 신뢰성 있는 바이트 스트림을 제공하며, UDP는 비연결형
데이터그램을 제공한다. 본 실습은 TCP를 사용한다.

TCP 서버는 `socket() → bind() → listen() → accept() → read()/write() →
close()` 순서로 동작하고, 클라이언트는 `socket() → connect() →
read()/write() → close()` 순서로 동작한다. 주소는 `struct sockaddr_in` 또는
`struct sockaddr_in6`에 저장하며, 포트 번호와 IP 주소는 네트워크 바이트
순서로 변환해야 한다. 호스트 이름은 `getaddrinfo()`로 주소로 변환하고,
`getnameinfo()`로 숫자 주소를 문자열로 바꿀 수 있다.

다중 클라이언트를 처리하는 방법은 크게 세 가지로 구분된다.

**표 3. 다중 클라이언트 처리 방식**

| 방식 | 구현 | 장단점 |
|---|---|---|
| 멀티프로세스 | 접속마다 `fork()` | 안정적이지만 프로세스 생성 비용이 큼 |
| 멀티쓰레드 | 접속마다 쓰레드 생성 | 자원 공유가 쉽지만 동기화가 필요 |
| I/O 다중화 | `select`/`poll`/`epoll` | 적은 자원으로 많은 연결 처리 |

`select()`는 `fd_set` 비트맵을 사용하며 `FD_SETSIZE`(보통 1024) 제한이 있고,
매 호출마다 전체 파일 디스크립터를 검사한다. `poll()`은 `pollfd` 배열을
사용해 제한은 없지만 역시 O(n)으로 검사한다. `epoll`은 관심 파일
디스크립터를 커널에 등록하고 준비된 것만 반환하므로 대규모 연결에 유리하다.
레벨 트리거는 준비 상태가 지속되는 동안 계속 이벤트가 발생하고, 엣지 트리거는
상태 변화 시 한 번만 발생한다. 본 실습은 구현이 직관적인 레벨 트리거를
사용한다.

### 2.4 HTTP와 CGI

HTTP는 요청/응답 기반의 응용 계층 프로토콜이다. 클라이언트는 요청 라인,
헤더, 빈 줄, 본문 순서로 요청을 보내고, 서버는 상태 라인, 헤더, 빈 줄, 본문
순서로 응답한다. GET은 요청 대상을 URL의 쿼리 문자열로 전달하고, POST는
`Content-Length` 또는 `Transfer-Encoding`에 따라 본문으로 데이터를 전달한다.

CGI(Common Gateway Interface)는 웹 서버가 외부 프로그램을 실행해 동적
응답을 생성하기 위한 규약이다. 서버는 요청 메소드, 쿼리 문자열, 본문 길이,
콘텐츠 타입 등을 환경변수로 전달하고, 요청 본문은 CGI 프로그램의 표준입력으로
보낸다. CGI 프로그램은 `Content-Type` 등의 헤더를 표준출력으로 먼저 보내고,
빈 줄 뒤에 본문을 출력한다.

### 2.5 리눅스 GUI 툴킷

리눅스 GUI는 전통적으로 X11 서버-클라이언트 구조를 사용했고, 최근에는
Wayland 컴포지터 구조로 전환되고 있다. 응용 프로그램은 위젯을 직접 그리는
대신 GTK+, Qt와 같은 툴킷을 사용한다.

**표 4. GTK+와 Qt의 비교**

| 항목 | GTK+ | Qt |
|---|---|---|
| 언어 | C (GObject 기반) | C++ |
| 객체 모델 | GObject | QObject |
| 이벤트 연결 | 시그널-콜백 (`g_signal_connect`) | 시그널-슬롯 (`connect`) |
| 레이아웃 | `GtkBox`, `GtkGrid` 등 | `QVBoxLayout`, `QGridLayout` 등 |
| 대표 응용 | GNOME, GIMP | KDE, VLC |

GTK+는 `gtk_init()`으로 초기화하고, 위젯을 생성하고 시그널을 연결한 뒤
`gtk_main()` 이벤트 루프를 실행한다. 위젯은 컨테이너에 담아 배치하며,
`gtk_widget_show_all()`로 한 번에 표시할 수 있다. 텍스트 편집은
`GtkTextView`와 `GtkTextBuffer`로 처리하고, 파일 선택은
`GtkFileChooserDialog`를 사용한다.

---

## 3. 실습 환경 및 설계

### 3.1 개발 환경

**표 5. 개발 환경**

| 구분 | 내용 |
|---|---|
| 운영체제 | Ubuntu 24.04 LTS (WSL2) |
| 컴파일러 | gcc 15.2.0 |
| 빌드 도구 | GNU Make 4.4.1 |
| 쓰레드 라이브러리 | POSIX Threads (glibc NPTL) |
| GUI 라이브러리 | GTK+ 3.24 |
| 테스트 도구 | curl, Xvfb, xdotool, ImageMagick |

빌드는 `make`로 수행하며, `-std=gnu11 -Wall -Wextra -Werror -g` 옵션을
적용한다. 경고를 오류로 처리하여 컴파일 단계에서 문제를 조기에 발견하도록
하였다.

```bash
sudo apt install -y build-essential libgtk-3-dev
make
```

### 3.2 저장소 구조

저장소는 프로그램 소스, CGI 소스, 웹 문서, 보고서, 자동 테스트로 구성된다.

```text
lab3/
├── Makefile                   # 최상위 빌드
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
│   └── www/                   # HTTP 문서 루트
├── cgi/echo.c                 # CGI 예제
├── docs/                      # 보고서·화면 캡처
└── tests/                     # 자동 테스트
```

### 3.3 구현 범위

**표 6. 구현 범위와 파일**

| 번호 | 주제 | 주요 파일 |
|---|---|---|
| 1 | GitHub 저장소 구성 | 저장소 전체 |
| 2 | 쓰레드 함수 연습 | `c/02_thread_basic.c` |
| 3 | 생산자-소비자 | `c/03_bounded_buffer.c` |
| 4 | 부모/자식 쓰레드 | `c/04_hello_threads.c` |
| 5 | TCP 소켓 | `c/05_socket_basic.c` |
| 6 | epoll 채팅 | `c/06_chat_server.c`, `c/06_chat_client.c` |
| 7 | HTTP/CGI | `c/07_http_server.c`, `cgi/echo.c` |
| 8 | GTK+ 위젯 | `c/08_gtk_basic.c` |
| 9 | GTK+ 편집기 | `c/09_gtk_editor.c` |
| 10 | GUI 메신저 (팀 과제) | 별도 팀 프로젝트 |

### 3.4 자동 테스트 방법

`make test`는 빌드 후 다음 테스트를 순서대로 실행한다.

- `thread_test.sh`: 2~4번 프로그램의 출력과 합계 검증
- `socket_test.sh`: TCP 에코 서버/클라이언트 송수신 검증
- `chat_test.sh`: 3명 동시 접속, 입장/퇴장, `/list`, `/me`, `/nick` 검증
- `http_test.sh`: GET/POST/CGI, HEAD, 404/405/403, Range, keep-alive 검증
- `editor_test.sh`: GTK 편집기의 열기·입력·저장 검증 (Xvfb + xdotool)

GUI 편집기 시험은 Xvfb 가상 디스플레이에서 편집기를 실행하고, xdotool로
텍스트를 입력한 뒤 `Ctrl+S`로 저장하여 파일 내용이 실제로 변경되었는지
확인한다. HTTP 시험은 같은 TCP 연결에서 요청을 두 번 보내는 keep-alive
시험과 100KB CGI 본문 시험도 포함한다.

---

## 4. 구현 및 실행 결과

이 장에서는 1번부터 9번까지의 구현을 **설계 의도, 핵심 자료구조, 실제 코드,
실행 결과와 검증** 순서로 설명한다. 코드 인용은 저장소의 실제 소스에서
발췌한 것이며, 전체 소스는 `c/` 디렉터리에서 확인할 수 있다.

### 4.0 구현 개요

구현은 다음과 같이 역할을 분리하였다.

- **쓰레드 계층**: `pthread`를 사용하는 2~4번 프로그램
- **소켓 계층**: TCP 에코(5번), `epoll` 채팅(6번), HTTP/CGI(7번)
- **GUI 계층**: GTK+ 3 위젯(8번), 파일 편집기(9번)
- **검증 계층**: `tests/`의 자동 테스트와 `docs/screenshots/`의 실행 캡처

모든 C 프로그램은 `-std=gnu11 -Wall -Wextra -Werror -g -D_GNU_SOURCE
-pthread`로 빌드한다. 경고를 오류로 처리하므로, 컴파일 단계에서 타입
불일치나 사용하지 않는 변수 같은 문제를 즉시 발견할 수 있다. 최상위
`Makefile`은 `c/Makefile`로 빌드를 위임하고, `make test`는 쓰레드·소켓·
채팅·HTTP·GUI 편집기 테스트를 순서대로 실행한다.

### 4.1 1번 — GitHub 저장소와 빌드 체계

#### 4.1.1 저장소 구조

저장소는 소스와 산출물을 분리하였다. `c/`에는 C 소스와 HTTP 문서 루트가,
`cgi/`에는 CGI 소스가, `docs/`에는 보고서와 실행 캡처가, `tests/`에는 자동
테스트가 위치한다. 빌드 산출물인 `c/bin/`과 `c/www/cgi-bin/echo.cgi`는
`.gitignore`로 제외하여 소스 저장소가 실행 파일로 오염되지 않도록 하였다.

```text
lab3/
├── Makefile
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
│   └── www/
├── cgi/echo.c
├── docs/
└── tests/
```

기능 단위로 커밋을 분리하여, 구현 변경과 테스트·문서 변경을 추적할 수
있도록 하였다. 그림 1은 GitHub 저장소의 파일 목록과 커밋 이력이다.

![그림 1. 1번 GitHub 저장소 화면](screenshots/01_github.png)

#### 4.1.2 빌드와 테스트 자동화

`c/Makefile`은 코어 프로그램, CGI, GTK 프로그램을 각각의 타깃으로
분리한다. GTK 개발 패키지가 없는 환경에서는 `pkg-config --libs gtk+-3.0`의
결과가 비어 있으므로 GTK 타깃만 자동으로 제외된다.

```make
CORE_SOURCES := 02_thread_basic.c 03_bounded_buffer.c \
                04_hello_threads.c 05_socket_basic.c \
                06_chat_server.c 06_chat_client.c \
                07_http_server.c
GTK_SOURCES  := 08_gtk_basic.c 09_gtk_editor.c
GTK_LIBS     := $(shell pkg-config --libs gtk+-3.0 2>/dev/null)

all: core cgi $(if $(strip $(GTK_LIBS)),gtk)
```

테스트는 셸 스크립트로 자동화하였다. 각 테스트는 프로그램을 실제로
실행하고, 종료 코드와 출력 문자열을 검사한다. HTTP 테스트는 서버를
백그라운드로 실행한 뒤 `curl`과 Python 소켓 클라이언트로 요청을 보내고,
마지막에 서버를 종료한다. GUI 테스트는 Xvfb와 xdotool을 사용해 실제
이벤트를 전달한다.

```bash
make            # 코어 + CGI + GTK
make test       # thread/socket/chat/http/editor 테스트
make clean      # c/bin, CGI 산출물 제거
```

#### 4.1.3 검증 결과

`make test`는 다음 다섯 테스트를 모두 통과한다.

```text
[PASS] thread_test.sh
[PASS] socket_test.sh
[PASS] chat_test.sh
[PASS] http_test.sh
[PASS] editor_test.sh
모든 테스트를 통과했습니다.
```

### 4.2 2번 — 쓰레드 함수 연습

#### 4.2.1 설계

2번 프로그램은 1부터 N까지의 합을 T개의 작업 쓰레드에 분배한다. 각
쓰레드는 중복 없이 연속된 구간을 담당하며, 자신의 부분합을 계산한 뒤
뮤텍스로 보호된 전역 합계에 더한다. 작업 단위는 다음 구조체로 표현한다.

```c
typedef struct {
    int id;
    long long start;
    long long end;
    long long partial_sum;
} worker_arg_t;
```

구간은 `N / T`를 기본 크기로 하고, 나머지 `N % T`를 앞쪽 쓰레드에 하나씩
더 배분한다. 따라서 모든 구간의 크기는 최대 1만큼만 차이 나고, 합이 정확히
N이 된다.

```c
long long chunk = limit / thread_count;
long long remainder = limit % thread_count;
long long next = 1;

for (int i = 0; i < thread_count; i++) {
    long long count = chunk + (i < remainder ? 1 : 0);
    args[i].start = next;
    args[i].end = next + count - 1;
    next += count;
    pthread_create(&threads[i], NULL, worker, &args[i]);
}
```

#### 4.2.2 핵심 구현

각 작업 쓰레드는 `pthread_once()`로 공용 초기화를 한 번만 수행한 뒤
부분합을 계산한다. 공유 변수 `total_sum`에 대한 갱신은 임계 구역으로
보호한다.

```c
pthread_once(&once_control, init_once);

long long sum = 0;
for (long long i = work->start; i <= work->end; i++) {
    sum += i;
}

pthread_mutex_lock(&sum_lock);
total_sum += sum;
pthread_mutex_unlock(&sum_lock);
```

메인 쓰레드는 `pthread_create()`로 작업 쓰레드를 만든 뒤
`pthread_join()`으로 모든 쓰레드가 종료될 때까지 기다린다. 계산이 끝나면
`N(N+1)/2`로 기대값을 구해 실제 합계와 비교하고, 일치하지 않으면 프로그램
종료 코드를 실패로 반환한다.

```c
long long expected = limit * (limit + 1) / 2;
return total_sum == expected ? EXIT_SUCCESS : EXIT_FAILURE;
```

계산량은 O(N), 추가 메모리는 쓰레드 수 T에 대해 O(T)이다. 임계 구역은
부분합을 더하는 짧은 구간에만 존재하므로, 쓰레드 수가 늘어나도 합산
자체는 병렬로 수행된다.

#### 4.2.3 실행 결과와 검증

4개 쓰레드, N=1,000,000으로 실행한 결과는 그림 2와 같다. 각 쓰레드가
25만 개 내외의 정수를 담당했고, 최종 합계가 기대값
`500000500000`과 일치하였다. `pthread_once()`가 출력한 초기화 메시지도
한 번만 나타나 공용 초기화가 정확히 한 번 수행되었음을 확인할 수 있다.

![그림 2. 2번 쓰레드 합계 실행 결과](screenshots/02_thread_basic.png)

검증 포인트는 다음과 같다.

- 구간의 합집합이 1~N 전체와 일치하는가
- 공유 합계가 뮤텍스로 보호되는가
- 모든 쓰레드가 `pthread_join()`으로 회수되는가
- 최종 결과가 수학적 기대값과 일치하는가

### 4.3 3번 — 생산자-소비자와 제한 버퍼

#### 4.3.1 자료구조와 불변식

제한 버퍼는 고정 크기 원형 큐로 구현하였다. 생산자와 소비자가 같은
구조체를 공유하며, 뮤텍스 1개와 조건변수 2개로 상태를 보호한다.

```c
typedef struct {
    item_t slots[MAX_SLOTS];
    int capacity;
    int head;
    int tail;
    int count;

    int producers_done;
    int producer_count;
    long long produced;
    long long consumed;

    pthread_mutex_t lock;
    pthread_cond_t not_empty;
    pthread_cond_t not_full;
} bounded_buffer_t;
```

자료구조는 다음 불변식을 만족해야 한다.

- `0 ≤ count ≤ capacity`
- `tail = (head + count) % capacity`
- 생산은 `tail`에서, 소비는 `head`에서 일어나므로 FIFO 순서가 유지된다
- 모든 쓰레드가 종료한 뒤 `produced = consumed = producer_count × items`
  이고 `count = 0`이다

#### 4.3.2 생산자와 소비자의 동기화

생산자는 버퍼가 가득 차면 `not_full`에서 기다린다. 대기에서 깨어난 뒤에도
조건을 다시 검사하는 `while` 루프를 사용하여 가짜 기상과 다른 쓰레드의
선점에 대비하였다.

```c
pthread_mutex_lock(&buffer->lock);
while (buffer->count == buffer->capacity) {
    pthread_cond_wait(&buffer->not_full, &buffer->lock);
}

buffer->slots[buffer->tail] = item;
buffer->tail = (buffer->tail + 1) % buffer->capacity;
buffer->count++;
buffer->produced++;

pthread_cond_signal(&buffer->not_empty);
pthread_mutex_unlock(&buffer->lock);
```

소비자는 버퍼가 비어 있고 생산이 끝나지 않았으면 `not_empty`에서 기다린다.
생산이 모두 끝났고 버퍼도 비었으면 종료한다. 소비 후에는 `not_full`을
신호하여 대기 중인 생산자를 깨운다.

```c
while (buffer->count == 0 && !buffer->producers_done) {
    pthread_cond_wait(&buffer->not_empty, &buffer->lock);
}
if (buffer->count == 0 && buffer->producers_done) {
    pthread_mutex_unlock(&buffer->lock);
    break;
}

item_t item = buffer->slots[buffer->head];
buffer->head = (buffer->head + 1) % buffer->capacity;
buffer->count--;
buffer->consumed++;
pthread_cond_signal(&buffer->not_full);
pthread_mutex_unlock(&buffer->lock);
```

종료 프로토콜은 마지막 생산자가 담당한다. 마지막 생산자가
`producers_done`을 증가시키고 `not_empty`를 브로드캐스트하면, 버퍼에 남은
항목을 소비한 소비자들이 차례로 종료한다.

```c
buffer->producers_done++;
if (buffer->producers_done == buffer->producer_count) {
    pthread_cond_broadcast(&buffer->not_empty);
}
```

#### 4.3.3 실행 결과와 검증

버퍼 2칸, 생산자 3명, 소비자 3명, 생산자당 4개 항목으로 실행한 결과는
그림 3과 같다. 버퍼가 가득 차서 생산자가 대기하는 상황이 실제로 발생했고,
최종적으로 생산 12개, 소비 12개, 남은 항목 0개를 기록하였다.

![그림 3. 3번 생산자-소비자 실행 결과](screenshots/03_bounded_buffer.png)

검증은 다음과 같이 수행하였다.

- 생산 항목 수와 소비 항목 수가 모두 `생산자 수 × 생산자당 항목 수`인가
- 소비자별 소비 합계가 전체 소비 수와 일치하는가
- 종료 후 버퍼에 남은 항목이 0인가
- 버퍼가 가득 찼을 때 생산자가, 비었을 때 소비자가 실제로 대기하는가

### 4.4 4번 — 부모/자식 쓰레드의 교대 실행

#### 4.4.1 공유 상태

4번 프로그램은 메인 쓰레드를 부모, 새로 만든 쓰레드를 자식으로 둔다.
요구사항에 따라 **하나의 이진 플래그**와 뮤텍스, 조건변수 하나를 사용한다.

```c
typedef struct {
    pthread_mutex_t lock;
    pthread_cond_t cond;
    int turn;          /* 0 = parent, 1 = child */
    int rounds;
    double start_time;
} shared_state_t;
```

`turn`은 오직 두 값만 가지며, 현재 출력할 차례를 나타낸다. 각 쓰레드는
자신의 차례가 될 때까지 조건변수에서 기다리고, 차례가 되면 1초 잠든 뒤
메시지를 출력하고 플래그를 상대 값으로 바꾼다.

```c
static void wait_for_turn(shared_state_t *s, int my_turn) {
    pthread_mutex_lock(&s->lock);
    while (s->turn != my_turn) {
        pthread_cond_wait(&s->cond, &s->lock);
    }
    pthread_mutex_unlock(&s->lock);
}

static void hand_over_turn(shared_state_t *s, int next_turn) {
    pthread_mutex_lock(&s->lock);
    s->turn = next_turn;
    pthread_cond_broadcast(&s->cond);
    pthread_mutex_unlock(&s->lock);
}
```

#### 4.4.2 교대 실행 순서

부모와 자식은 다음 순서로 실행된다.

1. 부모가 `turn = 0`을 확인하고 1초 대기한다.
2. 1.00초에 `hello parent`를 출력하고 `turn = 1`로 바꾼다.
3. 자식이 깨어나 1초 대기한 뒤 2.00초에 `hello child`를 출력한다.
4. 자식이 `turn = 0`으로 바꾸고, 부모가 다시 깨어난다.
5. 각 쓰레드가 지정된 횟수만큼 출력할 때까지 반복한다.

대기 중에는 뮤텍스를 잠근 상태로 조건변수에 들어가므로, 플래그 검사와
대기가 원자적으로 이루어진다. 1초 대기는 뮤텍스를 잠그지 않은 상태에서
수행하여 상대 쓰레드가 불필요하게 차단되지 않도록 하였다.

#### 4.4.3 실행 결과

3회씩 실행한 결과는 그림 4와 같다. 타임스탬프가 1.00, 2.00, 3.00,
4.00, 5.00, 6.00초로 증가하여 정확히 1초 간격으로 부모와 자식이
번갈아 출력되었음을 확인할 수 있다.

![그림 4. 4번 부모/자식 쓰레드 실행 결과](screenshots/04_hello_threads.png)

### 4.5 5번 — TCP 에코 서버/클라이언트

#### 4.5.1 서버 구조

서버는 `socket()`으로 IPv4 TCP 소켓을 만들고, `SO_REUSEADDR`을 설정한 뒤
`bind()`, `listen()`, `accept()` 순서로 접속을 받는다. 한 번에 한
클라이언트를 처리하는 단순한 구조이지만, 소켓 API의 기본 흐름을 익히는
것이 목적이므로 에코 동작을 명확하게 보여 준다.

```c
int listen_fd = socket(AF_INET, SOCK_STREAM, 0);
int reuse = 1;
setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

bind(listen_fd, (struct sockaddr *)&address, sizeof(address));
listen(listen_fd, BACKLOG);

int client_fd = accept(listen_fd, (struct sockaddr *)&peer, &peer_length);
```

`send()`는 요청한 바이트를 모두 보내지 못할 수 있으므로, 부분 전송을
처리하는 `send_all()`을 별도로 두었다.

```c
static int send_all(int fd, const char *data, size_t length) {
    size_t sent = 0;
    while (sent < length) {
        ssize_t n = send(fd, data + sent, length - sent, MSG_NOSIGNAL);
        if (n == -1) {
            if (errno == EINTR) continue;
            return -1;
        }
        sent += (size_t)n;
    }
    return 0;
}
```

#### 4.5.2 클라이언트의 poll 기반 입출력

클라이언트는 표준입력과 서버 소켓을 동시에 감시해야 하므로 `poll()`을
사용한다. 표준입력이 EOF이면 `shutdown(SHUT_WR)`로 서버에 쓰기 종료를
알리고, 서버가 남은 에코를 보낼 수 있도록 소켓은 계속 읽는다.

```c
if (fds[stdin_index].revents & (POLLIN | POLLHUP | POLLERR)) {
    if (fgets(line, sizeof(line), stdin) == NULL) {
        stdin_open = 0;
        shutdown(server_fd, SHUT_WR);
    } else if (send_all(server_fd, line, strlen(line)) == -1) {
        break;
    }
}

if (fds[socket_index].revents & (POLLIN | POLLHUP | POLLERR)) {
    ssize_t n = recv(server_fd, buffer, sizeof(buffer), 0);
    if (n == 0) {
        socket_open = 0;
        stdin_open = 0;
    } else if (n > 0) {
        fwrite(buffer, 1, (size_t)n, stdout);
    }
}
```

`POLLHUP`을 함께 검사하는 이유는 stdio가 파이프의 내용을 미리 버퍼에
읽어 간 뒤 커널 파이프에 EOF만 남는 경우를 처리하기 위해서이다. 서버는
`SIGPIPE`를 무시하고, `accept()`가 시그널로 중단되면 종료 플래그를
확인하도록 `sigaction()`에 `SA_RESTART`를 사용하지 않았다.

#### 4.5.3 실행 결과

서버와 클라이언트를 동시에 실행한 결과는 그림 5와 같다. 클라이언트가
`hello`와 `world`를 보내자 서버가 12바이트를 수신하여 그대로 에코했고,
클라이언트는 에코된 데이터를 출력한 뒤 정상 종료하였다.

![그림 5. 5번 TCP 에코 서버/클라이언트 실행 결과](screenshots/05_socket_basic.png)

### 4.6 6번 — epoll 다중 클라이언트 채팅

#### 4.6.1 클라이언트 상태 구조체

채팅 서버는 클라이언트마다 독립적인 입력·출력 버퍼와 닉네임, 등록 상태를
유지한다. 한 줄이 여러 패킷으로 나뉘어 도착할 수 있으므로 입력 버퍼에
데이터를 누적하고 개행 단위로 처리한다.

```c
typedef struct client {
    int fd;
    char host[NI_MAXHOST];
    char service[NI_MAXSERV];
    char nick[NICK_MAX + 1];
    int registered;

    char input[INPUT_SIZE];
    size_t input_len;

    char output[OUTPUT_SIZE];
    size_t output_start;
    size_t output_end;

    int closing;
} client_t;
```

#### 4.6.2 epoll 등록과 이벤트 루프

서버는 `socket()`을 논블로킹으로 만들고, `accept4()`에
`SOCK_NONBLOCK`을 전달하여 클라이언트 소켓도 논블로킹으로 생성한다.
클라이언트 구조체의 포인터를 `event.data.ptr`에 저장하면, 이벤트가
발생했을 때 파일 디스크립터로 다시 검색할 필요가 없다.

```c
int fd = accept4(listen_fd, (struct sockaddr *)&peer, &peer_length,
                 SOCK_NONBLOCK);

struct epoll_event event;
memset(&event, 0, sizeof(event));
event.events = EPOLLIN | EPOLLRDHUP;
event.data.ptr = client;
epoll_ctl(epoll_fd, EPOLL_CTL_ADD, fd, &event);
```

메인 루프는 `epoll_wait()`로 준비된 이벤트만 처리한다. `EPOLLIN`이면
데이터를 읽고, `EPOLLOUT`이면 밀린 출력을 플러시하며,
`EPOLLERR`/`EPOLLHUP`/`EPOLLRDHUP`이면 연결을 정리한다.

```c
int ready = epoll_wait(epoll_fd, events, MAX_EVENTS, -1);
for (int i = 0; i < ready; i++) {
    client_t *client = events[i].data.ptr;
    if (events[i].events & EPOLLIN) handle_read(client);
    if (client->fd >= 0 && (events[i].events & EPOLLOUT)) handle_write(client);
    if (client->fd >= 0 &&
        (events[i].events & (EPOLLERR | EPOLLHUP | EPOLLRDHUP))) {
        client_drop(client, 1);
    }
}
```

#### 4.6.3 입력 조립과 출력 큐

`handle_read()`는 `recv()`로 읽은 데이터를 입력 버퍼에 추가하고, 완성된
줄을 하나씩 `handle_line()`에 넘긴다. 처리하지 못한 나머지는 버퍼 앞으로
이동시켜 다음 수신 때 이어 붙인다.

```c
for (size_t i = 0; i < client->input_len; i++) {
    if (client->input[i] != '\n') continue;

    size_t length = i - start;
    if (length > 0 && client->input[start + length - 1] == '\r') length--;

    char line[INPUT_SIZE + 1];
    memcpy(line, client->input + start, length);
    line[length] = '\0';
    handle_line(client, line);
    start = i + 1;
}

size_t remaining = client->input_len - start;
memmove(client->input, client->input + start, remaining);
client->input_len = remaining;
```

출력은 클라이언트별 큐에 넣고 `send()`로 플러시한다. 소켓이 논블로킹이므로
`EAGAIN`이 발생하면 남은 데이터를 유지하고 `EPOLLOUT`을 활성화한다.
큐가 가득 찬 느린 클라이언트는 연결을 종료하여 서버 전체가 막히지 않게
하였다.

```c
if (client->output_end + length > sizeof(client->output)) return -1;

memcpy(client->output + client->output_end, data, length);
client->output_end += length;

while (client->output_start < client->output_end) {
    ssize_t n = send(client->fd,
                     client->output + client->output_start,
                     client->output_end - client->output_start,
                     MSG_NOSIGNAL);
    if (n > 0) { client->output_start += (size_t)n; continue; }
    if (n == -1 && errno == EAGAIN) break;
    if (n == -1 && errno == EINTR) continue;
    return -1;
}
```

#### 4.6.4 닉네임, 명령어, 연결 생명주기

클라이언트는 접속 후 첫 줄로 닉네임을 등록한다. 닉네임은 1~24자이며
공백·제어문자·`/`로 시작하는 이름을 거부하고, 대소문자를 구분하지 않고
중복을 검사한다. 등록 후에는 다음 명령을 처리한다.

- `/list`: 현재 접속자 목록
- `/nick 새이름`: 닉네임 변경
- `/me 내용`: 동작 표현
- `/help`: 명령어 도움말
- `/quit`: 정상 종료

연결 종료는 `client_drop()`으로 일원화하였다. epoll에서 제거하고 파일
디스크립터를 닫은 뒤, 등록된 사용자라면 퇴장 메시지를 브로드캐스트한다.
종료된 구조체는 즉시 해제하지 않고 다음 이벤트 루프 시작 시
`reap_clients()`에서 회수하여, 같은 배치의 이벤트가 해제된 포인터를
참조하는 것을 방지하였다.

```c
static void client_drop(client_t *client, int announce) {
    if (client == NULL || client->fd < 0) return;

    if (announce && client->registered) {
        char message[256];
        snprintf(message, sizeof(message),
                 "*** %s 님이 퇴장했습니다. (접속자 %d명) ***\n",
                 client->nick, client_count - 1);
        broadcast_except(client->fd, message);
    }

    epoll_ctl(epoll_fd, EPOLL_CTL_DEL, client->fd, NULL);
    close(client->fd);
    client->fd = -1;
    client->registered = 0;
    client_count--;
}
```

#### 4.6.5 실행 결과

서버와 alice, bob, carol 세 클라이언트를 동시에 실행한 결과는 그림 6-1,
6-2와 같다. 서버 로그에는 접속자 수가 1명에서 3명으로 증가하는 과정,
닉네임 변경, 퇴장이 순서대로 기록되었다. 각 클라이언트는 입장 알림,
채팅 메시지, `/list`, `/me`, `/nick` 결과를 브로드캐스트로 수신하였다.

![그림 6-1. 6번 epoll 채팅 — 서버와 alice](screenshots/06_chat_server_alice.png)

![그림 6-2. 6번 epoll 채팅 — bob과 carol](screenshots/06_chat_bob_carol.png)

### 4.7 7번 — HTTP GET/POST 및 CGI 웹 서버

#### 4.7.1 워커 프로세스 풀 구조

HTTP 서버는 요청마다 `fork()`하지 않는다. 서버 시작 시 지정한 수(기본
4개)의 워커 프로세스를 미리 생성하고, 모든 워커가 같은 listen 소켓에
`accept()`를 걸어 접속을 나누어 처리한다. 부모 프로세스는 접속을 직접
처리하지 않고 워커를 감시·재생성한다.

```c
for (int i = 0; i < worker_count; i++) {
    workers[i] = spawn_worker(listen_fd, i);
}

while (running) {
    sleep(1);
    for (int i = 0; i < worker_count; i++) {
        int status = 0;
        pid_t done = waitpid(workers[i], &status, WNOHANG);
        if (done == workers[i]) {
            workers[i] = running ? spawn_worker(listen_fd, i) : -1;
        }
    }
}
```

각 워커는 `accept()` → `handle_connection()` → `close()`를 반복한다.
워커가 비정상 종료하면 부모가 1초 이내에 재생성하므로, 일부 워커가
죽더라도 서비스가 완전히 중단되지 않는다. 워커에는
`prctl(PR_SET_PDEATHSIG, SIGTERM)`을 설정하여 부모가 종료되면 자동으로
정리되도록 하였다.

#### 4.7.2 요청 파싱과 keep-alive

`read_request()`는 최대 64KB의 요청 버퍼에 헤더가 끝나는
`\r\n\r\n`(또는 `\n\n`)이 나올 때까지 수신한다. 요청 라인은
`method`, `target`, `version`으로 나누고, 헤더는 `Content-Length`,
`Content-Type`, `Connection`, `Range`를 파싱한다.

```c
char *header_end = strstr(buffer, "\r\n\r\n");
*header_end = '\0';
char *body_start = header_end + 4;
size_t body_have = used - (size_t)(body_start - buffer);

sscanf(line, "%15s %4095s %15s",
       request->method, request->target, request->version);
```

HTTP/1.1은 기본적으로 keep-alive이며, `Connection: close`가 있으면
연결을 닫는다. HTTP/1.0은 기본적으로 close이며,
`Connection: keep-alive`가 있을 때만 유지한다.

```c
int http11 = strcmp(request->version, "HTTP/1.1") == 0;
int close_flag = strcasestr(request->connection, "close") != NULL;
int keep_flag = strcasestr(request->connection, "keep-alive") != NULL;

request->keep_alive = http11 ? !close_flag : (keep_flag && !close_flag);
```

`handle_connection()`은 keep-alive가 유지되는 동안 같은 소켓에서 요청을
반복 처리한다. 요청 본문을 읽은 뒤 다음 요청이 함께 들어온 파이프라인
요청은 구현 복잡도를 고려하여 연결을 닫도록 하였다.

```c
for (;;) {
    request_t *request = calloc(1, sizeof(*request));
    int rc = read_request(fd, request);

    if (rc == -1) break;              /* 정상 종료/타임아웃 */
    if (rc != 0) {                    /* 400, 411, 413 등 */
        send_error(fd, rc, "요청 형식이 올바르지 않습니다.", 0, 0);
        break;
    }

    int status = handle_request(fd, request, request->keep_alive);
    int keep_alive = request->keep_alive;
    free(request->body);
    free(request);
    if (!keep_alive) break;
}
```

#### 4.7.3 정적 파일과 Range 요청

정적 파일 경로는 문서 루트와 결합한 뒤 `realpath()`로 정규화하고, 결과가
문서 루트의 접두사와 일치하는지 검사한다. `../`나 문서 루트 밖을 가리키는
심볼릭 링크는 403으로 거부된다.

```c
if (snprintf(wanted, sizeof(wanted), "%s%s", docroot, path) >=
    (int)sizeof(wanted) ||
    realpath(wanted, resolved) == NULL) {
    send_error(fd, 404, "요청한 파일을 찾을 수 없습니다.", head_only, keep_alive);
    return 404;
}
if (!is_inside_docroot(resolved)) {
    send_error(fd, 403, "문서 루트 밖의 파일에는 접근할 수 없습니다.",
               head_only, keep_alive);
    return 403;
}
```

Range 헤더는 `bytes=start-end`, `bytes=start-`, `bytes=-suffix`의 단일
범위를 지원한다. 범위가 유효하면 206과 `Content-Range`를 반환하고,
범위를 만족할 수 없으면 416과 `Content-Range: bytes */전체크기`를
반환한다. 모든 정적 응답에는 `Accept-Ranges: bytes`를 포함한다.

```c
if (left[0] == '\0') {                 /* bytes=-suffix */
    long long suffix = strtoll(right, &endptr, 10);
    if (suffix > size) suffix = size;
    *start = size - suffix;
    *end = size - 1;
} else {                               /* bytes=start-end, start- */
    long long first = strtoll(left, &endptr, 10);
    long long last = right[0] ? strtoll(right, &endptr, 10) : size - 1;
    if (last >= size) last = size - 1;
    *start = first;
    *end = last;
}
```

#### 4.7.4 CGI 실행과 poll 기반 동시 입출력

CGI는 `fork()`로 자식 프로세스를 만들고, 두 개의 파이프로 표준입출력을
연결한다. 자식은 `chdir(docroot)` 후 `REQUEST_METHOD`, `QUERY_STRING`,
`CONTENT_LENGTH`, `CONTENT_TYPE`, `SCRIPT_NAME` 등을 환경변수로 설정하고
`execl()`로 CGI 프로그램을 실행한다.

```c
dup2(input_pipe[0], STDIN_FILENO);
dup2(output_pipe[1], STDOUT_FILENO);
chdir(docroot);
set_cgi_environment(request, script_name, script_path);
execl(script_path, script_path, (char *)NULL);
_exit(127);
```

부모는 요청 본문을 모두 파이프에 쓴 뒤 출력을 읽는 대신, `poll()`로
쓰기 가능/읽기 가능 이벤트를 동시에 감시한다. 이 방식은 큰 POST 본문과
많은 CGI 출력이 동시에 발생해도 파이프가 서로를 기다리는 교착을 막는다.

```c
while (input_open || output_open) {
    struct pollfd fds[2];
    int nfds = 0;

    fds[nfds++] = (struct pollfd){output_pipe[0], POLLIN, 0};
    if (input_open) {
        fds[nfds++] = (struct pollfd){input_pipe[1], POLLOUT, 0};
    }

    poll(fds, (nfds_t)nfds, 10000);

    /* 출력 파이프를 읽어 동적 버퍼에 누적 */
    /* 입력 파이프에 본문을 조금씩 쓰고, 완료되면 입력을 닫음 */
}
```

CGI 출력은 `Content-Type:`과 `Status:` 헤더를 파싱하여 서버 응답에
반영한다. 서버는 CGI가 보낸 `Content-Length`/`Connection` 헤더를 제거하고
자신이 계산한 값을 사용하여 헤더 중복을 방지한다.

#### 4.7.5 실행 결과와 검증

그림 7은 GET, CGI GET, CGI POST, 상태 코드, Range, keep-alive를 시험한
터미널 화면이고, 그림 8은 같은 서버의 웹 페이지를 브라우저로 연 화면이다.

![그림 7. 7번 HTTP/CGI 터미널 실행 결과](screenshots/07_http_cgi.png)

![그림 8. 7번 HTTP 서버 웹 페이지](screenshots/07_http_web.png)

**표 7. 7번 HTTP 상태 코드 시험 결과**

| 요청 | 상태 코드 | 확인 내용 |
|---|---|---|
| `GET /` | 200 | HTML 문서, keep-alive 헤더 |
| `GET /style.css` | 200 | CSS 파일 |
| `GET /cgi-bin/echo.cgi?name=...` | 200 | 쿼리 디코딩, `류동엽` 표시 |
| `POST /cgi-bin/echo.cgi` | 200 | 본문 디코딩, `POST 테스트` 표시 |
| `GET /not-found` | 404 | 오류 페이지 |
| `POST /` | 405 | Method Not Allowed |
| `HEAD /` | 200 | `Content-Length` 헤더, 본문 없음 |
| `GET /../Makefile` | 403 | 문서 루트 밖 접근 차단 |
| `GET /cgi-bin/no-such.cgi` | 404 | CGI 없음 |
| `GET /style.css` (`Range: bytes=0-9`) | 206 | `Content-Range`, 10바이트 |
| `GET /style.css` (`Range: bytes=-5`) | 206 | 마지막 5바이트 |
| `GET /style.css` (`Range: bytes=999999-`) | 416 | 범위 초과 |
| 같은 연결에서 GET 2회 | 200/200 | keep-alive 동작 |

추가로 100KB POST 본문을 CGI로 전송하는 시험을 수행하여, `poll()` 기반
동시 입출력에서 교착 없이 200 응답을 받는 것을 확인하였다. 워커 풀은
서버 시작 로그에서 4개의 워커가 생성되는 것으로 확인할 수 있다.

### 4.8 8번 — GTK+ 3 위젯 실습

#### 4.8.1 위젯 트리와 레이아웃

8번 프로그램은 세로 `GtkBox`를 중심으로 위젯을 배치한다. 입력과 버튼은
카드 형태의 별도 `GtkBox`에 넣고, 진행표시줄과 상태 표시줄은 하단에
배치하였다.

```text
GtkWindow
└─ GtkBox (vertical)
   ├─ GtkLabel "GTK+ 3 위젯 연습"
   ├─ GtkLabel 설명
   ├─ GtkBox (card)
   │  ├─ GtkEntry
   │  └─ GtkButton "인사하기", "정보"
   ├─ GtkLabel greeting
   ├─ GtkCheckButton
   ├─ GtkComboBoxText
   ├─ GtkProgressBar
   └─ GtkLabel status
```

#### 4.8.2 시그널 연결과 상태 갱신

GTK+의 이벤트는 시그널-콜백 방식으로 연결한다. 엔트리의 `activate`는
Enter 입력을, 버튼의 `clicked`는 클릭을, 체크 버튼의 `toggled`는 상태
변경을, 콤보 박스의 `changed`는 선택 변경을 전달한다.

```c
g_signal_connect(app.entry, "activate",
                 G_CALLBACK(on_entry_activate), &app);
g_signal_connect(app.greet_button, "clicked",
                 G_CALLBACK(on_greet_clicked), &app);
g_signal_connect(cheer_check, "toggled",
                 G_CALLBACK(on_cheer_toggled), &app);
g_signal_connect(combo, "changed",
                 G_CALLBACK(on_topic_changed), &app);
```

인사 버튼 콜백은 엔트리의 문자열을 읽어 마크업 라벨을 갱신하고, 인사
횟수를 증가시킨 뒤 진행표시줄의 비율과 상태 메시지를 함께 갱신한다.

```c
char *markup = g_markup_printf_escaped(
    "<span size=\"large\"><b>%s</b> 님, 안녕하세요!</span>", name);
gtk_label_set_markup(GTK_LABEL(app.greeting), markup);
g_free(markup);

app->greet_count++;
double fraction = app->greet_count / 10.0;
if (fraction > 1.0) fraction = 1.0;
gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(app->progress), fraction);
```

#### 4.8.3 실행 결과

이름을 입력하고 인사 버튼을 누르면 인사말, 진행표시줄, 상태 메시지가
갱신된다. 그림 9는 1회 인사한 상태의 화면이다.

![그림 9. 8번 GTK+ 3 위젯 실습](screenshots/08_gtk_basic.png)

### 4.9 9번 — GTK+ 3 파일 편집기

#### 4.9.1 편집기 구조와 파일 입출력

편집기는 하나의 `GtkTextView`와 `GtkTextBuffer`를 사용하며, 현재 파일
이름과 인코딩 상태를 `editor_t`에 유지한다.

```c
typedef struct {
    GtkWidget *window;
    GtkWidget *view;
    GtkTextBuffer *buffer;
    GtkWidget *status;
    GtkAccelGroup *accel_group;
    gchar *filename;
    char encoding[32];
} editor_t;
```

파일을 열 때 `g_file_get_contents()`로 바이트를 읽고 UTF-8인지
검증한다. UTF-8이 아니면 CP949, EUC-KR, ISO-8859-1 순서로
`g_convert()`를 시도하여 UTF-8로 변환한다.

```c
if (!g_utf8_validate(contents, (gssize)length, NULL)) {
    const char *codesets[] = {"CP949", "EUC-KR", "ISO-8859-1"};
    for (size_t i = 0; i < G_N_ELEMENTS(codesets); i++) {
        gsize written = 0;
        converted = g_convert(contents, (gssize)length, "UTF-8",
                              codesets[i], NULL, &written, NULL);
        if (converted != NULL) {
            snprintf(app.encoding, sizeof(app.encoding),
                     "%s → UTF-8", codesets[i]);
            break;
        }
    }
}
```

저장은 `g_file_set_contents()`로 UTF-8 텍스트를 기록한다. 저장 후에는
버퍼의 modified 플래그를 해제하고 상태 표시줄과 제목을 갱신한다.

```c
GtkTextIter start, end;
gtk_text_buffer_get_bounds(app.buffer, &start, &end);
gchar *text = gtk_text_buffer_get_text(app.buffer, &start, &end, FALSE);
gboolean ok = g_file_set_contents(path, text, -1, &error);
g_free(text);
if (ok) {
    gtk_text_buffer_set_modified(app.buffer, FALSE);
    snprintf(app.encoding, sizeof(app.encoding), "UTF-8");
}
```

#### 4.9.2 찾기와 바꾸기

찾기는 `gtk_text_iter_forward_search()`를 사용한다. 현재 커서 이후에서
먼저 검색하고, 끝까지 찾지 못하면 문서 처음부터 다시 검색하여 순환
검색을 구현하였다.

```c
gtk_text_buffer_get_iter_at_mark(app.buffer, &start,
                                 gtk_text_buffer_get_insert(app.buffer));
if (gtk_text_buffer_get_selection_bounds(app.buffer, &selection_start,
                                         &selection_end)) {
    start = selection_end;
}

gboolean found = gtk_text_iter_forward_search(
    &start, needle, 0, &match_start, &match_end, NULL);
if (!found) {
    gtk_text_buffer_get_start_iter(app.buffer, &begin);
    found = gtk_text_iter_forward_search(
        &begin, needle, 0, &match_start, &match_end, NULL);
}
if (found) {
    gtk_text_buffer_select_range(app.buffer, &match_start, &match_end);
}
```

바꾸기는 현재 선택된 문자열이 찾을 문자열과 일치할 때만 삭제·삽입하고,
전체 바꾸기는 버퍼 전체 텍스트를 순회하며 일치하는 모든 위치를
치환한다. 치환 후에는 버퍼를 수정됨 상태로 표시하여 제목에 `*`가
나타나도록 하였다.

```c
while ((found = strstr(cursor, needle)) != NULL) {
    g_string_append_len(result, cursor, (gssize)(found - cursor));
    g_string_append(result, replacement);
    cursor = found + strlen(needle);
    count++;
}
if (count > 0) {
    gtk_text_buffer_set_text(app.buffer, result->str, -1);
    gtk_text_buffer_set_modified(app.buffer, TRUE);
}
```

#### 4.9.3 수정 확인과 메뉴 구성

파일 메뉴에는 새로 만들기, 열기, 저장, 다른 이름으로 저장, 종료를 두고,
편집 메뉴에는 잘라내기·복사·붙여넣기·모두 선택·찾기·바꾸기를 두었다.
단축키는 `GtkAccelGroup`과 `gtk_widget_add_accelerator()`로 연결하였다.

```c
add_menu_item(file_menu, "저장", G_CALLBACK(on_save),
              GDK_KEY_s, GDK_CONTROL_MASK);
add_menu_item(edit_menu, "찾기", G_CALLBACK(on_find),
              GDK_KEY_f, GDK_CONTROL_MASK);
add_menu_item(edit_menu, "바꾸기", G_CALLBACK(on_replace),
              GDK_KEY_h, GDK_CONTROL_MASK);
```

저장하지 않은 변경 사항이 있으면 `confirm_discard()`가 저장/저장 안 함/
취소를 묻는다. 저장을 선택하면 파일 선택 대화상자를 거쳐 저장하고,
취소를 선택하면 창을 닫지 않는다. `delete-event`와 종료 메뉴 모두 같은
확인 절차를 사용한다.

#### 4.9.4 실행 결과와 검증

그림 10은 예제 C 파일을 열어 표시한 화면이다.

![그림 10. 9번 GTK+ 3 파일 편집기](screenshots/09_gtk_editor.png)

Xvfb 환경에서 xdotool로 텍스트를 입력하고 `Ctrl+S`로 저장한 뒤, 파일을
다시 읽어 내용이 실제로 변경되었는지 확인하였다. 또한 `Ctrl+F`로 찾기
대화상자를 열어 `worker` 문자열을 검색하고 선택되는 것을 확인하였으며,
CP949로 저장된 파일을 열어 상태 표시줄에 `CP949 → UTF-8`이 표시되는
것도 확인하였다.

### 4.10 10번 — 팀 과제

10번은 채팅방 구성, 사용자 등록, GUI 클라이언트, 파일 전송을 포함하는
팀 과제이다. 본 저장소는 개인 과제(1~9번)를 대상으로 하므로 10번은
포함하지 않았으며, 팀 과제는 별도 저장소에서 진행한다. 따라서 10번에 대한
개인 실행 화면은 본 보고서에 수록하지 않는다.

---

## 5. 결과 분석 및 고찰

### 5.1 요구사항 충족도

**표 8. 요구사항 충족도**

| 번호 | 요구사항 | 충족 여부 | 검증 방법 |
|---|---|---|---|
| 1 | GitHub 저장소 업로드 | 충족 | 저장소 화면 |
| 2 | 쓰레드 함수 사용 | 충족 | 합계 일치 |
| 3 | 생산자/소비자 각 2명 이상 | 충족 | 3명/3명 실행 |
| 4 | 이진 플래그·뮤텍스·조건변수 | 충족 | 1초 간격 교대 출력 |
| 5 | 소켓 프로그램 작성 | 충족 | 에코 송수신 |
| 6 | epoll 다중 클라이언트 | 충족 | 3명 동시 접속 |
| 7 | HTTP GET/POST/CGI, Range, keep-alive | 충족 | 상태 코드·본문·부분 응답 확인 |
| 8 | GTK+ GUI 함수 사용 | 충족 | 위젯 동작 화면 |
| 9 | GTK+ 파일 편집기, 찾기/바꾸기, 인코딩 | 충족 | 열기·수정·저장·검색 시험 |

### 5.2 동작 분석

2번은 쓰레드 수를 4개로 고정했을 때 각 쓰레드가 약 25만 개의 정수를
합산하고, 최종 결과가 수학적 기대값과 일치하였다. `pthread_once()`가
출력한 초기화 메시지도 한 번만 나타나 공용 초기화가 정확히 한 번 수행됨을
확인하였다.

3번은 버퍼 크기를 2로 줄여 생산자가 대기하는 상황을 의도적으로 발생시켰다.
그럼에도 생산 12개와 소비 12개가 정확히 일치하고 남은 항목이 0개여서,
조건변수 대기와 신호가 올바르게 동작함을 확인하였다.

4번은 3회씩 교대 출력하여 총 6개의 메시지가 1초 간격으로 출력되었다.
타임스탬프가 1.00, 2.00, 3.00, 4.00, 5.00, 6.00초로 증가하여 1초 주기가
지켜졌음을 확인할 수 있었다.

5번은 클라이언트가 보낸 12바이트(`hello\nworld\n`)가 서버에서 그대로
에코되었고, 클라이언트가 서버의 응답을 출력한 뒤 정상 종료하였다.

6번은 3명이 동시에 접속한 상태에서 입장 알림, 채팅 메시지, `/list`,
`/me`, `/nick` 명령이 모든 클라이언트에 전달되었다. 서버 로그에서도
접속자 수가 1명에서 3명으로 증가하고, 닉네임 변경과 퇴장이 순서대로
기록되었다.

7번은 정적 파일, CGI GET, CGI POST, HEAD, 404, 405, 403, Range, keep-alive를
모두 시험하였다. CGI는 GET 쿼리와 POST 본문을 URL 디코딩하여 `류동엽`,
`hello world`, `POST 테스트`를 정확히 출력하였다. `../Makefile` 요청은 문서
루트 밖으로 해석되어 403으로 거부되었다. `Range: bytes=0-9`는 10바이트
`206 Partial Content`로, 잘못된 범위는 `416 Range Not Satisfiable`로
응답하였다. 같은 TCP 연결에서 두 개의 GET 요청을 연속으로 보내는
keep-alive 시험도 통과하였다. 100KB POST 본문과 CGI 출력을 동시에
처리하는 시험에서도 교착 없이 200 응답을 받았다.

8번과 9번은 GTK+ 3 위젯이 정상적으로 렌더링되고, 시그널 콜백과 파일
입출력이 동작함을 확인하였다. 9번은 Xvfb 환경에서 xdotool로 텍스트를
입력하고 `Ctrl+S`로 저장한 뒤 파일 내용을 다시 읽어 검증하였다. 찾기
대화상자에서 `worker` 문자열을 검색하여 해당 위치가 선택되는 것도
확인하였다. CP949로 저장된 파일은 CP949 → UTF-8 변환을 거쳐 정상적으로
열린다.

### 5.3 구현 중 발생한 문제와 해결

**표 9. 주요 문제와 해결 방법**

| 문제 | 원인 | 해결 |
|---|---|---|
| 파이프 입력 클라이언트가 100% CPU 사용 | `fgets()`가 입력을 미리 버퍼링하여 `poll()`이 `POLLHUP`만 반환 | 표준입력 검사에 `POLLHUP`, `POLLERR` 포함 |
| SIGTERM 후에도 서버가 종료되지 않음 | `signal()`의 `SA_RESTART`로 `accept()`가 재시작 | `sigaction()`에 `sa_flags = 0` 적용 |
| 정적 파일 404 | 문서 루트와 실제 HTML 위치 불일치 | 웹 자산을 `c/www`로 통합 |
| CGI 출력과 서버 응답 헤더 중복 | CGI가 `Content-Length`를 포함할 수 있음 | 서버가 해당 헤더를 제거하고 재계산 |

첫 번째 문제는 파이프의 모든 데이터를 stdio가 미리 읽어 간 뒤 커널
파이프에 EOF만 남으면서 발생하였다. `poll()`의 반환 이벤트에 `POLLHUP`을
포함하고, `fgets()`가 NULL을 반환할 때까지 읽도록 수정하여 해결하였다.

두 번째 문제는 시그널 처리 함수가 시스템 호출을 자동 재시작하도록 설정되어
`accept()`가 종료되지 않는 것이었다. `sigaction()`의 플래그를 0으로 두어
`EINTR`을 반환하게 하고, 메인 루프에서 종료 플래그를 확인하도록 하였다.

세 번째 문제는 서버의 문서 루트(`c/www`)와 HTML 파일 위치(`www/`)가 달라
발생하였다. 웹 자산을 `c/www`로 통합하고 Makefile의 CGI 출력 위치와
일치시켰다.

---

## 6. 결론

본 실습에서는 POSIX 쓰레드, 소켓, HTTP/CGI, GTK+ 3를 이용한 프로그램을
단계적으로 구현하였다. 쓰레드 동기화에서는 뮤텍스와 조건변수를 사용해
공유 자원을 안전하게 보호하고, 생산자-소비자 문제와 교대 실행을 정확히
제어할 수 있었다. 소켓 프로그래밍에서는 TCP 서버/클라이언트의 기본 구조를
익히고, `epoll`을 사용해 적은 자원으로 다중 클라이언트를 처리하는 방법을
학습하였다. HTTP 서버에서는 요청 파싱, 정적 파일 서비스, CGI 실행, 경로
탈출 방어에 더해 워커 프로세스 풀, HTTP/1.1 keep-alive, Range 요청,
CGI 동시 입출력까지 구현하였다. GTK+ 3 편집기에서는 위젯과 시그널,
파일 입출력, 찾기/바꾸기, CP949·EUC-KR 인코딩 변환을 다루었다.

모든 개인 과제는 자동 테스트와 실제 화면 캡처를 통해 동작을 검증하였으며,
구현 중 발생한 동기화·시그널·경로 처리 문제를 분석하고 해결하였다. 이
과정에서 시스템 프로그래밍에서 동시성, 자원 관리, 오류 처리, 보안 검증이
얼마나 중요한지를 확인할 수 있었다.

---

## 참고문헌

1. Linux man pages: `pthreads(7)`, `pthread_create(3)`,
   `pthread_cond_wait(3)`, `epoll(7)`, `epoll_wait(2)`, `socket(2)`,
   `accept(2)`, `exec(3)`, `cgi(7)`.
2. MDN Web Docs, “HTTP POST 메소드,”
   https://developer.mozilla.org/ko/docs/Web/HTTP/Methods/POST.
3. GTK+ 3 Reference Manual, https://docs.gtk.org/gtk3/.
4. 수업 자료: 10장 쓰레드, 11장 시스템 관리/소켓 프로그래밍, 13장 GTK/Qt
   프로그래밍.

---

## 부록 A. 전체 자동 테스트 결과

`make test`는 2~9번 프로그램을 빌드하고 쓰레드, 소켓, 채팅, HTTP, GUI
편집기 테스트를 순서대로 실행한다. 그림 11은 모든 테스트가 통과한 결과이다.

![그림 11. 전체 자동 테스트 결과](screenshots/11_all_tests.png)

## 부록 B. 실행 방법

```bash
cd c
make
make test

./bin/02_thread_basic 4 1000000
./bin/03_bounded_buffer -p 3 -c 3 -b 2 -n 4
./bin/04_hello_threads 3
./bin/05_socket_basic server 5005
./bin/06_chat_server 9000
./bin/06_chat_client 127.0.0.1 9000 alice
./bin/07_http_server 8080 www
./bin/08_gtk_basic
./bin/09_gtk_editor
```

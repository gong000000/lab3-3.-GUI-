/*
 * 6번: epoll 기반 다중 클라이언트 채팅 서버
 *
 * - 논블로킹 소켓 + epoll(레벨 트리거)로 여러 클라이언트를 동시에 처리한다.
 * - 접속 후 첫 줄로 닉네임을 등록한다.
 * - 명령어: /list, /nick 새이름, /me 내용, /help, /quit
 *
 * 사용법: ./bin/06_chat_server [포트]   (기본 9000)
 */
#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define DEFAULT_PORT 9000
#define MAX_CLIENTS 64
#define MAX_EVENTS 64
#define NICK_MAX 24
#define INPUT_SIZE 4096
#define OUTPUT_SIZE 65536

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

static client_t *clients[MAX_CLIENTS];
static int client_count = 0;
static int epoll_fd = -1;
static volatile sig_atomic_t running = 1;
static char listen_tag;

static void client_drop(client_t *client, int announce);
static void broadcast_except(int exclude_fd, const char *message);

static void handle_signal(int signo) {
    (void)signo;
    running = 0;
}

static void format_time(char *buffer, size_t size) {
    time_t now = time(NULL);
    struct tm local;
    localtime_r(&now, &local);
    strftime(buffer, size, "%H:%M:%S", &local);
}

static void log_message(const char *format, ...) {
    char timestamp[16];
    format_time(timestamp, sizeof(timestamp));

    printf("[%s] ", timestamp);
    va_list args;
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    printf("\n");
    fflush(stdout);
}

static int client_flush(client_t *client) {
    while (client->output_start < client->output_end) {
        ssize_t n = send(client->fd, client->output + client->output_start,
                         client->output_end - client->output_start, MSG_NOSIGNAL);
        if (n > 0) {
            client->output_start += (size_t)n;
            continue;
        }
        if (n == -1 && errno == EINTR) {
            continue;
        }
        if (n == -1 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            return 0;
        }
        return -1;
    }

    client->output_start = 0;
    client->output_end = 0;
    return 0;
}

static int client_update_events(client_t *client) {
    if (client->fd < 0) {
        return -1;
    }

    struct epoll_event event;
    memset(&event, 0, sizeof(event));
    event.data.ptr = client;
    event.events = EPOLLRDHUP;
    if (!client->closing) {
        event.events |= EPOLLIN;
    }
    if (client->output_start < client->output_end) {
        event.events |= EPOLLOUT;
    }

    if (event.events == EPOLLRDHUP) {
        return 0;
    }
    return epoll_ctl(epoll_fd, EPOLL_CTL_MOD, client->fd, &event);
}

static int client_queue(client_t *client, const char *data, size_t length) {
    if (client->fd < 0 || length == 0) {
        return client->fd < 0 ? -1 : 0;
    }

    if (client->output_start > 0) {
        size_t pending = client->output_end - client->output_start;
        memmove(client->output, client->output + client->output_start, pending);
        client->output_start = 0;
        client->output_end = pending;
    }

    if (client->output_end + length > sizeof(client->output)) {
        return -1;
    }

    memcpy(client->output + client->output_end, data, length);
    client->output_end += length;

    if (client_flush(client) == -1) {
        return -1;
    }
    return client_update_events(client);
}

static int client_queuef(client_t *client, const char *format, ...) {
    char buffer[2048];
    va_list args;
    va_start(args, format);
    int length = vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);

    if (length < 0) {
        return -1;
    }
    if ((size_t)length >= sizeof(buffer)) {
        length = (int)sizeof(buffer) - 1;
    }
    return client_queue(client, buffer, (size_t)length);
}

static void broadcast_except(int exclude_fd, const char *message) {
    size_t length = strlen(message);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        client_t *client = clients[i];
        if (client == NULL || client->fd < 0 || client->fd == exclude_fd ||
            !client->registered) {
            continue;
        }
        if (client_queue(client, message, length) == -1) {
            /* 느린 클라이언트는 연결을 끊는다. (재귀 알림은 하지 않는다) */
            client_drop(client, 0);
        }
    }
}

static client_t *find_by_nick(const char *nick) {
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i] != NULL && clients[i]->fd >= 0 && clients[i]->registered &&
            strcasecmp(clients[i]->nick, nick) == 0) {
            return clients[i];
        }
    }
    return NULL;
}

static int valid_nick(const char *nick) {
    size_t length = strlen(nick);
    if (length == 0 || length > NICK_MAX || nick[0] == '/') {
        return 0;
    }
    for (const unsigned char *p = (const unsigned char *)nick; *p != '\0'; p++) {
        if (isspace(*p) || iscntrl(*p)) {
            return 0;
        }
    }
    return 1;
}

static void client_drop(client_t *client, int announce) {
    if (client == NULL || client->fd < 0) {
        return;
    }

    if (announce && client->registered) {
        char message[256];
        int remaining = client_count > 0 ? client_count - 1 : 0;
        snprintf(message, sizeof(message), "*** %s 님이 퇴장했습니다. (접속자 %d명) ***\n",
                 client->nick, remaining);
        broadcast_except(client->fd, message);
        log_message("%s(%s:%s) 연결 종료", client->nick, client->host, client->service);
    }

    epoll_ctl(epoll_fd, EPOLL_CTL_DEL, client->fd, NULL);
    close(client->fd);
    client->fd = -1;
    client->registered = 0;
    if (client_count > 0) {
        client_count--;
    }
}

static void reap_clients(void) {
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i] != NULL && clients[i]->fd < 0) {
            free(clients[i]);
            clients[i] = NULL;
        }
    }
}

static void send_help(client_t *client) {
    client_queuef(client,
                  "[서버] 명령어\n"
                  "  /list          접속자 목록\n"
                  "  /nick 새이름   닉네임 변경\n"
                  "  /me 내용       동작 표현\n"
                  "  /help          도움말\n"
                  "  /quit          종료\n");
}

static void handle_registration(client_t *client, const char *nick) {
    if (!valid_nick(nick)) {
        client_queuef(client,
                      "[서버] 닉네임은 공백/제어문자 없이 1~%d자로 입력하세요.\n"
                      "닉네임: ", NICK_MAX);
        return;
    }
    if (find_by_nick(nick) != NULL) {
        client_queuef(client, "[서버] 이미 사용 중인 닉네임입니다. 다시 입력하세요.\n닉네임: ");
        return;
    }

    snprintf(client->nick, sizeof(client->nick), "%s", nick);
    client->registered = 1;
    client_count++;

    log_message("%s(%s:%s) 입장 (접속자 %d명)", client->nick,
                client->host, client->service, client_count);

    client_queuef(client, "[서버] '%s' 님, 환영합니다! (접속자 %d명)\n", client->nick,
                  client_count);
    client_queuef(client, "[서버] 명령어는 /help 로 확인할 수 있습니다.\n");

    char message[256];
    snprintf(message, sizeof(message), "*** %s 님이 입장했습니다. (접속자 %d명) ***\n",
             client->nick, client_count);
    broadcast_except(client->fd, message);
}

static void send_user_list(client_t *client) {
    char buffer[2048];
    int length = snprintf(buffer, sizeof(buffer), "[서버] 접속자 %d명: ", client_count);

    for (int i = 0; i < MAX_CLIENTS && length > 0 && (size_t)length < sizeof(buffer); i++) {
        client_t *other = clients[i];
        if (other != NULL && other->fd >= 0 && other->registered) {
            length += snprintf(buffer + length, sizeof(buffer) - (size_t)length,
                               "%s%s", other->nick,
                               other == client ? "(나) " : " ");
        }
    }
    if (length > 0 && (size_t)length < sizeof(buffer) - 1) {
        buffer[length++] = '\n';
        buffer[length] = '\0';
        client_queue(client, buffer, (size_t)length);
    }
}

static void handle_command(client_t *client, const char *line) {
    if (strcmp(line, "/quit") == 0 || strcmp(line, "/exit") == 0) {
        client_queuef(client, "[서버] 안녕히 가세요, %s 님!\n", client->nick);
        client->closing = 1;
        if (client->output_start == client->output_end) {
            client_drop(client, 1);
        } else {
            client_update_events(client);
        }
        return;
    }

    if (strcmp(line, "/help") == 0) {
        send_help(client);
        return;
    }

    if (strcmp(line, "/list") == 0) {
        send_user_list(client);
        return;
    }

    if (strncmp(line, "/nick ", 6) == 0) {
        const char *new_nick = line + 6;
        while (*new_nick == ' ') {
            new_nick++;
        }
        if (!valid_nick(new_nick)) {
            client_queuef(client, "[서버] 사용할 수 없는 닉네임입니다.\n");
            return;
        }
        if (strcasecmp(new_nick, client->nick) == 0) {
            client_queuef(client, "[서버] 현재 닉네임과 같습니다.\n");
            return;
        }
        client_t *other = find_by_nick(new_nick);
        if (other != NULL) {
            client_queuef(client, "[서버] 이미 사용 중인 닉네임입니다.\n");
            return;
        }

        char old_nick[NICK_MAX + 1];
        snprintf(old_nick, sizeof(old_nick), "%s", client->nick);
        snprintf(client->nick, sizeof(client->nick), "%s", new_nick);

        char message[256];
        snprintf(message, sizeof(message), "*** %s 님이 %s 님으로 닉네임을 변경했습니다. ***\n",
                 old_nick, client->nick);
        client_queuef(client, "[서버] 닉네임을 '%s'로 변경했습니다.\n", client->nick);
        broadcast_except(client->fd, message);
        log_message("%s -> %s 닉네임 변경", old_nick, client->nick);
        return;
    }

    if (strncmp(line, "/me ", 4) == 0) {
        const char *action = line + 4;
        if (*action == '\0') {
            client_queuef(client, "[서버] 사용법: /me 내용\n");
            return;
        }
        char message[1024];
        snprintf(message, sizeof(message), "* %s %s\n", client->nick, action);
        broadcast_except(-1, message);
        return;
    }

    client_queuef(client, "[서버] 알 수 없는 명령어입니다. /help를 입력해 보세요.\n");
}

static void handle_line(client_t *client, char *line) {
    char *start = line;
    while (*start == ' ' || *start == '\t') {
        start++;
    }
    char *end = start + strlen(start);
    while (end > start && isspace((unsigned char)end[-1])) {
        *--end = '\0';
    }

    if (*start == '\0') {
        if (!client->registered) {
            client_queue(client, "닉네임: ", strlen("닉네임: "));
        }
        return;
    }

    if (!client->registered) {
        handle_registration(client, start);
        return;
    }

    if (start[0] == '/') {
        handle_command(client, start);
        return;
    }

    char timestamp[16];
    format_time(timestamp, sizeof(timestamp));

    char message[INPUT_SIZE + 128];
    snprintf(message, sizeof(message), "[%s] %s: %s\n", timestamp, client->nick, start);
    broadcast_except(-1, message);
}

static void process_input(client_t *client) {
    size_t start = 0;

    for (size_t i = 0; i < client->input_len; i++) {
        if (client->input[i] != '\n') {
            continue;
        }

        size_t length = i - start;
        if (length > 0 && client->input[start + length - 1] == '\r') {
            length--;
        }

        char line[INPUT_SIZE + 1];
        memcpy(line, client->input + start, length);
        line[length] = '\0';

        handle_line(client, line);
        if (client->fd < 0) {
            return;
        }
        if (client->closing) {
            return;
        }
        start = i + 1;
    }

    if (start > 0) {
        size_t remaining = client->input_len - start;
        memmove(client->input, client->input + start, remaining);
        client->input_len = remaining;
    }

    if (client->input_len == sizeof(client->input) - 1) {
        client_queuef(client, "[서버] 한 줄이 너무 깁니다. 연결을 종료합니다.\n");
        client->closing = 1;
        client_update_events(client);
    }
}

static void handle_read(client_t *client) {
    char buffer[1024];

    for (;;) {
        ssize_t n = recv(client->fd, buffer, sizeof(buffer), 0);
        if (n > 0) {
            if (client->input_len + (size_t)n > sizeof(client->input) - 1) {
                client_queuef(client, "[서버] 입력이 너무 많습니다. 연결을 종료합니다.\n");
                client->closing = 1;
                client_update_events(client);
                return;
            }
            memcpy(client->input + client->input_len, buffer, (size_t)n);
            client->input_len += (size_t)n;
            process_input(client);
            if (client->fd < 0) {
                return;
            }
            if (client->closing) {
                return;
            }
            continue;
        }
        if (n == 0) {
            client_drop(client, 1);
            return;
        }
        if (errno == EINTR) {
            continue;
        }
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return;
        }
        client_drop(client, 1);
        return;
    }
}

static void handle_write(client_t *client) {
    if (client_flush(client) == -1) {
        client_drop(client, 1);
        return;
    }

    if (client->output_start == client->output_end) {
        client->output_start = 0;
        client->output_end = 0;
        if (client->closing) {
            client_drop(client, 1);
            return;
        }
    }
    client_update_events(client);
}

static void accept_clients(int listen_fd) {
    for (;;) {
        struct sockaddr_storage peer;
        socklen_t peer_length = sizeof(peer);

        int fd = accept4(listen_fd, (struct sockaddr *)&peer, &peer_length, SOCK_NONBLOCK);
        if (fd == -1) {
            if (errno == EINTR) {
                continue;
            }
            if (errno != EAGAIN && errno != EWOULDBLOCK) {
                perror("accept4");
            }
            return;
        }

        int slot = -1;
        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (clients[i] == NULL || clients[i]->fd < 0) {
                slot = i;
                break;
            }
        }

        if (slot == -1) {
            const char *full = "[서버] 접속자가 가득 찼습니다. 잠시 후 다시 시도하세요.\n";
            send(fd, full, strlen(full), MSG_NOSIGNAL);
            close(fd);
            continue;
        }

        client_t *client = calloc(1, sizeof(*client));
        if (client == NULL) {
            close(fd);
            continue;
        }

        client->fd = fd;
        getnameinfo((struct sockaddr *)&peer, peer_length, client->host,
                    sizeof(client->host), client->service, sizeof(client->service),
                    NI_NUMERICHOST | NI_NUMERICSERV);

        if (clients[slot] != NULL) {
            free(clients[slot]);
        }
        clients[slot] = client;

        struct epoll_event event;
        memset(&event, 0, sizeof(event));
        event.events = EPOLLIN | EPOLLRDHUP;
        event.data.ptr = client;
        if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD, fd, &event) == -1) {
            perror("epoll_ctl(ADD)");
            close(fd);
            client->fd = -1;
            return;
        }

        log_message("새 연결: %s:%s", client->host, client->service);
        client_queue(client, "닉네임: ", strlen("닉네임: "));
    }
}

static int parse_port(const char *text, int *port) {
    char *end = NULL;
    errno = 0;
    long value = strtol(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || value < 1 || value > 65535) {
        return -1;
    }
    *port = (int)value;
    return 0;
}

static int create_listen_socket(int port) {
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);
    if (fd == -1) {
        perror("socket");
        return -1;
    }

    int reuse = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

    struct sockaddr_in address;
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons((uint16_t)port);

    if (bind(fd, (struct sockaddr *)&address, sizeof(address)) == -1) {
        perror("bind");
        close(fd);
        return -1;
    }
    if (listen(fd, SOMAXCONN) == -1) {
        perror("listen");
        close(fd);
        return -1;
    }
    return fd;
}

int main(int argc, char *argv[]) {
    int port = DEFAULT_PORT;

    if (argc > 2) {
        fprintf(stderr, "사용법: %s [포트]\n", argv[0]);
        return EXIT_FAILURE;
    }
    if (argc == 2 && parse_port(argv[1], &port) == -1) {
        fprintf(stderr, "포트는 1~65535 사이의 정수여야 합니다.\n");
        return EXIT_FAILURE;
    }

    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGPIPE, SIG_IGN);

    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = handle_signal;
    sigemptyset(&action.sa_mask);
    action.sa_flags = 0;
    sigaction(SIGINT, &action, NULL);
    sigaction(SIGTERM, &action, NULL);

    int listen_fd = create_listen_socket(port);
    if (listen_fd == -1) {
        return EXIT_FAILURE;
    }

    epoll_fd = epoll_create1(0);
    if (epoll_fd == -1) {
        perror("epoll_create1");
        close(listen_fd);
        return EXIT_FAILURE;
    }

    struct epoll_event event;
    memset(&event, 0, sizeof(event));
    event.events = EPOLLIN;
    event.data.ptr = &listen_tag;
    if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD, listen_fd, &event) == -1) {
        perror("epoll_ctl(listen)");
        close(epoll_fd);
        close(listen_fd);
        return EXIT_FAILURE;
    }

    log_message("채팅 서버 시작: 포트 %d (epoll, 최대 %d명)", port, MAX_CLIENTS);

    while (running) {
        reap_clients();

        struct epoll_event events[MAX_EVENTS];
        int ready = epoll_wait(epoll_fd, events, MAX_EVENTS, -1);
        if (ready == -1) {
            if (errno == EINTR) {
                continue;
            }
            perror("epoll_wait");
            break;
        }

        for (int i = 0; i < ready; i++) {
            if (events[i].data.ptr == &listen_tag) {
                accept_clients(listen_fd);
                continue;
            }

            client_t *client = events[i].data.ptr;
            if (client == NULL || client->fd < 0) {
                continue;
            }

            if (events[i].events & EPOLLIN) {
                handle_read(client);
            }
            if (client->fd >= 0 && (events[i].events & EPOLLOUT)) {
                handle_write(client);
            }
            if (client->fd >= 0 &&
                (events[i].events & (EPOLLERR | EPOLLHUP | EPOLLRDHUP))) {
                if (events[i].events & EPOLLIN) {
                    /* 남은 데이터를 읽다가 정상 종료(recv 0)로 처리되는 경우가 많다. */
                    handle_read(client);
                }
                if (client->fd >= 0) {
                    client_drop(client, 1);
                }
            }
        }
    }

    log_message("채팅 서버 종료 중...");
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i] != NULL) {
            client_drop(clients[i], 0);
            free(clients[i]);
            clients[i] = NULL;
        }
    }

    close(epoll_fd);
    close(listen_fd);
    log_message("채팅 서버를 종료했습니다.");
    return EXIT_SUCCESS;
}

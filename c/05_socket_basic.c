/*
 * 5번: 소켓 함수 연습 (TCP 에코 서버/클라이언트)
 *
 * socket(), bind(), listen(), accept(), connect(), send(), recv()의
 * 기본 사용법을 익히기 위한 한 파일짜리 프로그램이다.
 *
 * 사용법:
 *   서버: ./bin/05_socket_basic server [포트]        (기본 5005)
 *   클라이언트: ./bin/05_socket_basic client [호스트] [포트]
 *
 * 예:
 *   터미널 1: ./bin/05_socket_basic server 5005
 *   터미널 2: ./bin/05_socket_basic client 127.0.0.1 5005
 */
#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define DEFAULT_PORT 5005
#define BACKLOG 5
#define BUFFER_SIZE 1024

static volatile sig_atomic_t running = 1;

static void handle_signal(int signo) {
    (void)signo;
    running = 0;
}

static int send_all(int fd, const char *data, size_t length) {
    size_t sent = 0;
    while (sent < length) {
        ssize_t n = send(fd, data + sent, length - sent, MSG_NOSIGNAL);
        if (n == -1) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        sent += (size_t)n;
    }
    return 0;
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

static int run_server(int port) {
    int listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd == -1) {
        perror("socket");
        return EXIT_FAILURE;
    }

    int reuse = 1;
    if (setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) == -1) {
        perror("setsockopt");
        close(listen_fd);
        return EXIT_FAILURE;
    }

    struct sockaddr_in address;
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons((uint16_t)port);

    if (bind(listen_fd, (struct sockaddr *)&address, sizeof(address)) == -1) {
        perror("bind");
        close(listen_fd);
        return EXIT_FAILURE;
    }
    if (listen(listen_fd, BACKLOG) == -1) {
        perror("listen");
        close(listen_fd);
        return EXIT_FAILURE;
    }

    printf("[서버] %d번 포트에서 접속을 기다립니다.\n", port);
    fflush(stdout);

    while (running) {
        struct sockaddr_storage peer;
        socklen_t peer_length = sizeof(peer);

        int client_fd = accept(listen_fd, (struct sockaddr *)&peer, &peer_length);
        if (client_fd == -1) {
            if (errno == EINTR) {
                continue;
            }
            perror("accept");
            break;
        }

        char host[NI_MAXHOST];
        char service[NI_MAXSERV];
        if (getnameinfo((struct sockaddr *)&peer, peer_length, host, sizeof(host),
                        service, sizeof(service), NI_NUMERICHOST | NI_NUMERICSERV) == 0) {
            printf("[서버] 클라이언트 접속: %s:%s\n", host, service);
        } else {
            printf("[서버] 클라이언트 접속\n");
        }
        fflush(stdout);

        char buffer[BUFFER_SIZE];
        for (;;) {
            ssize_t n = recv(client_fd, buffer, sizeof(buffer), 0);
            if (n == 0) {
                printf("[서버] 클라이언트가 연결을 종료했습니다.\n");
                break;
            }
            if (n == -1) {
                if (errno == EINTR) {
                    continue;
                }
                perror("recv");
                break;
            }

            printf("[서버] 받은 데이터(%zd바이트): ", n);
            fwrite(buffer, 1, (size_t)n, stdout);
            fflush(stdout);

            if (send_all(client_fd, buffer, (size_t)n) == -1) {
                perror("send");
                break;
            }
        }

        close(client_fd);
        fflush(stdout);
    }

    close(listen_fd);
    printf("[서버] 종료합니다.\n");
    return EXIT_SUCCESS;
}

static int connect_to_server(const char *host, const char *port) {
    struct addrinfo hints;
    struct addrinfo *result = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    int rc = getaddrinfo(host, port, &hints, &result);
    if (rc != 0) {
        fprintf(stderr, "getaddrinfo: %s\n", gai_strerror(rc));
        return -1;
    }

    int fd = -1;
    for (struct addrinfo *rp = result; rp != NULL; rp = rp->ai_next) {
        fd = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (fd == -1) {
            continue;
        }
        if (connect(fd, rp->ai_addr, rp->ai_addrlen) == 0) {
            break;
        }
        close(fd);
        fd = -1;
    }

    freeaddrinfo(result);
    return fd;
}

static int run_client(const char *host, const char *port) {
    int server_fd = connect_to_server(host, port);
    if (server_fd == -1) {
        fprintf(stderr, "[클라이언트] %s:%s에 연결할 수 없습니다.\n", host, port);
        return EXIT_FAILURE;
    }

    printf("[클라이언트] %s:%s에 연결되었습니다. 메시지를 입력하세요.\n", host, port);
    fflush(stdout);

    int stdin_open = 1;
    int socket_open = 1;

    while (stdin_open || socket_open) {
        struct pollfd fds[2];
        nfds_t count = 0;
        nfds_t stdin_index = (nfds_t)-1;
        nfds_t socket_index = (nfds_t)-1;

        if (stdin_open) {
            fds[count].fd = STDIN_FILENO;
            fds[count].events = POLLIN;
            fds[count].revents = 0;
            stdin_index = count++;
        }
        if (socket_open) {
            fds[count].fd = server_fd;
            fds[count].events = POLLIN;
            fds[count].revents = 0;
            socket_index = count++;
        }

        int ready = poll(fds, count, -1);
        if (ready == -1) {
            if (errno == EINTR) {
                continue;
            }
            perror("poll");
            break;
        }

        if (stdin_index != (nfds_t)-1 &&
            (fds[stdin_index].revents & (POLLIN | POLLHUP | POLLERR))) {
            char line[BUFFER_SIZE];
            if (fgets(line, sizeof(line), stdin) == NULL) {
                stdin_open = 0;
                shutdown(server_fd, SHUT_WR);
            } else if (send_all(server_fd, line, strlen(line)) == -1) {
                perror("send");
                break;
            }
        }

        if (socket_index != (nfds_t)-1 &&
            (fds[socket_index].revents & (POLLIN | POLLHUP | POLLERR))) {
            char buffer[BUFFER_SIZE];
            ssize_t n = recv(server_fd, buffer, sizeof(buffer), 0);
            if (n == 0) {
                socket_open = 0;
                stdin_open = 0;
            } else if (n == -1) {
                if (errno != EINTR) {
                    perror("recv");
                    break;
                }
            } else {
                printf("[에코] ");
                fwrite(buffer, 1, (size_t)n, stdout);
                fflush(stdout);
            }
        }
    }

    close(server_fd);
    printf("\n[클라이언트] 종료합니다.\n");
    return EXIT_SUCCESS;
}

int main(int argc, char *argv[]) {
    setvbuf(stdout, NULL, _IOLBF, 0);

    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = handle_signal;
    sigemptyset(&action.sa_mask);
    action.sa_flags = 0;
    sigaction(SIGINT, &action, NULL);
    sigaction(SIGTERM, &action, NULL);
    signal(SIGPIPE, SIG_IGN);

    if (argc < 2) {
        fprintf(stderr, "사용법: %s server [포트]\n", argv[0]);
        fprintf(stderr, "        %s client [호스트] [포트]\n", argv[0]);
        return EXIT_FAILURE;
    }

    if (strcmp(argv[1], "server") == 0) {
        int port = DEFAULT_PORT;
        if (argc > 3) {
            fprintf(stderr, "사용법: %s server [포트]\n", argv[0]);
            return EXIT_FAILURE;
        }
        if (argc == 3 && parse_port(argv[2], &port) == -1) {
            fprintf(stderr, "포트는 1~65535 사이의 정수여야 합니다.\n");
            return EXIT_FAILURE;
        }
        return run_server(port);
    }

    if (strcmp(argv[1], "client") == 0) {
        const char *host = "127.0.0.1";
        const char *port_text = "5005";
        int port = DEFAULT_PORT;

        if (argc > 4) {
            fprintf(stderr, "사용법: %s client [호스트] [포트]\n", argv[0]);
            return EXIT_FAILURE;
        }
        if (argc >= 3) {
            host = argv[2];
        }
        if (argc == 4) {
            port_text = argv[3];
            if (parse_port(port_text, &port) == -1) {
                fprintf(stderr, "포트는 1~65535 사이의 정수여야 합니다.\n");
                return EXIT_FAILURE;
            }
        }
        return run_client(host, port_text);
    }

    fprintf(stderr, "알 수 없는 모드입니다: %s\n", argv[1]);
    fprintf(stderr, "사용법: %s server [포트]\n", argv[0]);
    fprintf(stderr, "        %s client [호스트] [포트]\n", argv[0]);
    return EXIT_FAILURE;
}

/*
 * 6번: epoll 채팅 서버용 클라이언트
 *
 * 사용법: ./bin/06_chat_client [호스트] [포트] [닉네임]
 *   예) ./bin/06_chat_client 127.0.0.1 9000 alice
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

#define DEFAULT_PORT "9000"
#define BUFFER_SIZE 2048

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

int main(int argc, char *argv[]) {
    if (argc > 4) {
        fprintf(stderr, "사용법: %s [호스트] [포트] [닉네임]\n", argv[0]);
        return EXIT_FAILURE;
    }

    const char *host = argc >= 2 ? argv[1] : "127.0.0.1";
    const char *port = argc >= 3 ? argv[2] : DEFAULT_PORT;
    const char *nick = argc >= 4 ? argv[3] : "guest";

    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGPIPE, SIG_IGN);

    int server_fd = connect_to_server(host, port);
    if (server_fd == -1) {
        fprintf(stderr, "[클라이언트] %s:%s에 연결할 수 없습니다.\n", host, port);
        return EXIT_FAILURE;
    }

    printf("[클라이언트] %s:%s에 연결되었습니다. 닉네임: %s\n", host, port, nick);
    printf("메시지를 입력하세요. 종료하려면 /quit을 입력하세요.\n");

    char nick_line[128];
    snprintf(nick_line, sizeof(nick_line), "%s\n", nick);
    if (send_all(server_fd, nick_line, strlen(nick_line)) == -1) {
        perror("send");
        close(server_fd);
        return EXIT_FAILURE;
    }

    int stdin_open = 1;

    for (;;) {
        struct pollfd fds[2];
        nfds_t count = 0;
        nfds_t stdin_index = (nfds_t)-1;

        if (stdin_open) {
            fds[count].fd = STDIN_FILENO;
            fds[count].events = POLLIN;
            fds[count].revents = 0;
            stdin_index = count++;
        }
        fds[count].fd = server_fd;
        fds[count].events = POLLIN;
        fds[count].revents = 0;
        nfds_t socket_index = count++;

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
            } else {
                int quit = (strcmp(line, "/quit\n") == 0 || strcmp(line, "/quit") == 0);
                if (send_all(server_fd, line, strlen(line)) == -1) {
                    perror("send");
                    break;
                }
                if (quit) {
                    stdin_open = 0;
                    shutdown(server_fd, SHUT_WR);
                }
            }
        }

        if (fds[socket_index].revents & (POLLIN | POLLHUP | POLLERR)) {
            char buffer[BUFFER_SIZE];
            ssize_t n = recv(server_fd, buffer, sizeof(buffer) - 1, 0);
            if (n == 0) {
                break;
            }
            if (n == -1) {
                if (errno != EINTR) {
                    perror("recv");
                    break;
                }
            } else {
                buffer[n] = '\0';
                fputs(buffer, stdout);
                fflush(stdout);
            }
        }
    }

    close(server_fd);
    printf("\n[클라이언트] 연결을 종료했습니다.\n");
    return EXIT_SUCCESS;
}

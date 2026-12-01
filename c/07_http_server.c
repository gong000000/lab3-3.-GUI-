/*
 * 7번: TCP 소켓 기반 HTTP 서버 (GET/HEAD/POST, CGI, keep-alive, Range)
 *
 * - 미리 생성한 워커 프로세스 풀(기본 4개)이 접속을 나누어 처리한다.
 *   요청마다 프로세스를 새로 만들지 않는다.
 * - HTTP/1.1 keep-alive를 지원하여 한 연결에서 여러 요청을 처리한다.
 * - 정적 파일에 대해 Range 요청(206 Partial Content)을 지원한다.
 * - CGI는 요청 본문 쓰기와 응답 읽기를 poll()로 동시에 처리하여
 *   큰 본문/큰 출력에서도 파이프 교착이 발생하지 않는다.
 *
 * 사용법: ./bin/07_http_server [포트] [문서루트] [워커수]
 *   예) ./bin/07_http_server 8080 www 4
 */
#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define DEFAULT_PORT 8080
#define DEFAULT_WORKERS 4
#define MAX_WORKERS 16
#define SERVER_SOFTWARE "Lab3Httpd/1.1"
#define REQUEST_MAX 65536
#define BODY_MAX (1024 * 1024)
#define CGI_OUTPUT_MAX (16 * 1024 * 1024)
#define READ_CHUNK 8192
#define KEEPALIVE_TIMEOUT 5

typedef struct {
    char method[16];
    char target[4096];
    char version[16];
    char path[PATH_MAX];
    char query[2048];
    char content_type[128];
    char connection[64];
    char range[128];
    size_t content_length;
    int has_content_length;
    char *body;
    char remote_addr[NI_MAXHOST];
    int keep_alive;
} request_t;

static char docroot[PATH_MAX];
static int server_port = DEFAULT_PORT;
static int worker_count = DEFAULT_WORKERS;
static volatile sig_atomic_t running = 1;
static pid_t workers[MAX_WORKERS];

static void stop_signal(int signo) {
    (void)signo;
    running = 0;
}

static void http_date(char *buffer, size_t size) {
    time_t now = time(NULL);
    struct tm gmt;
    gmtime_r(&now, &gmt);
    strftime(buffer, size, "%a, %d %b %Y %H:%M:%S GMT", &gmt);
}

static const char *status_text(int code) {
    switch (code) {
    case 200: return "OK";
    case 201: return "Created";
    case 204: return "No Content";
    case 206: return "Partial Content";
    case 301: return "Moved Permanently";
    case 302: return "Found";
    case 304: return "Not Modified";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 409: return "Conflict";
    case 411: return "Length Required";
    case 413: return "Payload Too Large";
    case 416: return "Range Not Satisfiable";
    case 431: return "Request Header Fields Too Large";
    case 500: return "Internal Server Error";
    case 501: return "Not Implemented";
    default: return "Error";
    }
}

static const char *connection_header(int keep_alive) {
    if (keep_alive) {
        return "Connection: keep-alive\r\nKeep-Alive: timeout=5\r\n";
    }
    return "Connection: close\r\n";
}

static int send_all(int fd, const void *data, size_t length) {
    const char *bytes = data;
    size_t sent = 0;
    while (sent < length) {
        ssize_t n = send(fd, bytes + sent, length - sent, MSG_NOSIGNAL);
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

static void send_error(int fd, int code, const char *detail, int head_only,
                       int keep_alive) {
    char date[64];
    http_date(date, sizeof(date));

    char detail_html[512] = "";
    if (detail != NULL) {
        snprintf(detail_html, sizeof(detail_html), "<p>%s</p>", detail);
    }

    char body[2048];
    int body_length = snprintf(body, sizeof(body),
        "<!DOCTYPE html>\n"
        "<html lang=\"ko\"><head><meta charset=\"utf-8\">"
        "<title>%d %s</title></head>\n"
        "<body><h1>%d %s</h1>%s<hr><p>%s</p></body></html>\n",
        code, status_text(code), code, status_text(code), detail_html, SERVER_SOFTWARE);
    if (body_length < 0) {
        return;
    }

    char header[1024];
    int header_length = snprintf(header, sizeof(header),
        "HTTP/1.1 %d %s\r\n"
        "Date: %s\r\n"
        "Server: %s\r\n"
        "Content-Type: text/html; charset=utf-8\r\n"
        "Content-Length: %d\r\n"
        "%s"
        "\r\n",
        code, status_text(code), date, SERVER_SOFTWARE, body_length,
        connection_header(keep_alive));

    if (header_length > 0 && send_all(fd, header, (size_t)header_length) == 0 && !head_only) {
        send_all(fd, body, (size_t)body_length);
    }
}

static void send_range_error(int fd, long long total_size, int head_only,
                             int keep_alive) {
    char date[64];
    http_date(date, sizeof(date));
    char body[512];
    int body_length = snprintf(body, sizeof(body),
        "<!DOCTYPE html><html lang=\"ko\"><head><meta charset=\"utf-8\">"
        "<title>416 Range Not Satisfiable</title></head><body>"
        "<h1>416 Range Not Satisfiable</h1>"
        "<p>요청한 바이트 범위를 만족할 수 없습니다. 전체 크기: %lld바이트</p>"
        "</body></html>\n", total_size);

    char header[1024];
    int header_length = snprintf(header, sizeof(header),
        "HTTP/1.1 416 Range Not Satisfiable\r\n"
        "Date: %s\r\n"
        "Server: %s\r\n"
        "Content-Type: text/html; charset=utf-8\r\n"
        "Content-Length: %d\r\n"
        "Content-Range: bytes */%lld\r\n"
        "Accept-Ranges: bytes\r\n"
        "%s"
        "\r\n",
        date, SERVER_SOFTWARE, body_length, total_size,
        connection_header(keep_alive));

    if (header_length > 0 && send_all(fd, header, (size_t)header_length) == 0 &&
        !head_only) {
        send_all(fd, body, (size_t)body_length);
    }
}

static void log_request(const request_t *request, int status) {
    printf("%s %s -> %d %s [%s]\n", request->method,
           request->target[0] != '\0' ? request->target : "-", status,
           status_text(status), request->remote_addr);
    fflush(stdout);
}

static int url_decode(const char *source, char *destination, size_t size,
                      int plus_as_space) {
    size_t out = 0;
    for (size_t i = 0; source[i] != '\0'; i++) {
        unsigned char ch = (unsigned char)source[i];
        if (ch == '%') {
            if (!isxdigit((unsigned char)source[i + 1]) ||
                !isxdigit((unsigned char)source[i + 2])) {
                return -1;
            }
            char hex[3] = {source[i + 1], source[i + 2], '\0'};
            ch = (unsigned char)strtoul(hex, NULL, 16);
            i += 2;
        } else if (ch == '+' && plus_as_space) {
            ch = ' ';
        }

        if (ch == '\0') {
            return -1;
        }
        if (out + 1 >= size) {
            return -1;
        }
        destination[out++] = (char)ch;
    }
    destination[out] = '\0';
    return (int)out;
}

static int read_more(int fd, char *buffer, size_t capacity, size_t *used) {
    if (*used >= capacity) {
        return 0;
    }
    ssize_t n = recv(fd, buffer + *used, capacity - *used, 0);
    if (n == 0) {
        return 0;
    }
    if (n == -1) {
        if (errno == EINTR) {
            return 1;
        }
        return -1;
    }
    *used += (size_t)n;
    return 1;
}

/*
 * 요청을 읽어 request_t를 채운다.
 *   0  : 성공
 *  -1  : 정상 종료/keep-alive 타임아웃 (응답 없음)
 *  >0  : HTTP 오류 코드
 */
static int read_request(int fd, request_t *request) {
    char *buffer = malloc(REQUEST_MAX + 1);
    if (buffer == NULL) {
        return 500;
    }

    size_t used = 0;
    char *header_end = NULL;
    size_t delimiter_length = 0;

    while (used < REQUEST_MAX) {
        int rc = read_more(fd, buffer, REQUEST_MAX, &used);
        if (rc <= 0) {
            int clean = (used == 0);
            free(buffer);
            return clean ? -1 : 400;
        }
        buffer[used] = '\0';

        header_end = strstr(buffer, "\r\n\r\n");
        delimiter_length = 4;
        if (header_end == NULL) {
            header_end = strstr(buffer, "\n\n");
            delimiter_length = 2;
        }
        if (header_end != NULL) {
            break;
        }
    }

    if (header_end == NULL) {
        free(buffer);
        return 431;
    }

    *header_end = '\0';
    char *body_start = header_end + delimiter_length;
    size_t body_have = used - (size_t)(body_start - buffer);

    char *save = NULL;
    char *line = strtok_r(buffer, "\n", &save);
    if (line == NULL) {
        free(buffer);
        return 400;
    }

    size_t line_length = strlen(line);
    if (line_length > 0 && line[line_length - 1] == '\r') {
        line[--line_length] = '\0';
    }

    if (sscanf(line, "%15s %4095s %15s", request->method, request->target,
               request->version) != 3) {
        free(buffer);
        return 400;
    }
    if (strncmp(request->version, "HTTP/", 5) != 0) {
        free(buffer);
        return 400;
    }

    while ((line = strtok_r(NULL, "\n", &save)) != NULL) {
        line_length = strlen(line);
        if (line_length > 0 && line[line_length - 1] == '\r') {
            line[--line_length] = '\0';
        }
        if (line_length == 0) {
            continue;
        }

        char *colon = strchr(line, ':');
        if (colon == NULL) {
            continue;
        }
        *colon = '\0';
        char *name = line;
        char *value = colon + 1;
        value += strspn(value, " \t");

        char *value_end = value + strlen(value);
        while (value_end > value && isspace((unsigned char)value_end[-1])) {
            *--value_end = '\0';
        }

        if (strcasecmp(name, "Content-Length") == 0) {
            char *end = NULL;
            errno = 0;
            unsigned long long length = strtoull(value, &end, 10);
            if (errno != 0 || end == value || *end != '\0' || length > BODY_MAX) {
                free(buffer);
                return length > BODY_MAX ? 413 : 400;
            }
            request->content_length = (size_t)length;
            request->has_content_length = 1;
        } else if (strcasecmp(name, "Content-Type") == 0) {
            snprintf(request->content_type, sizeof(request->content_type), "%s", value);
        } else if (strcasecmp(name, "Connection") == 0) {
            snprintf(request->connection, sizeof(request->connection), "%s", value);
        } else if (strcasecmp(name, "Range") == 0) {
            snprintf(request->range, sizeof(request->range), "%s", value);
        }
    }

    int http11 = strcmp(request->version, "HTTP/1.1") == 0;
    int close_flag = strcasestr(request->connection, "close") != NULL;
    int keep_flag = strcasestr(request->connection, "keep-alive") != NULL;
    request->keep_alive = http11 ? !close_flag : (keep_flag && !close_flag);

    if (strcmp(request->method, "POST") == 0 && !request->has_content_length) {
        request->keep_alive = 0;
        free(buffer);
        return 411;
    }

    if (request->content_length > 0) {
        request->body = malloc(request->content_length + 1);
        if (request->body == NULL) {
            free(buffer);
            return 500;
        }
        size_t copy = body_have < request->content_length ? body_have : request->content_length;
        memcpy(request->body, body_start, copy);
        size_t received = copy;

        while (received < request->content_length) {
            ssize_t n = recv(fd, request->body + received,
                             request->content_length - received, 0);
            if (n == 0) {
                free(request->body);
                request->body = NULL;
                free(buffer);
                request->keep_alive = 0;
                return 400;
            }
            if (n == -1) {
                if (errno == EINTR) {
                    continue;
                }
                free(request->body);
                request->body = NULL;
                free(buffer);
                request->keep_alive = 0;
                return 400;
            }
            received += (size_t)n;
        }
        request->body[request->content_length] = '\0';

        /* 파이프라인으로 다음 요청이 함께 들어온 경우에는 연결을 닫는다. */
        if (body_have > request->content_length) {
            request->keep_alive = 0;
        }
    }

    free(buffer);

    char *question = strchr(request->target, '?');
    if (question != NULL) {
        *question = '\0';
        snprintf(request->query, sizeof(request->query), "%s", question + 1);
    }

    if (url_decode(request->target, request->path, sizeof(request->path), 0) == -1) {
        request->keep_alive = 0;
        return 400;
    }
    if (request->path[0] != '/') {
        request->keep_alive = 0;
        return 400;
    }

    return 0;
}

static const char *mime_type(const char *path) {
    const char *extension = strrchr(path, '.');
    if (extension == NULL) {
        return "application/octet-stream";
    }
    if (strcasecmp(extension, ".html") == 0 || strcasecmp(extension, ".htm") == 0) {
        return "text/html; charset=utf-8";
    }
    if (strcasecmp(extension, ".css") == 0) {
        return "text/css; charset=utf-8";
    }
    if (strcasecmp(extension, ".js") == 0) {
        return "application/javascript; charset=utf-8";
    }
    if (strcasecmp(extension, ".json") == 0) {
        return "application/json; charset=utf-8";
    }
    if (strcasecmp(extension, ".txt") == 0) {
        return "text/plain; charset=utf-8";
    }
    if (strcasecmp(extension, ".png") == 0) {
        return "image/png";
    }
    if (strcasecmp(extension, ".jpg") == 0 || strcasecmp(extension, ".jpeg") == 0) {
        return "image/jpeg";
    }
    if (strcasecmp(extension, ".gif") == 0) {
        return "image/gif";
    }
    if (strcasecmp(extension, ".svg") == 0) {
        return "image/svg+xml";
    }
    if (strcasecmp(extension, ".ico") == 0) {
        return "image/x-icon";
    }
    if (strcasecmp(extension, ".pdf") == 0) {
        return "application/pdf";
    }
    return "application/octet-stream";
}

static int is_inside_docroot(const char *path) {
    size_t root_length = strlen(docroot);
    if (strncmp(path, docroot, root_length) != 0) {
        return 0;
    }
    return path[root_length] == '\0' || path[root_length] == '/';
}

/*
 * bytes=start-end, bytes=start-, bytes=-suffix 형식을 지원한다.
 * 여러 범위(multipart/byteranges)는 지원하지 않고 416으로 응답한다.
 */
static int parse_range(const char *header, long long size,
                       long long *start, long long *end) {
    if (size <= 0 || strncasecmp(header, "bytes=", 6) != 0) {
        return -1;
    }
    const char *spec = header + 6;
    while (*spec == ' ') {
        spec++;
    }
    if (*spec == '\0' || strchr(spec, ',') != NULL) {
        return -1;
    }

    const char *dash = strchr(spec, '-');
    if (dash == NULL) {
        return -1;
    }

    char left[64];
    char right[64];
    size_t left_length = (size_t)(dash - spec);
    if (left_length >= sizeof(left)) {
        return -1;
    }
    memcpy(left, spec, left_length);
    left[left_length] = '\0';
    snprintf(right, sizeof(right), "%s", dash + 1);

    char *endptr = NULL;
    if (left[0] == '\0') {
        errno = 0;
        long long suffix = strtoll(right, &endptr, 10);
        if (errno != 0 || endptr == right || *endptr != '\0' || suffix <= 0) {
            return -1;
        }
        if (suffix > size) {
            suffix = size;
        }
        *start = size - suffix;
        *end = size - 1;
        return 0;
    }

    errno = 0;
    long long first = strtoll(left, &endptr, 10);
    if (errno != 0 || endptr == left || *endptr != '\0' ||
        first < 0 || first >= size) {
        return -1;
    }

    long long last;
    if (right[0] == '\0') {
        last = size - 1;
    } else {
        errno = 0;
        last = strtoll(right, &endptr, 10);
        if (errno != 0 || endptr == right || *endptr != '\0' || last < first) {
            return -1;
        }
        if (last >= size) {
            last = size - 1;
        }
    }

    *start = first;
    *end = last;
    return 0;
}

static int serve_static(int fd, const request_t *request, int head_only,
                        int keep_alive) {
    char wanted[PATH_MAX];
    const char *path = request->path;

    if (strcmp(path, "/") == 0) {
        path = "/index.html";
    }
    if (snprintf(wanted, sizeof(wanted), "%s%s", docroot, path) >= (int)sizeof(wanted)) {
        send_error(fd, 400, "경로가 너무 깁니다.", head_only, keep_alive);
        return 400;
    }

    char resolved[PATH_MAX];
    if (realpath(wanted, resolved) == NULL) {
        send_error(fd, 404, "요청한 파일을 찾을 수 없습니다.", head_only, keep_alive);
        return 404;
    }

    struct stat info;
    if (stat(resolved, &info) == -1) {
        send_error(fd, 404, "요청한 파일을 찾을 수 없습니다.", head_only, keep_alive);
        return 404;
    }

    if (S_ISDIR(info.st_mode)) {
        char index_path[PATH_MAX];
        if (snprintf(index_path, sizeof(index_path), "%s/index.html", resolved) >=
            (int)sizeof(index_path) ||
            realpath(index_path, resolved) == NULL || stat(resolved, &info) == -1) {
            send_error(fd, 403, "디렉토리 목록은 제공하지 않습니다.", head_only, keep_alive);
            return 403;
        }
    }

    if (!is_inside_docroot(resolved)) {
        send_error(fd, 403, "문서 루트 밖의 파일에는 접근할 수 없습니다.", head_only, keep_alive);
        return 403;
    }
    if (!S_ISREG(info.st_mode)) {
        send_error(fd, 403, "일반 파일만 제공할 수 있습니다.", head_only, keep_alive);
        return 403;
    }

    int file_fd = open(resolved, O_RDONLY);
    if (file_fd == -1) {
        send_error(fd, 403, "파일을 열 수 없습니다.", head_only, keep_alive);
        return 403;
    }

    long long total_size = (long long)info.st_size;
    long long start = 0;
    long long end = total_size > 0 ? total_size - 1 : 0;
    int status = 200;

    if (request->range[0] != '\0') {
        if (parse_range(request->range, total_size, &start, &end) == -1) {
            close(file_fd);
            send_range_error(fd, total_size, head_only, keep_alive);
            return 416;
        }
        status = 206;
    }

    long long content_length = total_size == 0 ? 0 : end - start + 1;

    char date[64];
    char modified[64];
    http_date(date, sizeof(date));
    struct tm gmt;
    gmtime_r(&info.st_mtime, &gmt);
    strftime(modified, sizeof(modified), "%a, %d %b %Y %H:%M:%S GMT", &gmt);

    char range_header[128] = "";
    if (status == 206) {
        snprintf(range_header, sizeof(range_header),
                 "Content-Range: bytes %lld-%lld/%lld\r\n", start, end, total_size);
    }

    char header[2048];
    int header_length = snprintf(header, sizeof(header),
        "HTTP/1.1 %d %s\r\n"
        "Date: %s\r\n"
        "Server: %s\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %lld\r\n"
        "Last-Modified: %s\r\n"
        "Accept-Ranges: bytes\r\n"
        "%s"
        "%s"
        "\r\n",
        status, status_text(status), date, SERVER_SOFTWARE, mime_type(resolved),
        content_length, modified, range_header, connection_header(keep_alive));

    if (header_length < 0 || send_all(fd, header, (size_t)header_length) == -1) {
        close(file_fd);
        return status;
    }

    if (!head_only && content_length > 0) {
        if (lseek(file_fd, (off_t)start, SEEK_SET) == (off_t)-1) {
            close(file_fd);
            return status;
        }
        char chunk[READ_CHUNK];
        long long remaining = content_length;
        while (remaining > 0) {
            size_t wanted_chunk = (size_t)(remaining < (long long)sizeof(chunk)
                                               ? remaining : (long long)sizeof(chunk));
            ssize_t n = read(file_fd, chunk, wanted_chunk);
            if (n == 0) {
                break;
            }
            if (n == -1) {
                if (errno == EINTR) {
                    continue;
                }
                break;
            }
            if (send_all(fd, chunk, (size_t)n) == -1) {
                break;
            }
            remaining -= n;
        }
    }

    close(file_fd);
    return status;
}

static void set_cgi_environment(const request_t *request, const char *script_name,
                                const char *script_filename) {
    char number[64];

    setenv("GATEWAY_INTERFACE", "CGI/1.1", 1);
    setenv("SERVER_SOFTWARE", SERVER_SOFTWARE, 1);
    setenv("SERVER_PROTOCOL", request->version, 1);
    setenv("REQUEST_METHOD", request->method, 1);
    setenv("QUERY_STRING", request->query, 1);
    setenv("SCRIPT_NAME", script_name, 1);
    setenv("SCRIPT_FILENAME", script_filename, 1);
    setenv("DOCUMENT_ROOT", docroot, 1);
    setenv("REMOTE_ADDR", request->remote_addr, 1);
    setenv("SERVER_NAME", "localhost", 1);

    snprintf(number, sizeof(number), "%d", server_port);
    setenv("SERVER_PORT", number, 1);

    if (request->has_content_length) {
        snprintf(number, sizeof(number), "%zu", request->content_length);
        setenv("CONTENT_LENGTH", number, 1);
    }
    if (request->content_type[0] != '\0') {
        setenv("CONTENT_TYPE", request->content_type, 1);
    }
}

static int send_cgi_output(int fd, char *output, size_t length, int head_only,
                           int keep_alive) {
    char *separator = strstr(output, "\r\n\r\n");
    size_t separator_length = 4;
    if (separator == NULL) {
        separator = strstr(output, "\n\n");
        separator_length = 2;
    }

    char *cgi_headers = NULL;
    char *body = output;
    size_t body_length = length;

    if (separator != NULL) {
        *separator = '\0';
        cgi_headers = output;
        body = separator + separator_length;
        body_length = length - (size_t)(body - output);
    }

    int status = 200;
    if (cgi_headers != NULL) {
        char *copy = strdup(cgi_headers);
        if (copy != NULL) {
            char *save = NULL;
            for (char *line = strtok_r(copy, "\n", &save); line != NULL;
                 line = strtok_r(NULL, "\n", &save)) {
                if (strncasecmp(line, "Status:", 7) == 0) {
                    int parsed = atoi(line + 7);
                    if (parsed >= 100 && parsed <= 599) {
                        status = parsed;
                    }
                }
            }
            free(copy);
        }
    }

    char date[64];
    http_date(date, sizeof(date));

    char header[1024];
    int header_length = snprintf(header, sizeof(header),
        "HTTP/1.1 %d %s\r\n"
        "Date: %s\r\n"
        "Server: %s\r\n",
        status, status_text(status), date, SERVER_SOFTWARE);
    if (header_length < 0 || send_all(fd, header, (size_t)header_length) == -1) {
        return 500;
    }

    int has_content_type = 0;
    if (cgi_headers != NULL) {
        char *save = NULL;
        for (char *line = strtok_r(cgi_headers, "\n", &save); line != NULL;
             line = strtok_r(NULL, "\n", &save)) {
            size_t line_length = strlen(line);
            if (line_length > 0 && line[line_length - 1] == '\r') {
                line[--line_length] = '\0';
            }
            if (line_length == 0) {
                continue;
            }
            if (strncasecmp(line, "Status:", 7) == 0 ||
                strncasecmp(line, "Content-Length:", 15) == 0 ||
                strncasecmp(line, "Connection:", 11) == 0) {
                continue;
            }
            if (strncasecmp(line, "Content-Type:", 13) == 0) {
                has_content_type = 1;
            }
            if (send_all(fd, line, line_length) == -1 ||
                send_all(fd, "\r\n", 2) == -1) {
                return status;
            }
        }
    }

    if (!has_content_type) {
        const char *content_type = "Content-Type: text/html; charset=utf-8\r\n";
        if (send_all(fd, content_type, strlen(content_type)) == -1) {
            return status;
        }
    }

    char trailer[128];
    int trailer_length = snprintf(trailer, sizeof(trailer),
                                  "Content-Length: %zu\r\n%s\r\n",
                                  body_length, connection_header(keep_alive));
    if (trailer_length < 0 || send_all(fd, trailer, (size_t)trailer_length) == -1) {
        return status;
    }

    if (!head_only && body_length > 0) {
        send_all(fd, body, body_length);
    }

    return status;
}

static int run_cgi(int fd, const request_t *request, int head_only,
                   int keep_alive) {
    char script_name[PATH_MAX];
    snprintf(script_name, sizeof(script_name), "%s", request->path);

    char wanted[PATH_MAX];
    if (snprintf(wanted, sizeof(wanted), "%s%s", docroot, request->path) >=
        (int)sizeof(wanted)) {
        send_error(fd, 400, "경로가 너무 깁니다.", head_only, keep_alive);
        return 400;
    }

    char script_path[PATH_MAX];
    if (realpath(wanted, script_path) == NULL || !is_inside_docroot(script_path) ||
        access(script_path, X_OK) == -1) {
        send_error(fd, 404, "CGI 프로그램을 찾을 수 없습니다.", head_only, keep_alive);
        return 404;
    }

    int input_pipe[2];
    int output_pipe[2];
    if (pipe(input_pipe) == -1) {
        perror("pipe");
        send_error(fd, 500, "CGI 파이프 생성에 실패했습니다.", head_only, keep_alive);
        return 500;
    }
    if (pipe(output_pipe) == -1) {
        perror("pipe");
        close(input_pipe[0]);
        close(input_pipe[1]);
        send_error(fd, 500, "CGI 파이프 생성에 실패했습니다.", head_only, keep_alive);
        return 500;
    }

    pid_t pid = fork();
    if (pid == -1) {
        perror("fork");
        close(input_pipe[0]);
        close(input_pipe[1]);
        close(output_pipe[0]);
        close(output_pipe[1]);
        send_error(fd, 500, "CGI 프로세스 생성에 실패했습니다.", head_only, keep_alive);
        return 500;
    }

    if (pid == 0) {
        close(input_pipe[1]);
        close(output_pipe[0]);
        dup2(input_pipe[0], STDIN_FILENO);
        dup2(output_pipe[1], STDOUT_FILENO);
        if (input_pipe[0] != STDIN_FILENO) {
            close(input_pipe[0]);
        }
        if (output_pipe[1] != STDOUT_FILENO) {
            close(output_pipe[1]);
        }
        if (chdir(docroot) == -1) {
            perror("chdir");
        }
        set_cgi_environment(request, script_name, script_path);
        execl(script_path, script_path, (char *)NULL);
        perror("execl");
        _exit(127);
    }

    close(input_pipe[0]);
    close(output_pipe[1]);

    int flags = fcntl(input_pipe[1], F_GETFL, 0);
    if (flags != -1) {
        fcntl(input_pipe[1], F_SETFL, flags | O_NONBLOCK);
    }

    size_t capacity = 8192;
    size_t length = 0;
    char *output = malloc(capacity);
    if (output == NULL) {
        close(input_pipe[1]);
        close(output_pipe[0]);
        waitpid(pid, NULL, 0);
        send_error(fd, 500, "메모리가 부족합니다.", head_only, keep_alive);
        return 500;
    }

    size_t body_offset = 0;
    int input_open = 1;
    int output_open = 1;
    int failed = 0;

    if (request->content_length == 0) {
        close(input_pipe[1]);
        input_open = 0;
    }

    /* 요청 본문 쓰기와 CGI 출력 읽기를 poll()로 동시에 처리한다. */
    while (input_open || output_open) {
        struct pollfd fds[2];
        int nfds = 0;
        int input_index = -1;
        int output_index = -1;

        fds[nfds].fd = output_pipe[0];
        fds[nfds].events = POLLIN;
        fds[nfds].revents = 0;
        output_index = nfds++;

        if (input_open) {
            fds[nfds].fd = input_pipe[1];
            fds[nfds].events = POLLOUT;
            fds[nfds].revents = 0;
            input_index = nfds++;
        }

        int ready = poll(fds, (nfds_t)nfds, 10000);
        if (ready == -1) {
            if (errno == EINTR) {
                continue;
            }
            failed = 1;
            break;
        }
        if (ready == 0) {
            failed = 1;
            kill(pid, SIGTERM);
            break;
        }

        if (output_index >= 0 &&
            (fds[output_index].revents & (POLLIN | POLLHUP | POLLERR))) {
            if (length + READ_CHUNK > capacity) {
                if (capacity >= CGI_OUTPUT_MAX) {
                    failed = 1;
                    kill(pid, SIGTERM);
                    break;
                }
                size_t new_capacity = capacity * 2;
                if (new_capacity > CGI_OUTPUT_MAX) {
                    new_capacity = CGI_OUTPUT_MAX;
                }
                char *grown = realloc(output, new_capacity);
                if (grown == NULL) {
                    failed = 1;
                    kill(pid, SIGTERM);
                    break;
                }
                output = grown;
                capacity = new_capacity;
            }

            ssize_t n = read(output_pipe[0], output + length, capacity - length);
            if (n > 0) {
                length += (size_t)n;
            } else if (n == 0) {
                output_open = 0;
            } else if (errno != EINTR && errno != EAGAIN) {
                output_open = 0;
            }
        }

        if (input_index >= 0 &&
            (fds[input_index].revents & (POLLOUT | POLLERR | POLLHUP))) {
            if (body_offset < request->content_length) {
                size_t remaining = request->content_length - body_offset;
                if (remaining > 65536) {
                    remaining = 65536;
                }
                ssize_t n = write(input_pipe[1], request->body + body_offset, remaining);
                if (n > 0) {
                    body_offset += (size_t)n;
                } else if (n < 0 && errno != EAGAIN && errno != EINTR) {
                    close(input_pipe[1]);
                    input_open = 0;
                }
            }
            if (input_open && body_offset >= request->content_length) {
                close(input_pipe[1]);
                input_open = 0;
            }
        }

        if (!output_open && input_open) {
            close(input_pipe[1]);
            input_open = 0;
        }
    }

    if (input_open) {
        close(input_pipe[1]);
    }
    close(output_pipe[0]);

    int child_status = 0;
    waitpid(pid, &child_status, 0);

    if (failed || length == 0) {
        free(output);
        send_error(fd, 500, "CGI 프로그램 실행에 실패했습니다.", head_only, keep_alive);
        return 500;
    }

    int status = send_cgi_output(fd, output, length, head_only, keep_alive);
    free(output);
    return status;
}

static int handle_request(int fd, request_t *request, int keep_alive) {
    int head_only = strcmp(request->method, "HEAD") == 0;
    int is_get = strcmp(request->method, "GET") == 0;
    int is_post = strcmp(request->method, "POST") == 0;

    if (!is_get && !is_post && !head_only) {
        send_error(fd, 501, "GET, POST, HEAD 메소드만 지원합니다.", 0, keep_alive);
        return 501;
    }

    if (strncmp(request->path, "/cgi-bin/", 9) == 0) {
        return run_cgi(fd, request, head_only, keep_alive);
    }

    if (is_post) {
        send_error(fd, 405, "POST는 /cgi-bin/ CGI 프로그램으로만 보낼 수 있습니다.",
                   0, keep_alive);
        return 405;
    }

    return serve_static(fd, request, head_only, keep_alive);
}

static void handle_connection(int fd, const char *remote_addr) {
    struct timeval timeout;
    timeout.tv_sec = KEEPALIVE_TIMEOUT;
    timeout.tv_usec = 0;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

    for (;;) {
        request_t *request = calloc(1, sizeof(*request));
        if (request == NULL) {
            send_error(fd, 500, "메모리가 부족합니다.", 0, 0);
            return;
        }
        snprintf(request->remote_addr, sizeof(request->remote_addr), "%s", remote_addr);

        int rc = read_request(fd, request);
        if (rc == -1) {
            free(request);
            return;
        }
        if (rc != 0) {
            send_error(fd, rc, "요청 형식이 올바르지 않습니다.", 0, 0);
            free(request);
            return;
        }

        int status = handle_request(fd, request, request->keep_alive);
        log_request(request, status);
        int keep_alive = request->keep_alive;

        free(request->body);
        free(request);

        if (!keep_alive) {
            return;
        }
    }
}

static void worker_loop(int listen_fd, int index) {
    signal(SIGINT, SIG_DFL);
    signal(SIGTERM, SIG_DFL);
    signal(SIGCHLD, SIG_DFL);
    signal(SIGPIPE, SIG_IGN);
    prctl(PR_SET_PDEATHSIG, SIGTERM);

    printf("[워커 %d] 시작 (pid=%d)\n", index, (int)getpid());
    fflush(stdout);

    for (;;) {
        struct sockaddr_storage peer;
        socklen_t peer_length = sizeof(peer);
        int connection = accept(listen_fd, (struct sockaddr *)&peer, &peer_length);
        if (connection == -1) {
            if (errno == EINTR) {
                continue;
            }
            perror("accept");
            sleep(1);
            continue;
        }

        char remote[NI_MAXHOST];
        char service[NI_MAXSERV];
        if (getnameinfo((struct sockaddr *)&peer, peer_length, remote, sizeof(remote),
                        service, sizeof(service),
                        NI_NUMERICHOST | NI_NUMERICSERV) != 0) {
            snprintf(remote, sizeof(remote), "unknown");
        }

        handle_connection(connection, remote);
        close(connection);
    }
}

static pid_t spawn_worker(int listen_fd, int index) {
    pid_t pid = fork();
    if (pid == 0) {
        worker_loop(listen_fd, index);
        _exit(0);
    }
    if (pid == -1) {
        perror("fork(worker)");
        return -1;
    }
    return pid;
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

static int parse_worker_count(const char *text, int *count) {
    char *end = NULL;
    errno = 0;
    long value = strtol(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || value < 1 || value > MAX_WORKERS) {
        return -1;
    }
    *count = (int)value;
    return 0;
}

static int create_listen_socket(int port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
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
    const char *root = "www";

    if (argc > 4) {
        fprintf(stderr, "사용법: %s [포트] [문서루트] [워커수(1~%d)]\n",
                argv[0], MAX_WORKERS);
        return EXIT_FAILURE;
    }
    if (argc >= 2 && parse_port(argv[1], &server_port) == -1) {
        fprintf(stderr, "포트는 1~65535 사이의 정수여야 합니다.\n");
        return EXIT_FAILURE;
    }
    if (argc >= 3) {
        root = argv[2];
    }
    if (argc == 4 && parse_worker_count(argv[3], &worker_count) == -1) {
        fprintf(stderr, "워커 수는 1~%d 사이여야 합니다.\n", MAX_WORKERS);
        return EXIT_FAILURE;
    }

    if (realpath(root, docroot) == NULL) {
        fprintf(stderr, "문서루트를 찾을 수 없습니다: %s\n", root);
        perror("realpath");
        return EXIT_FAILURE;
    }
    struct stat root_info;
    if (stat(docroot, &root_info) == -1 || !S_ISDIR(root_info.st_mode)) {
        fprintf(stderr, "문서루트가 디렉토리가 아닙니다: %s\n", docroot);
        return EXIT_FAILURE;
    }

    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGPIPE, SIG_IGN);

    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = stop_signal;
    sigemptyset(&action.sa_mask);
    action.sa_flags = 0;
    sigaction(SIGINT, &action, NULL);
    sigaction(SIGTERM, &action, NULL);

    int listen_fd = create_listen_socket(server_port);
    if (listen_fd == -1) {
        return EXIT_FAILURE;
    }

    printf("HTTP 서버 시작: http://localhost:%d/ (문서루트: %s, 워커 %d개)\n",
           server_port, docroot, worker_count);
    fflush(stdout);

    for (int i = 0; i < worker_count; i++) {
        workers[i] = spawn_worker(listen_fd, i);
        if (workers[i] == -1) {
            fprintf(stderr, "워커 %d 생성 실패\n", i);
        }
    }

    int alive = 0;
    for (int i = 0; i < worker_count; i++) {
        if (workers[i] > 0) {
            alive++;
        }
    }
    if (alive == 0) {
        close(listen_fd);
        return EXIT_FAILURE;
    }

    while (running) {
        sleep(1);
        for (int i = 0; i < worker_count; i++) {
            if (workers[i] <= 0) {
                continue;
            }
            int status = 0;
            pid_t done = waitpid(workers[i], &status, WNOHANG);
            if (done == workers[i]) {
                printf("[워커 %d] 종료됨 (pid=%d)\n", i, (int)done);
                fflush(stdout);
                workers[i] = -1;
                if (running) {
                    workers[i] = spawn_worker(listen_fd, i);
                }
            }
        }
    }

    printf("HTTP 서버 종료 중...\n");
    for (int i = 0; i < worker_count; i++) {
        if (workers[i] > 0) {
            kill(workers[i], SIGTERM);
        }
    }
    for (int i = 0; i < worker_count; i++) {
        if (workers[i] > 0) {
            waitpid(workers[i], NULL, 0);
        }
    }

    close(listen_fd);
    printf("HTTP 서버를 종료했습니다.\n");
    return EXIT_SUCCESS;
}

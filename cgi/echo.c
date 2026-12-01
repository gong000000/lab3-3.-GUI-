/*
 * 7번 CGI 예제: echo.cgi
 *
 * GET의 QUERY_STRING과 POST의 표준입력(form-urlencoded)을 읽어
 * 요청 정보와 폼 필드를 HTML로 출력한다.
 *
 * 빌드하면 www/cgi-bin/echo.cgi 로 설치된다.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MAX_INPUT (1024 * 1024)

static void html_escape(FILE *out, const char *text) {
    for (const unsigned char *p = (const unsigned char *)text; *p != '\0'; p++) {
        switch (*p) {
        case '&': fputs("&amp;", out); break;
        case '<': fputs("&lt;", out); break;
        case '>': fputs("&gt;", out); break;
        case '"': fputs("&quot;", out); break;
        case '\'': fputs("&#39;", out); break;
        case '\n': fputs("<br>", out); break;
        default:
            if (*p >= 0x20 || *p == '\t') {
                fputc(*p, out);
            }
            break;
        }
    }
}

static int hex_value(int ch) {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    return -1;
}

/* application/x-www-form-urlencoded 형식의 %xx와 '+'를 푼다. */
static char *url_decode(const char *source) {
    size_t length = strlen(source);
    char *decoded = malloc(length + 1);
    if (decoded == NULL) {
        return NULL;
    }

    size_t out = 0;
    for (size_t i = 0; i < length; i++) {
        if (source[i] == '%' && i + 2 < length) {
            int high = hex_value((unsigned char)source[i + 1]);
            int low = hex_value((unsigned char)source[i + 2]);
            if (high >= 0 && low >= 0) {
                decoded[out++] = (char)((high << 4) | low);
                i += 2;
                continue;
            }
        }
        if (source[i] == '+') {
            decoded[out++] = ' ';
        } else {
            decoded[out++] = source[i];
        }
    }
    decoded[out] = '\0';
    return decoded;
}

static int starts_with_case(const char *text, const char *prefix) {
    size_t length = strlen(prefix);
    for (size_t i = 0; i < length; i++) {
        if (tolower((unsigned char)text[i]) != tolower((unsigned char)prefix[i])) {
            return 0;
        }
    }
    return 1;
}

static void print_form_fields(const char *data) {
    char *copy = strdup(data);
    if (copy == NULL) {
        return;
    }

    int row = 0;
    char *save = NULL;
    for (char *pair = strtok_r(copy, "&", &save); pair != NULL;
         pair = strtok_r(NULL, "&", &save)) {
        if (*pair == '\0') {
            continue;
        }
        char *equals = strchr(pair, '=');
        char *name;
        char *value;
        if (equals != NULL) {
            *equals = '\0';
            name = url_decode(pair);
            value = url_decode(equals + 1);
        } else {
            name = url_decode(pair);
            value = url_decode("");
        }

        if (name != NULL && value != NULL) {
            printf("<tr><th>");
            html_escape(stdout, name);
            printf("</th><td>");
            html_escape(stdout, value);
            printf("</td></tr>\n");
            row++;
        }
        free(name);
        free(value);
    }

    if (row == 0) {
        printf("<tr><td colspan=\"2\">(전달된 폼 필드가 없습니다)</td></tr>\n");
    }
    free(copy);
}

int main(void) {
    const char *method = getenv("REQUEST_METHOD");
    const char *query = getenv("QUERY_STRING");
    const char *content_type = getenv("CONTENT_TYPE");
    const char *content_length_text = getenv("CONTENT_LENGTH");
    const char *remote_addr = getenv("REMOTE_ADDR");
    const char *script_name = getenv("SCRIPT_NAME");
    const char *server_port = getenv("SERVER_PORT");

    if (method == NULL) {
        method = "(없음)";
    }
    if (query == NULL) {
        query = "";
    }
    if (content_type == NULL) {
        content_type = "";
    }
    if (remote_addr == NULL) {
        remote_addr = "(없음)";
    }
    if (script_name == NULL) {
        script_name = "(없음)";
    }
    if (server_port == NULL) {
        server_port = "(없음)";
    }

    size_t content_length = 0;
    if (content_length_text != NULL) {
        content_length = (size_t)strtoul(content_length_text, NULL, 10);
        if (content_length > MAX_INPUT) {
            content_length = MAX_INPUT;
        }
    }

    char *body = NULL;
    if (content_length > 0) {
        body = malloc(content_length + 1);
        if (body != NULL) {
            size_t received = 0;
            while (received < content_length) {
                size_t n = fread(body + received, 1, content_length - received, stdin);
                if (n == 0) {
                    break;
                }
                received += n;
            }
            body[received] = '\0';
        }
    }

    printf("Content-Type: text/html; charset=utf-8\r\n");
    printf("Cache-Control: no-store\r\n");
    printf("\r\n");

    printf("<!DOCTYPE html>\n<html lang=\"ko\"><head><meta charset=\"utf-8\">\n");
    printf("<title>CGI Echo</title>\n");
    printf("<style>");
    printf("body{font-family:sans-serif;margin:2rem;background:#f7f7fb;color:#222}");
    printf("h1{color:#2b4c7e}table{border-collapse:collapse;margin:1rem 0;background:#fff}");
    printf("th,td{border:1px solid #ccd;padding:.45rem .8rem;text-align:left;vertical-align:top}");
    printf("th{background:#e8eefc;min-width:9rem}code{background:#eef;padding:.1rem .3rem}");
    printf("a{color:#2b4c7e}</style></head><body>\n");
    printf("<h1>CGI Echo</h1>\n");
    printf("<p><b>%s</b> 요청을 CGI 프로그램이 처리했습니다.</p>\n", method);

    printf("<h2>요청 정보</h2>\n<table>\n");
    printf("<tr><th>REQUEST_METHOD</th><td>");
    html_escape(stdout, method);
    printf("</td></tr>\n");
    printf("<tr><th>QUERY_STRING</th><td>");
    html_escape(stdout, query);
    printf("</td></tr>\n");
    printf("<tr><th>CONTENT_TYPE</th><td>");
    html_escape(stdout, content_type);
    printf("</td></tr>\n");
    printf("<tr><th>CONTENT_LENGTH</th><td>%zu</td></tr>\n", content_length);
    printf("<tr><th>REMOTE_ADDR</th><td>");
    html_escape(stdout, remote_addr);
    printf("</td></tr>\n");
    printf("<tr><th>SCRIPT_NAME</th><td>");
    html_escape(stdout, script_name);
    printf("</td></tr>\n");
    printf("<tr><th>SERVER_PORT</th><td>");
    html_escape(stdout, server_port);
    printf("</td></tr>\n");
    printf("</table>\n");

    const char *form_data = NULL;
    if (strcmp(method, "POST") == 0 && body != NULL) {
        if (starts_with_case(content_type, "application/x-www-form-urlencoded")) {
            form_data = body;
        }
    } else if (strcmp(method, "GET") == 0) {
        form_data = query;
    }

    printf("<h2>폼 필드</h2>\n<table>\n");
    if (form_data != NULL) {
        print_form_fields(form_data);
    } else {
        printf("<tr><td colspan=\"2\">(폼 형식이 아닙니다)</td></tr>\n");
    }
    printf("</table>\n");

    if (body != NULL && body[0] != '\0') {
        printf("<h2>POST 본문 (원본)</h2>\n<pre>");
        html_escape(stdout, body);
        printf("</pre>\n");
    }

    printf("<hr><p><a href=\"/form.html\">폼으로 돌아가기</a> | "
           "<a href=\"/\">홈으로</a></p>\n");
    printf("</body></html>\n");

    free(body);
    return 0;
}

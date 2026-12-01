#!/usr/bin/env python3
"""HTTP/1.1 keep-alive 동작 확인.

같은 TCP 연결에서 요청 2개를 연속으로 보내고,
첫 응답은 keep-alive, 두 번째 응답은 close인지 확인한다.
"""
import socket
import sys


def read_response(sock):
    data = b""
    while b"\r\n\r\n" not in data:
        chunk = sock.recv(4096)
        if not chunk:
            raise RuntimeError("응답 헤더를 받지 못했습니다.")
        data += chunk

    header_block, rest = data.split(b"\r\n\r\n", 1)
    header_text = header_block.decode("iso-8859-1")
    length = 0
    for line in header_text.split("\r\n"):
        if line.lower().startswith("content-length:"):
            length = int(line.split(":", 1)[1].strip())
            break

    body = rest
    while len(body) < length:
        chunk = sock.recv(4096)
        if not chunk:
            break
        body += chunk

    return header_text, body[:length]


def main():
    if len(sys.argv) != 2:
        print("사용법: http_keepalive_test.py <포트>")
        return 2

    port = int(sys.argv[1])
    with socket.create_connection(("127.0.0.1", port), timeout=5) as sock:
        sock.sendall(
            b"GET / HTTP/1.1\r\n"
            b"Host: localhost\r\n"
            b"Connection: keep-alive\r\n\r\n"
        )
        first_header, first_body = read_response(sock)
        if "200" not in first_header.split("\r\n")[0]:
            raise RuntimeError("첫 번째 요청이 200이 아닙니다.")
        if "keep-alive" not in first_header.lower():
            raise RuntimeError("첫 응답에 Connection: keep-alive가 없습니다.")
        if len(first_body) == 0:
            raise RuntimeError("첫 응답 본문이 비어 있습니다.")

        sock.sendall(
            b"GET /style.css HTTP/1.1\r\n"
            b"Host: localhost\r\n"
            b"Connection: close\r\n\r\n"
        )
        second_header, second_body = read_response(sock)
        if "200" not in second_header.split("\r\n")[0]:
            raise RuntimeError("두 번째 요청이 200이 아닙니다.")
        if "close" not in second_header.lower():
            raise RuntimeError("두 번째 응답에 Connection: close가 없습니다.")
        if len(second_body) == 0:
            raise RuntimeError("두 번째 응답 본문이 비어 있습니다.")

    print("keep-alive: 같은 연결에서 요청 2개 처리 확인")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Exception as error:  # noqa: BLE001 - 테스트 실패를 출력하고 종료
        print(f"keep-alive 테스트 실패: {error}")
        raise SystemExit(1)

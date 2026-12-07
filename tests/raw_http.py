"""Byte-level checks for one local test server. Invoked by test.sh."""

import errno
import socket
import sys
import time


def receive(sock):
    response = bytearray()
    while chunk := sock.recv(8192):
        response.extend(chunk)
    headers, separator, body = response.partition(b"\r\n\r\n")
    if not separator:
        raise ValueError("incomplete response headers")
    return headers, body


def head(sock):
    sock.sendall(b"HEAD / HTTP/1.1\r\nHost: localhost\r\n\r\n")
    sock.shutdown(socket.SHUT_WR)
    headers, body = receive(sock)
    if not headers.startswith(b"HTTP/1.1 200 OK\r\n"):
        raise ValueError("expected a 200 HEAD response")
    return len(body)


def exactly_8_kb(sock):
    prefix = b"GET / HTTP/1.1\r\nHost: localhost\r\nX-Padding: "
    end = b"\r\n\r\n"
    sock.sendall(prefix + b"a" * (8192 - len(prefix) - len(end)) + end)
    sock.shutdown(socket.SHUT_WR)
    headers, _ = receive(sock)
    return headers.split(b" ")[1].decode("ascii")


def start_post(sock, size):
    headers = (f"POST / HTTP/1.1\r\nHost: localhost\r\nContent-Length: {size}\r\n\r\n"
               .encode("ascii"))
    sock.sendall(headers + b"a")
    response, body = receive(sock)
    if not response.startswith(b"HTTP/1.1 405 Method Not Allowed\r\n"):
        raise ValueError("expected a 405 POST response")
    length = next(line.split(b": ", 1)[1] for line in response.split(b"\r\n")
                  if line.startswith(b"Content-Length: "))
    if len(body) != int(length):
        raise ValueError("the 405 body was cut off")


def fragmented_post(sock):
    start_post(sock, 49153)
    # The server already sent its FIN. The rest of our body is still in flight.
    for _ in range(3):
        time.sleep(0.06)
        sock.sendall(b"b" * 16384)
    sock.shutdown(socket.SHUT_WR)
    time.sleep(0.08)
    return "yes" if sock.getsockopt(socket.SOL_SOCKET, socket.SO_ERROR) == 0 else "no"


def drain_deadline(sock):
    start_post(sock, 1000)
    started = time.monotonic()
    while (elapsed := time.monotonic() - started) < 1.85:
        try:
            sock.sendall(b"b")
            error = sock.getsockopt(socket.SOL_SOCKET, socket.SO_ERROR)
        except OSError as exc:
            error = exc.errno
        if error in (errno.ECONNRESET, errno.EPIPE):
            return "yes" if elapsed >= 0.75 else "closed before the drain window"
        if error:
            raise OSError(error, "client socket error")
        time.sleep(0.10)
    return "still reading after the deadline"


if __name__ == "__main__":
    cases = {"head": head, "exact-limit": exactly_8_kb,
             "fragmented-post": fragmented_post, "deadline": drain_deadline}
    port, case = sys.argv[1:]
    with socket.create_connection(("127.0.0.1", int(port)), timeout=4) as connection:
        print(cases[case](connection))

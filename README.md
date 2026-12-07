# Basic HTTP server in C

ENPM818M course project. A dependency-free HTTP/1.1 server serves static files with BSD sockets and uses one child process per connection.

<!-- metrics:start -->
The server is **344 lines of C**. The WSL test suite runs **38 checks**.
<!-- metrics:end -->

## Video and repository

| Item | Address |
| --- | --- |
| Video presentation (17 minutes) | https://youtu.be/Z1_gsTqb4IY |
| Source code repository | https://github.com/piyush-bankar/enpm818m-http-server |

## Build and test in WSL

```bash
make clean && make && make test
./http_server 8080 www
```

Open [http://localhost:8080/](http://localhost:8080/) on Windows. The port defaults to `8080` and the web root defaults to `www`. The test suite uses `gcc`, `curl`, `python3`, and OpenBSD `nc`. Its server logs to `/tmp/http_server.log`. Stop a manually started server with Ctrl+C.

The server supports GET and HEAD with `Content-Type` and `Content-Length`. It serves HTML, CSS, JS, plain text, PNG, JPEG, GIF, and SVG. It accepts complete request headers through 8,192 bytes, including the terminating blank line, and returns 431 when that limit is reached without the terminator. An incomplete or malformed request returns 400. A forbidden path, a missing file, or an unsupported method returns 403, 404, or 405 respectively.

Each connection serves one request. The child half-closes the write side after sending its response, then drains up to 1 second or 1 MiB of unread input, whichever comes first. This gives the client time to receive the response while later pieces of a request body are still arriving. The server has no TLS or keep-alive and does not decode URL-encoded paths.

The half-close follows the staged teardown in HTTP/1.1. [RFC 9112 §9.6](https://www.rfc-editor.org/rfc/rfc9112.html#section-9.6)

The server binds to every IPv4 interface. In WSL 2, use `localhost` from Windows or the current Linux address from `hostname -I`. Connections from another physical device depend on the Windows networking configuration.

## What is in this package

| File | Contents |
| --- | --- |
| `src/http_server.c` | The server: one C file, the same file the video walks through. |
| `Makefile` | `make`, `make test`, `make run`, `make clean`. |
| `tests/test.sh`, `tests/raw_http.py` | The automated checks, run by `make test`. |
| `www/` | The small web site the server serves. |
| `capture/http_server_demo.pcapng` | The Wireshark capture of one complete request. |
| `Report.pdf` | The written report: requirements, design, tests, results. |
| `Requirements.pdf`, `REQUIREMENTS.md` | The five requirements and how each one is demonstrated. |
| `DEMO_CHECKLIST.md` | The commands of the demo, to run it by hand. |


## Wireshark evidence

Open `capture/http_server_demo.pcapng` and filter `tcp.stream eq 8`. Frames 58–60 establish the connection. Frame 61 is `GET / HTTP/1.1` from curl. Frame 63 contains the response headers, including `Content-Length: 881`. Frame 64 carries the entire HTML body and the server’s FIN. Its 881 payload bytes match `www/index.html` byte for byte. Frames 65–67 finish the connection. The capture is the original recording.

The largest source read buffer is 8 KB. Wireshark shows the actual packet payload lengths, which depend on the response and TCP.

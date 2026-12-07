# Project requirements – Basic HTTP server in C

**Course** ENPM818M, Fall 2026  
**Project** Implement a basic HTTP server in C  
**Team** One person, server side

| # | Requirement | How it is demonstrated |
| --- | --- | --- |
| R1 | The server compiles with `gcc`, starts on the requested TCP port, defaults to 8080, accepts a browser connection, and serves `index.html` with `HTTP/1.1 200 OK`. | `make`, `./http_server 8080 www`, then open [the home page](http://localhost:8080/). |
| R2 | GET and HEAD serve HTML, CSS, plain text, and images with the correct `Content-Type` and `Content-Length`. HEAD returns no body. | Load the home page, inspect its assets, and run `curl -I`. The suite also checks the raw reply body. |
| R3 | Malformed requests get 400. A path containing `..` gets 403, a missing file gets 404, and an unsupported method gets 405. | Run the local requests in `DEMO_CHECKLIST.md`. The tests also cover the 8 KB header boundary and a fragmented POST. |
| R4 | A child process handles each connection. The server accepts overlapping clients on localhost and on its network address. | Run 25 parallel requests and make a request while another client is idle. |
| R5 | Invalid ports, an occupied port, and a missing web root give a clear error and exit with code 1. The log records the client IP, request line, and response status. | Start a second copy on the same port, pass `abc` as the port, and inspect `/tmp/http_server.log` after `make test`. |

All five requirements are exercised by `make test` in WSL.

<!-- metrics:start -->
The server is **344 lines of C**. The WSL test suite runs **38 checks**.
<!-- metrics:end -->

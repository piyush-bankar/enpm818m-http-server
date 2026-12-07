/*
 * http_server.c - A basic HTTP/1.1 server in C
 * ENPM818M course project using the C library and BSD sockets.
 * Run: ./http_server [port] [web_root] (defaults: 8080 and ./www)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <errno.h>
#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <time.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define DEFAULT_PORT 8080
#define DEFAULT_ROOT "www"
#define BACKLOG      64      /* clients allowed to wait in the listen queue */
#define BUF_SIZE     8192    /* request header limit and file chunk size    */
#define RECV_TIMEOUT 5       /* seconds to wait for a silent client         */
#define DRAIN_MS     1000    /* total time to drain after sending our FIN   */
#define DRAIN_BYTES  (1024 * 1024)

static const char *web_root = DEFAULT_ROOT;

/* send() may send fewer bytes than asked, so loop until all are sent. */
static int send_all(int fd, const char *data, size_t len)
{
    while (len > 0) {
        ssize_t n = send(fd, data, len, 0);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            return -1;
        data += n;
        len  -= (size_t)n;
    }
    return 0;
}

static const char *mime_type(const char *path)
{
    const char *ext = strrchr(path, '.');

    if (ext == NULL)                    return "application/octet-stream";
    if (strcasecmp(ext, ".html") == 0)  return "text/html";
    if (strcasecmp(ext, ".htm")  == 0)  return "text/html";
    if (strcasecmp(ext, ".css")  == 0)  return "text/css";
    if (strcasecmp(ext, ".js")   == 0)  return "application/javascript";
    if (strcasecmp(ext, ".txt")  == 0)  return "text/plain";
    if (strcasecmp(ext, ".png")  == 0)  return "image/png";
    if (strcasecmp(ext, ".jpg")  == 0)  return "image/jpeg";
    if (strcasecmp(ext, ".jpeg") == 0)  return "image/jpeg";
    if (strcasecmp(ext, ".gif")  == 0)  return "image/gif";
    if (strcasecmp(ext, ".svg")  == 0)  return "image/svg+xml";
    if (strcasecmp(ext, ".ico")  == 0)  return "image/x-icon";
    return "application/octet-stream";
}

static void send_header(int fd, int code, const char *reason,
                        const char *type, long length, const char *extra)
{
    char header[512];
    int n = snprintf(header, sizeof(header),
                     "HTTP/1.1 %d %s\r\n"
                     "Server: ENPM818M-C-Server\r\n"
                     "Content-Type: %s\r\n"
                     "Content-Length: %ld\r\n"
                     "%s"
                     "Connection: close\r\n"
                     "\r\n",
                     code, reason, type, length, extra);
    if (n < 0 || n >= (int)sizeof(header))
        return;                         /* never send a cut-off header */
    send_all(fd, header, (size_t)n);
}

static int send_error(int fd, int code, const char *reason,
                      const char *detail, const char *extra, int head_only)
{
    char body[512];
    int n = snprintf(body, sizeof(body),
                     "<html><head><title>%d %s</title></head>"
                     "<body><h1>%d %s</h1><p>%s</p></body></html>\n",
                     code, reason, code, reason, detail);
    if (n < 0 || n >= (int)sizeof(body))
        n = 0;                          /* fall back to an empty body */
    send_header(fd, code, reason, "text/html", n, extra);
    if (!head_only && n > 0)
        send_all(fd, body, (size_t)n);
    return code;
}

static int send_file(int fd, const char *path, int head_only)
{
    struct stat st;
    int file = open(path, O_RDONLY);

    if (file < 0 || fstat(file, &st) < 0 || !S_ISREG(st.st_mode)) {
        if (file >= 0)
            close(file);
        return send_error(fd, 404, "Not Found",
                          "The requested file does not exist here.",
                          "", head_only);
    }
    send_header(fd, 200, "OK", mime_type(path), (long)st.st_size, "");
    while (!head_only) {
        char chunk[BUF_SIZE];
        ssize_t n = read(file, chunk, sizeof(chunk));
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0 || send_all(fd, chunk, (size_t)n) < 0)
            break;
    }
    close(file);
    return 200;
}

/* One log line per request:  [client ip] "request line" -> status  */
static void log_request(const char *ip, const char *line, int status)
{
    char clean[160];
    size_t i;

    for (i = 0; line[i] != '\0' && i < sizeof(clean) - 1; i++)
        clean[i] = (line[i] >= 32 && line[i] < 127) ? line[i] : '?';
    clean[i] = '\0';
    printf("[%s] \"%s\" -> %d\n", ip, clean, status);
}

static void handle_client(int fd, const char *client_ip)
{
    char request[BUF_SIZE + 1], path[2048];
    char method[16] = "", target[1024] = "", version[16] = "", extra[2];
    size_t used = 0;
    int complete = 0, parsed, method_end, target_end, head_only, plen, status;
    char *end, *query;

    /* Keep reading until the blank line that ends the request headers. */
    while (used < BUF_SIZE) {
        ssize_t n = recv(fd, request + used, BUF_SIZE - used, 0);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            break;                      /* closed, error or timeout */
        used += (size_t)n;
        request[used] = '\0';
        if (strstr(request, "\r\n\r\n") != NULL) {
            complete = 1;
            break;
        }
    }
    if (used == 0)
        return;                         /* connected but never sent data */

    /* Parse the first line only:  GET /index.html HTTP/1.1  */
    end = strstr(request, "\r\n");
    if (end != NULL)
        *end = '\0';
    parsed = sscanf(request, "%15s%n %1023s%n %15s %1s", method, &method_end,
                    target, &target_end, version, extra);
    head_only = (strcmp(method, "HEAD") == 0);

    if (!complete && used == BUF_SIZE) {
        status = send_error(fd, 431, "Request Header Fields Too Large",
                            "Request headers are limited to 8 KB.", "", head_only);
    } else if (!complete || parsed != 3 || target[0] != '/'
               || request[0] == ' ' || request[method_end] != ' ' || request[target_end] != ' '
               || strpbrk(request, "\r\n\t\v\f") != NULL
               || strncmp(version, "HTTP/", 5) != 0 || strlen(version) != 8
               || version[5] < '0' || version[5] > '9' || version[6] != '.'
               || version[7] < '0' || version[7] > '9') {
        status = send_error(fd, 400, "Bad Request",
                            "The request could not be understood.", "", head_only);
    } else if (strcmp(method, "GET") != 0 && !head_only) {
        status = send_error(fd, 405, "Method Not Allowed",
                            "This server only supports GET and HEAD.",
                            "Allow: GET, HEAD\r\n", 0);
    } else {
        query = strchr(target, '?');
        if (query != NULL)
            *query = '\0';              /* the log keeps the full line */
        /* Paths ending in a slash are served as index.html. */
        plen = snprintf(path, sizeof(path), "%s%s%s", web_root, target,
                        target[strlen(target) - 1] == '/' ? "index.html" : "");
        if (strstr(target, "..") != NULL) {
            status = send_error(fd, 403, "Forbidden",
                                "Paths containing '..' are not allowed.",
                                "", head_only);
        } else if (plen < 0 || plen >= (int)sizeof(path)) {
            status = send_error(fd, 400, "Bad Request",
                                "The requested path is too long.",
                                "", head_only);
        } else {
            status = send_file(fd, path, head_only);
        }
    }
    log_request(client_ip, request, status);
}

static long long monotonic_ms(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) < 0)
        return -1;
    return now.tv_sec * 1000LL + now.tv_nsec / 1000000;
}

/* Send our FIN before draining unread input. Use a single deadline so
 * a client trickling in body bytes cannot keep this child alive. */
static void close_gracefully(int fd)
{
    char sink[4096];
    struct pollfd input = { .fd = fd, .events = POLLIN };
    size_t remaining = DRAIN_BYTES;
    long long start = monotonic_ms();

    shutdown(fd, SHUT_WR);
    while (start >= 0 && remaining > 0) {
        long long now = monotonic_ms();
        long long wait_ms = DRAIN_MS - (now - start);
        if (now < 0 || wait_ms <= 0)
            break;
        int ready = poll(&input, 1, (int)wait_ms);
        if (ready < 0 && errno == EINTR)
            continue;
        if (ready <= 0)
            break;
        size_t limit = remaining < sizeof(sink) ? remaining : sizeof(sink);
        ssize_t n = recv(fd, sink, limit, MSG_DONTWAIT);
        if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK))
            continue;
        if (n <= 0)
            break;
        remaining -= (size_t)n;
    }
    close(fd);
}

int main(int argc, char *argv[])
{
    int port = DEFAULT_PORT;
    int server_fd, yes = 1;
    struct sockaddr_in addr;
    struct stat st;

    if (argc >= 2) {
        char *end;
        long p = strtol(argv[1], &end, 10);
        if (*end != '\0' || p < 1 || p > 65535) {
            fprintf(stderr, "Error: '%s' is not a valid port (use 1-65535).\n"
                            "Usage: %s [port] [web_root]\n", argv[1], argv[0]);
            return 1;
        }
        port = (int)p;
    }
    if (argc >= 3)
        web_root = argv[2];
    if (stat(web_root, &st) < 0 || !S_ISDIR(st.st_mode)) {
        fprintf(stderr, "Error: web root folder '%s' was not found.\n"
                        "Run the server from the project folder or pass the "
                        "folder as the second argument.\n", web_root);
        return 1;
    }

    setvbuf(stdout, NULL, _IOLBF, 0);   /* print each log line immediately  */
    signal(SIGPIPE, SIG_IGN);           /* a client that hangs up is not fatal */
    signal(SIGCHLD, SIG_IGN);           /* let the kernel clean up children */

    server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        perror("Error: socket() failed");
        return 1;
    }
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;                 /* IPv4 */
    addr.sin_addr.s_addr = htonl(INADDR_ANY);       /* any interface */
    addr.sin_port        = htons((unsigned short)port);

    if (bind(server_fd, (struct sockaddr *)&addr,
             sizeof(addr)) < 0) {
        if (errno == EADDRINUSE)
            fprintf(stderr, "Error: port %d is already in use.\n"
                            "Stop the other program or pick another port, "
                            "for example: %s %d\n", port, argv[0],
                            port < 65535 ? port + 1 : port - 1);
        else if (errno == EACCES)
            fprintf(stderr, "Error: no permission to use port %d "
                            "(ports below 1024 need root).\n", port);
        else
            perror("Error: bind() failed");
        close(server_fd);
        return 1;
    }
    if (listen(server_fd, BACKLOG) < 0) {
        perror("Error: listen() failed");
        close(server_fd);
        return 1;
    }

    printf("HTTP server listening on port %d, serving files from '%s/'\n",
           port, web_root);
    printf("Open http://localhost:%d/ in a browser. Press Ctrl+C to stop.\n",
           port);

    for (;;) {
        struct sockaddr_in client;
        socklen_t client_len = sizeof(client);
        int client_fd = accept(server_fd,
                               (struct sockaddr *)&client,
                               &client_len);
        pid_t pid;

        if (client_fd < 0) {
            if (errno != EINTR)
                perror("Warning: accept() failed");
            continue;
        }

        pid = fork();
        if (pid == 0) {                 /* child: serve this client */
            char ip[INET_ADDRSTRLEN] = "?";
            struct timeval tv = { RECV_TIMEOUT, 0 };

            close(server_fd);
            setsockopt(client_fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
            inet_ntop(AF_INET, &client.sin_addr, ip, sizeof(ip));
            handle_client(client_fd, ip);
            close_gracefully(client_fd);
            exit(0);
        }
        if (pid < 0)
            perror("Warning: fork() failed");
        close(client_fd);               /* parent: back to accept() */
    }
}

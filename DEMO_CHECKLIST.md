# Live demo after the explainer

## 1. Build and open the page

Run these commands from the project folder in your first Ubuntu/WSL terminal.

```bash
make clean && make
./http_server 8080 www
```

Open [http://localhost:8080/](http://localhost:8080/) in Chrome. Show the home page, its CSS, and the logo. Leave the server running.

## 2. Show the response codes

Run these requests in a second Ubuntu/WSL terminal in the same folder.

```bash
curl -i http://127.0.0.1:8080/
curl -I http://127.0.0.1:8080/about.html
curl -i http://127.0.0.1:8080/missing.html
curl -i -X POST --data 'demo body' http://127.0.0.1:8080/
curl -i --path-as-is http://127.0.0.1:8080/../notes.txt
printf 'HELLO\r\n\r\n' | nc -N -w 4 127.0.0.1 8080
```

Expect 200 with the page, 200 with HEAD headers, then 404, 405 with `Allow: GET, HEAD`, 403, and 400. Show the first terminal’s request log.

## 3. Show concurrent clients and a port conflict

```bash
seq 25 | xargs -P 25 -I '{}' curl -sS -o /dev/null -w '%{http_code}\n' http://127.0.0.1:8080/about.html | sort | uniq -c
./http_server 8080 www
echo $?
make test
```

Expect 25 responses with status 200. The second server reports that port 8080 is occupied and exits with code 1. The automated suite normally uses port 8099.

## 4. Follow the original capture

Open `capture/http_server_demo.pcapng` in Wireshark and apply this display filter.

```text
tcp.stream eq 8
```

Point out the handshake in 58–60, curl’s request in 61, the response headers in 63, the 881-byte HTML payload and FIN in 64, and the rest of the close in 65–67. Stop the demo server with Ctrl+C.

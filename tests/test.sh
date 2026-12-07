#!/bin/bash
# Automated checks for the five project requirements.  Usage: bash tests/test.sh
# Every test is one line that starts with "check": name, actual value, expected value.
cd "$(dirname "$0")/.." || exit 1
PORT=${HTTP_TEST_PORT:-8099}; BASE="http://127.0.0.1:$PORT"
LOG=${HTTP_TEST_LOG:-/tmp/http_server.log}; PASS=0; FAIL=0
check() { if [ "$2" = "$3" ]; then PASS=$((PASS+1)); echo "  PASS  $1"; else FAIL=$((FAIL+1)); echo "  FAIL  $1 (expected '$3', got '$2')"; fi; }
code()  { curl -s --noproxy '*' --max-time 6 -o /dev/null -w '%{http_code}' "$@"; }
ctype() { curl -s --max-time 6 -o /dev/null -w '%{content_type}' "$@"; }
raw()   { nc -N -w 4 127.0.0.1 $PORT; }                 # send stdin as raw bytes, print the reply
line1() { head -1 | tr -d '\r'; }                        # first line of a raw reply
yes_if() { "$@" > /dev/null 2>&1 && echo yes || echo no; }
raw_check() { python3 tests/raw_http.py "$PORT" "$1"; }

./http_server "$PORT" www > "$LOG" 2>&1 &
SERVER=$!
trap 'kill "$SERVER" 2>/dev/null; wait "$SERVER" 2>/dev/null' EXIT
for _ in {1..30}; do
    if ! kill -0 "$SERVER" 2>/dev/null; then cat "$LOG"; exit 1; fi
    if grep -q '^HTTP server listening' "$LOG"; then break; fi
    sleep 0.05
done

echo "R1  Starts and serves a page"
check "GET / returns 200"                  "$(code $BASE/)" 200
check "body of / is index.html"            "$(curl -s $BASE/ | grep -c 'It works')" 1

echo "R2  GET and HEAD, several file types"
check "index.html is text/html"            "$(ctype $BASE/index.html)" text/html
check "style.css is text/css"              "$(ctype $BASE/style.css)" text/css
check "notes.txt is text/plain"            "$(ctype $BASE/notes.txt)" text/plain
check "logo.png is image/png"              "$(ctype $BASE/logo.png)" image/png
check "logo.png bytes are identical"       "$(curl -s $BASE/logo.png | cmp -s - www/logo.png && echo same)" same
check "HEAD / returns 200"                 "$(printf 'HEAD / HTTP/1.1\r\nHost: t\r\n\r\n' | raw | line1)" "HTTP/1.1 200 OK"
check "HEAD / sends no body"               "$(raw_check head)" 0
check "HEAD Content-Length = file size"    "$(curl -sI $BASE/ | tr -d '\r' | awk -F': ' 'tolower($1)=="content-length"{print $2}')" "$(wc -c < www/index.html)"
check "GET / body = file size"             "$(curl -s "$BASE/" | wc -c)" "$(wc -c < www/index.html)"

echo "R3  HTTP error answers"
check "missing file returns 404"           "$(code $BASE/missing.html)" 404
check "POST returns 405"                   "$(code -X POST $BASE/)" 405
check "405 carries Allow header"           "$(curl -si -X POST $BASE/ | tr -d '\r' | grep -c '^Allow: GET, HEAD$')" 1
check "PROPFIND (long method) returns 405" "$(code -X PROPFIND $BASE/)" 405
check "POST with 100 KB body gets 405"      "$(head -c 100000 /dev/zero | code -H 'Expect:' --data-binary @- "$BASE/")" 405
check "POST with body is not reset"         "$(head -c 100000 /dev/zero | curl -s -o /dev/null -H 'Expect:' --data-binary @- "$BASE/"; echo $?)" 0
check "POST body in pieces after FIN gets an intact 405" "$(raw_check fragmented-post)" yes
check "POST drain has one deadline even with continuing input" "$(raw_check deadline)" yes
check "path traversal returns 403"          "$(code --path-as-is "$BASE/../notes.txt")" 403
check "garbage request returns 400"        "$(printf 'HELLO\r\n\r\n' | raw | line1)" "HTTP/1.1 400 Bad Request"
check "request split over lines is 400"    "$(printf 'GET\r\n/\r\nHTTP/1.1\r\n\r\n' | raw | line1)" "HTTP/1.1 400 Bad Request"
check "bare LF inside request line is 400" "$(printf 'GET\n/ HTTP/1.1\r\n\r\n' | raw | line1)" "HTTP/1.1 400 Bad Request"
check "extra word on request line is 400"  "$(printf 'GET / HTTP/1.1 extra\r\n\r\n' | raw | line1)" "HTTP/1.1 400 Bad Request"
check "headers without blank line are 400" "$(printf 'GET / HTTP/1.1\r\nHost: t\r\n' | raw | line1)" "HTTP/1.1 400 Bad Request"
check "complete headers of exactly 8 KB are accepted" "$(raw_check exact-limit)" 200
check "headers over 8 KB return 431"       "$({ printf 'GET / HTTP/1.1\r\nX-Big: '; head -c 9000 /dev/zero | tr '\0' a; printf '\r\n\r\n'; } | raw | line1)" "HTTP/1.1 431 Request Header Fields Too Large"

echo "R4  Concurrent clients, local and network"
( sleep 4 | nc 127.0.0.1 $PORT > /dev/null ) &          # a client that connects and stays silent
sleep 0.3
check "answers while another client is idle" "$(code --max-time 2 $BASE/)" 200
check "25 parallel requests all get 200"   "$(for i in $(seq 1 25); do code $BASE/about.html & done | grep -o 200 | wc -l)" 25
IP=$(hostname -I | awk '{print $1}')
check "reachable on network address $IP"   "$(code http://$IP:$PORT/)" 200

echo "R5  Start-up faults and request log"
check "port in use is reported"            "$(./http_server $PORT www 2>&1 | grep -c 'already in use')" 1
check "port in use exits with code 1"      "$(./http_server $PORT www > /dev/null 2>&1; echo $?)" 1
check "port 65535 never suggests 65536"    "$(nc -l 65535 > /dev/null 2>&1 & sleep 0.3; ./http_server 65535 www 2>&1 | grep -c 65536; kill $! 2>/dev/null)" 0
check "invalid port is reported"           "$(./http_server abc 2>&1 | grep -c 'not a valid port')" 1
check "missing web root is reported"       "$(./http_server 8098 nofolder 2>&1 | grep -c 'was not found')" 1
check "log has IP, request line, status"   "$(yes_if grep -qx '\[127\.0\.0\.1\] "GET /index\.html HTTP/1\.1" -> 200' "$LOG")" yes
check "log records errors too"             "$(yes_if grep -qx '\[127\.0\.0\.1\] "GET /missing\.html HTTP/1\.1" -> 404' "$LOG")" yes
check "log keeps the ?query string"        "$(code "$BASE/notes.txt?x=1"; yes_if grep -q '"GET /notes.txt?x=1 HTTP/1.1" -> 200' "$LOG")" 200yes

echo; echo "Server log (first lines):"; sed 's/^/  /' "$LOG" | head -6
echo; echo "$PASS passed, $FAIL failed"; [ $FAIL -eq 0 ]

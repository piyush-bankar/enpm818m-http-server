CC     = gcc
CFLAGS = -Wall -Wextra -O2

http_server: src/http_server.c
	$(CC) $(CFLAGS) -o $@ $<

run: http_server
	./http_server 8080 www

test: http_server
	bash tests/test.sh

clean:
	rm -f http_server

.PHONY: run test clean

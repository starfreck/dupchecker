CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra -std=c99

all: twincheck

twincheck: twincheck.c
	$(CC) $(CFLAGS) -o twincheck twincheck.c

clean:
	rm -f twincheck twincheck.exe

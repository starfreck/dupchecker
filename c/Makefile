CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra -std=c99

all: dupcheck

dupcheck: dupcheck.c
	$(CC) $(CFLAGS) -o dupcheck dupcheck.c

clean:
	rm -f dupcheck dupcheck.exe

CC ?= gcc
CFLAGS ?= -O2 -Wall -Wextra

all: attempt_write attempt_discard

attempt_write: attempt_write.c
	$(CC) $(CFLAGS) -o $@ $<

attempt_discard: attempt_discard.c
	$(CC) $(CFLAGS) -o $@ $<

clean:
	rm -f attempt_write attempt_discard

CC      := gcc
CFLAGS  := -Wall -g -Werror -Wno-error=unused-variable

.PHONY: all clean 

all: server subscriber

server: server.c
	$(CC) $(CFLAGS) -o $@ $<

subscriber: subscriber.c
	$(CC) $(CFLAGS) -o $@ $<

clean:
	rm -f server subscriber *.o

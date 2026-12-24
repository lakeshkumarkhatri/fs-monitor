CC = gcc
CFLAGS = -Wall -Wextra -Wpedantic -std=c11 -g
LDLIBS = -lcrypto
THREAD_FLAGS = -pthread

all: fsmonitor process_demo thread_demo mutex_demo

fsmonitor: src/main.c
	$(CC) $(CFLAGS) $(THREAD_FLAGS) src/main.c -o fsmonitor $(LDLIBS)

process_demo: src/process_demo.c
	$(CC) $(CFLAGS) src/process_demo.c -o process_demo

thread_demo: src/thread_demo.c
	$(CC) $(CFLAGS) src/thread_demo.c -o thread_demo $(THREAD_FLAGS)

mutex_demo: src/mutex_demo.c
	$(CC) $(CFLAGS) src/mutex_demo.c -o mutex_demo $(THREAD_FLAGS)

clean:
	rm -f fsmonitor process_demo thread_demo mutex_demo

.PHONY: all clean

# C Complier
CC = gcc

# C Complier Flags
CFLAGS = -Wall -g

# Linker Driver Flags
LDFLAGS = -pthread

# Targets
TARGETS = epoll_server epoll_client

# sources, objects
SRCS = $(wildcard *.c)
OBJS = $(patsubst %.c, %.o, $(SRCS))

all: $(TARGETS)

$(TARGETS): %: %.o
	$(CC) $^ -o $@ $(LDFLAGS)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

.PHONY: clean
clean:
	rm -f *.o $(TARGETS)
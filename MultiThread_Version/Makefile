# 编译器
CC = gcc

# 编辑选项
CFLAGS = -Wall -g

# 链接选项
LDFLAGS = -pthread

# 最终目标
TARGETS = net_server net_client

# 自动获取
SRCS = $(wildcard *.c)
OBJS = $(patsubst %.c, %.o, $(SRCS))

all: $(TARGETS)

$(TARGETS): %: %.o
	$(CC) $^ -o $@ $(LDFLAGS)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

.PHONY: clean
clean:
	rm -f $(OBJS) $(TARGETS)
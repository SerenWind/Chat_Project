#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/epoll.h>
#include <fcntl.h>
#include <stdbool.h>
#include <errno.h>

#define MAX_EVENTS 1024
#define MAX_CLIENTS 100

// 通信协议
typedef struct 
{
    char sender_id;
    int msg_len;
    char content[1024];
} ChatPacket;

// 单线程专属：为每个客户端维护一个独立的数据仓库
typedef struct
{
    int fd;
    char id;    // 客户端的ID
    char buffer[sizeof(ChatPacket)];
    int current_len;
} ClientBuffer;

static int client_fds[MAX_CLIENTS];
static int client_count = 0;
bool id_used[26] = {false};
ClientBuffer client_bufs[MAX_CLIENTS];

// 设置非阻塞
int set_nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

// 分配ID
char allocate_id() {
    char my_id = '?';
    for (int i = 0; i < 26; i++) {
        if (('A' + i) == 'S') continue;
        if (!id_used[i]) {
            my_id = 'A' + i;
            id_used[i] = true;
            break;
        }
    }
    return my_id;
}

// 群发广播
void broadcast(ChatPacket *pkt, int exclude_fd) {
    for (int i = 0; i < client_count; i++) {
        if (client_fds[i] != exclude_fd) {
            send(client_fds[i], pkt, sizeof(ChatPacket), MSG_NOSIGNAL);
        }
    }
}

int main(int argc, char *argv[]) {
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    set_nonblocking(server_fd);

    struct sockaddr_in server_add;
    memset(&server_add, 0, sizeof(server_add));
    server_add.sin_family = AF_INET;
    server_add.sin_port = htons(8080);
    server_add.sin_addr.s_addr = INADDR_ANY;

    if (bind(server_fd, (struct sockaddr*)&server_add, sizeof(server_add)) == -1) {
        perror("bind failed!");
        exit(EXIT_FAILURE);
    }

    if (listen(server_fd, 5) == -1) {
        perror("listen failed!");
        exit(EXIT_FAILURE);
    }

    printf("【Epoll服务端】监听 8080 端口...\n");

    // ==========epoll核心骨架==========
    int epfd = epoll_create1(0);
    if (epfd == -1) {
        perror("epoll_create1: create failed!");
        exit(EXIT_FAILURE);
    }

    struct epoll_event ev, events[MAX_EVENTS];
    memset(&ev, 0, sizeof(ev));
    memset(events, 0, sizeof(events));
    ev.events = EPOLLIN;
    ev.data.fd = server_fd;
    if (epoll_ctl(epfd, EPOLL_CTL_ADD, server_fd, &ev) == -1) {
        perror("epoll_ctl: add server_fd failed!");
        exit(EXIT_FAILURE);
    }

    while (1) {
        int nfds = epoll_wait(epfd, events, MAX_EVENTS, -1);
        if (nfds == -1) {
            perror("epoll_wait: wait failed!");
            exit(EXIT_FAILURE);
        }

        printf("有动静了，事件数量：%d\n", nfds);

        for (int i = 0; i < nfds; i++) {
            int current_fd = events[i].data.fd;

            // ================= 情况 A：有新连接 =================
            if (current_fd == server_fd) {
                // 接受新连接，并设为非阻塞
                int client_fd = accept(server_fd, NULL, NULL);
                set_nonblocking(client_fd);

                // 分配一个唯一的 ID
                char my_id = allocate_id();
                printf("【新连接】分配ID:[%c]，当前人数:%d\n", my_id, client_count + 1);

                // 把客户端的信息存进全局数组和专属仓库
                client_fds[client_count] = client_fd;
                client_bufs[client_count].fd = client_fd;
                client_bufs[client_count].id = my_id;
                client_bufs[client_count].current_len = 0;
                client_count++;

                // 新客户端的 fd 也加入 epoll 的监控雷达
                ev.events = EPOLLIN;
                ev.data.fd = client_fd;
                epoll_ctl(epfd, EPOLL_CTL_ADD, client_fd, &ev);

                // 把分配的 ID 发给客户端
                send(client_fd, &my_id, sizeof(my_id), MSG_NOSIGNAL);

                // 广播上线通知
                ChatPacket sys_pkt;
                memset(&sys_pkt, 0, sizeof(sys_pkt));
                sys_pkt.sender_id = 'S';
                snprintf(sys_pkt.content, sizeof(sys_pkt.content), "欢迎客户端[%c]入群！", my_id);
                sys_pkt.msg_len = strlen(sys_pkt.content);
                
                broadcast(&sys_pkt, -1);    // -1 表示不排除任何人
            } else {
                // 找到这个 fd 在仓库数组里的下标
                int idx = -1;
                for (int j = 0; j < client_count; j++) {
                    if (client_bufs[j].fd == current_fd) { 
                        idx = j; 
                        break; 
                    }
                }
                if (idx == -1) continue;    // 找不到就不管

                // 接收数据，直接追加到该客户端专属的仓库里
                int n = recv(current_fd, client_bufs[idx].buffer + client_bufs[idx].current_len, 
                             sizeof(ChatPacket) - client_bufs[idx].current_len, 0);

                if (n > 0) {
                    client_bufs[idx].current_len += n;

                    // 核心：如果仓库攒满了一个完整的结构体
                    if (client_bufs[idx].current_len == sizeof(ChatPacket)) {
                        ChatPacket *pkt = (ChatPacket*)client_bufs[idx].buffer;
                        printf("收到客户端[%c]的消息: %s\n", pkt->sender_id, pkt->content);

                        // 群发广播
                        broadcast(pkt, current_fd);
                        
                        // 清空仓库，准备接收下一个包
                        client_bufs[idx].current_len = 0;
                    }
                } 
                // 处理断开连接
                // n == 0 说明正常断开；n < 0 且错误码不是 EAGAIN 说明发生异常
                else if (n == 0 || (n < 0 && errno != EAGAIN)) {
                    printf("【断开】客户端[%c] fd:%d 下线\n", client_bufs[idx].id, current_fd);
                    
                    // 广播下线通知
                    ChatPacket sys_pkt;
                    memset(&sys_pkt, 0, sizeof(sys_pkt));
                    sys_pkt.sender_id = 'S';
                    snprintf(sys_pkt.content, sizeof(sys_pkt.content), "用户[%c] 已离开群聊。", client_bufs[idx].id);
                    sys_pkt.msg_len = strlen(sys_pkt.content);
                    broadcast(&sys_pkt, current_fd);

                    // 从 epoll 中移除并关闭
                    epoll_ctl(epfd, EPOLL_CTL_DEL, current_fd, NULL);
                    close(current_fd);

                    // 回收 ID
                    id_used[client_bufs[idx].id - 'A'] = false;

                    // 从数组中安全地踢掉他 (把最后一个移过来覆盖)
                    client_fds[idx] = client_fds[client_count - 1];
                    client_bufs[idx] = client_bufs[client_count - 1];
                    client_count--;
                    printf("当前在线人数：%d\n", client_count);
                }
            }
        }
    }
    return 0;
}
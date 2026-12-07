#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <stdbool.h>

#define MAX_CLIENT_COUNT 100

int client_fds[MAX_CLIENT_COUNT];
int client_count = 0;
bool id_used[26] = {false};
pthread_mutex_t fd_mutex = PTHREAD_MUTEX_INITIALIZER;

// 连接的客户端的信息
struct client_info
{
    int fd;
    struct sockaddr_in addr;
};

// 通信包
typedef struct
{
    char sender_id;
    int msg_len;
    char content[1024];
} ChatPacket;

void* handle_client(void *arg) {
    struct client_info *info = (struct client_info*)arg;
    int client_fd = info->fd;
    struct sockaddr_in client_addr = info->addr;
    free(info);

    char ip_str[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &client_addr.sin_addr, ip_str, sizeof(ip_str));
    int port = ntohs(client_addr.sin_port);

    pthread_mutex_lock(&fd_mutex);
    
    // 判断服务器是否接满了
    if (client_count >= MAX_CLIENT_COUNT) {
        pthread_mutex_unlock(&fd_mutex);
        printf("服务器已满，拒绝新连接！[IP:%s]\n", ip_str);
        close(client_fd);
        return NULL;
    }
    
    // 找空闲ID
    char my_id = '?';
    for (int i = 0; i < 26; i++) {
        if (('A' + i) == 'S') {
            continue;   // ID为‘S’（system）表示系统信息
        }
        if (!id_used[i]) {
            my_id = 'A' + i;
            id_used[i] = true;  // 标记占用
            break;
        }
    }
    
    // 无空闲ID了
    if (my_id == '?') {
        pthread_mutex_unlock(&fd_mutex);
        printf("无空闲ID，拒绝连接！\n");
        close(client_fd);
        return NULL;
    }

    client_fds[client_count] = client_fd;
    client_count++;
    printf("【新连接】客户端[IP:%s Port:%d]，分配ID：[%c]，已上线。\n当前在线人数：%d\n", ip_str, port, my_id, client_count);
    pthread_mutex_unlock(&fd_mutex);
    send(client_fd, &my_id, sizeof(my_id), MSG_NOSIGNAL);   // 将分配的ID发送给客户端
    
    // 上线播报
    ChatPacket sys_pkt;
    memset(&sys_pkt, 0, sizeof(sys_pkt));
    sys_pkt.sender_id = 'S';
    snprintf(sys_pkt.content, sizeof(sys_pkt.content), "欢迎客户端[%c]入群！", my_id);
    sys_pkt.msg_len = strlen(sys_pkt.content);

    pthread_mutex_lock(&fd_mutex);
    for (int i = 0; i < client_count; i++) {
        send(client_fds[i], &sys_pkt, sizeof(sys_pkt), MSG_NOSIGNAL);
    }
    pthread_mutex_unlock(&fd_mutex);

    // 准备客户信息
    ChatPacket pkt;
    while (1) {
        memset(&pkt, 0, sizeof(pkt));
        int total_read = 0;
        int n;

        // 死循环读满一个完整的结构体
        while (total_read < sizeof(ChatPacket)) {
            n = recv(client_fd, (char*)&pkt + total_read, sizeof(ChatPacket) - total_read, 0);
            if (n <= 0) {
                break;
            }
            total_read += n;
        }

        // 完整读满了一个包，再进行广播
        if (total_read == sizeof(ChatPacket)) {
            printf("收到客户端[%c]的信息：%s\n", pkt.sender_id, pkt.content);
            
            pthread_mutex_lock(&fd_mutex);
            for (int i = 0; i < client_count; i++) {
                if (client_fds[i] != client_fd) {
                    send(client_fds[i], &pkt, sizeof(pkt), MSG_NOSIGNAL);
                }
            }
            pthread_mutex_unlock(&fd_mutex);
        } else {
            break; 
        }
    }

    printf("【断开】客户端[IP:%s Port:%d]，ID：%c，已下线\n", ip_str, port, my_id);

    // 客户端断开，服务端资源回收
    pthread_mutex_lock(&fd_mutex);
    id_used[my_id - 'A'] = false;
    for (int i = 0; i < client_count; i++) {
        if (client_fds[i] == client_fd) {
            client_fds[i] = client_fds[client_count - 1];
            client_count--;
            break;
        }
    }
    
    printf("当前在线人数：%d\n", client_count);
    
    // 系统信息，下线播报
    memset(&sys_pkt, 0, sizeof(sys_pkt));
    sys_pkt.sender_id = 'S';
    snprintf(sys_pkt.content, sizeof(sys_pkt.content), "用户 [%c] 已离开群聊。", my_id);
    sys_pkt.msg_len = strlen(sys_pkt.content);

    for (int i = 0; i < client_count; i++) {
        send(client_fds[i], &sys_pkt, sizeof(sys_pkt), MSG_NOSIGNAL);
    }
    
    pthread_mutex_unlock(&fd_mutex);

    close(client_fd);
    return NULL;
}

int main(int argc, char *argv[]) {
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd == -1) {
        perror("socket失败");
        exit(1);
    }

    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in server_addr;
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(8080);
    server_addr.sin_addr.s_addr = INADDR_ANY;

    if (bind(server_fd, (struct sockaddr*)&server_addr, sizeof(server_addr)) == -1) {
        perror("bind绑定失败！");
        exit(1);
    }

    if (listen(server_fd, 5) == -1){
        perror("listen监听失败！");
        exit(1);
    }
    printf("server服务器监听开始...\n");

    while (1) {
        struct sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr); 

        int client_fd = accept(server_fd, (struct sockaddr*)&client_addr, &client_len);
        if (client_fd == -1) continue;

        struct client_info *info = malloc(sizeof(struct client_info));
        info->fd = client_fd;
        info->addr = client_addr;

        pthread_t tid;
        pthread_create(&tid, NULL, handle_client, info);
        pthread_detach(tid);
    }

    return 0;
}
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <pthread.h>

char my_id = '?';

typedef struct
{
    char sender_id;
    int msg_len;
    char content[1024];
} ChatPacket;

void* recv_read(void *arg) {
    int fd = *(int*)arg;
    
    // 准备接收包
    ChatPacket pkt;
    while (1) {
        memset(&pkt, 0 , sizeof(pkt));
        int total_read = 0;
        int n;

        // 用死循环读满一个完整的结构体，防半包/粘包
        while (total_read < sizeof(ChatPacket)) {
            n = recv(fd, (char*)&pkt + total_read, sizeof(ChatPacket) - total_read, 0);
            if (n <= 0) {
                break;
            }
            total_read += n;
        }

        // 读满了一个完整的包，才进行打印
        if (total_read == sizeof(ChatPacket)) {
            printf("\r\033[K");

            // 判断系统信息
            if (pkt.sender_id == 'S') {
                printf("【系统通知】：%s\n", pkt.content);
            } else {
                printf("客户端[%c]：%s\n", pkt.sender_id, pkt.content);
            }

            printf("输入发送的消息(quit退出)：");
            fflush(stdout);
        } else {
            printf("\r\033[K");
            printf("与服务器的连接断开，客户端自动退出。\n");
            _exit(0);
        }
    }
    return NULL;
}

int main() {
    int client_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (client_fd == -1) {
        perror("socket创建失败");
        exit(1);
    }

    struct sockaddr_in server_addr;
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(8080);
    inet_pton(AF_INET, "127.0.0.1", &server_addr.sin_addr);

    if (connect(client_fd, (struct sockaddr*)&server_addr, sizeof(server_addr)) == -1) {
        perror("连接服务端失败");
        exit(1);
    }
    printf("已连接到服务端！\n");

    // 接受服务端分配的ID
    recv(client_fd, &my_id, sizeof(my_id), 0);
    printf("专属聊天ID：[%c]\n", my_id);

    pthread_t tid;
    pthread_create(&tid, NULL, recv_read, &client_fd);
    pthread_detach(tid);
 
    char write_buffer[1024];
    ChatPacket pkt;
    while (1) {
        memset(write_buffer, 0, sizeof(write_buffer));
        memset(&pkt, 0, sizeof(pkt));
        printf("输入发送的消息(quit退出)：");
        fflush(stdout);
        if (fgets(write_buffer, sizeof(write_buffer), stdin) == NULL) {
            break;
        }
        write_buffer[strcspn(write_buffer, "\n")] = '\0';
        if (strlen(write_buffer) == 0) {
            printf("\033[A\r\033[K");  
            continue; 
        }
        if (strncmp(write_buffer, "quit", 4) == 0) {
            break;
        }

        // 准备发送包
        pkt.sender_id = my_id;
        strncpy(pkt.content, write_buffer, sizeof(pkt.content) - 1);
        pkt.msg_len = strlen(pkt.content);

        send(client_fd, &pkt, sizeof(pkt), MSG_NOSIGNAL);
    }

    shutdown(client_fd, SHUT_RDWR); 
    close(client_fd);
    return 0;
}
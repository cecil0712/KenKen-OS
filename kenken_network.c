#include <unistd.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <errno.h>
#include "kenken.h"

int network_connect(const char *ip_address, int port) {
    int sock_fd; struct sockaddr_in serv_addr;
    if ((sock_fd = socket(AF_INET, SOCK_STREAM, 0)) < 0) return -1;
    serv_addr.sin_family = AF_INET; serv_addr.sin_port = htons(port);
    if (inet_pton(AF_INET, ip_address, &serv_addr.sin_addr) <= 0) { close(sock_fd); return -1; }
    if (connect(sock_fd, (struct sockaddr *)&serv_addr, sizeof(serv_addr)) < 0) { close(sock_fd); return -1; }
    int flags = fcntl(sock_fd, F_GETFL, 0); fcntl(sock_fd, F_SETFL, flags | O_NONBLOCK);
    return sock_fd;
}

int network_send(int sock_fd, NetPacket *pkt) {
    ssize_t total_sent = 0; size_t to_send = sizeof(NetPacket); char *ptr = (char *)pkt;
    while (total_sent < to_send) {
        ssize_t sent = send(sock_fd, ptr + total_sent, to_send - total_sent, 0);
        if (sent <= 0) { if (errno == EAGAIN || errno == EWOULDBLOCK) continue; return -1; }
        total_sent += sent;
    }
    return (int)total_sent;
}

int network_receive(int sock_fd, NetPacket *pkt) {
    ssize_t valread = recv(sock_fd, pkt, sizeof(NetPacket), 0);
    if (valread == sizeof(NetPacket)) return 1;
    if (valread == 0) return -1;
    if (valread < 0) { if (errno == EAGAIN || errno == EWOULDBLOCK) return 0; return -1; }
    return 0;
}

void network_close(int sock_fd) { if (sock_fd >= 0) close(sock_fd); }

char* network_discover_lan_server() {
    static char server_ip[INET_ADDRSTRLEN] = ""; int sock;
    if ((sock = socket(AF_INET, SOCK_DGRAM, 0)) < 0) return NULL;
    int broadcast = 1; if (setsockopt(sock, SOL_SOCKET, SO_BROADCAST, &broadcast, sizeof(broadcast)) < 0) { close(sock); return NULL; }
    struct sockaddr_in broadcast_addr; memset(&broadcast_addr, 0, sizeof(broadcast_addr));
    broadcast_addr.sin_family = AF_INET; broadcast_addr.sin_port = htons(8889); broadcast_addr.sin_addr.s_addr = inet_addr("255.255.255.255");
    const char *ping_msg = "KENKEN_PING"; if (sendto(sock, ping_msg, strlen(ping_msg), 0, (struct sockaddr*)&broadcast_addr, sizeof(broadcast_addr)) < 0) { close(sock); return NULL; }
    struct timeval tv; tv.tv_sec = 1; tv.tv_usec = 500000; fd_set readfds; FD_ZERO(&readfds); FD_SET(sock, &readfds);
    if (select(sock + 1, &readfds, NULL, NULL, &tv) > 0) {
        struct sockaddr_in server_addr; socklen_t addr_len = sizeof(server_addr); char buffer[256];
        int n = recvfrom(sock, buffer, 255, 0, (struct sockaddr*)&server_addr, &addr_len);
        if (n > 0) { buffer[n] = '\0'; if (strcmp(buffer, "KENKEN_PONG") == 0) { strcpy(server_ip, inet_ntoa(server_addr.sin_addr)); close(sock); return server_ip; } }
    }
    close(sock); return NULL;
}
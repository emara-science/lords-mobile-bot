#include "connection.h"
#include <errno.h>

int set_nonblocking(Connection *conn)
{
#ifdef _WIN32
    u_long mode = 1;
    return ioctlsocket(conn->sock, FIONBIO, &mode);
#else
    int flags = fcntl(conn->sock, F_GETFL, 0);
    if (flags < 0) return -1;

    return fcntl(conn->sock, F_SETFL, flags | O_NONBLOCK);
#endif
}

int connect_server(const char *ip, unsigned short port)
{
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        perror("socket");
        return -1;
    }

    struct sockaddr_in serv_addr;
    memset(&serv_addr, 0, sizeof(serv_addr));

    serv_addr.sin_family = AF_INET;
    serv_addr.sin_port = htons(port);

    if (inet_pton(AF_INET, ip, &serv_addr.sin_addr) <= 0) {
        perror("inet_pton");
        close_socket(sock);
        return -1;
    }

    if (connect(sock, (struct sockaddr *)&serv_addr, sizeof(serv_addr)) < 0) {
        perror("connect");
        close_socket(sock);
        return -1;
    }

    return sock;
}

bool send_packet(Connection *conn, bool enc)
{
    size_t sent_total = 0;
    unsigned int wait_count = 0;

    if (conn == NULL || conn->sock < 0 || conn->size < 4 || conn->size > sizeof(conn->data))
        return false;

    if (enc) {
        EncryptData(conn->data + 4, conn->size - 4,
                    conn->data + 4, ENCRYPTION_KEY);
    }

    while (sent_total < conn->size) {
        int sent = send(conn->sock,
                        (const char *)conn->data + sent_total,
                        (int)((size_t)conn->size - sent_total), 0);
        if (sent > 0) {
            sent_total += (size_t)sent;
            wait_count = 0;
            continue;
        }

        if (sent == 0)
            return false;

#ifdef _WIN32
        if (WSAGetLastError() != WSAEWOULDBLOCK)
            return false;
#else
        if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
            return false;
#endif

        if (++wait_count > 5000)
            return false;

        {
            fd_set writable;
            struct timeval timeout;
            FD_ZERO(&writable);
            FD_SET(conn->sock, &writable);
            timeout.tv_sec = 0;
            timeout.tv_usec = 1000;

#ifdef _WIN32
            if (select(0, NULL, &writable, NULL, &timeout) < 0)
                return false;
#else
            if (select(conn->sock + 1, NULL, &writable, NULL, &timeout) < 0) {
                if (errno == EINTR)
                    continue;
                return false;
            }
#endif
        }
    }

    return true;
}

void disconnect(Connection *c)
{
    if (c->sock >= 0)
        close_socket(c->sock);
        c->sock = -1;
}


void reset_connection(Connection *c)
{
    c->sock = -1;
    
    memset(&c, 0, sizeof(c));
}
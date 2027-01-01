/* The few things of Windows that are needed, to build without its headers. */
#ifndef XL_WINDOWS_H
#define XL_WINDOWS_H

#include <stdint.h>

typedef uintptr_t SOCKET;
typedef unsigned long u_long;
typedef unsigned long DWORD;
typedef void *HANDLE;

#define INVALID_SOCKET (~(SOCKET)0)
#define AF_INET 2
#define SOCK_STREAM 1
#define SOCK_DGRAM 2
#define IPPROTO_IP 0
#define IP_MULTICAST_IF 9
#define SOL_SOCKET 0xffff
#define SO_BROADCAST 0x0020
#define SO_RCVBUF 0x1002

struct in_addr {
    uint32_t s_addr;
};

struct sockaddr {
    uint16_t sa_family;
    char sa_data[14];
};

struct sockaddr_in {
    int16_t sin_family;
    uint16_t sin_port;
    struct in_addr sin_addr;
    char sin_zero[8];
};

typedef struct WSADATA {
    uint8_t bytes[512];
} WSADATA;

#define XL_FROM_WINDOWS __declspec(dllimport)

XL_FROM_WINDOWS int WSAStartup(uint16_t version, WSADATA *data);
XL_FROM_WINDOWS int WSAIoctl(SOCKET socket, DWORD code, void *in, DWORD in_size, void *out, DWORD out_size, DWORD *size,
                             void *later, void *done);
XL_FROM_WINDOWS SOCKET socket(int family, int type, int protocol);
XL_FROM_WINDOWS int closesocket(SOCKET socket);
XL_FROM_WINDOWS int ioctlsocket(SOCKET socket, long command, u_long *value);
XL_FROM_WINDOWS int setsockopt(SOCKET socket, int level, int name, const char *value, int size);
XL_FROM_WINDOWS int bind(SOCKET socket, const struct sockaddr *address, int size);
XL_FROM_WINDOWS int connect(SOCKET socket, const struct sockaddr *address, int size);
XL_FROM_WINDOWS int getsockname(SOCKET socket, struct sockaddr *address, int *size);
XL_FROM_WINDOWS int WSAGetLastError(void);
XL_FROM_WINDOWS int recvfrom(SOCKET socket, char *bytes, int size, int flags, struct sockaddr *from, int *from_size);
XL_FROM_WINDOWS int sendto(SOCKET socket, const char *bytes, int size, int flags, const struct sockaddr *to, int to_size);
XL_FROM_WINDOWS int send(SOCKET socket, const char *bytes, int size, int flags);
XL_FROM_WINDOWS int recv(SOCKET socket, char *bytes, int size, int flags);
XL_FROM_WINDOWS uint16_t htons(uint16_t value);
XL_FROM_WINDOWS uint16_t ntohs(uint16_t value);

XL_FROM_WINDOWS uint64_t GetTickCount64(void);
XL_FROM_WINDOWS long BCryptGenRandom(void *algorithm, unsigned char *out, unsigned long size, unsigned long flags);

#endif

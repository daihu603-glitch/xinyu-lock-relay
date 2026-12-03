#pragma once
#include <stdint.h>

typedef uint32_t socklen_t;
struct sockaddr { uint16_t sa_family; };
struct sockaddr_storage { uint16_t ss_family; uint8_t data[126]; };
struct in_addr { uint32_t s_addr; };
struct sockaddr_in { uint16_t sin_family; struct in_addr sin_addr; };
struct in6_addr { uint8_t s6_addr[16]; };
struct sockaddr_in6 { uint16_t sin6_family; struct in6_addr sin6_addr; };

#define AF_INET 2
#define AF_INET6 10
#define IN6_IS_ADDR_V4MAPPED(address) 0

int getsockname(int socket, struct sockaddr *address, socklen_t *size);
uint32_t inet_addr(const char *address);

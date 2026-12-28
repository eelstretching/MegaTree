#pragma once
#include <stdint.h>
#include <stdio.h>
typedef struct { uint32_t addr; } ip_addr_t;
typedef int8_t err_t;
typedef uint8_t u8_t;
typedef uint16_t u16_t;
typedef uint32_t u32_t;
#define ERR_OK 0
#define ERR_MEM -1
#define ERR_INPROGRESS -5
#define ERR_ARG -16
static inline int ipaddr_aton(const char* s, ip_addr_t* ip) {
    unsigned a, b, c, d;
    if (sscanf(s, "%u.%u.%u.%u", &a, &b, &c, &d) != 4) return 0;
    ip->addr = a | b << 8 | c << 16 | d << 24;
    return 1;
}

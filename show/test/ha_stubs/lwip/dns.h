#pragma once
#include "lwip/ip_addr.h"
typedef void (*dns_found_callback)(const char*, const ip_addr_t*, void*);
err_t dns_gethostbyname(const char* name, ip_addr_t* addr, dns_found_callback cb, void* arg);

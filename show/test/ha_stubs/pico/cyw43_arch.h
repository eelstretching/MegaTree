#pragma once
#include <stdint.h>
#define CYW43_ITF_STA 0
struct fake_netif { uint8_t hwaddr[6]; };
struct fake_cyw43 { fake_netif netif[1]; };
extern fake_cyw43 cyw43_state;

#pragma once
#include <stdint.h>
#define count_of(a) (sizeof(a) / sizeof((a)[0]))
extern uint64_t fakeNowUs;
static inline uint64_t time_us_64() { return fakeNowUs; }

/* The few kernel functions that sample_clock.h needs, for a normal program */
#ifndef KERNEL_H
#define KERNEL_H
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
typedef int64_t s64;
typedef uint64_t u64;
typedef int32_t s32;
typedef uint32_t u32;
#define S64_MAX INT64_MAX
#define NSEC_PER_SEC 1000000000L
#define abs(v) llabs(v)
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define clamp(v, lo, hi) min(max(v, lo), hi)
static inline s64 div_s64(s64 a, s32 b) { return a / b; }
static inline u64 div_u64(u64 a, u32 b) { return a / b; }
#endif

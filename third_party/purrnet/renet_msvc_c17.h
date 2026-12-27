#pragma once

/* MSVC x86 C17 compatibility header for vendored PurrNet Cheetah C sources.
 * Force-included via /FI so upstream PurrNet files stay completely unmodified.
 */
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#ifndef _WINSOCK_DEPRECATED_NO_WARNINGS
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#if defined(_MSC_VER)
#pragma warning(disable: 4068) /* unknown pragma STDC */

#include <intrin.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#ifndef _Thread_local
#define _Thread_local __declspec(thread)
#endif
#ifndef __attribute__
#define __attribute__(x)
#endif
#ifndef __builtin_expect
#define __builtin_expect(expr, expected) (expr)
#endif
#ifndef __builtin_memset
#define __builtin_memset memset
#endif
#ifndef __builtin_memmove
#define __builtin_memmove memmove
#endif
#ifndef __builtin_memcpy
#define __builtin_memcpy memcpy
#endif

static inline int __renet_msvc_ctz(unsigned int x) {
    unsigned long idx = 0;
    return _BitScanForward(&idx, x) ? (int)idx : 32;
}
static inline int __renet_msvc_ctzll(unsigned long long x) {
    unsigned long idx = 0;
    unsigned int lo = (unsigned int)(x & 0xFFFFFFFFu);
    if (lo != 0u) return _BitScanForward(&idx, lo) ? (int)idx : 32;
    unsigned int hi = (unsigned int)(x >> 32);
    return _BitScanForward(&idx, hi) ? (int)(idx + 32u) : 64;
}
#ifndef __builtin_ctz
#define __builtin_ctz(x) __renet_msvc_ctz((unsigned int)(x))
#endif
#ifndef __builtin_ctzll
#define __builtin_ctzll(x) __renet_msvc_ctzll((unsigned long long)(x))
#endif

#ifndef __ATOMIC_RELAXED
#define __ATOMIC_RELAXED 0
#define __ATOMIC_CONSUME 1
#define __ATOMIC_ACQUIRE 2
#define __ATOMIC_RELEASE 3
#define __ATOMIC_ACQ_REL 4
#define __ATOMIC_SEQ_CST 5
#endif

static inline uint64_t __renet_atomic_load_u64(const volatile uint64_t *p) {
    return (uint64_t)_InterlockedCompareExchange64((volatile __int64 *)p, 0, 0);
}
static inline void __renet_atomic_store_u32(volatile uint32_t *p, uint32_t v) {
    _InterlockedExchange((volatile long *)p, (long)v);
}
static inline void __renet_atomic_store_u64(volatile uint64_t *p, uint64_t v) {
    __int64 cur = 0;
    for (;;) {
        __int64 prev = _InterlockedCompareExchange64((volatile __int64 *)p, (__int64)v, cur);
        if (prev == cur) break;
        cur = prev;
    }
}
static inline uint32_t __renet_atomic_add_fetch_u32(volatile uint32_t *p, uint32_t v) {
    return (uint32_t)_InterlockedExchangeAdd((volatile long *)p, (long)v) + v;
}
static inline uint32_t __renet_atomic_sub_fetch_u32(volatile uint32_t *p, uint32_t v) {
    return (uint32_t)_InterlockedExchangeAdd((volatile long *)p, -(long)v) - v;
}
static inline uint64_t __renet_atomic_fetch_or_u64(volatile uint64_t *p, uint64_t v) {
    __int64 cur = _InterlockedCompareExchange64((volatile __int64 *)p, 0, 0);
    for (;;) {
        __int64 desired = cur | (__int64)v;
        __int64 prev = _InterlockedCompareExchange64((volatile __int64 *)p, desired, cur);
        if (prev == cur) return (uint64_t)prev;
        cur = prev;
    }
}
static inline uint32_t __renet_atomic_fetch_or_u32(volatile uint32_t *p, uint32_t v) {
    return (uint32_t)_InterlockedOr((volatile long *)p, (long)v);
}
static inline bool __renet_atomic_cas_u32(volatile uint32_t *p, uint32_t *expected, uint32_t desired) {
    uint32_t exp = *expected;
    uint32_t prev = (uint32_t)_InterlockedCompareExchange((volatile long *)p, (long)desired, (long)exp);
    if (prev == exp) return true;
    *expected = prev;
    return false;
}

#define __atomic_load_n(ptr, mo) \
    _Generic((ptr), \
        uint64_t *: __renet_atomic_load_u64((const volatile uint64_t *)(ptr)), \
        const uint64_t *: __renet_atomic_load_u64((const volatile uint64_t *)(ptr)), \
        volatile uint64_t *: __renet_atomic_load_u64((const volatile uint64_t *)(ptr)), \
        const volatile uint64_t *: __renet_atomic_load_u64((const volatile uint64_t *)(ptr)), \
        default: (_ReadWriteBarrier(), *(ptr)))

#define __atomic_store_n(ptr, val, mo) \
    _Generic((ptr), \
        uint32_t *: __renet_atomic_store_u32((volatile uint32_t *)(ptr), (uint32_t)(val)), \
        volatile uint32_t *: __renet_atomic_store_u32((volatile uint32_t *)(ptr), (uint32_t)(val)), \
        uint64_t *: __renet_atomic_store_u64((volatile uint64_t *)(ptr), (uint64_t)(val)), \
        volatile uint64_t *: __renet_atomic_store_u64((volatile uint64_t *)(ptr), (uint64_t)(val)), \
        default: (*(ptr) = (val), _ReadWriteBarrier()))

#define __atomic_add_fetch(ptr, val, mo) \
    __renet_atomic_add_fetch_u32((volatile uint32_t *)(ptr), (uint32_t)(val))

#define __atomic_sub_fetch(ptr, val, mo) \
    __renet_atomic_sub_fetch_u32((volatile uint32_t *)(ptr), (uint32_t)(val))

#define __atomic_fetch_or(ptr, val, mo) \
    _Generic((ptr), \
        uint32_t *: __renet_atomic_fetch_or_u32((volatile uint32_t *)(ptr), (uint32_t)(val)), \
        volatile uint32_t *: __renet_atomic_fetch_or_u32((volatile uint32_t *)(ptr), (uint32_t)(val)), \
        uint64_t *: __renet_atomic_fetch_or_u64((volatile uint64_t *)(ptr), (uint64_t)(val)), \
        volatile uint64_t *: __renet_atomic_fetch_or_u64((volatile uint64_t *)(ptr), (uint64_t)(val)))

#define __atomic_compare_exchange_n(ptr, exp, des, weak, s, f) \
    __renet_atomic_cas_u32((volatile uint32_t *)(ptr), (uint32_t *)(exp), (uint32_t)(des))

#endif

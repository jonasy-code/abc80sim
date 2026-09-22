/*
 * Small portability layer for the emulator core (which is shared with
 * H. Peter Anvin's abc80sim and expects this header to exist).
 */
#ifndef COMPILER_H
#define COMPILER_H

#include <assert.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

typedef unsigned char uchar;
#ifdef _WIN32
typedef unsigned short ushort;
#endif

#if defined(__BYTE_ORDER__) && (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
#define WORDS_LITTLEENDIAN 0
#define WORDS_BIGENDIAN 1
#else
#define WORDS_LITTLEENDIAN 1
#define WORDS_BIGENDIAN 0
#endif

#if defined(__GNUC__) || defined(__clang__)
#define likely(x) __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)
#else
#define likely(x) (x)
#define unlikely(x) (x)
#endif

/*
 * The emulator runs on a single thread, so the "atomic" bit operations
 * the interrupt controller uses are plain read-modify-write here.
 */
static inline bool atomic_test_set_bit(volatile unsigned int *p,
                                       unsigned int v) {
  bool old = (*p >> v) & 1;
  *p |= 1U << v;
  return old;
}
static inline bool atomic_test_clear_bit(volatile unsigned int *p,
                                         unsigned int v) {
  bool old = (*p >> v) & 1;
  *p &= ~(1U << v);
  return old;
}
#define atomic_set_bit(p, v) ((void)atomic_test_set_bit(p, v))
#define atomic_clear_bit(p, v) ((void)atomic_test_clear_bit(p, v))
#define atomic_load(p) (*(p))
#define atomic_store(p, v) (*(p) = (v))
#define barrier() ((void)0)
#define xchg(p, v)                                                             \
  __extension__({                                                              \
    __typeof__(*(p)) _old = *(p);                                              \
    *(p) = (v);                                                                \
    _old;                                                                      \
  })
#define cmpxchg(p, e, d)                                                       \
  __extension__({                                                              \
    bool _ok = (*(p) == *(e));                                                 \
    if (_ok)                                                                   \
      *(p) = (d);                                                              \
    else                                                                       \
      *(e) = *(p);                                                             \
    _ok;                                                                       \
  })

#endif /* COMPILER_H */

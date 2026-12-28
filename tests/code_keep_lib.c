/* A library with 4096 functions and some megabytes of code, for test_code_keep.c. */
#include <stdint.h>
#define S(k) x = x * (0x9E3779B1u + (k)) + ((k) ^ 0x5bd1e995u); x ^= x >> ((k) % 13 + 3);
#define S8(k) S((k) + 1) S((k) + 3) S((k) + 5) S((k) + 7) S((k) + 9) S((k) + 11) S((k) + 13) S((k) + 15)
#define F(X, Y, Z) static __attribute__((noinline)) uint32_t f_##X##Y##Z(uint32_t x) { S8(0x##X##Y##Z##0u) S8(0x##X##Y##Z##1u) S8(0x##X##Y##Z##2u) S8(0x##X##Y##Z##3u) return x; }
#define P(X, Y, Z) f_##X##Y##Z,
#define EACH(M, X, Y) M(X, Y, 0) M(X, Y, 1) M(X, Y, 2) M(X, Y, 3) M(X, Y, 4) M(X, Y, 5) M(X, Y, 6) M(X, Y, 7) M(X, Y, 8) M(X, Y, 9) M(X, Y, a) M(X, Y, b) M(X, Y, c) M(X, Y, d) M(X, Y, e) M(X, Y, f)
#define ROW(M, X) EACH(M, X, 0) EACH(M, X, 1) EACH(M, X, 2) EACH(M, X, 3) EACH(M, X, 4) EACH(M, X, 5) EACH(M, X, 6) EACH(M, X, 7) EACH(M, X, 8) EACH(M, X, 9) EACH(M, X, a) EACH(M, X, b) EACH(M, X, c) EACH(M, X, d) EACH(M, X, e) EACH(M, X, f)
#define ALL(M) ROW(M, 0) ROW(M, 1) ROW(M, 2) ROW(M, 3) ROW(M, 4) ROW(M, 5) ROW(M, 6) ROW(M, 7) ROW(M, 8) ROW(M, 9) ROW(M, a) ROW(M, b) ROW(M, c) ROW(M, d) ROW(M, e) ROW(M, f)
ALL(F)
uint32_t (*const code_table[])(uint32_t) = {ALL(P)};
const unsigned code_count = sizeof(code_table) / sizeof(*code_table);

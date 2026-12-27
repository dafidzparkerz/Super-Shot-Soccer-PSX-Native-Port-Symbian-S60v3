/* pairs of 16 bit numbers often lie at addresses that are only even (SVECTOR3 on the stack): the ARM build must not take them for words */
typedef unsigned __attribute__((aligned(2), may_alias)) gte_w;
// The console's geometry coprocessor and the MIPS helpers behind the translated inline assembly (tools/asmc.py)
#ifndef GTE_H
#define GTE_H
#include "spad.h"
#define GI static __inline__ __attribute__((always_inline, unused))
typedef struct { unsigned d[32], c[32]; } GteRegs;                   /* 16 bit registers are kept extended to 32 bit */
extern GteRegs g_gte;
extern int mips_hi, mips_lo;
#define GD(n) g_gte.d[n]
#define GTE_C(n, v) (g_gte.c[n] = (unsigned)(v))
#define GTE_RC(n) (g_gte.c[n])
#define G_RAW(n) GI void GTE_D##n(unsigned v) { GD(n) = v; }
#define G_S16(n) GI void GTE_D##n(unsigned v) { GD(n) = (short)v; }
#define G_U16(n) GI void GTE_D##n(unsigned v) { GD(n) = v & 0xffff; }
G_RAW(0) G_S16(1) G_RAW(2) G_S16(3) G_RAW(4) G_S16(5) G_RAW(6) G_U16(7) G_S16(8) G_S16(9) G_S16(10) G_S16(11) G_RAW(12) G_RAW(13) G_RAW(14)
GI void GTE_D15(unsigned v) { GD(12) = GD(13); GD(13) = GD(14); GD(14) = v; }
G_U16(16) G_U16(17) G_U16(18) G_U16(19) G_RAW(20) G_RAW(21) G_RAW(22) G_RAW(23) G_RAW(24) G_RAW(25) G_RAW(26) G_RAW(27)
GI void GTE_D28(unsigned v) { GD(9) = (v & 31) << 7; GD(10) = (v & 0x3e0) << 2; GD(11) = (v & 0x7c00) >> 3; }
G_RAW(30)
#define G_RD(n) GI unsigned GTE_RD##n(void) { return GD(n); }
G_RD(0) G_RD(1) G_RD(2) G_RD(3) G_RD(4) G_RD(5) G_RD(6) G_RD(7) G_RD(8) G_RD(9) G_RD(10) G_RD(11) G_RD(12) G_RD(13) G_RD(14) G_RD(16) G_RD(17) G_RD(18) G_RD(19) G_RD(20) G_RD(21) G_RD(22) G_RD(23) G_RD(24) G_RD(25) G_RD(26) G_RD(27) G_RD(30)
GI unsigned GTE_RD15(void) { return GD(14); }
GI unsigned GTE_RD31(void) { int v = GD(30); if (v < 0) v = ~v; return v ? __builtin_clz(v) : 32; }
GI unsigned GTE_RD28(void) { int r = (int)GD(9) >> 7, g = (int)GD(10) >> 7, b = (int)GD(11) >> 7; r = r < 0 ? 0 : r > 31 ? 31 : r; g = g < 0 ? 0 : g > 31 ? 31 : g; b = b < 0 ? 0 : b > 31 ? 31 : b; return r | g << 5 | b << 10; }
#define GTE_RD29 GTE_RD28
#define GTE_CMD(op) gte_##op()
#define GF(n) void gte_##n(void);
#include "gteops.h"
#undef GF

GI unsigned mips_lwl(unsigned r, char *p) { unsigned a = (unsigned)p & 3; unsigned w = *(unsigned *)((unsigned)p & ~3u); return a == 3 ? w : (r & (0x00ffffffu >> 8 * a)) | w << (24 - 8 * a); }
GI unsigned mips_lwr(unsigned r, char *p) { unsigned a = (unsigned)p & 3; unsigned w = *(unsigned *)((unsigned)p & ~3u); return a == 0 ? w : (r & ~(0xffffffffu >> 8 * a)) | w >> 8 * a; }
GI void mips_swl(unsigned r, char *p) { unsigned a = (unsigned)p & 3, *w = (unsigned *)((unsigned)p & ~3u); *w = a == 3 ? r : (*w & (0xffffffffu << 8 * (a + 1))) | r >> (24 - 8 * a); }
GI void mips_swr(unsigned r, char *p) { unsigned a = (unsigned)p & 3, *w = (unsigned *)((unsigned)p & ~3u); *w = a == 0 ? r : (*w & ((1u << 8 * a) - 1)) | r << 8 * a; }
GI void mips_div(int a, int b) { if (!b) { mips_lo = a < 0 ? 1 : -1; mips_hi = a; } else if (b == -1) { mips_lo = 0u - a; mips_hi = 0; } else { mips_lo = a / b; mips_hi = a - mips_lo * b; } }
GI void mips_mult(int a, int b) { long long r = (long long)a * b; mips_lo = (int)r; mips_hi = (int)(r >> 32); }
GI void mips_multu(unsigned a, unsigned b) { unsigned long long r = (unsigned long long)a * b; mips_lo = (int)r; mips_hi = (int)(r >> 32); }
#endif
/* GM_FindMap() and GM_GetMap() of a map that is not loaded: on the console address 0 can be read, here an empty map stands in for it (put in by tools/patches.py) */
#define hle_seg(s) ((HZD_SEG *)((unsigned)(s) & 0x7fffffff))
#define hle_map(m) ({ static __typeof__(*(m)) none_; __typeof__(m) m_ = (m); m_ ? m_ : &none_; })

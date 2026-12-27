/* The console's registers and memory for the translated code (tools/rec.py) */
#ifndef REC_H
#define REC_H
typedef unsigned u32; typedef int s32; typedef unsigned short u16; typedef short s16; typedef unsigned char u8;
typedef struct { u32 r[32], hi, lo; } C;
typedef void (*Fn)(C *);
typedef struct { u32 a; Fn f; } FnEnt;
typedef struct { const char *n; u32 base; const FnEnt *t; const int *cnt; } OvlEnt;
/* 2 MB at an address that is a multiple of 16 MB, so that the 24 bit links of drawing lists can be completed with its top byte */
#ifdef PHONE
extern u8 g_ram[];
#ifdef MASKALL                                                          /* every address is brought into the 2 MB, as the console does: address 0 can be used */
#define P(a) PM(a)
#else
#define P(a) (g_ram + ((a) - 0x80000000u))
#endif
#define PM(a) (g_ram + ((a) & 0x1fffff))
#else
extern u8 g_ram[]; u8 *memBad(u32 a, const char *f);
static inline u8 *P_(u32 a, const char *f) { u32 o = a & 0x7fffffffu; return o < 0x200000u && (a >= 0x80000000u || a >= 0x10000u) ? g_ram + o : memBad(a, f); }
#define P(a) P_(a, __func__)
#define PM(a) (g_ram + ((a) & 0x1fffff))
#endif
typedef u32 __attribute__((may_alias)) w32; typedef u16 __attribute__((may_alias)) w16;
#define L8(a) ((u32)*(u8 *)P(a))
#define L8S(a) (*(signed char *)P(a))
#define L16(a) ((u32)*(w16 *)P(a))
#define L16S(a) (*(s16 __attribute__((may_alias)) *)P(a))
#define L32(a) (*(w32 *)P(a))
#define S8(a, v) (*(u8 *)P(a) = (u8)(v))
#define S16(a, v) (*(w16 *)P(a) = (u16)(v))
#define S32(a, v) (*(w32 *)P(a) = (v))
#define AL static inline __attribute__((always_inline, unused))
AL u32 LWL(u32 p, u32 r) { u32 a = p & 3, w = L32(p & ~3u); return a == 3 ? w : (r & (0xffffffu >> 8 * a)) | w << (24 - 8 * a); }
AL u32 LWR(u32 p, u32 r) { u32 a = p & 3, w = L32(p & ~3u); return !a ? w : (r & ~(~0u >> 8 * a)) | w >> 8 * a; }
AL void SWL(u32 p, u32 r) { u32 a = p & 3, q = p & ~3u; S32(q, a == 3 ? r : (L32(q) & (~0u << 8 * (a + 1))) | r >> (24 - 8 * a)); }
AL void SWR(u32 p, u32 r) { u32 a = p & 3, q = p & ~3u; S32(q, !a ? r : (L32(q) & ((1u << 8 * a) - 1)) | r << 8 * a); }
#define MULT(a, b) { long long q_ = (long long)(s32)(a) * (s32)(b); c->lo = (u32)q_; c->hi = (u32)(q_ >> 32); }
#define MULTU(a, b) { unsigned long long q_ = (unsigned long long)(a) * (b); c->lo = (u32)q_; c->hi = (u32)(q_ >> 32); }
AL void rdiv(C *c, s32 a, s32 b) { if (!b) { c->lo = a < 0 ? 1 : ~0u; c->hi = a; } else if (b == -1) { c->lo = 0u - (u32)a; c->hi = 0; } else { s32 q = a / b; c->lo = q; c->hi = a - q * b; } }
AL void rdivu(C *c, u32 a, u32 b) { if (!b) { c->lo = ~0u; c->hi = a; } else { u32 q = a / b; c->lo = q; c->hi = a - q * b; } }
#define DIV(a, b) rdiv(c, a, b)
#define DIVU(a, b) rdivu(c, a, b)
void DYN(C *c, u32 a); void BRK(u32 a);
#include "gte.h"
#define GTE_D29(v) ((void)(v))
#define GTE_D31(v) ((void)(v))
#endif

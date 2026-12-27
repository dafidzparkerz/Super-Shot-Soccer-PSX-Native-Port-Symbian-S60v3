#include "cda.h"
typedef unsigned u32; typedef unsigned char u8;
typedef struct { const u8 *p, *end; u32 w; int n; } Bits;                /* w: next bits at the top, n of them */
#define FILL while (n <= 24) { w |= (p < end ? (u32)*p : 0u) << (24 - n); p++; n += 8; }
static u32 get(Bits *b, int k) { const u8 *p = b->p, *end = b->end; u32 w = b->w, v; int n = b->n; FILL v = w >> (32 - k); b->w = w << k; b->n = n - k; b->p = p; return v; }
static int sget(Bits *b, int k) { return (int)(get(b, k) << (32 - k)) >> (32 - k); }
/* arithmetic modulo 2^32 on both sides: exact whatever the coefficients */
static int channel(Bits *b, int *o) {
	int ord = get(b, 4), sh = get(b, 4), c[16], i, j, at; if (ord > 12) return -1; for (i = 0; i < 12; i++) c[i] = 0; for (i = 0; i < ord; i++) c[i] = sget(b, 14); for (i = 0; i < ord; i++) o[i] = sget(b, 17);
	for (at = ord, i = 0; i < CDA_FR; i += CDA_PART) { int k = get(b, 4), e = i + CDA_PART; const u8 *p = b->p, *end = b->end; u32 w = b->w; int n = b->n;
		for (; at < e; at++) { u32 v, s = 0; const int *h = o + at; int z; FILL z = w ? __builtin_clz(w) : 32;
			if (z >= CDA_ESC) { w <<= CDA_ESC; n -= CDA_ESC; FILL v = w >> 14; w <<= 18; n -= 18; }
			else { w <<= z; w <<= 1; n -= z + 1; v = z; if (k) { FILL v = v << k | w >> (32 - k); w <<= k; n -= k; } }
			if (ord > 8) for (j = 8; j < ord; j++) s += (u32)c[j] * (u32)h[-1 - j];
			if (ord > 4) s += (u32)c[4] * (u32)h[-5] + (u32)c[5] * (u32)(ord > 5 ? h[-6] : 0) + (u32)c[6] * (u32)(ord > 6 ? h[-7] : 0) + (u32)c[7] * (u32)(ord > 7 ? h[-8] : 0);
			if (ord > 3) s += (u32)c[0] * (u32)h[-1] + (u32)c[1] * (u32)h[-2] + (u32)c[2] * (u32)h[-3] + (u32)c[3] * (u32)h[-4];
			else for (j = 0; j < ord; j++) s += (u32)c[j] * (u32)h[-1 - j];
			o[at] = ((int)s >> sh) + (int)(v >> 1 ^ -(v & 1)); }
		b->p = p; b->w = w; b->n = n; }
	return 0; }
int cda_decode(const u8 *in, int n, short *out) {
	static int a[2][CDA_FR] __attribute__((section(".bss.ns"))); Bits b; int m, i; if (!n) { for (i = 0; i < CDA_FR * 2; i++) out[i] = 0; return 0; }
	b.p = in; b.end = in + n; b.w = 0; b.n = 0; m = get(&b, 2); if (m > 2 || channel(&b, a[0]) || channel(&b, a[1]) || b.p > b.end + 4) return -1;
	for (i = 0; i < CDA_FR; i++, out += 2) { int l = a[0][i], r = a[1][i]; if (m == 1) r = l - r; else if (m == 2) l += r; out[0] = l; out[1] = r; }
	return 0; }

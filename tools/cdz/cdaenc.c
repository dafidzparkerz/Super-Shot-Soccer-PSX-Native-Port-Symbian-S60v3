/* cdaenc OUT TRACK2.bin TRACK3.bin ... : the music for the .cdz (format: src/cda.h) -> OUT.blk (blocks) and OUT.tab (table, places counted from the start of OUT.blk). Every block is decoded again and compared */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "../../src/cda.h"
typedef unsigned char u8; typedef unsigned u32;
typedef struct { u8 b[40000]; int n; } Out;                              /* n: bits */
static void put(Out *o, u32 v, int k) { while (k--) { if (!(o->n & 7)) o->b[o->n >> 3] = 0; o->b[o->n >> 3] |= (v >> k & 1) << (7 - (o->n & 7)); o->n++; } }
static u32 zz(int v) { return (u32)v << 1 ^ (u32)(v >> 31); }
static int cost(const u32 *r, int n, int k) { int s = 0; while (n--) { u32 q = *r++ >> k; s += q < CDA_ESC ? q + 1 + k : CDA_ESC + 18; } return s; }
static int residual(const int *x, int ord, int sh, const int *c, u32 *r) { int i, j; for (i = ord; i < CDA_FR; i++) { u32 s = 0; int d; for (j = 0; j < ord; j++) s += (u32)c[j] * (u32)x[i - 1 - j]; d = x[i] - ((int)s >> sh); if (d < -131072 || d > 131071) return 0; r[i] = zz(d); } return 1; }
static int total(const u32 *r, int ord, int *ks) { int i, k, s = 0; for (i = 0; i < CDA_FR; i += CDA_PART) { int a = i ? i : ord, b = 1 << 30; for (k = 0; k < 16; k++) { int t = cost(r + a, i + CDA_PART - a, k); if (t < b) b = t, ks[i / CDA_PART] = k; } s += b + 4; } return s; }
/* best way for one channel; bits */
static int chan(const int *x, Out *o) {
	static double w[CDA_FR]; double ac[13], a[13] = {0}, err; int i, j, m, best = 1 << 30, bo = 0, bs = 0, bc[16] = {0}, ks[16], bk[16]; static u32 r[CDA_FR], br[CDA_FR];
	for (i = 0; i < CDA_FR; i++) { double t = 2.0 * i / (CDA_FR - 1) - 1; t = fabs(t) < 0.75 ? 1 : 0.5 + 0.5 * cos(M_PI * (fabs(t) - 0.75) / 0.25); w[i] = x[i] * t; }
	for (j = 0; j < 13; j++) for (ac[j] = 0, i = j; i < CDA_FR; i++) ac[j] += w[i] * w[i - j]; ac[0] = ac[0] * (1 + 1e-9) + 1; err = ac[0];
	for (m = 0; m <= 12; m++) { int c[16] = {0}, sh = 0; if (m) { double k = ac[m], t[13]; for (j = 1; j < m; j++) k -= a[j] * ac[m - j]; k /= err; memcpy(t, a, sizeof t); for (j = 1; j < m; j++) a[j] = t[j] - k * t[m - j]; a[m] = k; err *= 1 - k * k; if (err <= 0) break;
			{ double mx = 0, e = 0; for (j = 1; j <= m; j++) mx = fmax(mx, fabs(a[j])); sh = 13; while (sh && mx * (1 << sh) > 8190) sh--; for (j = 0; j < m; j++) { double v = a[j + 1] * (1 << sh) + e; c[j] = lrint(v); if (c[j] > 8191) c[j] = 8191; if (c[j] < -8192) c[j] = -8192; e = v - c[j]; } } }
		if (!residual(x, m, sh, c, r)) continue; i = total(r, m, ks) + m * 31 + 8; if (i < best) { best = i; bo = m; bs = sh; memcpy(bc, c, sizeof c); memcpy(bk, ks, sizeof ks); memcpy(br, r, sizeof r); } }
	if (o) { put(o, bo, 4); put(o, bs, 4); for (i = 0; i < bo; i++) put(o, bc[i] & 0x3fff, 14); for (i = 0; i < bo; i++) put(o, x[i] & 0x1ffff, 17);
		for (i = bo, j = 0; j < CDA_FR / CDA_PART; j++) { int k = bk[j]; put(o, k, 4); for (; i < (j + 1) * CDA_PART; i++) { u32 q = br[i] >> k; if (q < CDA_ESC) { put(o, 0, q); put(o, 1, 1); put(o, br[i] & ((1u << k) - 1), k); } else { put(o, 0, CDA_ESC); put(o, br[i], 18); } } } }
	return best; }
int main(int c, char **v) { char p[600]; FILE *fb, *ft; int t, nb = 0, pos = 0, big = 0, i; static int at[60000], hd[64]; if (c < 3) return 2; snprintf(p, 600, "%s.blk", v[1]); fb = fopen(p, "wb"); snprintf(p, 600, "%s.tab", v[1]); ft = fopen(p, "wb"); if (!fb || !ft) return 1; hd[0] = c - 2;
	for (t = 2; t < c; t++) { FILE *f = fopen(v[t], "rb"); long z; int sec, b, any = 0; short *d; if (!f) return puts(v[t]), 1; fseek(f, 0, 2); z = ftell(f); rewind(f); if (z % 2352) return puts("not 2352 byte sectors"), 1; sec = z / 2352; d = calloc(1, z + 8 * 2352 * 3); if (fread((char *)d + 2 * 2352, 1, z, f) != (size_t)z) return 1; fclose(f);       /* two sectors in front: 150 + 2 is a multiple of 8 */
		for (i = 0; i < z / 2; i++) any |= d[2352 + i]; hd[t * 2 - 3] = sec; hd[t * 2 - 2] = any ? nb : -1; int p0 = pos;
		if (any) for (b = 0; b < (sec + 2 + CDA_SEC - 1) / CDA_SEC; b++) { static int x[3][CDA_FR]; static Out o; static short y[CDA_FR * 2], w[CDA_FR * 2]; const short *s = d + b * CDA_SEC * 1176; int m, n = 0, nz = 0, q[3];
			for (i = 0; i < CDA_FR; i++, s += 4) { x[0][i] = w[i * 2] = s[0]; x[1][i] = w[i * 2 + 1] = s[1]; x[2][i] = s[0] - s[1]; nz |= s[0] | s[1]; }
			if (nz) { for (i = 0; i < 3; i++) q[i] = chan(x[i], 0); m = q[0] <= q[2] && q[1] <= q[2] ? 0 : q[0] <= q[1] ? 1 : 2; o.n = 0; put(&o, m, 2); chan(x[m == 2 ? 2 : 0], &o); chan(x[m == 1 ? 2 : 1], &o); n = (o.n + 7) >> 3; memset(o.b + n, 0, 8); }
			if (n > CDA_MAX) return puts("block too big"), 1; if (cda_decode(o.b, n, y) || memcmp(y, w, sizeof w)) return printf("track %d block %d comes back different\n", t, b), 1; if (n > big) big = n; at[nb++] = pos; fwrite(o.b, 1, n, fb); pos += n; }
		printf("track %d: %d sectors, %.1f -> %.1f MB\n", t, sec, z / 1e6, (pos - p0) / 1e6); free(d); }
	at[nb++] = pos; fwrite(hd, 4, 1 + hd[0] * 2, ft); fwrite(at, 4, nb, ft); fclose(fb); fclose(ft); printf("music: %d blocks, biggest %d bytes, %.1f MB, all decoded again and equal\n", nb - 1, big, pos / 1e6); return 0; }

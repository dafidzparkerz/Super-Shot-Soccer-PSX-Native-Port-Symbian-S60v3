void *memcpy(void *, const void *, __SIZE_TYPE__); void *memset(void *, int, __SIZE_TYPE__);
#include "cdz.h"
typedef unsigned u32; typedef unsigned char u8; typedef unsigned short u16;

/* ---- inflate: tables of FB bits, longer codes the canonical way ---- */
#define FB 10
typedef struct { u16 fast[1 << FB], cnt[16], sym[288]; } Huff;
static int build(Huff *h, const u8 *len, int n) {
	u16 of[16], code = 0; int i, l, left = 1;
	memset(h, 0, sizeof *h); for (i = 0; i < n; i++) h->cnt[len[i]]++; h->cnt[0] = 0;
	for (l = 1; l < 16; l++) { left = left * 2 - h->cnt[l]; if (left < 0) return -1; }
	of[1] = 0; for (l = 1; l < 15; l++) of[l + 1] = of[l] + h->cnt[l];
	for (i = 0; i < n; i++) if (len[i]) h->sym[of[len[i]]++] = i;
	for (l = 1, i = 0; l <= FB; l++, code <<= 1) { int k; for (k = 0; k < h->cnt[l]; k++, code++, i++) {
		u32 r = 0, c = code; int b; for (b = 0; b < l; b++, c >>= 1) r = r << 1 | (c & 1);
		for (; r < 1 << FB; r += 1 << l) h->fast[r] = h->sym[i] << 4 | l; } }
	return 0;
}
typedef struct { const u8 *p, *end; u32 b; int n; } Bits;
static void fill(Bits *s) { while (s->n <= 24) { s->b |= (u32)*s->p << s->n; if (s->p < s->end + 7) s->p++; s->n += 8; } }
static u32 bits(Bits *s, int k) { u32 v; fill(s); v = s->b & ((1u << k) - 1); s->b >>= k; s->n -= k; return v; }
static int sym(Bits *s, const Huff *h) {
	int e, l, code = 0, first = 0, at = 0; u32 b; fill(s); e = h->fast[s->b & ((1 << FB) - 1)];
	if (e) { s->b >>= e & 15; s->n -= e & 15; return e >> 4; }
	for (l = 1, b = s->b; l < 16; l++, b >>= 1) { int c = h->cnt[l]; code |= b & 1; if (code - c < first) { s->b >>= l; s->n -= l; return h->sym[at + code - first]; } at += c; first = (first + c) << 1; code <<= 1; }
	return -1;
}
int cdz_inflate(const u8 *in, int n, u8 *out, int max) {
	static const u16 lb[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
	static const u8 lx[29] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
	static const u16 db[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
	static const u8 ord[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
	static Huff L, D; u8 len[320]; Bits s; int o = 0, last, i, c;
	s.p = in; s.end = in + n; s.b = 0; s.n = 0;
	do {
		last = bits(&s, 1); c = bits(&s, 2);
		if (c == 0) { bits(&s, s.n & 7); i = bits(&s, 16); bits(&s, 16); if (i > max - o) return -1; while (i--) { if (s.p - s.n / 8 >= s.end) return -1; out[o++] = bits(&s, 8); } continue; }
		if (c == 3) return -1;
		if (c == 1) { for (i = 0; i < 288; i++) len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8; build(&L, len, 288); memset(len, 5, 30); build(&D, len, 30); }
		else { int nl = bits(&s, 5) + 257, nd = bits(&s, 5) + 1, nc = bits(&s, 4) + 4, k, v; if (nl > 286 || nd > 30) return -1;
			memset(len, 0, 19); for (i = 0; i < nc; i++) len[ord[i]] = bits(&s, 3); if (build(&L, len, 19)) return -1;
			for (i = 0; i < nl + nd;) { c = sym(&s, &L); if (c < 0) return -1; if (c < 16) { len[i++] = c; continue; }
				v = 0; if (c == 16) { if (!i) return -1; v = len[i - 1]; k = 3 + bits(&s, 2); } else k = c == 17 ? 3 + bits(&s, 3) : 11 + bits(&s, 7);
				if (i + k > nl + nd) return -1; while (k--) len[i++] = v; }
			if (build(&D, len + nl, nd) || build(&L, len, nl)) return -1; }
		for (;;) {
			if (s.p >= s.end + 7) return -1;
			c = sym(&s, &L);
			if (c < 256) { if (c < 0 || o >= max) return -1; out[o++] = c; continue; }
			if (c == 256) break;
			{ int k, d; const u8 *f; u8 *t; if ((c -= 257) > 28) return -1; k = lb[c] + bits(&s, lx[c]); c = sym(&s, &D); if (c < 0 || c > 29) return -1;
			  d = db[c] + (c > 3 ? bits(&s, (c >> 1) - 1) : 0); if (d > o || k > max - o) return -1; t = out + o; f = t - d; o += k; do *t++ = *f++; while (--k); }
		}
	} while (!last);
	return o;
}

/* ---- the file ---- */
static int pages(const u32 *hd) { return ((int)hd[1] + 1023) >> 10; }
static int head(CdzRead rd, int h, u32 *hd) { return rd(h, 0, hd, 64) == 64 && hd[0] == 0x315a4443 && hd[2] <= 4096 && hd[1] < 500000 && hd[3] < 100000 && hd[4] < 100000 ? 0 : -1; }
int cdz_tabsize(CdzRead rd, int h) { u32 hd[16]; return head(rd, h, hd) ? -1 : (int)(pages(hd) + hd[3] + hd[4] + 3) * 4; }
int cdz_open(Cdz *z, CdzRead rd, int h, void *tab) {
	int i, n[3]; static const u8 at[3] = {7, 8, 9}; u32 *t = (u32 *)tab;
	z->rd = rd; z->h = h; z->tick = 0; z->unpacked = 0; if (head(rd, h, z->hd)) return -1;
	z->nsec = z->hd[1]; z->silent = z->hd[11]; n[0] = pages(z->hd) + 1; n[1] = z->hd[3] + 1; n[2] = z->hd[4] + 1;
	if (rd(h, z->hd[6], z->pal, z->hd[2] * 12) != (int)z->hd[2] * 12) return -1;
	for (i = 0; i < 3; i++) { z->tab[i] = t; if (rd(h, z->hd[at[i]], t, n[i] * 4) != n[i] * 4) return -1; t += n[i]; }
	for (i = 0; i < CDZ_PAGES; i++) z->pno[i] = -1, z->puse[i] = 0; for (i = 0; i < CDZ_BLOCKS; i++) z->bno[i] = -1, z->buse[i] = 0;
	return 0;
}
static int load(Cdz *z, const u32 *t, int i, void *out, int size) {     /* size: of a full one; the last may be shorter */
	int stored = t[i] >> 31, at = t[i] & 0x7fffffff, n = (t[i + 1] & 0x7fffffff) - at;
	if (n <= 0 || n > CDZ_BSIZE) return -1;
	if (stored) return n <= size && z->rd(z->h, at, out, n) == n ? 0 : -1;
	if (z->rd(z->h, at, z->in, n) != n) return -1; memset(z->in + n, 0, 8); return cdz_inflate(z->in, n, (u8 *)out, size) > 0 ? 0 : -1;
}
static const u8 *block(Cdz *z, int voice, int i) {
	int k, b = 0, id = i * 2 + voice; for (k = 0; k < CDZ_BLOCKS; k++) { if (z->bno[k] == id) { z->buse[k] = ++z->tick; return z->blk[k]; } if (z->buse[k] < z->buse[b]) b = k; }
	if (i >= (int)z->hd[3 + voice]) return 0; z->bno[b] = -1; if (load(z, z->tab[1 + voice], i, z->blk[b], CDZ_BSIZE)) return 0; z->bno[b] = id; z->buse[b] = ++z->tick; z->unpacked++; return z->blk[b];
}
static int entry(Cdz *z, int lba, u32 *e) {
	int k, b = 0, pg = lba >> 10; if (lba < 0 || lba >= z->nsec) return -1;
	for (k = 0; k < CDZ_PAGES && z->pno[k] != pg; k++) if (z->puse[k] < z->puse[b]) b = k;
	if (k == CDZ_PAGES) { k = b; z->pno[k] = -1; if (load(z, z->tab[0], pg, z->page[k], 4096)) return -1; z->pno[k] = pg; }
	z->puse[k] = ++z->tick; *e = z->page[k][lba & 1023]; return *e >> 20 < z->hd[2] ? 0 : -1;
}
const u8 *cdz_sub(Cdz *z, int lba) { u32 e; return entry(z, lba, &e) ? 0 : z->pal[e >> 20] + 1; }
int cdz_sector(Cdz *z, int lba, u8 *o) {
	int no, t; const u8 *p, *q; u32 e; if (entry(z, lba, &e)) return -1; no = e & 0xfffff; p = z->pal[e >> 20];
	if (p[0] == 4) return z->rd(z->h, z->hd[10] + no * 2352, o, 2352) == 2352 ? 4 : -1;
	o[0] = o[11] = 0; memset(o + 1, 255, 10); t = lba + 150;
#define BCD(x) (u8)((x) / 10 << 4 | (x) % 10)
	o[12] = BCD(t / 4500); o[13] = BCD(t / 75 % 60); o[14] = BCD(t % 75); o[15] = 2; memcpy(o + 16, p + 1, 8);
	if (p[0] == 1) { if (!(q = block(z, 0, no >> 4))) return -1; memcpy(o + 24, q + (no & 15) * 2048, 2048); memset(o + 2072, 0, 280); }
	else { if (!(q = block(z, 1, no / 14))) return -1; memcpy(o + 24, q + no % 14 * 2324, 2324); memset(o + 2348, 0, 4); }
	return p[0];
}
int cdz_read(Cdz *z, int pos, void *b, int n) {
	u8 *o = (u8 *)b; int got = 0; static u8 one[2352]; if (pos < 0) return -1;
	while (n > 0) { int s = pos / 2352, a = pos % 2352, k = 2352 - a; if (s >= z->nsec) break; if (k > n) k = n;
		if (k == 2352) { if (cdz_sector(z, s, o) < 0) return -1; } else { if (cdz_sector(z, s, one) < 0) return -1; memcpy(o, one + a, k); }
		o += k; pos += k; n -= k; got += k; }
	return got;
}

/* The films of the disc: MDEC pictures (bit stream version 2, 320 x 240, 30 a second) with XA sound, decoded straight into the picture memory.
   Five sectors belong to one picture and 150 go by in a second, so picture number n is due n / 30 s after the first. */
#include "plat_api.h"
#include "state.h"
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned u32; typedef unsigned long long u64;
void *memcpy(void *, const void *, __SIZE_TYPE__); void *memset(void *, int, __SIZE_TYPE__);
u16 *gpu_filmPage(int k); void gpu_filmShow(int k); void hle_wait(void); int d_read(int, void *, int), d_read_ready(void), d_read_wait(void), d_packed(void); void d_read_start(int, void *, int);
static const u8 s_zz[64] = { 0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63 };
static const u8 s_q[64] = { 2,16,19,22,26,27,29,34,16,16,22,24,27,29,34,37,19,22,26,27,29,34,34,38,22,22,26,27,29,34,37,40,22,26,27,29,32,35,40,48,26,27,29,32,35,40,48,58,26,27,29,34,38,46,56,69,27,29,35,38,46,56,69,83 };
/* MPEG-1's codes for run and level: code, length; for run 0 the levels 1 to 40, for run 1 1 to 18 ... */
static const u8 s_lev[32] = { 40, 18, 5, 4, 3, 3, 3, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 };
static const u8 s_code[111][2] = { {3,2},{4,4},{5,5},{6,7},{38,8},{33,8},{10,10},{29,12},{24,12},{19,12},{16,12},{26,13},{25,13},{24,13},{23,13},{31,14},{30,14},{29,14},{28,14},{27,14},{26,14},{25,14},{24,14},{23,14},{22,14},{21,14},{20,14},{19,14},{18,14},{17,14},{16,14},
	{24,15},{23,15},{22,15},{21,15},{20,15},{19,15},{18,15},{17,15},{16,15}, {3,3},{6,6},{37,8},{12,10},{27,12},{22,13},{21,13},{31,15},{30,15},{29,15},{28,15},{27,15},{26,15},{25,15},{19,16},{18,16},{17,16},{16,16},
	{5,4},{4,7},{11,10},{20,12},{20,13}, {7,5},{36,8},{28,12},{19,13}, {6,5},{15,10},{18,12}, {7,6},{9,10},{18,13}, {5,6},{30,12},{20,16}, {4,6},{21,12}, {7,7},{17,12}, {5,7},{17,13}, {39,8},{16,13}, {35,8},{26,16}, {34,8},{25,16}, {32,8},{24,16}, {14,10},{23,16}, {13,10},{22,16}, {8,10},{21,16},
	{31,12},{26,12},{25,12},{23,12},{22,12},{31,13},{30,13},{29,13},{28,13},{27,13},{31,16},{30,16},{29,16},{28,16},{27,16} };
/* length | run << 8 | level << 16. t1: by the next 9 bits; t2: by the next 17, when the first six are 0. Run 64: end of block, 65: any run and level, 66: no code */
static NOSAVE int t1[512], t2[2048]; static NOSAVE int s_ready;
static void put(u32 code, int len, int e) { u32 a = code << (17 - len), b = a + (1u << (17 - len)); for (; a < b; a++) { if (a < 2048) t2[a] = e; else t1[a >> 8] = e; } }
static void tables(void) { int r, l, k = 0, i; if (s_ready) return; s_ready = 1; for (i = 0; i < 512; i++) t1[i] = 66 << 8 | 1; for (i = 0; i < 2048; i++) t2[i] = 66 << 8 | 1;
	for (r = 0; r < 32; r++) for (l = 1; l <= s_lev[r]; l++, k++) { int n = s_code[k][1] + 1, c = s_code[k][0] << 1; put(c, n, n | r << 8 | l << 16); put(c | 1, n, (int)((u32)(n | r << 8) | (u32)-l << 16)); }
	put(2, 2, 2 | 64 << 8); put(1, 6, 6 | 65 << 8); }

#define ONE8(p, st, sh, rnd) { int a0 = p[0] * 4096 + rnd, a4 = p[4 * st] * 4096, x2 = p[2 * st], x6 = p[6 * st], x1 = p[st], x3 = p[3 * st], x5 = p[5 * st], x7 = p[7 * st], e0 = a0 + a4, e1 = a0 - a4, e2 = x2 * 5352 + x6 * 2217, e3 = x2 * 2217 - x6 * 5352, \
	s0 = e0 + e2, s3 = e0 - e2, s1 = e1 + e3, s2 = e1 - e3, o0 = x1 * 5681 + x3 * 4816 + x5 * 3218 + x7 * 1130, o1 = x1 * 4816 - x3 * 1130 - x5 * 5681 - x7 * 3218, o2 = x1 * 3218 - x3 * 5681 + x5 * 1130 + x7 * 4816, o3 = x1 * 1130 - x3 * 3218 + x5 * 4816 - x7 * 5681; \
	p[0] = (s0 + o0) >> sh; p[7 * st] = (s0 - o0) >> sh; p[st] = (s1 + o1) >> sh; p[6 * st] = (s1 - o1) >> sh; p[2 * st] = (s2 + o2) >> sh; p[5 * st] = (s2 - o2) >> sh; p[3 * st] = (s3 + o3) >> sh; p[4 * st] = (s3 - o3) >> sh; }
typedef struct { u32 w; int n; const u16 *p, *e; } Bits;                /* w: the next bits at the top, n of them */
#define FILL { if (n <= 16) { w |= (p < e ? (u32)*p++ : 0u) << (16 - n); n += 16; } }
static int block(Bits *z, int *b, const int *qt) { u32 w = z->w; int n = z->n, k = 0, cols = 1, low = 0, i, v; const u16 *p = z->p, *e = z->e; int *q; memset(b, 0, 64 * sizeof *b);
	FILL b[0] = ((int)w >> 22) * 16; w <<= 10; n -= 10;
	for (;;) { u32 x; int t, r; FILL x = w >> 15; t = x < 2048 ? t2[x] : t1[x >> 8]; w <<= t & 255; n -= t & 255; r = t >> 8 & 255; v = t >> 16;
		if (r >= 64) { if (r == 64) break; if (r == 66) return 0; FILL r = w >> 26; v = (int)(w << 6) >> 22; w <<= 16; n -= 16; }
		k += r + 1; if (k > 63) return 0; i = s_zz[k]; v *= qt[i]; if (v > 16382) v = 16382; else if (v < -16384) v = -16384; b[i] = v; cols |= 1 << (i & 7); if (i > 7) low |= 1 << (i & 7); }
	z->w = w; z->n = n; z->p = p;
	if (cols == 1 && !low) { v = b[0] >> 6; for (i = 0; i < 64; i += 4) b[i] = b[i + 1] = b[i + 2] = b[i + 3] = v; return 1; }
	for (i = 0, q = b; i < 8; i++, q++) { if (!(low >> i & 1)) { v = q[0]; if (v) q[8] = q[16] = q[24] = q[32] = q[40] = q[48] = q[56] = v; continue; } ONE8(q, 8, 12, 2048) }
	for (i = 0, q = b; i < 8; i++, q += 8) { if (cols == 1) { v = q[0] >> 6; q[0] = q[1] = q[2] = q[3] = q[4] = q[5] = q[6] = q[7] = v; continue; } ONE8(q, 1, 18, (1 << 17)) }
	return 1; }
#if defined(__arm__)
#define US(v) ({ int r_; __asm__("usat %0, #8, %1" : "=r"(r_) : "r"(v)); r_; })
#else
#define US(v) ({ int r_ = (v); r_ < 0 ? 0 : r_ > 255 ? 255 : r_; })
#endif
#define PX(l, d) (u32)(US((l) + r + (d)) >> 3 | (US((l) + g + (d)) >> 3) << 5 | (US((l) + b + (d)) >> 3) << 10)
/* one picture; the squares of 16 x 16 go down the columns */
static int picture(const u8 *s, int len, u16 *d, int st) { static NOSAVE int b6[6][64]; const u16 *h = (const u16 *)s; int qt[64], i, mx, my, y, x; Bits z; if (len < 8 || h[1] != 0x3800) return 0; for (i = 0; i < 64; i++) qt[i] = s_q[i] * h[2]; z.w = 0; z.n = 0; z.p = h + 4; z.e = (const u16 *)(s + len);
	for (mx = 0; mx < 320; mx += 16) for (my = 0; my < 240; my += 16) { u16 *o = d + my * st + mx; for (i = 0; i < 6; i++) if (!block(&z, b6[i], qt)) return 0;
		for (y = 0; y < 8; y++, o += st * 2) { const int *cr = b6[0] + y * 8, *cb = b6[1] + y * 8, *Y = b6[y < 4 ? 2 : 4] + (y & 3) * 16; u32 *o0 = (u32 *)o, *o1 = (u32 *)(o + st);
			for (x = 0; x < 8; x++, Y += 2) { int R = cr[x], B = cb[x], r = (R * 359 >> 8) + 128, g = (-(B * 88 + R * 183) >> 8) + 128, b = (B * 454 >> 8) + 128; if (x == 4) Y += 64 - 8; o0[x] = PX(Y[0], 1) | PX(Y[1], 5) << 16; o1[x] = PX(Y[8], 7) | PX(Y[9], 3) << 16; } } }
	return 1; }

/* ---- reading: 16 sectors at a time in the background, pictures are put together in a queue ---- */
enum { QN = 16, SECS = 16, CHUNK = 2016, MAXS = 6 };
static NOSAVE struct { int no, have, len; u32 got; } s_f[QN]; static NOSAVE u8 s_d[QN][MAXS * CHUNK] __attribute__((aligned(4))), s_rd[2][SECS * 2352] __attribute__((aligned(4)));
static NOSAVE int s_pos, s_left, s_busy, s_buf, s_first, s_next;      /* s_next: the picture to be decoded now; older ones are not kept */
static void sector(const u8 *r) { const u16 *h = (const u16 *)(r + 24); int no, k, n, i; if (r[18] & 4) { xa_sector(r); return; } if (h[0] != 0x0160) return; k = h[2]; n = h[3]; no = *(const int *)(r + 32); if (n > MAXS || k >= n) return;
	if (!s_first) s_first = s_next = no; if (no < s_next) return; i = no % QN; if (s_f[i].no != no) { s_f[i].no = no; s_f[i].got = 0; s_f[i].have = 0; } memcpy(s_d[i] + k * CHUNK, r + 56, CHUNK); s_f[i].got |= 1u << k; s_f[i].len = n * CHUNK; if (s_f[i].got == (1u << n) - 1) s_f[i].have = 1; }
static int ready(void) { int k, n = 0; for (k = 0; k < QN && s_f[(s_next + k) % QN].no == s_next + k && s_f[(s_next + k) % QN].have; k++) n++; return n; }
static void pump(void) { int i, n = s_busy, b = s_buf; if (n) { if (!d_read_ready()) return; if (d_read_wait() < n * 2352) { hle_log("film: read error\n"); s_left = 0; s_busy = 0; return; } s_busy = 0; }
	if (s_left > 0 && ready() <= QN - 8) { int k = s_left < SECS ? s_left : SECS; s_buf ^= 1; d_read_start(s_pos * 2352, s_rd[s_buf], k * 2352); s_pos += k; s_left -= k; s_busy = k; }
	for (i = 0; i < n; i++) sector(s_rd[b] + i * 2352); }
/* 1: ended with the start key */
int film_play(int lba, int secs, int last) { u64 t0; int page = 0, shown = 0, late = 0, bad = 0, skip = 0, was = ~0, i; u32 us = 0; tables(); s_pos = lba; s_left = secs; s_busy = s_buf = s_first = s_next = 0; for (i = 0; i < QN; i++) s_f[i].no = -1; xa_start(8000);
	while (ready() < 4 && (s_left > 0 || s_busy)) { pump(); if (s_busy && !d_read_ready()) plat_sleep_us(2000); if (plat_quit()) break; }
	t0 = plat_us();
	while (!plat_quit() && !skip) { u64 due, now; int k, ok; pump(); if (last && s_next > last) break;
		if (!ready()) { if (s_left <= 0 && !s_busy) { for (k = 1; k < QN && !(s_f[(s_next + k) % QN].no == s_next + k && s_f[(s_next + k) % QN].have); k++) ; if (k == QN) break; s_next += k; bad += k; } else if (s_first && s_f[s_next % QN].no == s_next && s_f[(s_next + 1) % QN].no == s_next + 1 && s_f[(s_next + 1) % QN].have) { s_next++; bad++; } else hle_wait(); continue; }
		due = t0 + (u64)(s_next - s_first) * 33333; now = plat_us(); if (now > due + 33333 && ready() > 1) { late++; s_next++; continue; }
		page ^= 1; k = s_next % QN; ok = picture(s_d[k], s_f[k].len, gpu_filmPage(page), 1024); us += (u32)(plat_us() - now); s_next++; if (!ok) { bad++; page ^= 1; continue; }
		while (plat_us() < due) { int b; pump(); hle_wait(); b = plat_buttons() & (PAD_START | PAD_CIR); if (b & ~was) { skip = 1; break; } was = b; }
		if (!skip) { gpu_filmShow(page); shown++; } hle_poll(); }
	if (s_busy) { if (!d_packed()) p_read_wait(); s_busy = 0; } xa_stop(); hle_log("film: %d pictures shown, %d left out, %d damaged, %d us to decode one%s\n", shown, late, bad, shown ? us / shown : 0, skip ? ", ended with a key" : "");
	for (i = 0; skip && i < 60 && plat_buttons() & (PAD_START | PAD_CIR) && !plat_quit(); i++) hle_wait(); return skip; }

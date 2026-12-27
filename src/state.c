/* Save states: everything the game knows (the console's memory, picture and sound memory, our own variables) in one packed file for each slot.
   All variables have fixed places, so addresses of them stay right in a later run; only the code may lie elsewhere (shift).
   The game runs on a stack of its own (rt.c), which is one of the variables: the state is made and loaded from outside, while the game waits in VSync.
   The memory card is not part of it: loading a state never takes away a game saved in the meantime. */
#include "plat_api.h"
#include "state.h"
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned u32; typedef unsigned long long u64;
void *memcpy(void *, const void *, __SIZE_TYPE__); void *memset(void *, int, __SIZE_TYPE__); void *memmove(void *, const void *, __SIZE_TYPE__); int hle_sprintf(char *o, const char *f, ...);
extern char g_ram[], st_d0[], st_d1[], st_b0[], st_r0[], st_r1[]; extern const u32 g_buildId;

/* ---- packing: runs and repeats up to 64 KB back ---- */
static u8 *lz_len(u8 *o, u32 n) { for (; n >= 255; n -= 255) *o++ = 255; *o++ = n; return o; }
static u32 rd4(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
static int lz_pack(const u8 *s, int n, u8 *out) {
	static NOSAVE int h[4096]; const u8 *lit = s, *p = s, *e = s + n; u8 *o = out; int miss = 0; memset(h, 0xff, sizeof h);
	while (p + 8 < e) { u32 v = rd4(p); int k = (v * 2654435761u) >> 20, c = h[k]; const u8 *q = s + c; h[k] = p - s;
		if (c < 0 || p - q > 65535 || rd4(q) != v) { p += 1 + (miss++ >> 6); continue; }
		{ const u8 *a = p + 4, *b = q + 4; u32 l = p - lit, m; u8 *t = o++; while (a < e && *a == *b) a++, b++; m = a - p - 4;
			*t = (l > 14 ? 15 : l) << 4 | (m > 14 ? 15 : m); if (l > 14) o = lz_len(o, l - 15); memcpy(o, lit, l); o += l; *o++ = p - q; *o++ = (p - q) >> 8; if (m > 14) o = lz_len(o, m - 15); p = lit = a; miss = 0; } }
	{ u32 l = e - lit; *o++ = (l > 14 ? 15 : l) << 4; if (l > 14) o = lz_len(o, l - 15); memcpy(o, lit, l); o += l; } return o - out; }
static int lz_unpack(const u8 *s, int n, u8 *out, int cap) {             /* 1 = exactly cap bytes came out */
	const u8 *e = s + n; u8 *o = out, *oe = out + cap;
	while (s < e) { u32 t = *s++, l = t >> 4, m = t & 15, d; if (l == 15) { u32 c; do { if (s >= e) return 0; c = *s++; l += c; } while (c == 255); }
		if (l > (u32)(e - s) || l > (u32)(oe - o)) return 0; memcpy(o, s, l); o += l; s += l; if (s >= e) break; if (e - s < 2) return 0; d = s[0] | s[1] << 8; s += 2;
		if (m == 15) { u32 c; do { if (s >= e) return 0; c = *s++; m += c; } while (c == 255); } m += 4; if (!d || d > (u32)(o - out) || m > (u32)(oe - o)) return 0;
		if (d >= m) { memcpy(o, o - d, m); o += m; } else while (m--) { *o = o[-(int)d]; o++; } }
	return o == oe; }
static u32 sum(u32 h, const void *p, int n) { const u32 *s = p; u32 a = 0x9e3779b9 ^ h, b = h << 5 | h >> 27; for (n >>= 4; n; n--, s += 4) { a = (a ^ s[0]) * 0x01000193; b += a ^ s[1]; a = (a << 7 | a >> 25) + s[2]; b = (b << 11 | b >> 21) ^ s[3] ^ a; } return (a ^ b * 0x85ebca6b) + b; }

/* ---- the parts, in the order of the file: which screen and map are loaded has to be known before their variables come ---- */
static int part(int k, char **a, char **b, int *raw) { *raw = 0;
	switch (k) { case 0: *a = st_d0; *b = st_d1; return 1; case 1: *a = st_b0; *b = st_r0; return 1; case 2: *a = st_r0; *b = st_r1; *raw = 1; return 1;
	case 3: *a = g_ram; *b = g_ram + 0x200000; *raw = 1; return 1; }    /* the console's memory: no addresses of ours */
	return 0; }
enum { PARTS = 4, CH = 0x10000 };
unsigned state_sums(unsigned *o) { int k, raw; char *a, *b; u32 t = 0; for (k = 0; k < PARTS; k++) { o[k] = part(k, &a, &b, &raw) ? sum(k, a, b - a) : 0; t = t * 31 + o[k]; } return t; }

/* ---- the file: header, then for every 64 KB at most: size, packed size, data (filled up to 16 bytes), all in pieces of CH bytes with one sum over them ---- */
static NOSAVE u8 s_io[CH * 2 + 4096] __attribute__((aligned(16))), s_un[CH] __attribute__((aligned(16))); static NOSAVE int s_h, s_pos, s_n, s_at, s_bad; static NOSAVE u32 s_sum; static NOSAVE StHead s_head; extern char g_dir[];
static void path(char *o, int slot, const char *x) { if (slot < 0) hle_sprintf(o, "%s/states", g_dir); else hle_sprintf(o, "%s/states/slot%d%s", g_dir, slot + 1, x); }
#define MAGIC 0x31545350
static u32 where(void) { char *c0, *c1; u32 v[8], a = g_buildId; int i; hle_code(&c0, &c1); v[0] = (u32)g_ram; v[1] = (u32)st_d0; v[2] = (u32)st_b0; v[3] = (u32)st_r0; v[4] = (u32)st_r1; v[5] = sizeof(StHead); v[6] = c1 - c0; v[7] = (u32)g_ram; for (i = 0; i < 8; i++) a = (a ^ v[i]) * 0x01000193, a ^= a >> 15; return a; }
int state_head(int slot, StHead *h) {                                    /* 0 empty, 1 fits, 2 made by another version of the program */
	char p[320], t[320]; int f, z, ok; path(p, slot, "");
	if (p_stat(p, &z) != 1) { path(t, slot, ".tmp"); if (p_stat(t, &z) != 1) return 0; f = p_open(t, 0); if (f < 0) return 0; ok = p_read(f, 0, h, sizeof *h) == (int)sizeof *h && h->magic == MAGIC && (int)(sizeof *h + h->len) == z; p_close(f); if (!ok || p_rename(t, p)) return 0; }      /* power went off between the two steps */
	f = p_open(p, 0); if (f < 0) return 0; ok = p_read(f, 0, h, sizeof *h) == (int)sizeof *h && h->magic == MAGIC; p_close(f); return !ok ? 2 : h->where == where() ? 1 : 2; }
static void out(int all) { while (s_n >= CH || (all && s_n)) { int n = s_n < CH ? s_n : CH; s_sum = sum(s_sum, s_io, n); if (!s_bad && p_write(s_h, s_pos, s_io, n) != n) s_bad = 1; s_pos += n; s_n -= n; if (s_n) memcpy(s_io, s_io + CH, s_n); } }
static void put(const char *a, const char *b) { while (a < b && !s_bad) { int n = b - a < CH / 2 ? b - a : CH / 2; u32 *q = (u32 *)(s_io + s_n); int k = lz_pack((const u8 *)a, n, (u8 *)(q + 4)); q[0] = n; q[1] = k; q[2] = q[3] = 0; while (k & 15) ((u8 *)(q + 4))[k++] = 0; s_n += 16 + k; a += n; out(0); } }
int state_save(int slot, const u16 *thumb, int map) {
	char a[320], b[320], *x, *y; int i, raw; StHead *h = &s_head; u64 now = hle_now(); char *c0, *c1; hle_code(&c0, &c1);
	path(a, -1, ""); p_mkdir(a); path(a, slot, ".tmp"); path(b, slot, ""); s_h = p_open(a, 1); if (s_h < 0) return -1;
	memset(h, 0, sizeof *h); h->magic = MAGIC; h->where = where(); h->code = (u32)c0; h->map = map; plat_date(h->date, sizeof h->date); memcpy(h->thumb, thumb, sizeof h->thumb);
	s_bad = p_write(s_h, 0, h, sizeof *h) != (int)sizeof *h; s_pos = sizeof *h; s_n = 0; s_sum = 0;
	{ static NOSAVE u64 t[2]; t[0] = now; put((char *)t, (char *)(t + 2)); }
	for (i = 0; i < PARTS && !s_bad; i++) if (part(i, &x, &y, &raw)) put(x, y);
	out(1); h->len = s_pos - sizeof *h; h->check = s_sum; if (!s_bad && p_write(s_h, 0, h, sizeof *h) != (int)sizeof *h) s_bad = 1; p_close(s_h);
	if (s_bad) { p_remove(a); return -1; } p_remove(b); if (p_rename(a, b)) return -1;
	hle_log("program: state %d saved, map %x, %d bytes\n", slot + 1, map, h->len); return 0; }

/* the next n bytes of the file, in one piece */
static u8 *in(int n) { if (s_at + n > s_n) { int k = s_n - s_at, z = s_head.len + sizeof s_head - s_pos; memmove(s_io, s_io + s_at, k); s_n = k; s_at = 0; if (z > CH) z = CH; if (z > 0 && p_read(s_h, s_pos, s_io + s_n, z) == z) { s_n += z; s_pos += z; } if (n > s_n) return 0; } s_at += n; return s_io + s_at - n; }
/* a word that is an address of code goes along with the code. One that is the same now as in the state is a constant and no address: the addresses of this run are other ones */
static int get(char *a, char *b, int raw, u32 from, u32 len, u32 by) {
	while (a < b) { u32 *q = (u32 *)in(16); int n = b - a < CH / 2 ? b - a : CH / 2, k; u8 *s; if (!q || q[0] != (u32)n) return 0; k = q[1]; if (k < 0 || k > CH) return 0; s = in((k + 15) & ~15); if (!s) return 0;
		if (raw || !by) { if (!lz_unpack(s, k, (u8 *)a, n)) return 0; }
		else { u32 *o = (u32 *)a; const u32 *w = (const u32 *)s_un; int i; if (!lz_unpack(s, k, s_un, n)) return 0; for (i = 0; i < n >> 2; i++) { u32 v = w[i]; if (v - from < len && v != o[i]) v += by; o[i] = v; } for (i = n & ~3; i < n; i++) a[i] = s_un[i]; }
		a += n; }
	return 1; }
int state_load(int slot) {                                               /* 0 good; < 0: nothing was changed */
	char p[320], *x, *y, *c0, *c1; int r = state_head(slot, &s_head), z, i, raw, ok; u32 h = 0, by, code; if (r != 1) return r ? -4 : -2;
	path(p, slot, ""); s_h = p_open(p, 0); if (s_h < 0) return -2; z = p_size(s_h); ok = z == (int)(sizeof s_head + s_head.len);
	for (i = 0; ok && i < (int)s_head.len; i += CH) { int n = s_head.len - i < CH ? s_head.len - i : CH; ok = p_read(s_h, sizeof s_head + i, s_io, n) == n; if (ok) h = sum(h, s_io, n); }
	if (!ok || h != s_head.check) { p_close(s_h); return -2; }
	hle_code(&c0, &c1); code = s_head.code; by = (u32)c0 - code; s_pos = sizeof s_head; s_n = s_at = 0; gpu_forget();
	{ static NOSAVE u64 t[2]; ok = get((char *)t, (char *)(t + 2), 1, 0, 0, 0); if (ok) hle_setNow(t[0]); }
	for (i = 0; ok && i < PARTS; i++) { if (part(i, &x, &y, &raw)) ok = get(x, y, raw, code, c1 - c0, by); }
	p_close(s_h); if (!ok) { hle_log("program: state does not unpack\n"); p_exit(5); }
	gpu_restored(); hle_log("program: state %d loaded, map %x, code moved by %x\n", slot + 1, s_head.map, by); return 0; }

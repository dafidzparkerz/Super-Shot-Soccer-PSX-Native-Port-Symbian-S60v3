// The finished picture (PS1 colours) to the screen or a bitmap of W x H pixels, 16 or 32 bit.
// A picture as wide as the screen is copied line by line with black bars above and below, any other size is stretched to all of it.
#include "plat_api.h"
#include "state.h"
#define C32(c) (0xff000000u | ((c) & 31) << 19 | ((c) & 0x3e0) << 6 | ((c) >> 7 & 0xf8))
#define C16(c) (((c) & 31) << 11 | ((c) & 0x3e0) << 1 | ((c) >> 10 & 31))
/* Eight pixels are written with one instruction: that is much quicker on the phone than eight single writes, because the bitmap is not in the cache */
#if defined(__arm__)
void line32(unsigned *d, const unsigned short *s, int n); void line16(unsigned short *d, const unsigned short *s, int n);              /* n: a multiple of 8 */
#define P32(o, w) " and r3, " w ", #0x1f\n and r4, " w ", #0x3e0\n orr " o ", lr, r3, lsl #19\n and r3, " w ", #0x7c00\n orr " o ", " o ", r4, lsl #6\n orr " o ", " o ", r3, lsr #7\n" \
	" and r3, " w ", #0x1f0000\n and r4, " w ", #0x3e00000\n and " w ", " w ", #0x7c000000\n orr " w ", lr, " w ", lsr #23\n orr " w ", " w ", r3, lsl #3\n orr " w ", " w ", r4, lsr #10\n"
#define P16(w) " and r12, r3, " w "\n and lr, r4, " w "\n and " w ", r3, " w ", lsr #10\n orr " w ", " w ", r12, lsl #11\n orr " w ", " w ", lr, lsl #1\n"
__asm__(".text\n.arm\n.align 5\n.global line32\n.type line32,%function\nline32:\n stmfd sp!, {r4-r11, lr}\n mov lr, #0xff000000\n"
"1: ldmia r1!, {r6, r8, r10, r12}\n pld [r1, #48]\n" P32("r5", "r6") P32("r7", "r8") P32("r9", "r10") P32("r11", "r12") " subs r2, r2, #8\n stmia r0!, {r5-r12}\n bgt 1b\n ldmfd sp!, {r4-r11, pc}\n"
".align 5\n.global line16\n.type line16,%function\nline16:\n stmfd sp!, {r4-r10, lr}\n mov r3, #0x1f\n orr r3, r3, r3, lsl #16\n mov r4, r3, lsl #5\n"
"1: ldmia r1!, {r5-r8}\n pld [r1, #48]\n" P16("r5") P16("r6") P16("r7") P16("r8") " subs r2, r2, #8\n stmia r0!, {r5-r8}\n bgt 1b\n ldmfd sp!, {r4-r10, pc}\n");
#else
static void line32(unsigned *d, const unsigned short *s, int n) { for (; n >= 8; n -= 8, d += 8, s += 8) { unsigned a = s[0], b = s[1], c = s[2], e = s[3]; __builtin_prefetch(s + 32); d[0] = C32(a); d[1] = C32(b); d[2] = C32(c); d[3] = C32(e); a = s[4]; b = s[5]; c = s[6]; e = s[7]; d[4] = C32(a); d[5] = C32(b); d[6] = C32(c); d[7] = C32(e); } for (; n; n--) { *d++ = C32(*s); s++; } }
static void line16(unsigned short *d, const unsigned short *s, int n) { if (!((unsigned long)d & 2)) for (; n >= 2; n -= 2, d += 2, s += 2) { unsigned a = s[0], b = s[1]; *(unsigned *)d = C16(a) | C16(b) << 16; } for (; n; n--) { *d++ = C16(*s); s++; } }
#endif
static void black(char *d, int n) { for (; n >= 4; n -= 4, d += 4) *(unsigned *)d = 0xff000000u; }
static void black16(char *d, int n) { for (; n >= 4; n -= 4, d += 4) *(unsigned *)d = 0; }
void gt_show(void *dst, int pitch, int bits, int W, int H, const unsigned short *p, int w, int h, int st) {
	char *d = dst; int y, x, last = -1; static NOSAVE unsigned lb[640]; static NOSAVE unsigned short xm[640]; static NOSAVE int xw, xW;
	if (w == W && h <= H) { int t = (H - h) / 2;
		for (y = 0; y < H; y++, d += pitch) if (y < t || y >= t + h) { if (bits == 32) black(d, W * 4); else black16(d, W * 2); } else { if (bits == 32) line32((unsigned *)d, p, W); else line16((unsigned short *)d, p, W); p += st; }
		return; }
	if (W == 320 && H == 240 && (w == 384 || w == 640)) { static NOSAVE unsigned one[160]; void gpu_line(unsigned short *, const unsigned short *, int); int gpu_line32(unsigned *, const unsigned short *, int); st *= h / H;      /* by way of one line that stays in the cache */
		for (y = 0; y < H; y++, d += pitch, p += st) { if (bits == 32 && gpu_line32((unsigned *)d, p, w)) continue; gpu_line((unsigned short *)one, p, w); if (bits == 32) line32((unsigned *)d, (unsigned short *)one, W); else line16((unsigned short *)d, (unsigned short *)one, W); }
		return; }
	if (W > 640) W = 640; if (xw != w || xW != W) { for (x = 0; x < W; x++) xm[x] = x * w / W; xw = w; xW = W; }
	for (y = 0; y < H; y++, d += pitch) { int sy = y * h / H; const unsigned short *s = p + sy * st;
		if (sy != last) { last = sy;
			if (w * 2 == W) {                                                        // twice as wide (Nokia E6): no table, two pixels at a time
				if (bits == 32) { unsigned *o = lb; for (x = 0; x < w; x++, o += 2) { unsigned c = s[x]; c = C32(c); o[0] = c; o[1] = c; } }
				else { unsigned *o = lb; for (x = 0; x < w; x++) { unsigned c = s[x]; c = C16(c); *o++ = c | c << 16; } } }
			else if (bits == 32) for (x = 0; x < W; x++) { unsigned c = s[xm[x]]; lb[x] = C32(c); } else for (x = 0; x < W; x++) { unsigned c = s[xm[x]]; ((unsigned short *)lb)[x] = C16(c); } }
		__builtin_memcpy(d, lb, W * bits / 8); } }

/* How the phone's memory behaves, for the log: 256 KB written in halves, words and eight words at a time, in halves after the line was fetched, one word read of every line; then a whole picture brought to 32 bits */
void mem_test(unsigned *buf, unsigned (*us)(void), unsigned *out) { unsigned t, i, k, sum = 0; volatile unsigned short *h; volatile unsigned *w = buf;
	for (k = 0; k < 6; k++) { t = us();
		if (k == 0 || k == 3) for (h = (volatile unsigned short *)buf, i = 0; i < 0x20000; i += 16, h += 16) { if (k) __builtin_prefetch((const void *)(h + 32)); h[0] = i; h[1] = i; h[2] = i; h[3] = i; h[4] = i; h[5] = i; h[6] = i; h[7] = i; h[8] = i; h[9] = i; h[10] = i; h[11] = i; h[12] = i; h[13] = i; h[14] = i; h[15] = i; }
		else if (k == 1) for (i = 0; i < 0x10000; i += 8) { w[i] = i; w[i + 1] = i; w[i + 2] = i; w[i + 3] = i; w[i + 4] = i; w[i + 5] = i; w[i + 6] = i; w[i + 7] = i; }
#if defined(__arm__)
		else if (k == 2) { unsigned *d = buf, n = 0x2000; __asm__ volatile("1: stmia %0!, {r2-r9}\n subs %1, %1, #1\n bne 1b\n" : "+r"(d), "+r"(n) : : "r2", "r3", "r4", "r5", "r6", "r7", "r8", "r9", "cc", "memory"); }
#endif
		else if (k == 4) for (i = 0; i < 0x10000; i += 8) sum += w[i];
		else if (k == 5) for (i = 0; i < 240; i++) line32(buf, (const unsigned short *)buf + (i & 127) * 1024, 320);
		out[k] = us() - t; } }

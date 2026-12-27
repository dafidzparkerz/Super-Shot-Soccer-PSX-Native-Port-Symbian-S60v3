// The PS1 graphics chip in software. Whole numbers only. Everything is drawn into VRAM as on the console; the shown part is brought to the phone's size.
#include <sys/types.h>
#include <libgte.h>
#include <libgpu.h>
#include <libetc.h>
#include "plat_api.h"
#include "state.h"
#include "spad.h"
void *memcpy(void *, const void *, __SIZE_TYPE__); void *memset(void *, int, __SIZE_TYPE__); void *memmove(void *, const void *, __SIZE_TYPE__);
typedef short s16; typedef long long s64;
#define VW 1024
#define VH 512
#define CIN static inline __attribute__((always_inline))
/* The phone's code cache holds 16 KB. What runs for every polygon lies together in this order (src/state.ld sorts .text.h.*), everything else is kept out of there and out of these functions */
#ifdef __arm__
#define HOT(n) __attribute__((noinline, section(".text.h." #n)))
#define COLD __attribute__((noinline, section(".text.z")))
#define HOTASM ".section .text.h.30, \"ax\", %progbits\n"
#else
#define HOT(n) __attribute__((noinline))
#define COLD __attribute__((noinline))
#endif
static RAW u16 s_vram[VW * VH + 2048] __attribute__((aligned(32)));
// The same texels for reading, one block of 128 bytes x 256 lines for every 64 words of VRAM. In VRAM itself the lines of a texture are 2048 bytes
// apart, so that a 16 KB cache with 4 ways holds only 8 of them. Uploads are repeated here at once, drawn parts (s_dirty, one bit a block) when they are used.
static NOSAVE u8 s_tex[36 * 32768] __attribute__((aligned(32)));
static u32 s_dirty; static int s_drawn;
static DISPENV s_disp; static DRAWENV activeDrawEnv; static int s_dispOn; NOSAVE int s_skipDraw, s_noShow;
struct GpuStats { unsigned tris, rects, px, texpx, semipx, gpx, spans, skipped; } g_gs;

// ---- target ------------------------------------------------------------------------------------------------------
static struct { u16 *base; int stride, x0, y0, x1, y1;       // clip, x1/y1 exclusive
	int ofx, ofy, kx, ky; u32 pages; } T;                      // a corner lies at ((x + ofx) * kx >> 8, ...) in 1/16 pixels
// The 3D part of a race can be drawn smaller, g_optW x g_optH: into s_lo, up to the list entry s_lowEnd where the instruments begin. Then it is stretched
// on its way to the screen (gpu_line). A match is 384 wide and has three lists: field, figures, instruments. Only the lines the instruments touch (hud) are brought to VRAM, in full size, before
// these are drawn. keep: s_lo still holds the other lines of the picture at x, y; lowFlat() puts them into VRAM as well, for whoever wants to read them there. y0, y1: the lines in use
NOSAVED int g_optW = 384, g_optH = 240; int g_lowWorld, g_lowFlat, g_lowStat[4]; static int s_lowWant; u32 s_lowEnd; static NOSAVE u16 s_lo[320 * 240] __attribute__((aligned(32))); static struct { int on, x, y, y0, y1, keep, stage; u8 hud[240]; } s_low; static NOSAVED int s_lw = 320, s_lh = 240;
#define LW 384
/* 3D Reso AUTO: the size follows the time the pictures take. busy: us for the last step with a picture drawn, room: what there is for one. Down at once when it does not fit, up when the larger one
   would fit for a while; a step up that had to be taken back makes the next one wait longer */
NOSAVED int g_optAuto; int g_paceStat[4]; static NOSAVED int s_pace, s_paceHigh, s_paceOk, s_paceNeed = 30, s_paceAge; static const short s_paceSize[3][2] = { { 320, 240 }, { 256, 192 }, { 192, 144 } };
void gpu_pace(int busy, int room) { int k = s_pace; if (!g_optAuto || !g_lowStat[0]) return; g_paceStat[s_pace]++; s_paceAge++; if (busy > room * 4) return;            // loading, not drawing
	if (busy > room - 1000) { s_paceOk = 0; if (++s_paceHigh >= 2 || busy > room * 5 / 4) { s_paceHigh = 0; if (s_pace < 2) { s_pace++; if (s_paceAge < 60) s_paceNeed = s_paceNeed >= 240 ? 480 : s_paceNeed * 2; } } }
	else { s_paceHigh = 0; if (s_pace && busy + (s_pace == 2 ? 4000 : 3500) < room - 1500) { if (++s_paceOk >= s_paceNeed) { s_paceOk = 0; s_pace--; } } else if (s_paceOk) s_paceOk--; if (s_paceAge > 900) s_paceNeed = 30; }
	if (s_pace != k) s_paceAge = 0; g_optW = s_paceSize[s_pace][0]; g_optH = s_paceSize[s_pace][1]; }
static struct { const u8 *tex; const u16 *clut, *cl0; u32 key, mask; int solid, solid0; u32 part, mark; int mode, uand, uor, vand, vor, win; u32 mset, mchk; int dith; } X;   // mset, mchk: 0x8000 = pixels get the mask bit / pixels that have it stay as they are
// dithering, as the console does it with every lit or shaded polygon: -4..3 of 255 is added before the colour is cut to 5 bits. One word a line, the pixel's own number times 32 in the top byte
#define D4(a, b, c, d) ((u32)((a) * 32 & 255) << 24 | (u32)((b) * 32 & 255) << 16 | (u32)((c) * 32 & 255) << 8 | (u32)((d) * 32 & 255))
static const u32 s_dit[2][4] = { { 0, 0, 0, 0 }, { D4(-4, 0, -3, 1), D4(2, -2, 3, -1), D4(-3, 1, -4, 0), D4(3, -1, 2, -2) } }; static const u32 *s_dw = s_dit[0]; static u16 s_pat[16] __attribute__((aligned(8))); static u32 s_patOr;
#define DITX(d) ((u32)(d) >> 1 & 3)
#define DITW(d) ({ const u16 *d_ = (d); u32 o_ = d_ - T.base, w_ = s_dw[(T.stride == VW ? o_ / VW : o_ / (u32)T.stride) & 3], k_ = DITX(d_) * 8; k_ ? w_ << k_ | w_ >> (32 - k_) : w_; })
#define DNEXT(w) (w = w << 8 | w >> 24)
NOSAVED int s_ditherOn = 1; static int s_dirtyEnv = 1; static u16 s_clutMod[256];
/* the lines of each block of 64 x 256 that were drawn into since it was last copied (both ends included). Textures lie below the pictures in the same blocks: they need no copy */
static u8 s_dl0[32], s_dl1[32]; static int s_dith;         // s_dith: what the game wants. The reduced 3D part is drawn without: stretched, the pattern only looks coarse, and it costs a lot
static void dirtyLines(u32 m, int y0, int y1) { int i; for (i = 0; i < 32; i++) if (m >> i & 1) { int a = i < 16 ? y0 : y0 - 256, b = (i < 16 ? y1 : y1 - 256) - 1; if (a < 0) a = 0; if (b > 255) b = 255; if (b < a) continue; if (!(s_dirty >> i & 1)) { s_dl0[i] = a; s_dl1[i] = b; } else { if (a < s_dl0[i]) s_dl0[i] = a; if (b > s_dl1[i]) s_dl1[i] = b; } } }
/* Texture places are rounded to the middle of a texel, right for pixels that are whole numbers apart from the corner. In a smaller picture they lie between those, the last line of a
   sprite would read the line below its own in the texture (lines under and beside people). So there the place is taken a little less than half a pixel of the full size earlier, in 1/256 pixel */
static NOSAVED int s_texOff;
/* How far the place a texel is taken from is moved in a picture drawn smaller. Never as much as half a texel: with the camera far away a pixel is several texels wide, and the first row
   of every piece of grass came from the piece beside it in the texture (lines across the field when the ball flew high) */
#define OFFMAX 31000
CIN int texMove(int g) { g = (g >> 8) * s_texOff; return g > OFFMAX ? OFFMAX : g < -OFFMAX ? -OFFMAX : g; }
/* Menus are 640 x 480, four times the phone's screen. As on a television only every other line of them is drawn, the even ones in one picture and the odd ones in the next, at half height into the
   upper half of the picture's place; what is shown is the middle of both. f: which lines, news: something was drawn since the last showing, have: the other half is there, hold: pictures to be drawn whole */
static NOSAVE struct { int on, f, news, have, hold; } s_fld; NOSAVED int g_optField = 1; int g_fldStat[2];
CIN int fldRow(int y) { return (y - s_fld.f + 1) >> 1; }            // the first line of this half at or below line y
static COLD void setupTarget(void) { s_texOff = s_low.on ? 118 * s_lw / LW : 0;
	const RECT *c = &activeDrawEnv.clip; int i; s_dirtyEnv = 0; T.ofx = activeDrawEnv.ofs[0]; T.ofy = activeDrawEnv.ofs[1]; T.base = s_vram; T.stride = VW;
	T.x0 = c->x < 0 ? 0 : c->x; T.y0 = c->y < 0 ? 0 : c->y; T.x1 = c->x + c->w; T.y1 = c->y + c->h; if (T.x1 > VW) T.x1 = VW; if (T.y1 > VH) T.y1 = VH; if (T.x1 < T.x0) T.x1 = T.x0 = 0; if (T.y1 < T.y0) T.y1 = T.y0 = 0;        // an empty area: nothing may be written outside the picture memory
	T.pages = 0; for (i = T.x0 >> 6; i * 64 < T.x1; i++) { if (T.y0 < 256) T.pages |= 1u << i; if (T.y1 > 256) T.pages |= 0x10000u << i; } dirtyLines(T.pages, T.y0, T.y1);
	T.kx = T.ky = 4096;
	if (s_fld.on) { T.ky = 2048; T.ofy -= s_fld.f; T.y0 = fldRow(T.y0); T.y1 = fldRow(T.y1); }
	if (s_low.on) { int w = s_lw, h = s_lh, a = T.y0 - s_low.y, b = T.y1 - s_low.y; T.base = s_lo; T.stride = w; T.pages = 0; T.ofx -= s_low.x; T.ofy -= s_low.y; T.kx = w * 4096 / LW; T.ky = h * 4096 / 240;
		T.x0 = (T.x0 - s_low.x) * w; T.x0 = T.x0 < 0 ? 0 : (T.x0 + LW - 1) / LW; T.x1 = ((T.x1 - s_low.x) * w + LW - 1) / LW; if (T.x1 > w) T.x1 = w; if (a < 0) a = 0; if (b > 240) b = 240; if (b < a) b = a;
		T.y0 = (a * h + 239) / 240; T.y1 = (b * h + 239) / 240; if (a < s_low.y0) s_low.y0 = a; if (b > s_low.y1) s_low.y1 = b; }
	X.win = (activeDrawEnv.tw.w | activeDrawEnv.tw.h) != 0;
	X.uand = ~(activeDrawEnv.tw.w * 8) & 255; X.uor = (activeDrawEnv.tw.x & activeDrawEnv.tw.w) * 8;
	X.vand = ~(activeDrawEnv.tw.h * 8) & 255; X.vor = (activeDrawEnv.tw.y & activeDrawEnv.tw.h) * 8;
}
#define tx(x) ((x) * 16)
#define ty(y) ((y) * 16)
static u8 s_bver[32];                                                 // counts the changes of each block
static void texSync(int x, int y, int w, int h) {
	int j; if (x < 0) { w += x; x = 0; } if (y < 0) { h += y; y = 0; } if (x + w > VW) w = VW - x; if (y + h > VH) h = VH - y;
	if (w > 0 && h > 0) { int i; for (i = x >> 6; i <= (x + w - 1) >> 6; i++) { if (y < 256) s_bver[i]++; if (y + h > 256) s_bver[i + 16]++; } }
	while (w > 0) { int k = 64 - (x & 63); if (k > w) k = w;
		for (j = y; j < y + h; j++) memcpy(s_tex + ((j >> 8) * 16 + (x >> 6)) * 32768 + (j & 255) * 128 + (x & 63) * 2, s_vram + j * VW + x, k * 2);
		x += k; w -= k; } }

// ---- colour arithmetic ---------------------------------------------------------------------------------------------
CIN u32 addSat(u32 b, u32 f) {
	u32 t = (b & 0x7c1f) + (f & 0x7c1f), g = (b & 0x3e0) + (f & 0x3e0), m = t & 0x8020; t |= m - (m >> 5); m = g & 0x400; g |= m - (m >> 5);
	return (t & 0x7c1f) | (g & 0x3e0);
}
CIN u32 blend(int k, u32 b, u32 f) {
	if (k == 0) return ((b & 0x7bde) >> 1) + ((f & 0x7bde) >> 1);
	if (k == 1) return addSat(b, f);
	if (k == 3) return addSat(b, (f >> 2) & 0x1ce7);
	{ u32 t = ((b & 0x7c1f) | 0x8020) - (f & 0x7c1f), g = ((b & 0x3e0) | 0x400) - (f & 0x3e0), m = t & 0x8020; t &= m - (m >> 5); m = g & 0x400; g &= m - (m >> 5);
	  return (t & 0x7c1f) | (g & 0x3e0); }
}
CIN u32 sat5(u32 v) { return v > 31 ? 31 : v; }
CIN u32 modc(u32 c, u32 r, u32 g, u32 b) {                            // r,g,b 0..255, 128 = unchanged
	return sat5(((c & 31) * r) >> 7) | sat5((((c >> 5) & 31) * g) >> 7) << 5 | sat5((((c >> 10) & 31) * b) >> 7) << 10 | (c & 0x8000);
}

#if defined(__arm__)
CIN u32 clamp5(int v) { u32 r; __asm__("usat %0, #5, %1, asr #3" : "=r"(r) : "r"(v)); return r; }
#else
CIN u32 clamp5(int v) { return v < 0 ? 0 : v > 255 ? 31 : v >> 3; }
#endif
CIN u32 modd(u32 c, u32 r, u32 g, u32 b, int d) { return clamp5((int)((c & 31) * r >> 4) + d) | clamp5((int)((c >> 5 & 31) * g >> 4) + d) << 5 | clamp5((int)((c >> 10 & 31) * b >> 4) + d) << 10 | (c & 0x8000); }
CIN u32 shade(int r, int g, int b, int d) { return clamp5((r >> 16) + d) | clamp5((g >> 16) + d) << 5 | clamp5((b >> 16) + d) << 10; }
// ---- spans ---------------------------------------------------------------------------------------------------------
// TM 0 none 1: 4 bit 2: 8 bit 3: 15 bit; GS gouraud; SM -1 opaque else blend mode
typedef struct { int u, v, r, g, b, du, dv, dr, dg, db; } Grad;
typedef void (*SpanFn)(u16 *d, int n, const Grad *g, u32 flat);
CIN u32 texel(int tm, const u8 *t, const u16 *cl, u32 u, u32 v) {     // u,v 16.16
	u32 o = (v >> 9) & (255 << 7);
	if (tm == 1) { u32 b = t[o + ((u >> 17) & 127)]; return cl[(b >> ((u >> 14) & 4)) & 15]; }
	if (tm == 2) return cl[t[o + ((u >> 16) & 127) + ((u >> 8) & 32768)]];
	return *(const u16 *)(t + o + ((u >> 15) & 126) + ((u >> 7) & (3 << 15)));
}
CIN void span(u16 *d, int n, const Grad *G, u32 flat, int tm, int gs, int sm, int win) {
	int u = G->u, v = G->v, du = G->du, dv = G->dv, r = G->r, g = G->g, b = G->b, dr = G->dr, dg = G->dg, db = G->db;
	const u8 *t = X.tex; const u16 *cl = X.clut; u16 *e = d + n; u32 dw = gs ? DITW(d) : 0;
	do {
		u32 c;
		if (tm) {
			u32 uu = u, vv = v;
			if (win) { uu = ((((u >> 16) & X.uand) | X.uor) << 16) | (u & 0xffff); vv = (((v >> 16) & X.vand) | X.vor) << 16; }
			c = texel(tm, t, cl, uu, vv); u += du; v += dv;
			if (c) {
				if (gs) c = modd(c, (u32)r >> 16, (u32)g >> 16, (u32)b >> 16, (int)dw >> 29);
				if (sm >= 0 && (c & 0x8000)) c = blend(sm, *d, c) | 0x8000;
				*d = c;
			}
		} else {
			c = gs ? shade(r, g, b, (int)dw >> 29) : flat;
			if (sm >= 0) c = blend(sm, *d, c);
			*d = c;
		}
		if (gs) { r += dr; g += dg; b += db; DNEXT(dw); }
	} while (++d < e);
}
// one colour: eight words at a time (the phone writes a run of words much faster than single halves)
static void fillRow(u16 *d, int n, u32 c) { c |= c << 16; if ((u32)d & 2) { *d++ = c; if (!--n) return; }
#if defined(__arm__)
	if (n >= 24) { int k = -((u32)d >> 1) & 15; n -= k; for (; k > 0; k -= 2, d += 2) *(u32 *)d = c;
		__asm__ volatile("mov r4, %2\n mov r5, r4\n mov r6, r4\n mov r7, r4\n mov r8, r4\n mov r9, r4\n mov r12, r4\n mov lr, r4\n subs %1, %1, #16\n1: stmiage %0!, {r4-r9, r12, lr}\n subsge %1, %1, #16\n bge 1b\n add %1, %1, #16\n" : "+&r"(d), "+&r"(n) : "r"(c) : "r4", "r5", "r6", "r7", "r8", "r9", "r12", "lr", "cc", "memory"); }
#endif
	for (; n >= 2; n -= 2, d += 2) *(u32 *)d = c; if (n) *d = c; }
// sprites: 4 bit, one texel a pixel, two pixels from every byte
static void sp_spr(u16 *d, int n, const Grad *G, u32 f) { const u8 *t = X.tex + (G->v >> 9 & (255 << 7)); const u16 *cl = X.clut; u32 u = G->u >> 16 & 255, b, c;
	if (u & 1) { c = cl[t[u >> 1] >> 4]; if (c) *d = c; d++; n--; u++; }
	for (u >>= 1; n >= 2; n -= 2, d += 2, u++) { b = t[u & 127]; if (!b && !cl[0]) continue; c = cl[b & 15]; if (c) d[0] = c; c = cl[b >> 4]; if (c) d[1] = c; }
	if (n > 0) { c = cl[t[u & 127] & 15]; if (c) *d = c; } }
static void sp_01x(u16 *d, int n, const Grad *G, u32 f) { span(d, n, G, f, 0, 1, -1, 0); }
// a run of colours without a texture (the sky): one colour for two pixels, at most one step of 32 beside the exact one
static void sp_grad(u16 *d, int n, const Grad *G, u32 f) { if (s_dw != s_dit[0]) { sp_01x(d, n, G, f); return; } u32 r = G->r, g = G->g, b = G->b, dr = G->dr, dg = G->dg, db = G->db, c;
	if ((u32)d & 2) { *d++ = r >> 19 | (g >> 19) << 5 | (b >> 19) << 10; r += dr; g += dg; b += db; n--; } dr *= 2; dg *= 2; db *= 2;
	for (; n >= 2; n -= 2, d += 2, r += dr, g += dg, b += db) { c = r >> 19 | (g >> 19) << 5; c |= (b >> 19) << 10; *(u32 *)d = c | c << 16; } if (n > 0) *d = r >> 19 | (g >> 19) << 5 | (b >> 19) << 10; }
// the same with the mask bit (the fog lies on every pixel once: what it has covered is marked). Any kind of surface, the window included
// light of strength nothing, with the mask: only marks the pixels
static void markRow(u16 *d, int n) { u32 m = 0x80008000u; if ((u32)d & 2) { *d++ |= 0x8000; n--; }
#if defined(__arm__)
	if (n >= 16) __asm__ volatile("sub %1, %1, #16\n1: pld [%0, #64]\n ldmia %0, {r4-r9, r12, lr}\n orr r4, r4, %2\n orr r5, r5, %2\n orr r6, r6, %2\n orr r7, r7, %2\n orr r8, r8, %2\n orr r9, r9, %2\n orr r12, r12, %2\n orr lr, lr, %2\n subs %1, %1, #16\n stmia %0!, {r4-r9, r12, lr}\n bge 1b\n add %1, %1, #16\n" : "+&r"(d), "+&r"(n) : "r"(m) : "r4", "r5", "r6", "r7", "r8", "r9", "r12", "lr", "cc", "memory");
#endif
	for (; n >= 2; n -= 2, d += 2) *(u32 *)d |= m; if (n > 0) *d |= 0x8000; }
CIN void spanm(u16 *d, int n, const Grad *G, u32 flat, int tm, int gs, int sm) { if (!tm && !gs && sm > 0 && !(flat & 0x7fff) && X.mset) { markRow(d, n); return; } if (!tm && !gs && sm < 0 && !X.mchk) { fillRow(d, n, flat | X.mset); return; }
	/* the sky: one colour along the whole line, so only the four steps of the dither pattern differ */
	if (!tm && gs && sm < 0 && n >= 8 && !(G->dr | G->dg | G->db) && !X.mchk) { u32 w = DITW(d), q[4], i, p0, p1, m = X.mset; for (i = 0; i < 4; i++) { q[i] = shade(G->r, G->g, G->b, (int)w >> 29) | m; DNEXT(w); }
		if ((u32)d & 2) { *d++ = q[0]; n--; p0 = q[1] | q[2] << 16; p1 = q[3] | q[0] << 16; } else { p0 = q[0] | q[1] << 16; p1 = q[2] | q[3] << 16; }
		for (; n >= 8; n -= 8, d += 8) { ((u32 *)d)[0] = p0; ((u32 *)d)[1] = p1; ((u32 *)d)[2] = p0; ((u32 *)d)[3] = p1; } if (n >= 4) { ((u32 *)d)[0] = p0; ((u32 *)d)[1] = p1; d += 4; n -= 4; } if (n >= 2) { *(u32 *)d = p0; p0 = p1; d += 2; n -= 2; } if (n) *d = p0; return; }
	int u = G->u, v = G->v, r = G->r, g = G->g, b = G->b, win = X.win; const u8 *t = X.tex; const u16 *cl = X.clut; u16 *e = d + n; u32 set = X.mset, chk = X.mchk, dw = gs ? DITW(d) : 0;
	do { u32 c, o = *d;
		if (tm) { u32 uu = u, vv = v; if (win) { uu = ((((u >> 16) & X.uand) | X.uor) << 16) | (u & 0xffff); vv = (((v >> 16) & X.vand) | X.vor) << 16; } c = texel(tm, t, cl, uu, vv); u += G->du; v += G->dv;
			if (c && !(o & chk)) { if (gs) c = modd(c, (u32)r >> 16, (u32)g >> 16, (u32)b >> 16, (int)dw >> 29); if (sm >= 0 && (c & 0x8000)) c = blend(sm, o, c) | 0x8000; *d = c | set; } }
		else if (!(o & chk)) { c = gs ? shade(r, g, b, (int)dw >> 29) : flat; if (sm >= 0) c = blend(sm, o, c); *d = c | set; }
		if (gs) { r += G->dr; g += G->dg; b += G->db; DNEXT(dw); } } while (++d < e); }
// one colour with its dither pattern (the sheets of fog)
CIN void spanp(u16 *d, int n, int sm, int m) { const u16 *q = s_pat + ((d - T.base) / T.stride & 3) * 4; u16 *e = d + n; u32 x = DITX(d), set = X.mset, chk = X.mchk; do { u32 o = *d, c = q[x++ & 3]; if (m && (o & chk)) continue; if (sm >= 0) c = blend(sm, o, c); *d = m ? c | set : c; } while (++d < e); }
// one colour (or its pattern, p0 for the pixels 0 and 1 of four, p1 for 2 and 3) over what is there, two pixels at a time
// quick, not exact: where one colour's overflow pushes the next one over too, the third comes out one level (of 31) low. sub16a/b below and blend are exact
CIN u32 addSat2(u32 b, u32 f) { u32 t = b ^ f, s = b + f, m = (s ^ t) & 0x84208420u; s -= m; return s | (m - (m >> 5)); }
CIN u32 blend2(int k, u32 b, u32 f) { b &= 0x7fff7fff; if (k == 0) return ((b & 0x7bde7bde) >> 1) + ((f & 0x7bde7bde) >> 1); if (k == 1) return addSat2(b, f); if (k == 3) return addSat2(b, f >> 2 & 0x1ce71ce7); return addSat2(b ^ 0x7fff7fff, f) ^ 0x7fff7fff; }
#if defined(__arm__)
// a colour taken away from everything (the light of the hour lies over the whole picture outside): 16 pixels a turn, n a multiple of it. sub16a: one of the three colours only, m its place
void sub16a(u32 *d, int n, u32 f, u32 m); void sub16b(u32 *d, int n, u32 f);
__asm__(".text\n.arm\n.align 5\n.global sub16a\n.type sub16a,%function\nsub16a:\n stmfd sp!, {r4-r11, lr}\n orr r12, r3, #0x80000000\n orr r12, r12, #0x8000\n mvn r12, r12\n"
"1: pld [r0, #96]\n ldmia r0, {r4-r11}\n"
" and lr, r4, r3\n uqsub16 lr, lr, r2\n and r4, r4, r12\n orr r4, r4, lr\n and lr, r5, r3\n uqsub16 lr, lr, r2\n and r5, r5, r12\n orr r5, r5, lr\n and lr, r6, r3\n uqsub16 lr, lr, r2\n and r6, r6, r12\n orr r6, r6, lr\n and lr, r7, r3\n uqsub16 lr, lr, r2\n and r7, r7, r12\n orr r7, r7, lr\n and lr, r8, r3\n uqsub16 lr, lr, r2\n and r8, r8, r12\n orr r8, r8, lr\n and lr, r9, r3\n uqsub16 lr, lr, r2\n and r9, r9, r12\n orr r9, r9, lr\n and lr, r10, r3\n uqsub16 lr, lr, r2\n and r10, r10, r12\n orr r10, r10, lr\n and lr, r11, r3\n uqsub16 lr, lr, r2\n and r11, r11, r12\n orr r11, r11, lr\n"
" subs r1, r1, #16\n stmia r0!, {r4-r11}\n bgt 1b\n ldmfd sp!, {r4-r11, pc}\n"
".align 5\n.global sub16b\n.type sub16b,%function\nsub16b:\n stmfd sp!, {r4-r11, lr}\n mov r12, r2\n mov r2, #0x1f\n orr r2, r2, r2, lsl #16\n mov r3, r2, lsl #5\n mov lr, r2, lsl #10\n and r4, r12, r2\n and r5, r12, r3\n and r6, r12, lr\n"
"1: pld [r0, #96]\n ldmia r0, {r9-r12}\n"
" and r7, r9, r2\n uqsub16 r7, r7, r4\n and r8, r9, r3\n uqsub16 r8, r8, r5\n and r9, r9, lr\n uqsub16 r9, r9, r6\n orr r7, r7, r8\n orr r9, r9, r7\n and r7, r10, r2\n uqsub16 r7, r7, r4\n and r8, r10, r3\n uqsub16 r8, r8, r5\n and r10, r10, lr\n uqsub16 r10, r10, r6\n orr r7, r7, r8\n orr r10, r10, r7\n and r7, r11, r2\n uqsub16 r7, r7, r4\n and r8, r11, r3\n uqsub16 r8, r8, r5\n and r11, r11, lr\n uqsub16 r11, r11, r6\n orr r7, r7, r8\n orr r11, r11, r7\n and r7, r12, r2\n uqsub16 r7, r7, r4\n and r8, r12, r3\n uqsub16 r8, r8, r5\n and r12, r12, lr\n uqsub16 r12, r12, r6\n orr r7, r7, r8\n orr r12, r12, r7\n"
" stmia r0!, {r9-r12}\n ldmia r0, {r9-r12}\n"
" and r7, r9, r2\n uqsub16 r7, r7, r4\n and r8, r9, r3\n uqsub16 r8, r8, r5\n and r9, r9, lr\n uqsub16 r9, r9, r6\n orr r7, r7, r8\n orr r9, r9, r7\n and r7, r10, r2\n uqsub16 r7, r7, r4\n and r8, r10, r3\n uqsub16 r8, r8, r5\n and r10, r10, lr\n uqsub16 r10, r10, r6\n orr r7, r7, r8\n orr r10, r10, r7\n and r7, r11, r2\n uqsub16 r7, r7, r4\n and r8, r11, r3\n uqsub16 r8, r8, r5\n and r11, r11, lr\n uqsub16 r11, r11, r6\n orr r7, r7, r8\n orr r11, r11, r7\n and r7, r12, r2\n uqsub16 r7, r7, r4\n and r8, r12, r3\n uqsub16 r8, r8, r5\n and r12, r12, lr\n uqsub16 r12, r12, r6\n orr r7, r7, r8\n orr r12, r12, r7\n"
" subs r1, r1, #16\n stmia r0!, {r9-r12}\n bgt 1b\n ldmfd sp!, {r4-r11, pc}\n");
#endif
// a little light added to everything: while no colour of 16 pixels is half bright, nothing can pass white and a plain sum does. Stops at the first 16 where that is not so; returns the pixels done
#if defined(__arm__)
int add16(u32 *d, int n, u32 p0, u32 p1);
__asm__(".text\n.arm\n.align 5\n.global add16\n.type add16,%function\nadd16:\n stmfd sp!, {r1, r4-r11, lr}\n subs r1, r1, #16\n blt 2f\n"
"1: pld [r0, #64]\n ldmia r0, {r4-r11}\n orr r12, r4, r5\n orr lr, r6, r7\n orr r12, r12, r8\n orr lr, lr, r9\n orr r12, r12, r10\n orr lr, lr, r11\n orr r12, r12, lr\n bic r12, r12, #0x80000000\n bic r12, r12, #0x8000\n ldr lr, 3f\n tst r12, lr\n bne 2f\n"
" pld [r0, #96]\n mov lr, #0x80000000\n orr lr, lr, #0x8000\n"
" bic r4, r4, lr\n bic r5, r5, lr\n bic r6, r6, lr\n bic r7, r7, lr\n bic r8, r8, lr\n bic r9, r9, lr\n bic r10, r10, lr\n bic r11, r11, lr\n"
" add r4, r4, r2\n add r5, r5, r3\n add r6, r6, r2\n add r7, r7, r3\n add r8, r8, r2\n add r9, r9, r3\n add r10, r10, r2\n add r11, r11, r3\n stmia r0!, {r4-r11}\n subs r1, r1, #16\n bge 1b\n"
"2: add r1, r1, #16\n ldr r0, [sp], #4\n sub r0, r0, r1\n ldmfd sp!, {r4-r11, pc}\n3: .word 0x42104210\n");
#else
static int add16(u32 *d, int n, u32 p0, u32 p1) { int k = n, i; for (; n >= 16; n -= 16, d += 8) { u32 o = 0; for (i = 0; i < 8; i++) o |= d[i]; if (o & 0x42104210) break; for (i = 0; i < 8; i++) d[i] = (d[i] & 0x7fff7fff) + (i & 1 ? p1 : p0); } return k - n; }
#endif
CIN void flat2(u16 *d, int n, u32 p0, u32 p1, int sm) { u32 *w; int k; p0 &= 0x7fff7fff; p1 &= 0x7fff7fff; if ((u32)d & 2) { *d = blend(sm, *d, ((u32)d & 4 ? p1 : p0) >> 16); d++; n--; } w = (u32 *)d; if ((u32)w & 4) { u32 x = p0; p0 = p1; p1 = x; }
	if (sm == 1 && !((p0 | p1) & 0x42104210)) while (n >= 16) { k = add16(w, n, p0, p1); w += k >> 1; n -= k; if (n < 16) break; for (k = 0; k < 4; k++, w += 2) { w[0] = blend2(1, w[0], p0); w[1] = blend2(1, w[1], p1); } n -= 16; }
#if defined(__arm__)
	if (sm == 2 && p0 == p1 && n >= 16) { u32 r = p0 & 0x1f001f, g = p0 & 0x3e003e0, b = p0 & 0x7c007c00; k = n & ~15; if (!g && !b) sub16a(w, k, r, 0x1f001f); else if (!r && !b) sub16a(w, k, g, 0x3e003e0); else if (!r && !g) sub16a(w, k, b, 0x7c007c00); else sub16b(w, k, p0); w += k >> 1; n -= k; }
#endif
	for (k = n >> 2; k > 0; k--, w += 2) { u32 a = w[0], b = w[1]; w[0] = blend2(sm, a, p0); w[1] = blend2(sm, b, p1); } if (n & 2) { *w = blend2(sm, *w, p0); w++; p0 = p1; } if (n > 0 && n & 1) *(u16 *)w = blend(sm, *(u16 *)w, p0 & 0xffff); }
// the sheet of fog behind everything: only where nothing is yet. Mostly there is something, sixteen pixels are looked at together
static void pm_o(u16 *d, int n, const Grad *G, u32 f) { const u16 *q = s_pat + ((d - T.base) / T.stride & 3) * 4; u32 set = X.mset, chk = X.mchk, p0 = q[0] | q[1] << 16 | set | set << 16, p1 = q[2] | q[3] << 16 | set | set << 16, *w; int i;
	if (!chk && p0 == p1 && !((p0 ^ p0 >> 16) & 0xffff)) { fillRow(d, n, p0 & 0xffff); return; }              // black behind everything
	if ((u32)d & 2) { if (!(*d & chk)) *d = ((u32)d & 4 ? p1 : p0) >> 16; d++; n--; } w = (u32 *)d; if ((u32)w & 4) { u32 x = p0; p0 = p1; p1 = x; }
	while (n >= 2) { if (n >= 16 && chk) { u32 a = w[0], b = w[1], c = w[2], e = w[3]; a &= b; c &= e; a &= w[4]; c &= w[5]; a &= w[6]; c &= w[7]; if ((a & c & 0x80008000u) == 0x80008000u) { w += 8; n -= 16; continue; } }
		for (i = 0; i < 8 && n >= 2; i++, w++, n -= 2) { u32 o = *w, p = i & 1 ? p1 : p0; if (chk) { u32 m = o & 0x80008000u; if (m) { if (m == 0x80008000u) continue; m = m >> 15; m *= 0xffff; p = (o & m) | (p & ~m); } } *w = p; } }
	if (n > 0 && !(*(u16 *)w & chk)) *(u16 *)w = p0; }
// one colour over what is not marked yet, two pixels at a time
CIN void maskp(u16 *d, int n, int sm) { const u16 *q = s_pat + ((d - T.base) / T.stride & 3) * 4; u32 set = X.mset, set2 = set | set << 16, p0 = (q[0] | q[1] << 16) & 0x7fff7fff, p1 = (q[2] | q[3] << 16) & 0x7fff7fff, *w; int k;
	if (sm > 0 && !(p0 | p1) && set) { markRow(d, n); return; } if (!X.mchk) { spanp(d, n, sm, 1); return; } if ((u32)d & 2) { if (!(*d & 0x8000)) *d = blend(sm, *d, ((u32)d & 4 ? p1 : p0) >> 16) | set; d++; n--; } w = (u32 *)d; if ((u32)w & 4) { u32 x = p0; p0 = p1; p1 = x; }
	for (k = n >> 1; k > 0; k--, w++) { u32 o = *w, m = o & 0x80008000u, x;
#if defined(__arm__)
		if (!((u32)w & 31)) __asm__("pld [%0, #64]" : : "r"(w));
#endif
		if (m != 0x80008000u) { x = blend2(sm, o, p0) | set2; if (m) { m = (m >> 15) * 0xffff; x = (o & m) | (x & ~m); } *w = x; } x = p0; p0 = p1; p1 = x; }
	if (n & 1 && !(*(u16 *)w & 0x8000)) *(u16 *)w = blend(sm, *(u16 *)w, p0 & 0xffff) | set; }
#define PF(sm, nm) static void pp_##nm(u16 *d, int n, const Grad *G, u32 f) { const u32 *q = (const u32 *)s_pat + ((d - T.base) / T.stride & 3) * 2; flat2(d, n, q[0], q[1], sm); } static void pm_##nm(u16 *d, int n, const Grad *G, u32 f) { maskp(d, n, sm); } \
	static void sf_##nm(u16 *d, int n, const Grad *G, u32 f) { f |= f << 16; flat2(d, n, f, f, sm); }
static void pp_o(u16 *d, int n, const Grad *G, u32 f) { spanp(d, n, -1, 0); }
PF(0, a) PF(1, b) PF(2, c) PF(3, d)
static const SpanFn s_patFn[2][5] = { { pp_o, pp_a, pp_b, pp_c, pp_d }, { pm_o, pm_a, pm_b, pm_c, pm_d } };
static void sp_flat(u16 *d, int n, const Grad *G, u32 c) { fillRow(d, n, c); }
// 15 bit texture, texel for pixel: the picture itself drawn again (water, heat, night vision). Two pixels at a time, without dithering
#if defined(__arm__)
CIN u32 mul2(u32 l, u32 m) { u32 q = l * m; __asm__("uxtb16 %0, %0, ror #8\n usat16 %0, #5, %0" : "+r"(q)); return q; }
#else
CIN u32 mul2(u32 l, u32 m) { u32 q = l * m, a = q >> 8 & 255, b = q >> 24; return (a > 31 ? 31 : a) | (b > 31 ? 31 : b) << 16; }
#endif
CIN u32 lit2(u32 c, u32 r, u32 g, u32 b) { return mul2(c & 0x1f001f, r) | mul2(c >> 5 & 0x1f001f, g) << 5 | mul2(c >> 10 & 0x1f001f, b) << 10; }
CIN int span1(u16 *d, int n, const Grad *G, int gs, int sm, u32 set) { u32 u, r, g, b, set2 = set | set << 16; const u8 *t; if (G->du != 65536 || G->dv || X.win || X.mchk || (gs && (G->dr | G->dg | G->db))) return 0;
	u = (u32)G->u >> 16 & 255; t = X.tex + (G->v >> 9 & (255 << 7)); r = G->r >> 15 & 510; g = G->g >> 15 & 510; b = G->b >> 15 & 510;
	while (n > 0) { const u16 *s = (const u16 *)(t + (u >> 6) * 32768) + (u & 63); int k = 64 - (u & 63), one = (u32)d >> 1 & 1; if (k > n) k = n; n -= k; u = (u + k) & 255;
		while (k > 0) { u32 c, h, q; if (one || k == 1) { one = 0; c = *s++; k--; if (c) { q = gs ? lit2(c, r, g, b) : c & 0x7fff; h = c & 0x8000; if (sm >= 0 && h) q = blend(sm, *d, q); *d = q | h | set; } d++; continue; }
			if (!((u32)d & 28)) __builtin_prefetch((const char *)s + 64); c = (u32)s & 2 ? s[0] | (u32)s[1] << 16 : *(const u32 *)s; h = c & 0x80008000u;
			if (h != 0x80008000u) { if (!c) { s += 2; d += 2; k -= 2; continue; } if (h || !(c & 0xffff) || !(c >> 16)) { int i; for (i = 0; i < 2; i++) { u32 e = s[i]; if (!e) continue; q = gs ? lit2(e, r, g, b) : e & 0x7fff; if (sm >= 0 && (e & 0x8000)) q = blend(sm, d[i], q); d[i] = q | (e & 0x8000) | set; } s += 2; d += 2; k -= 2; continue; } }
			q = gs ? lit2(c, r, g, b) : c & 0x7fff7fff; if (sm >= 0 && h) q = blend2(sm, *(u32 *)d, q); *(u32 *)d = q | h | set2; s += 2; d += 2; k -= 2; } }
	return 1; }
// 8 and 15 bit textures times one colour (the picture itself, drawn again for water and heat): the products come from a table, a[place in the dither pattern][channel][value]
static u16 s_mulT[8][3][32]; static u32 s_mulK = ~0u; static u8 s_mulHave;
static __attribute__((noinline)) void mulTable(u32 k, int d) { int i, r = k & 255, g = k >> 8 & 255, b = k >> 16 & 255, q = d << 29 >> 29; u16 (*o)[32] = s_mulT[d]; if (s_mulK != k) { s_mulK = k; s_mulHave = 0; } s_mulHave |= 1 << d; for (i = 0; i < 32; i++) { o[0][i] = clamp5((i * r >> 4) + q); o[1][i] = clamp5((i * g >> 4) + q) << 5; o[2][i] = clamp5((i * b >> 4) + q) << 10; } }
CIN int spanK(u16 *d, int n, const Grad *G, int tm, int sm, u32 set) { u32 k, dw = DITW(d), u = G->u, v = G->v, du = G->du, dv = G->dv; const u8 *t = X.tex; const u16 *cl = X.clut; int i; if (tm < 2 || (G->dr | G->dg | G->db) || X.win || X.mchk) return 0;
	k = ((u32)G->r >> 16 & 255) | ((u32)G->g >> 16 & 255) << 8 | ((u32)G->b >> 16 & 255) << 16; for (i = 0; i < 4; i++) { int q = dw << i * 8 >> 29; if (s_mulK != k || !(s_mulHave >> q & 1)) mulTable(k, q); }
	do { u32 c = texel(tm, t, cl, u, v); u += du; v += dv; if (c) { const u16 (*o)[32] = (const u16 (*)[32])s_mulT[dw >> 29]; u32 q = o[0][c & 31] | o[1][c >> 5 & 31] | o[2][c >> 10 & 31]; if (sm >= 0 && (c & 0x8000)) q = blend(sm, *d, q); *d = q | (c & 0x8000) | set; } d++; DNEXT(dw); } while (--n > 0);
	return 1; }
#if defined(__arm__)
/* 8 bit texture with light, opaque or (run_8h) half transparent where the colour says so. As run_1; behind the dither: the mask bit to set */
void run_8(u16 *d, u32 uv, const u32 *steps, u32 rb, u32 gg, u32 dw, u32 set); void run_8h(u16 *d, u32 uv, const u32 *steps, u32 rb, u32 gg, u32 dw, u32 set);
#define RUN8(name, mix) ".align 5\n.global " name "\n.type " name ",%function\n" name ":\n stmfd sp!, {r4-r11, lr}\n ldmia r2, {r5-r9}\n mov r2, r1\n mov r1, r0\n ldr r4, [sp, #36]\n ldr r0, [sp, #40]\n" \
"2: uxtb r10, r2, ror #8\n mov r11, r2, lsr #24\n add r2, r2, r5\n tst r10, #128\n add r11, r8, r11, lsl #7\n addne r11, r11, #0x8000\n subne r11, r11, #0x80\n ldrb r11, [r11, r10]\n add r1, r1, #2\n add r11, r9, r11, lsl #1\n ldrh r11, [r11]\n cmp r11, #0\n beq 3f\n" \
" and r10, r11, #0x1f\n and r12, r11, #0x3e0\n smulbb r10, r10, r3\n and lr, r11, #0x7c00\n smulbt r12, r12, r4\n smulbt lr, lr, r3\n add r10, r10, r0, asr #18\n add r12, r12, r0, asr #13\n add lr, lr, r0, asr #8\n usat r10, #5, r10, asr #14\n usat r12, #5, r12, asr #19\n usat lr, #5, lr, asr #24\n orr r10, r10, r12, lsl #5\n ands r11, r11, #0x8000\n orr r10, r10, lr, lsl #10\n" mix \
" ldr r12, [sp, #44]\n orr r10, r10, r11\n orr r10, r10, r12\n strh r10, [r1, #-2]\n3: add r4, r4, r7\n add r3, r3, r6\n mov r0, r0, ror #24\n movs r10, r4, lsl #16\n bne 2b\n ldmfd sp!, {r4-r11, pc}\n"
__asm__(".text\n.arm\n" RUN8("run_8", "") RUN8("run_8h", " ldrhne r12, [r1, #-2]\n bicne r10, r10, #0x420\n bicne r12, r12, #0x8400\n bicne r12, r12, #0x20\n movne r12, r12, lsr #1\n addne r10, r12, r10, lsr #1\n"));
CIN int span8(u16 *d, int n, const Grad *G, int sm, u32 set) { u32 s[5]; int p = 0; if (X.win || X.mchk) return 0;
	s[0] = ((u32)(G->dv >> 8) << 16) + (u32)(G->du >> 8); s[1] = ((u32)(G->db >> 9) << 16) + (u32)(G->dr >> 9); s[2] = ((u32)(G->dg >> 9) << 16) - 1; s[3] = (u32)X.tex; s[4] = (u32)X.clut;
	while (p < n) { int k = n - p; if (k > 64) k = 64; (sm < 0 ? run_8 : run_8h)(d + p, ((u32)((G->v + p * G->dv) >> 8) << 16) + ((u32)((G->u + p * G->du) >> 8) & 0xffff), s, ((u32)((G->b + p * G->db) >> 9) << 16) + ((u32)((G->r + p * G->dr) >> 9) & 0xffff), ((u32)((G->g + p * G->dg) >> 9) << 16) | k, DITW(d + p), set); p += k; }
	return 1; }
#else
#define span8(d, n, G, sm, set) 0
#endif
// the same with any step
CIN int spanS(u16 *d, int n, const Grad *G, int gs, int sm, u32 set) { u32 u, du, r, g, b, set2 = set | set << 16; const u8 *t; u32 v = G->v, dv = G->dv; if (X.win || X.mchk || (gs && (G->dr | G->dg | G->db))) return 0;
	u = (u32)G->u << 8; du = (u32)G->du << 8; t = X.tex; r = G->r >> 15 & 510; g = G->g >> 15 & 510; b = G->b >> 15 & 510;
#define AT(u) *(const u16 *)(t + ((u) >> 30 << 15) + (v >> 9 & (255 << 7)) + ((u) >> 23 & 126))
#define ONE(e) { u32 e_ = e, q_; if (e_) { q_ = gs ? lit2(e_, r, g, b) : e_ & 0x7fff; if (sm >= 0 && (e_ & 0x8000)) q_ = blend(sm, *d, q_); *d = q_ | (e_ & 0x8000) | set; } d++; }
	if ((u32)d & 2) { ONE(AT(u)) u += du; v += dv; n--; }
	for (; n >= 2; n -= 2) { u32 c0 = AT(u), c1, c, h, q; u += du; v += dv; c1 = AT(u); u += du; v += dv; c = c0 | c1 << 16; h = c & 0x80008000u; if (!c) { d += 2; continue; }
		if (!c0 || !c1) { ONE(c0) ONE(c1) continue; }
		if (!gs && (sm < 0 || !h)) { *(u32 *)d = c | set2; d += 2; continue; }
		q = gs ? lit2(c, r, g, b) : c & 0x7fff7fff; if (sm >= 0 && h) { u32 z = blend2(sm, *(u32 *)d, q); if (h != 0x80008000u) { u32 m = (h >> 15) * 0xffff; z = (z & m) | (q & ~m); } q = z; } *(u32 *)d = q | h | set2; d += 2; }
	if (n) ONE(AT(u))
	return 1; }
#define F(tm, gs, sm, nm) static void sp_##tm##gs##nm(u16 *d, int n, const Grad *G, u32 f) { if (gs && tm == 2 && sm < 1 && span8(d, n, G, sm, 0)) return; if (tm == 3 && (span1(d, n, G, gs, sm, 0) || spanS(d, n, G, gs, sm, 0))) return; if (gs && tm > 1 && spanK(d, n, G, tm, sm, 0)) return; span(d, n, G, f, tm, gs, sm, 0); } \
	static void sw_##tm##gs##nm(u16 *d, int n, const Grad *G, u32 f) { span(d, n, G, f, tm, gs, sm, 1); } \
	static void sm_##tm##gs##nm(u16 *d, int n, const Grad *G, u32 f) { if (gs && tm == 2 && sm < 1 && span8(d, n, G, sm, X.mset)) return; if (tm == 3 && (span1(d, n, G, gs, sm, X.mset) || spanS(d, n, G, gs, sm, X.mset))) return; if (gs && tm > 1 && spanK(d, n, G, tm, sm, X.mset)) return; spanm(d, n, G, f, tm, gs, sm); }
#define F5(tm, gs) F(tm, gs, -1, o) F(tm, gs, 0, a) F(tm, gs, 1, b) F(tm, gs, 2, c) F(tm, gs, 3, d)
F5(0,0) F5(0,1) F5(1,0) F5(1,1) F5(2,0) F5(2,1) F5(3,0) F5(3,1)
#define R5(p, tm, gs) { p##_##tm##gs##o, p##_##tm##gs##a, p##_##tm##gs##b, p##_##tm##gs##c, p##_##tm##gs##d }
static const SpanFn s_spans[3][4][2][5] = {
	{ { { sp_flat, sf_a, sf_b, sf_c, sf_d }, { sp_grad, sp_01a, sp_01b, sp_01c, sp_01d } }, { { sp_spr, sp_10a, sp_10b, sp_10c, sp_10d }, R5(sp,1,1) }, { R5(sp,2,0), R5(sp,2,1) }, { R5(sp,3,0), R5(sp,3,1) } },
	{ { { sp_flat, sf_a, sf_b, sf_c, sf_d }, { sp_grad, sp_01a, sp_01b, sp_01c, sp_01d } }, { R5(sw,1,0), R5(sw,1,1) }, { R5(sw,2,0), R5(sw,2,1) }, { R5(sw,3,0), R5(sw,3,1) } },
	{ { R5(sm,0,0), R5(sm,0,1) }, { R5(sm,1,0), R5(sm,1,1) }, { R5(sm,2,0), R5(sm,2,1) }, { R5(sm,3,0), R5(sm,3,1) } } };
#define SPW (X.mset | X.mchk ? 2 : X.win)

// ---- fast rows: 4 bit texture on a picture page, no texture window ---------------------------------------------------
// uv: v 8.8 high, u 8.8 low; rb: b 8.7 high, r 8.7 low; g 8.7. Colour steps never leave 0..255 inside a triangle (+ a margin, see tri).
typedef struct { int xl, xr, dl, dr, n; u16 *row; int u, v, du, dv, uy, vy, r, g, b, dr_, dg_, db_, ry, gy, by; } Rows;
typedef void (*RowFn)(Rows *w);
#if defined(__arm__)
CIN u32 us5(int v) { u32 r; __asm__("usat %0, #5, %1, asr #14" : "=r"(r) : "r"(v)); return r; }
#else
CIN u32 us5(int v) { v >>= 14; return v < 0 ? 0 : v > 31 ? 31 : v; }
#endif
CIN void rows(Rows *w, int gs, int sm) {
	const u8 *tex = X.tex; const u16 *cl = X.clut; int xl = w->xl, xr = w->xr, n = w->n, cx0 = T.x0, cx1 = T.x1; u16 *row = w->row;
	int U = w->u, V = w->v, R = w->r, Gc = w->g, B = w->b; u32 duv = ((u32)(w->dv >> 8) << 16) + (u32)(w->du >> 8), drb = ((u32)(w->db_ >> 9) << 16) + (u32)(w->dr_ >> 9); int dg = w->dg_ >> 9;
	do {
		int p0 = (xl + 0xffff) >> 16, p1 = (xr + 0xffff) >> 16;
		if (p0 < cx0) p0 = cx0;
		if (p1 > cx1) p1 = cx1;
		while (p0 < p1) {
			u16 *d = row + p0, *e; int k = p1 - p0; u32 uv, rb = 0, dw = gs ? DITW(d) : 0; int g = 0;
			if (k > 64) k = 64;                                // start values are exact again every 64 pixels
			e = d + k; uv = ((u32)((V + p0 * w->dv) >> 8) << 16) + ((u32)((U + p0 * w->du) >> 8) & 0xffff);
			if (gs) { rb = ((u32)((B + p0 * w->db_) >> 9) << 16) + ((u32)((R + p0 * w->dr_) >> 9) & 0xffff); g = (Gc + p0 * w->dg_) >> 9; }
			p0 += k; g_gs.px += k;
			do {
				u32 c = tex[((uv >> 17) & (255 << 7)) + ((uv >> 9) & 127)]; if (uv & 0x100) c >>= 4;
				c = cl[c & 15]; uv += duv;
				if (c) {
					u32 q = c;
					if (gs) { int di = (int)dw >> 18; q = us5((int)(s16)(c & 31) * (s16)rb + di) | us5((int)(s16)((c >> 5) & 31) * (s16)g + di) << 5 | us5((int)(s16)((c >> 10) & 31) * (s16)(rb >> 16) + di) << 10; }
					if (sm >= 0 && (c & 0x8000)) q = blend(sm, *d, q);
					*d = q | (c & 0x8000);
				}
				if (gs) { rb += drb; g += dg; DNEXT(dw); }
			} while (++d < e);
		}
		xl += w->dl; xr += w->dr; row += T.stride; U += w->uy; V += w->vy; if (gs) { R += w->ry; Gc += w->gy; B += w->by; }
	} while (--n);
}
static int s_lit2; static u32 s_litMark;            // 1: dithering is off (s_litMark: which bits of a texel stay), 2: and the palette has no holes and one mask bit for all colours (s_litMark: that bit)
#if defined(__arm__)
void run_1n(u16 *d, u32 uv, const u32 *steps, u32 rb, u32 gg); void run_1s(u16 *d, u32 uv, const u32 *steps, u32 rb, u32 gg);
void run_0s(u16 *d, int n, u32 uv, u32 duv, const u8 *tex, const u16 *clut); void run_0(u16 *d, int n, u32 uv, u32 duv, const u8 *tex, const u16 *clut); void run_1(u16 *d, u32 uv, const u32 *steps, u32 rb, u32 gg, u32 dw);   // below
static HOT(41) void rowsAsm(Rows *w, int gs) { const u8 *tex = X.tex; const u16 *cl = X.clut; int xl = w->xl, xr = w->xr, n = w->n, cx0 = T.x0, cx1 = T.x1, st = T.stride, sol = X.solid; u16 *row = w->row;
	int U = w->u, V = w->v, R = w->r, Gc = w->g, B = w->b; u32 s[6]; s[5] = s_litMark; s[0] = ((u32)(w->dv >> 8) << 16) + (u32)(w->du >> 8); s[1] = ((u32)(w->db_ >> 9) << 16) + (u32)(w->dr_ >> 9); s[2] = ((u32)(w->dg_ >> 9) << 16) - 1; s[3] = (u32)tex; s[4] = (u32)cl;
	do { int p0 = (xl + 0xffff) >> 16, p1 = (xr + 0xffff) >> 16; if (p0 < cx0) p0 = cx0; if (p1 > cx1) p1 = cx1;
		while (p0 < p1) { int k = p1 - p0; u32 uv = ((u32)((V + p0 * w->dv) >> 8) << 16) + ((u32)((U + p0 * w->du) >> 8) & 0xffff); if (k > 64) k = 64;
			if (gs && s_lit2) (s_lit2 == 2 ? run_1s : run_1n)(row + p0, uv, s, ((u32)((B + p0 * w->db_) >> 9) << 16) + ((u32)((R + p0 * w->dr_) >> 9) & 0xffff), ((u32)((Gc + p0 * w->dg_) >> 9) << 16) | k); else
			if (gs) run_1(row + p0, uv, s, ((u32)((B + p0 * w->db_) >> 9) << 16) + ((u32)((R + p0 * w->dr_) >> 9) & 0xffff), ((u32)((Gc + p0 * w->dg_) >> 9) << 16) | k, DITW(row + p0)); else (sol ? run_0s : run_0)(row + p0, k, uv, s[0], tex, cl);
			p0 += k; }
		xl += w->dl; xr += w->dr; row += st; U += w->uy; V += w->vy; if (gs) { R += w->ry; Gc += w->gy; B += w->by; } } while (--n); }
static void ra_0(Rows *w) { rowsAsm(w, 0); } static void ra_1(Rows *w) { rowsAsm(w, 1); }
#else
#define ra_0 rw_0o
#define ra_1 rw_1o
#endif
// one colour times the texture, added, with dithering (the glow of the lamp: large sheets that change few pixels). The palette is made ready for the 4 x 4 places of the pattern
static u32 s_add[4][4][16] __attribute__((aligned(32)));
static COLD int addTable(u32 col) { u32 any = 0; int i, x, y, r = col & 255, g = col >> 8 & 255, b = col >> 16 & 255; for (i = 0; i < 16; i++) { u32 c = X.clut[i]; int R = (c & 31) * r >> 4, G = (c >> 5 & 31) * g >> 4, B = (c >> 10 & 31) * b >> 4; if (c && !(c & 0x8000)) return -1;
		for (y = 0; y < 4; y++) for (x = 0; x < 4; x++) { int d = (int)(s_dw[y] << x * 8) >> 29; any |= s_add[y][x][i] = clamp5(R + d) | clamp5(G + d) << 5 | clamp5(B + d) << 10; } } return any != 0; }
#if defined(__arm__)
void run_add(u16 *d, int n, u32 uv, u32 duv, const u8 *tex, const u32 *tab);
#else
static void run_add(u16 *d, int n, u32 uv, u32 duv, const u8 *tex, const u32 *tab) { for (; n > 0; n--, d++, uv += duv) { u32 c = tex[(uv >> 24) * 128 + (uv >> 9 & 127)]; c = tab[DITX(d) * 16 + (uv & 0x100 ? c >> 4 : c & 15)]; if (c) *d = addSat2(*d & 0x7fff, c) | 0x8000; } }
#endif
static void rw_add(Rows *w) { int xl = w->xl, xr = w->xr, n = w->n, y = (w->row - T.base) / T.stride, U = w->u, V = w->v; u16 *row = w->row; u32 duv = ((u32)(w->dv >> 8) << 16) + (u32)(w->du >> 8);
	do { int p0 = (xl + 0xffff) >> 16, p1 = (xr + 0xffff) >> 16; if (p0 < T.x0) p0 = T.x0; if (p1 > T.x1) p1 = T.x1;
		while (p0 < p1) { int k = p1 - p0; if (k > 64) k = 64; run_add(row + p0, k, ((u32)((V + p0 * w->dv) >> 8) << 16) + ((u32)((U + p0 * w->du) >> 8) & 0xffff), duv, X.tex, s_add[y & 3][0]); p0 += k; }
		xl += w->dl; xr += w->dr; row += T.stride; y++; U += w->uy; V += w->vy; } while (--n); }
#define RF(gs, sm, nm) static void rw_##gs##nm(Rows *w) { rows(w, gs, sm); }
RF(0,-1,o) RF(0,0,a) RF(0,1,b) RF(0,2,c) RF(0,3,d) RF(1,-1,o) RF(1,0,a) RF(1,1,b) RF(1,2,c) RF(1,3,d)
static const RowFn s_rows[2][5] = { { ra_0, rw_0a, rw_0b, rw_0c, rw_0d }, { ra_1, rw_1a, rw_1b, rw_1c, rw_1d } };
static RowFn s_rowFn;

// ---- small opaque triangles (most of them): at most 64 x 64 pixels and inside the clip, everything stepped in packed form ------------------------
// uv as in Rows, relative to column 0 of the box; gg: green 8.7 high, pixels left low (its step also counts down). xl, xr: 16.16 + 0xffff from the box' left.
typedef struct { int xl, xr; u32 uv, rb, gg; u16 *row; int dl, dr; u32 uvy, rby, ggy; int stride; u32 duv, drb, dgg; const u8 *tex; const u16 *clut; int n, y; const u32 *dw; u32 mark; } Box;      // y - n: number of the line, for the dithering
void box_0(Box *w); void box_0s(Box *w); void box_1(Box *w);
typedef void (*BoxFn)(Box *w); static BoxFn s_boxFn;
#if defined(__arm__)
void box_1n(Box *w); void box_1s(Box *w);
#define BOXROW " ldmia r0, {r1-r6}\n add r7, r0, #24\n ldmia r7, {r7-r12}\n"           /* xl xr uv rb gg row + their steps */ \
	" add r7, r1, r7\n add r8, r2, r8\n add r9, r3, r9\n add r10, r4, r10\n add r11, r5, r11\n add r12, r6, r12\n stmia r0, {r7-r12}\n mov r10, r1, asr #16\n mov r11, r2, asr #16\n cmp r10, r11\n bge 8f\n"
#define BOXEND "8: ldr r1, [r0, #68]\n subs r1, r1, #1\n str r1, [r0, #68]\n bne 1b\n ldmfd sp!, {r4-r11, pc}\n"
#define TX(uv, a, b) " uxtb " a ", " uv ", ror #8\n mov " b ", " uv ", lsr #24\n movs " a ", " a ", lsr #1\n add " b ", r8, " b ", lsl #7\n ldrb " b ", [" b ", " a "]\n"
__asm__(HOTASM ".arm\n.align 5\n.global box_1\n.type box_1,%function\nbox_1:\n stmfd sp!, {r4-r11, lr}\n1:" BOXROW
" add r1, r6, r10, lsl #1\n add r12, r0, #48\n mov r2, r3\n mov r3, r4\n add r4, r5, r11\n mov lr, r10\n ldmia r12, {r5-r9}\n"            /* r1 dst r2 uv r3 rb r4 gg r5 duv r6 drb r7 dgg r8 texels r9 palette */
" mla r2, lr, r5, r2\n mla r3, lr, r6, r3\n mla r4, lr, r7, r4\n"
" ldr r12, [r0, #68]\n ldr lr, [r0, #72]\n ldr r11, [r0, #76]\n str r0, [sp, #-8]!\n sub r12, lr, r12\n and r12, r12, #3\n ldr r11, [r11, r12, lsl #2]\n and r12, r1, #6\n mov r12, r12, lsl #2\n rsb r12, r12, #32\n mov r0, r11, ror r12\n"        /* r0: dither */
"2:" TX("r2", "r10", "r11") " add r2, r2, r5\n movcs r11, r11, lsr #4\n andcc r11, r11, #15\n add r11, r9, r11, lsl #1\n ldrh r11, [r11]\n add r1, r1, #2\n cmp r11, #0\n beq 3f\n"
" and r10, r11, #0x1f\n and r12, r11, #0x3e0\n smulbb r10, r10, r3\n and lr, r11, #0x7c00\n smulbt r12, r12, r4\n smulbt lr, lr, r3\n add r10, r10, r0, asr #18\n add r12, r12, r0, asr #13\n add lr, lr, r0, asr #8\n usat r10, #5, r10, asr #14\n usat r12, #5, r12, asr #19\n usat lr, #5, lr, asr #24\n orr r10, r10, r12, lsl #5\n and r11, r11, #0x8000\n orr r10, r10, lr, lsl #10\n orr r10, r10, r11\n strh r10, [r1, #-2]\n"
"3: add r4, r4, r7\n add r3, r3, r6\n mov r0, r0, ror #24\n movs r10, r4, lsl #16\n bne 2b\n ldr r0, [sp], #8\n" BOXEND
".align 5\n.global box_0\n.type box_0,%function\nbox_0:\n stmfd sp!, {r4-r11, lr}\n1:" BOXROW
" add r1, r6, r10, lsl #1\n mov lr, r10\n sub r6, r11, r10\n ldr r5, [r0, #48]\n ldr r8, [r0, #60]\n ldr r9, [r0, #64]\n mla r2, lr, r5, r3\n"           /* r6 pixels left */
" tst r6, #1\n beq 4f\n" TX("r2", "r10", "r11") " add r2, r2, r5\n movcs r11, r11, lsr #4\n andcc r11, r11, #15\n add r11, r9, r11, lsl #1\n ldrh r11, [r11]\n sub r6, r6, #1\n cmp r11, #0\n strhne r11, [r1]\n add r1, r1, #2\n"
"4: subs r6, r6, #2\n bmi 8f\n"
"5:" TX("r2", "r10", "r11") " add r2, r2, r5\n movcs r11, r11, lsr #4\n andcc r11, r11, #15\n" TX("r2", "r10", "r12") " add r11, r9, r11, lsl #1\n add r2, r2, r5\n ldrh r11, [r11]\n movcs r12, r12, lsr #4\n andcc r12, r12, #15\n add r12, r9, r12, lsl #1\n ldrh r12, [r12]\n"
" cmp r11, #0\n strhne r11, [r1]\n cmp r12, #0\n strhne r12, [r1, #2]\n add r1, r1, #4\n subs r6, r6, #2\n bpl 5b\n" BOXEND
/* the same without holes: r1 pixels, r6 count, r2 uv, r5 step, r8 texels, r9 palette */
#define PX1 TX("r2", "r10", "r11") " add r2, r2, r5\n movcs r11, r11, lsr #4\n andcc r11, r11, #15\n add r11, r9, r11, lsl #1\n ldrh r11, [r11]\n strh r11, [r1], #2\n"
#define SOLID " tst r1, #2\n beq 4f\n" PX1 " sub r6, r6, #1\n4: subs r6, r6, #2\n bmi 6f\n" \
	"5:" TX("r2", "r10", "r11") " add r2, r2, r5\n movcs r11, r11, lsr #4\n andcc r11, r11, #15\n" TX("r2", "r10", "r12") " add r11, r9, r11, lsl #1\n add r2, r2, r5\n ldrh r11, [r11]\n movcs r12, r12, lsr #4\n andcc r12, r12, #15\n add r12, r9, r12, lsl #1\n ldrh r12, [r12]\n" \
	" subs r6, r6, #2\n orr r11, r11, r12, lsl #16\n str r11, [r1], #4\n bpl 5b\n6: tst r6, #1\n beq 8f\n" PX1
".align 5\n.global box_0s\n.type box_0s,%function\nbox_0s:\n stmfd sp!, {r4-r11, lr}\n1:" BOXROW
" add r1, r6, r10, lsl #1\n mov lr, r10\n sub r6, r11, r10\n ldr r5, [r0, #48]\n ldr r8, [r0, #60]\n ldr r9, [r0, #64]\n mla r2, lr, r5, r3\n" SOLID BOXEND
".align 5\n.global run_0s\n.type run_0s,%function\nrun_0s:\n stmfd sp!, {r4-r11, lr}\n mov r5, r3\n mov r6, r1\n mov r1, r0\n ldr r8, [sp, #36]\n ldr r9, [sp, #40]\n" SOLID "8: ldmfd sp!, {r4-r11, pc}\n"
/* one row: r0 pixels, r1 count, r2 uv, r3 step, [sp] texels, palette */
".align 5\n.global run_0\n.type run_0,%function\nrun_0:\n stmfd sp!, {r4-r11, lr}\n mov r5, r3\n mov r6, r1\n mov r1, r0\n ldr r8, [sp, #36]\n ldr r9, [sp, #40]\n"
" tst r6, #1\n beq 4f\n" TX("r2", "r10", "r11") " add r2, r2, r5\n movcs r11, r11, lsr #4\n andcc r11, r11, #15\n add r11, r9, r11, lsl #1\n ldrh r11, [r11]\n sub r6, r6, #1\n cmp r11, #0\n strhne r11, [r1]\n add r1, r1, #2\n"
"4: subs r6, r6, #2\n ldmfdmi sp!, {r4-r11, pc}\n"
"5:" TX("r2", "r10", "r11") " add r2, r2, r5\n movcs r11, r11, lsr #4\n andcc r11, r11, #15\n" TX("r2", "r10", "r12") " add r11, r9, r11, lsl #1\n add r2, r2, r5\n ldrh r11, [r11]\n movcs r12, r12, lsr #4\n andcc r12, r12, #15\n add r12, r9, r12, lsl #1\n ldrh r12, [r12]\n"
" cmp r11, #0\n strhne r11, [r1]\n cmp r12, #0\n strhne r12, [r1, #2]\n add r1, r1, #4\n subs r6, r6, #2\n bpl 5b\n ldmfd sp!, {r4-r11, pc}\n"
/* one lit row: r0 pixels, r1 uv, r2 steps (uv rb gg texels palette), r3 rb, [sp] gg with the count, dither */
".align 5\n.global run_1\n.type run_1,%function\nrun_1:\n stmfd sp!, {r4-r11, lr}\n ldmia r2, {r5-r9}\n mov r2, r1\n mov r1, r0\n ldr r4, [sp, #36]\n ldr r0, [sp, #40]\n"
"2:" TX("r2", "r10", "r11") " add r2, r2, r5\n movcs r11, r11, lsr #4\n andcc r11, r11, #15\n add r11, r9, r11, lsl #1\n ldrh r11, [r11]\n add r1, r1, #2\n cmp r11, #0\n beq 3f\n"
" and r10, r11, #0x1f\n and r12, r11, #0x3e0\n smulbb r10, r10, r3\n and lr, r11, #0x7c00\n smulbt r12, r12, r4\n smulbt lr, lr, r3\n add r10, r10, r0, asr #18\n add r12, r12, r0, asr #13\n add lr, lr, r0, asr #8\n usat r10, #5, r10, asr #14\n usat r12, #5, r12, asr #19\n usat lr, #5, lr, asr #24\n orr r10, r10, r12, lsl #5\n and r11, r11, #0x8000\n orr r10, r10, lr, lsl #10\n orr r10, r10, r11\n strh r10, [r1, #-2]\n"
"3: add r4, r4, r7\n add r3, r3, r6\n mov r0, r0, ror #24\n movs r10, r4, lsl #16\n bne 2b\n ldmfd sp!, {r4-r11, pc}\n"
/* one colour added: r0 pixels, r1 count, r2 uv, r3 step, [sp] texels, table of the line */
".align 5\n.global run_add\n.type run_add,%function\nrun_add:\n stmfd sp!, {r4-r9, r11, lr}\n mov r5, r3\n mov r6, r1\n mov r1, r0\n ldr r8, [sp, #32]\n ldr r9, [sp, #36]\n mov r7, #0x8400\n orr r7, r7, #0x20\n and r3, r1, #6\n"
"2:" " uxtb r12, r2, ror #8\n mov r11, r2, lsr #24\n movs r12, r12, lsr #1\n add r11, r8, r11, lsl #7\n ldrb r11, [r11, r12]\n" " add r2, r2, r5\n add r0, r9, r3, lsl #5\n movcs r11, r11, lsr #4\n andcc r11, r11, #15\n add r3, r3, #2\n ldr r12, [r0, r11, lsl #2]\n and r3, r3, #6\n add r1, r1, #2\n cmp r12, #0\n beq 3f\n"
" ldrh r0, [r1, #-2]\n bic r0, r0, #0x8000\n eor lr, r0, r12\n add r0, r0, r12\n eor lr, lr, r0\n and lr, lr, r7\n sub r0, r0, lr\n sub lr, lr, lr, lsr #5\n orr r0, r0, lr\n orr r0, r0, #0x8000\n strh r0, [r1, #-2]\n"
"3: subs r6, r6, #1\n bne 2b\n ldmfd sp!, {r4-r9, r11, pc}\n");

/* Light without dithering, two pixels at a time with the light of the first. r1 pixels, r2 uv, r3 rb, r4 gg and count, r5-r7 their steps, r8 texels, r9 palette; [sp] s_litMark, [sp, #4] room.
   A product of one multiplication holds the same colour of both pixels (5 bits times 0..511, 128 = unchanged * 2: 14 bits); uxtb16 takes the upper bytes of both */
#define NTEX(o) TX("r2", "r10", o) " add r2, r2, r5\n movcs " o ", " o ", lsr #4\n andcc " o ", " o ", #15\n add " o ", r9, " o ", lsl #1\n ldrh " o ", [" o "]\n"
#define NONE NTEX("r11") " add r1, r1, #2\n cmp r11, #0\n beq 7f\n and r10, r11, #0x1f\n and r12, r11, #0x3e0\n smulbb r10, r10, r3\n and lr, r11, #0x7c00\n smulbt r12, r12, r4\n smulbt lr, lr, r3\n usat r10, #5, r10, asr #14\n usat r12, #5, r12, asr #19\n usat lr, #5, lr, asr #24\n orr r10, r10, r12, lsl #5\n and r11, r11, #0x8000\n orr r10, r10, lr, lsl #10\n orr r10, r10, r11\n strh r10, [r1, #-2]\n7:\n"
#define NPAIR(keep, mark, store) " mov r0, #0x1f\n orr r0, r0, r0, lsl #16\n tst r1, #2\n beq 2f\n" NONE " add r3, r3, r6\n add r4, r4, r7\n2: add r6, r6, r6\n add r7, r7, r7\n mov r10, r4, lsl #16\n cmp r10, #0x20000\n blo 5f\n" \
	"3:" NTEX("lr") NTEX("r12") " mov r11, r3, lsl #16\n orr lr, lr, r12, lsl #16\n" keep " and r10, r0, lr\n mov r11, r11, lsr #22\n mul r10, r11, r10\n and r11, r0, lr, lsr #5\n mov r12, r4, lsr #22\n mul r11, r12, r11\n and r12, r0, lr, lsr #10\n mov lr, r3, lsr #22\n mul r12, lr, r12\n" \
	" uxtb16 r10, r10, ror #8\n uxtb16 r11, r11, ror #8\n usat16 r10, #5, r10\n uxtb16 r12, r12, ror #8\n usat16 r11, #5, r11\n ldr lr, [sp]\n usat16 r12, #5, r12\n orr r10, r10, r11, lsl #5\n add r4, r4, r7\n orr r10, r10, r12, lsl #10\n mov r12, r4, lsl #16\n " mark " add r3, r3, r6\n" store " cmp r12, #0x20000\n bhs 3b\n" \
	"5: tst r4, #1\n beq 6f\n" NONE "6:\n"
#define NSOLID NPAIR("", " orr r10, r10, lr\n", " str r10, [r1], #4\n")
#define NHOLES NPAIR(" str lr, [sp, #4]\n", " ldr r11, [sp, #4]\n add r1, r1, #4\n and lr, lr, r11\n orr r10, r10, lr\n", " movs lr, r11, lsl #16\n strhne r10, [r1, #-4]\n movs lr, r11, lsr #16\n mov r10, r10, lsr #16\n strhne r10, [r1, #-2]\n")
#define BOXN(name, body) ".align 5\n.global " name "\n.type " name ",%function\n" name ":\n stmfd sp!, {r4-r11, lr}\n1:" BOXROW \
	" add r1, r6, r10, lsl #1\n add r12, r0, #48\n mov r2, r3\n mov r3, r4\n add r4, r5, r11\n mov lr, r10\n ldmia r12, {r5-r9}\n mla r2, lr, r5, r2\n mla r3, lr, r6, r3\n mla r4, lr, r7, r4\n ldr r12, [r0, #80]\n str r0, [sp, #-16]!\n str r12, [sp, #-8]!\n" body " ldr r0, [sp, #8]\n add sp, sp, #24\n" BOXEND
#define RUNN(name, body) ".align 5\n.global " name "\n.type " name ",%function\n" name ":\n stmfd sp!, {r4-r11, lr}\n ldmia r2, {r5-r9, r12}\n mov r2, r1\n mov r1, r0\n ldr r4, [sp, #36]\n str r12, [sp, #-8]!\n" body " add sp, sp, #8\n ldmfd sp!, {r4-r11, pc}\n"
__asm__(HOTASM ".arm\n" BOXN("box_1s", NSOLID) BOXN("box_1n", NHOLES) RUNN("run_1s", NSOLID) RUNN("run_1n", NHOLES) ".text\n");

/* light of one hue on a texture (see litPoly). r0 dither of the line r1 pixels r2 uv r3 s 8.8 high, pixels left low, r5 r6 their steps r7 mask r8 texels r9 palettes. LITS: without holes, two pixels at a time; LITH: with holes */
#define LA " uxtb r10, r2, ror #8\n mov r11, r2, lsr #24\n add r2, r2, r5\n movs r10, r10, lsr #1\n add r11, r8, r11, lsl #7\n ldrb r11, [r11, r10]\n mov r12, r3, lsr #25\n add r3, r3, r6\n add r12, r9, r12, lsl #6\n movcs r11, r11, lsr #4\n andcc r11, r11, #15\n ldr r12, [r12, r11, lsl #2]\n"
#define LONE LA " and r10, r1, #6\n ldr lr, [r0, r10, lsl #1]\n add r1, r1, #2\n cmp r12, #0\n add r12, r12, lr\n and lr, r7, r12, lsr #5\n and r12, r12, #0x7c000000\n orr lr, lr, r12, lsr #21\n strhne lr, [r1, #-2]\n"
#define LPAIR(a, b) LA " ldr lr, [r0, #" a "]\n uxtb r10, r2, ror #8\n mov r11, r2, lsr #24\n add r2, r2, r5\n add r12, r12, lr\n and r4, r7, r12, lsr #5\n and r12, r12, #0x7c000000\n movs r10, r10, lsr #1\n add r11, r8, r11, lsl #7\n ldrb r11, [r11, r10]\n orr r4, r4, r12, lsr #21\n mov r12, r3, lsr #25\n add r3, r3, r6\n movcs r11, r11, lsr #4\n andcc r11, r11, #15\n add r12, r9, r12, lsl #6\n ldr r12, [r12, r11, lsl #2]\n ldr lr, [r0, #" b "]\n mov r10, r3, lsl #16\n cmp r10, #0x20000\n add r12, r12, lr\n and lr, r7, r12, lsr #5\n and r12, r12, #0x7c000000\n orr lr, lr, r12, lsr #21\n orr r4, r4, lr, lsl #16\n str r4, [r1], #4\n"
#define LITS " tst r1, #2\n beq 2f\n" LONE "2: mov r10, r3, lsl #16\n cmp r10, #0x20000\n blo 5f\n tst r1, #4\n bne 4f\n3:" LPAIR("0", "4") " blo 5f\n4:" LPAIR("8", "12") " bhs 3b\n5: tst r3, #1\n beq 6f\n" LONE "6:\n"
#define LITH "2:" LONE " movs r10, r3, lsl #16\n bne 2b\n"
#define BOXL(name, body) ".align 5\n.global " name "\n.type " name ",%function\n" name ":\n stmfd sp!, {r4-r11, lr}\n1:" BOXROW \
" add r1, r6, r10, lsl #1\n sub lr, r11, r10\n ldr r5, [r0, #48]\n ldr r6, [r0, #52]\n mla r2, r10, r5, r3\n mla r3, r10, r6, r4\n sub r6, r6, #1\n add r3, r3, lr\n ldr r12, [r0, #68]\n ldr r10, [r0, #72]\n ldr r11, [r0, #76]\n ldr r8, [r0, #60]\n ldr r9, [r0, #64]\n sub r12, r10, r12\n and r12, r12, #3\n str r0, [sp, #-8]!\n add r0, r11, r12, lsl #4\n mov r7, #0xfc00\n orr r7, r7, #0x1f\n" body " ldr r0, [sp], #8\n" BOXEND
#define RUNL(name, body) ".align 5\n.global " name "\n.type " name ",%function\n" name ":\n stmfd sp!, {r4-r11, lr}\n ldr r4, [sp, #36]\n ldmia r3, {r5, r6, r8, r9}\n mov r3, r2\n mov r2, r1\n mov r1, r0\n mov r0, r4\n mov r7, #0xfc00\n orr r7, r7, #0x1f\n" body " ldmfd sp!, {r4-r11, pc}\n"
__asm__(".text\n.arm\n" BOXL("box_l", LITH) BOXL("box_ls", LITS) RUNL("run_l", LITH) RUNL("run_ls", LITS));
#else
CIN void boxc(Box *w, int gs) { int i; u32 m; do { int p0 = w->xl >> 16, p1 = w->xr >> 16; u32 uv = w->uv + p0 * w->duv, rb = w->rb + p0 * w->drb, gg = w->gg + p0 * w->dgg;
		u32 dw = gs ? DITW(w->row + p0) : 0; for (i = p0; i < p1; i++, uv += w->duv, rb += w->drb, gg += w->dgg, DNEXT(dw)) { int di = (int)dw >> 18; u32 c = w->tex[(uv >> 24) * 128 + ((uv >> 9) & 127)]; c = w->clut[uv & 0x100 ? c >> 4 : c & 15]; if (!c) continue; m = c & 0x8000;
			if (gs) c = us5((int)(s16)(c & 31) * (s16)rb + di) | us5((int)(s16)((c >> 5) & 31) * (s16)(gg >> 16) + di) << 5 | us5((int)(s16)((c >> 10) & 31) * (s16)(rb >> 16) + di) << 10; w->row[i] = c | m; }
		w->xl += w->dl; w->xr += w->dr; w->uv += w->uvy; w->rb += w->rby; w->gg += w->ggy; w->row = (u16 *)((char *)w->row + w->stride); } while (--w->n); }
void box_0(Box *w) { boxc(w, 0); } void box_0s(Box *w) { boxc(w, 0); } void box_1(Box *w) { boxc(w, 1); }
#endif

// ---- reciprocals: rcp(n) ~ 2^30 / n for 1 <= n < 2^31, as mantissa and shift ------------------------------------------
static u32 s_rcp[1025];                                             // 2^30/(1024+i) << 0
static u32 s_rcpy[8193];                                            // 2^28 / n (dy in 1/16)
static void initTables(void) { int i; for (i = 0; i <= 1024; i++) s_rcp[i] = (1u << 31) / (1024 + i);
	for (i = 1; i <= 8192; i++) s_rcpy[i] = (1u << 28) / i; }

typedef struct { int x, y, u, v; u32 c; } Vtx;

static u32 flat15(u32 c) { return ((c >> 3) & 31) | ((c >> 11) & 31) << 5 | ((c >> 19) & 31) << 10; }

// a palette without the colour 0 has no holes: its pixels can be written two at a time
CIN int solid(const u16 *c) { const u32 *w = (const u32 *)c; u32 z = 0; int i; for (i = 0; i < 8; i++) z |= (w[i] - 0x10001) & ~w[i]; return !(z & 0x80008000u); }
static HOT(13) void setTexture(int tpage, int clut) {
	u32 key = (u32)tpage << 16 | (clut & 0xffff); if (key == X.key) { X.part = s_dirty & X.mask; X.clut = X.cl0; X.solid = X.solid0; return; }
	int py = (tpage >> 4) & 1, px = tpage & 15; u32 m; X.mode = (tpage >> 7) & 3; if (X.mode == 3) X.mode = 2;
	m = (X.mode == 0 ? 1u : X.mode == 1 ? 3u : 15u) << px; m = (m & 0xffff) << py * 16; X.mask = m; X.key = key; X.part = m & s_dirty;
	X.mode++; X.tex = s_tex + (py * 16 + px) * 32768; X.clut = X.cl0 = s_vram + ((clut >> 6) & 511) * VW + (clut & 0x3f) * 16; X.solid = X.solid0 = X.mode == 1 && solid(X.cl0);
}
/* A texture that lies in the part of VRAM being drawn to (water, heat, stealth: they read the picture itself): every polygon changes it again, so only the
   piece this polygon reads is brought up to date, and the block stays marked. u, v: the texels in use, both ends included */
static HOT(45) void texPart(int u0, int v0, int u1, int v1) { int sh = 3 - X.mode, px, py, x, e, y; px = X.key >> 16 & 15; py = (X.key >> 20 & 1) * 256;
	if (X.win) u0 = v0 = 0, u1 = v1 = 255; else { if (u0 > 0) u0--; if (v0 > 0) v0--; if (u1 < 255) u1++; if (v1 < 255) v1++; if (u1 > 255) u1 = 255; if (v1 > 255) v1 = 255; }
	x = px * 64 + (u0 >> sh); e = px * 64 + (u1 >> sh) + 1; if (e > VW) e = VW;
	while (x < e) { int k = 64 - (x & 63), b = x >> 6, w0 = x & 63 & ~1, n; if (k > e - x) k = e - x; n = ((x & 63) + k - w0 + 1) >> 1;
		int o = b + (py >> 4); if (!(X.part >> o & 1) || v1 < s_dl0[o] || v0 > s_dl1[o]) { x += k; continue; }
		if (!(T.pages >> o & 1)) { texSync(b * 64, py + s_dl0[o], 64, s_dl1[o] - s_dl0[o] + 1); s_dirty &= ~(1u << o); X.part &= ~(1u << o); x += k; continue; }      // not being drawn to: all of it, once
		for (y = v0; y <= v1; y++) { u32 *d = (u32 *)(s_tex + ((py >> 4) + b) * 32768 + y * 128 + w0 * 2); const u32 *s = (const u32 *)(s_vram + (py + y) * VW + b * 64 + w0); int i = n; for (; i >= 4; i -= 4, d += 4, s += 4) { u32 q = s[0], r = s[1], g = s[2], h = s[3]; d[0] = q; d[1] = r; d[2] = g; d[3] = h; } while (i-- > 0) *d++ = *s++; }
		x += k; } }
static HOT(44) void texPartV(const Vtx *v, int n) { int i, a = v[0].u, b = a, c = v[0].v, d = c; for (i = 1; i < n; i++) { if (v[i].u < a) a = v[i].u; if (v[i].u > b) b = v[i].u; if (v[i].v < c) c = v[i].v; if (v[i].v > d) d = v[i].v; } texPart(a, c, b, d); }
// colour * texture for one colour over the whole surface: change the palette instead of every pixel. Nearly every polygon of the course has a colour of its own,
// but from one picture to the next they are the same ones, so the finished palettes are kept. palGone: this part of VRAM has changed
#define PALS 512
static u16 s_pal[PALS][16] __attribute__((aligned(32))); static struct { u32 clut, col; } s_palKey[PALS]; static u8 s_palSolid[PALS]; static int s_pals;              // clut: place in VRAM + 1
static void fogGone(int x, int y, int w, int h);
static void palGone(int x, int y, int w, int h) { int i; X.key = ~0u; fogGone(x, y, w, h); if (!s_pals) return; for (i = 0; i < PALS; i++) if (s_palKey[i].clut) { u32 k = (s_palKey[i].clut & 0xffffff) - 1; int cx = k & 1023, cy = k >> 10; if (cx < x + w && cx + 16 > x && cy < y + h && cy >= y) s_palKey[i].clut = 0; } }
static void palMake(u16 *o, const u16 *s, int n, u32 col) { u32 r = col & 255, g = (col >> 8) & 255, b = (col >> 16) & 255; int i; for (i = 0; i < n; i++) { u32 c = s[i]; if (c) { c = modc(c, r, g, b); if (!c) c = 1 << 10; c |= X.mark; } o[i] = c; } }
CIN void modPalette(u32 col) {
	if (X.mode == 1) { u32 k = (X.clut - s_vram + 1) | X.mark << 10, h = (col * 0x9E3779B1u + k * 0x85EBCA6Bu) >> 23; if (s_palKey[h].clut != k || s_palKey[h].col != col) { palMake(s_pal[h], X.clut, 16, col); s_palKey[h].clut = k; s_palKey[h].col = col; s_pals = 1; s_palSolid[h] = solid(s_pal[h]); } X.clut = s_pal[h]; X.solid = s_palSolid[h]; return; }
	palMake(s_clutMod, X.clut, 256, col); X.clut = s_clutMod; X.solid = 0;
}

CIN int gradOf(int num, u32 rc, int z) { s64 p = (s64)num * (int)rc; return (int)((u32)(p >> 32) << z | (u32)p >> (32 - z)); }          // (num * rc) >> (32 - z), z 1..31

static HOT(40) void tri(const Vtx *a, const Vtx *b, const Vtx *c, SpanFn fn, int tex, int gs, u32 flat) {
	const Vtx *t; int area, y, yb, yc, i; int xl, xr, dl, dr, x02, d02, d; u16 *row; Grad G, L; int neg = 0;
	if (b->y < a->y) { t = a; a = b; b = t; }
	if (c->y < a->y) { t = a; a = c; c = t; }
	if (c->y < b->y) { t = b; b = c; c = t; }
	y = (a->y + 15) >> 4; yc = (c->y + 15) >> 4; if (y < T.y0) y = T.y0;
	if (yc > T.y1) yc = T.y1;
	if (y >= yc) return;
	{ int mn = a->x < b->x ? a->x : b->x, mx = a->x > b->x ? a->x : b->x; if (c->x < mn) mn = c->x; if (c->x > mx) mx = c->x;
	  if (((mn + 15) >> 4) >= T.x1 || ((mx + 15) >> 4) <= T.x0) return; }
	area = (b->x - a->x) * (c->y - a->y) - (c->x - a->x) * (b->y - a->y);      // > 0: b is right of a-c
	if (!area) return;
	g_gs.tris++;
	if (tex || gs) {
		u32 aa = area < 0 ? -area : area; int z = __builtin_clz(aa), sh; u32 rc; int x1 = b->x - a->x, y1 = b->y - a->y, x2 = c->x - a->x, y2 = c->y - a->y;
		// 1/aa = s_rcp[mant] / 2^(31 + 21 - z) ; mant = top 11 bits
		u32 m = aa << z; rc = s_rcp[(m >> 21) - 1024]; { u32 lo = (m >> 11) & 1023, r2 = s_rcp[(m >> 21) - 1023]; rc -= ((rc - r2) * lo) >> 10; }
		sh = z; (void)neg;                                       // result 16.16 per pixel (num is in 1/16 px)
		if (area < 0) { x1 = -x1; y1 = -y1; x2 = -x2; y2 = -y2; }
#define GR(f, dxn, dyn, v0, v1, v2) { int e1 = (v1) - (v0), e2 = (v2) - (v0); L.dxn = gradOf(e1 * y2 - e2 * y1, rc, sh); L.dyn = gradOf(e2 * x1 - e1 * x2, rc, sh); }
		int gxu = 0, gyu = 0;
		(void)gxu; (void)gyu;
		if (tex) { GR(u, du, u, a->u, b->u, c->u); GR(v, dv, v, a->v, b->v, c->v); }
		if (gs) { GR(r, dr, r, a->c & 255, b->c & 255, c->c & 255); GR(g, dg, g, (a->c >> 8) & 255, (b->c >> 8) & 255, (c->c >> 8) & 255);
			GR(b, db, b, (a->c >> 16) & 255, (b->c >> 16) & 255, (c->c >> 16) & 255); }
	}
	// L.u .. L.b hold d/dy for now; value at pixel (px,py) = v0 + (px*16-ax)*dx/16 + (py*16-ay)*dy/16
#define V0(f, dxn, val) (((val) << 16) + 0x8000 - (int)(((s64)a->x * L.dxn + (s64)a->y * L.f) >> 4))
#define V0T(f, dxn, val) (V0(f, dxn, val) - texMove(L.dxn + L.f))
	{ int bu = tex ? V0T(u, du, a->u) : 0, bv = tex ? V0T(v, dv, a->v) : 0, br = 0, bg = 0, bb = 0; if (gs) { br = V0(r, dr, a->c & 255); bg = V0(g, dg, (a->c >> 8) & 255); bb = V0(b, db, (a->c >> 16) & 255); }
	int lim = 0xff0000, box = 0, bx = 0; Box k;
	if (!s_rowFn) G = L;
	if (s_boxFn && yc - y <= 64) { int mn = a->x < b->x ? a->x : b->x, mx = a->x > b->x ? a->x : b->x; if (c->x < mn) mn = c->x; if (c->x > mx) mx = c->x; bx = mn >> 4; box = mx - mn <= 63 * 16 && mn >= T.x0 * 16 + 16 && mx <= T.x1 * 16; }
	if (box) {
#define PKT(hi, lo) (s_texOff ? ((u32)(((hi) + 8) / 256) << 16) + (u32)(((lo) + 8) / 256) : PK(hi, lo, 8))          // drawn smaller: a step too short is harmless, one too long leaves the picture
#define PK(hi, lo, s) (((u32)(((hi) + (1 << (s - 1))) >> s) << 16) + (u32)(((lo) + (1 << (s - 1))) >> s))
		k.duv = PKT(L.dv, L.du); k.uvy = PKT(L.v, L.u); k.stride = T.stride * 2; k.tex = X.tex; k.clut = X.clut; k.rb = k.gg = k.drb = k.dgg = k.rby = k.ggy = 0;
		if (gs) { k.drb = PK(L.db, L.dr, 9); k.rby = PK(L.b, L.r, 9); k.dgg = ((u32)((L.dg + 256) >> 9) << 16) - 1; k.ggy = (u32)((L.g + 256) >> 9) << 16; } }
	d = c->y - a->y; d02 = d > 0 && d <= 8192 ? (int)(((s64)(c->x - a->x) * s_rcpy[d]) >> 12) : 0;          // 16.16 per 1/1 line, x in 1/16 -> 16.16
	x02 = (a->x << 12) + (int)(((s64)d02 * (y * 16 - a->y)) >> 4);
	yb = (b->y + 15) >> 4; if (yb > yc) yb = yc;
	row = T.base + y * T.stride;
	for (i = 0; i < 2; i++) {
		int ye = i ? yc : yb; const Vtx *p = i ? b : a, *q = i ? c : b; int e, de;
		if (y >= ye) continue;
		d = q->y - p->y; de = d > 0 && d <= 8192 ? (int)(((s64)(q->x - p->x) * s_rcpy[d]) >> 12) : 0;
		e = (p->x << 12) + (int)(((s64)de * (y * 16 - p->y)) >> 4);
		if (area > 0) { xl = x02; dl = d02; xr = e; dr = de; } else { xl = e; dl = de; xr = x02; dr = d02; }
		if (box) { int n = ye - y; k.n = n; k.y = y + n; k.dw = s_dw; k.xl = xl + 0xffff - (bx << 16); k.xr = xr + 0xffff - (bx << 16); k.dl = dl; k.dr = dr; k.row = row + bx;
			{ int u = bu + bx * L.du + y * L.u, v = bv + bx * L.dv + y * L.v; k.uv = ((u32)(v >> 8) << 16) + ((u32)(u >> 8) & 0xffff); }
			if (gs) { int r = br + bx * L.dr + y * L.r, g = bg + bx * L.dg + y * L.g, b_ = bb + bx * L.db + y * L.b; k.rb = ((u32)(b_ >> 9) << 16) + ((u32)(r >> 9) & 0xffff); k.gg = (u32)(g >> 9) << 16; }
			s_boxFn(&k); x02 += d02 * n; row += n * T.stride; y = ye; continue; }
		if (s_rowFn) { Rows w; w.xl = xl; w.xr = xr; w.dl = dl; w.dr = dr; w.n = ye - y; w.row = row; w.du = L.du; w.dv = L.dv; w.uy = L.u; w.vy = L.v; w.u = bu + y * L.u; w.v = bv + y * L.v;
			if (gs) { w.r = br + y * L.r; w.g = bg + y * L.g; w.b = bb + y * L.b; w.dr_ = L.dr; w.dg_ = L.dg; w.db_ = L.db; w.ry = L.r; w.gy = L.g; w.by = L.b; }
			s_rowFn(&w); x02 += d02 * w.n; row += w.n * T.stride; y = ye; continue; }
		for (; y < ye; y++, row += T.stride, xl += dl, xr += dr) {
			int p0 = (xl + 0xffff) >> 16, p1 = (xr + 0xffff) >> 16;
			if (p0 < T.x0) p0 = T.x0;
			if (p1 > T.x1) p1 = T.x1;
			if (p0 >= p1) continue;
			if (tex) { G.u = bu + p0 * L.du + y * L.u; G.v = bv + p0 * L.dv + y * L.v; }
			if (gs) {
				int w = p1 - p0 - 1, k;
				G.r = br + p0 * L.dr + y * L.r; G.g = bg + p0 * L.dg + y * L.g; G.b = bb + p0 * L.db + y * L.b;
#define CL(f, df) k = G.f + w * G.df; if (G.f < 0) G.f = 0; else if (G.f > lim) G.f = lim; if (k < 0 || k > 0xffffff) { if (k < 0) k = 0; else k = lim; G.df = w ? (k - G.f) / w : 0; }
				CL(r, dr) CL(g, dg) CL(b, db)
			}
			g_gs.spans++; g_gs.px += p1 - p0; if (tex) g_gs.texpx += p1 - p0; if (gs) g_gs.gpx += p1 - p0;
			fn(row + p0, p1 - p0, &G, flat);
			if (gs) { G.dr = L.dr; G.dg = L.dg; G.db = L.db; }
		}
		if (area > 0) x02 = xl; else x02 = xr;
	} }
}

// The way of nearly all triangles: 4 bit texture, opaque, at most 64 x 64 pixels, not cut at the sides. Same numbers as in tri(), without its detours. 0: not one of these
CIN int triFast(const Vtx *a, const Vtx *b, const Vtx *c, int gs) {
	const Vtx *t; int ax, ay, x1, y1, x2, y2, y, yb, yc, mn, mx, area, sh, i, bx; u32 rc, m, aa; Box k; int dl, dr, xl, xr, d02, d, e;
	if (b->y < a->y) { t = a; a = b; b = t; }
	if (c->y < a->y) { t = a; a = c; c = t; }
	if (c->y < b->y) { t = b; b = c; c = t; }
	ax = a->x; ay = a->y; y = (ay + 15) >> 4; yc = (c->y + 15) >> 4; if (y < T.y0) y = T.y0; if (yc > T.y1) yc = T.y1; if (y >= yc) return 1;
	mn = ax; mx = b->x; if (mx < mn) { mn = mx; mx = ax; } if (c->x < mn) mn = c->x; if (c->x > mx) mx = c->x;
	{ int l = (mn + 15) >> 4, r = (mx + 15) >> 4; if (l >= r || l >= T.x1 || r <= T.x0) return 1; }
	if (yc - y > 64 || mx - mn > 63 * 16 || mn < T.x0 * 16 + 16 || mx > T.x1 * 16) return 0;
	x1 = b->x - ax; y1 = b->y - ay; x2 = c->x - ax; y2 = c->y - ay; area = x1 * y2 - x2 * y1; if (!area) return 1; g_gs.tris++;
	aa = area; if (area < 0) { aa = -area; x1 = -x1; x2 = -x2; y1 = -y1; } else y2 = -y2;                         // y2 has the other sign from here on: e1 * y2 - e2 * y1 = -(e1 * y2' + e2 * y1)
	sh = __builtin_clz(aa); m = aa << sh; { const u32 *q = s_rcp + (m >> 21) - 1024; u32 r = q[0]; rc = r - (((r - q[1]) * ((m >> 11) & 1023)) >> 10); }
	bx = mn >> 4;
	{ int gx, gy, v0, X0 = ax, u0 = a->u, w0 = a->v, e1 = b->u - u0, e2 = c->u - u0, f1 = b->v - w0, f2 = c->v - w0, dx, dy;
#define GF(val, e1, e2) { dx = gradOf(-(e1 * y2 + e2 * y1), rc, sh); dy = gradOf(e2 * x1 - e1 * x2, rc, sh); v0 = ((val) << 16) + 0x8000 - (int)(((s64)X0 * dx + (s64)ay * dy) >> 4) + bx * dx + y * dy; }
	int du, uy, u_, dv, vy, v_;
	GF(u0, e1, e2) du = dx; uy = dy; u_ = v0 - texMove(dx + dy); GF(w0, f1, f2) dv = dx; vy = dy; v_ = v0 - texMove(dx + dy);
	k.duv = PKT(dv, du); k.uvy = PKT(vy, uy); k.uv = ((u32)(v_ >> 8) << 16) + ((u32)(u_ >> 8) & 0xffff);
	// after the first part the values start anew from the exact ones
	e = b->y; yb = (e + 15) >> 4; if (yb > yc) yb = yc;
	d = c->y - ay; d02 = d <= 8192 ? (int)(((s64)(c->x - ax) * s_rcpy[d]) >> 12) : 0;
	{ int x02 = (ax << 12) + (int)(((s64)d02 * (y * 16 - ay)) >> 4) + 0xffff - (bx << 16); int r_ = 0, g_ = 0, b_ = 0, ry = 0, gy_ = 0, by = 0;
	k.stride = T.stride * 2; k.tex = X.tex; k.clut = X.clut; k.row = T.base + y * T.stride + bx; (void)gx; (void)gy;
	if (gs) { u32 ca = a->c, cb = b->c, cc = c->c; int c0, dr1, dr2, drx, dgx, dbx;
#define GC(s) c0 = ca >> s & 255; dr1 = (int)(cb >> s & 255) - c0; dr2 = (int)(cc >> s & 255) - c0; GF(c0, dr1, dr2)
		GC(0) drx = dx; ry = dy; r_ = v0; GC(8) dgx = dx; gy_ = dy; g_ = v0; GC(16) dbx = dx; by = dy; b_ = v0;
		k.drb = PK(dbx, drx, 9); k.rby = PK(by, ry, 9); k.dgg = ((u32)((dgx + 256) >> 9) << 16) - 1; k.ggy = (u32)((gy_ + 256) >> 9) << 16; }
	else k.rb = k.gg = k.rby = k.ggy = 0;
	for (i = 0; i < 2; i++) { const Vtx *p = i ? b : a, *q = i ? c : b; int ye = i ? yc : yb, n = ye - y, de; if (n <= 0) continue;
		d = q->y - p->y; de = d <= 8192 ? (int)(((s64)(q->x - p->x) * s_rcpy[d]) >> 12) : 0; e = (p->x << 12) + (int)(((s64)de * (y * 16 - p->y)) >> 4) + 0xffff - (bx << 16);
		if (area > 0) { xl = x02; dl = d02; xr = e; dr = de; } else { xl = e; dl = de; xr = x02; dr = d02; }
		k.xl = xl; k.xr = xr; k.dl = dl; k.dr = dr; k.n = n; k.y = y + n; k.dw = s_dw; if (gs) { k.rb = ((u32)(b_ >> 9) << 16) + ((u32)(r_ >> 9) & 0xffff); k.gg = (u32)(g_ >> 9) << 16; }
		if (gs)
#if defined(__arm__)
			if (s_lit2) { k.mark = s_litMark; if (s_lit2 == 2) box_1s(&k); else box_1n(&k); } else
#endif
			box_1(&k); else if (X.solid) box_0s(&k); else box_0(&k);
		if (ye >= yc) break; { x02 += d02 * n; u_ += uy * n; v_ += vy * n; k.uv = ((u32)(v_ >> 8) << 16) + ((u32)(u_ >> 8) & 0xffff); k.row = T.base + ye * T.stride + bx; if (gs) { r_ += ry * n; g_ += gy_ * n; b_ += by * n; } y = ye; } } } }
	return 1;
}
static HOT(21) int tri0(const Vtx *a, const Vtx *b, const Vtx *c) { return triFast(a, b, c, 0); }
static HOT(20) int tri1(const Vtx *a, const Vtx *b, const Vtx *c) { return triFast(a, b, c, 1); }

// one colour, no texture: only the edges
static __attribute__((noinline)) void triFlat(const Vtx *a, const Vtx *b, const Vtx *c, SpanFn fn, u32 flat) {
	const Vtx *t; int y, yb, yc, i, area, d, d02, x02, st = T.stride; u16 *row; Grad G;
	if (b->y < a->y) { t = a; a = b; b = t; }
	if (c->y < a->y) { t = a; a = c; c = t; }
	if (c->y < b->y) { t = b; b = c; c = t; }
	y = (a->y + 15) >> 4; yc = (c->y + 15) >> 4; if (y < T.y0) y = T.y0; if (yc > T.y1) yc = T.y1; if (y >= yc) return;
	area = (b->x - a->x) * (c->y - a->y) - (c->x - a->x) * (b->y - a->y); if (!area) return; g_gs.tris++;
	d = c->y - a->y; d02 = d <= 8192 ? (int)(((s64)(c->x - a->x) * s_rcpy[d]) >> 12) : 0; x02 = (a->x << 12) + (int)(((s64)d02 * (y * 16 - a->y)) >> 4); yb = (b->y + 15) >> 4; if (yb > yc) yb = yc; row = T.base + y * st;
	for (i = 0; i < 2; i++) { const Vtx *p = i ? b : a, *q = i ? c : b; int ye = i ? yc : yb, e, de; if (y >= ye) continue; d = q->y - p->y; de = d <= 8192 ? (int)(((s64)(q->x - p->x) * s_rcpy[d]) >> 12) : 0; e = (p->x << 12) + (int)(((s64)de * (y * 16 - p->y)) >> 4);
		for (; y < ye; y++, row += st, x02 += d02, e += de) { int p0 = ((area > 0 ? x02 : e) + 0xffff) >> 16, p1 = ((area > 0 ? e : x02) + 0xffff) >> 16; if (p0 < T.x0) p0 = T.x0; if (p1 > T.x1) p1 = T.x1; if (p0 < p1) fn(row + p0, p1 - p0, &G, flat); } } }

enum { s_litFast = 0 }; static int litPoly(Vtx *v, int n);
/* The game marks every pixel of some scenes (mask bit) and never looks at the marks. With a 4 bit texture the mark can come out of the palette, so that the usual fast ways do; of a half
   transparent one only where all its colours carry the bit anyway. Returns what stands for SPW then */
static int markWay(int sm) { int i; X.mark = 0; if (SPW != 2 || X.mchk || X.win || X.mode != 1) return SPW; if (sm < 0) { X.mark = 0x8000; return 0; } for (i = 0; i < 16; i++) if (X.clut[i] && !(X.clut[i] & 0x8000)) return 2; return 0; }
static int s_noHoles;                                               // the texels of this polygon are known to use no transparent colour (see scan)
static int litWay(void) { const u32 *w = (const u32 *)X.clut; u32 o, a; int i; if (X.dith) return 0; s_litMark = 0x80008000u; if (!X.solid) return 1; o = a = w[0]; for (i = 1; i < 8; i++) { o |= w[i]; a &= w[i]; } a &= 0x80008000u; if ((o & 0x80008000u) != a || (a && a != 0x80008000u)) return 1; s_litMark = a; return 2; }
static HOT(14) void poly(Vtx *v, int n, u32 code, int tpage, int clut) {
	s_dw = s_dit[X.dith];
	int one = 0, tex = (code & 4) != 0, gs = (code & 0x10) != 0, sm = (code & 2) ? (tpage >> 5) & 3 : -1, i, tm = 0, spw = SPW; u32 flat = 0; SpanFn fn;
	for (i = 0; i < n; i++) { v[i].x = (v[i].x + T.ofx) * T.kx >> 8; v[i].y = (v[i].y + T.ofy) * T.ky >> 8; }
	if (tex) {
		setTexture(tpage, clut); if (X.part) texPartV(v, n); tm = X.mode; spw = markWay(sm);
		if (code & 1) gs = 0;
		else if (!(code & 0x10) && tm == 1 && (X.dith || (sm == 1 && !spw)) && (v[0].c & 0xf8f8f8) != 0x808080) { gs = X.dith; one = 1; for (i = 1; i < n; i++) v[i].c = v[0].c; }
		else {
			if (gs && ((v[0].c ^ v[1].c) & 0xf8f8f8) == 0 && ((v[0].c ^ v[2].c) & 0xf8f8f8) == 0 && (n == 3 || ((v[0].c ^ v[3].c) & 0xf8f8f8) == 0)) gs = 0;
			if (!gs) { if ((v[0].c & 0xf8f8f8) != 0x808080) { if (tm == 1 && !X.dith) modPalette(v[0].c); else gs = 1; } }
			if (!(code & 0x10)) for (i = 1; i < n; i++) v[i].c = v[0].c;
		}
	} else { if (gs && !((v[0].c ^ v[1].c) & 0xf8f8f8) && !((v[0].c ^ v[2].c) & 0xf8f8f8) && (n == 3 || !((v[0].c ^ v[3].c) & 0xf8f8f8))) gs = 0;
		if (!gs) { flat = flat15(v[0].c); if ((sm == 1 || sm == 2) && !flat && !X.mset && (!(X.dith && (code & 0x10)) || !(v[0].c & 0xffffff))) return; } }          // adds or takes away nothing
	fn = s_spans[spw][tm][gs][sm + 1]; s_rowFn = tm == 1 && !spw ? s_rows[gs][sm + 1] : 0; s_boxFn = s_rowFn && sm < 0 ? gs ? box_1 : box_0 : 0;
	if (s_rowFn && sm == 1 && one) { int x0 = v[0].x, x1 = x0, y0 = v[0].y, y1 = y0, k; if (!v[0].c) return;                       // adds nothing
		for (i = 1; i < n; i++) { if (v[i].x < x0) x0 = v[i].x; if (v[i].x > x1) x1 = v[i].x; if (v[i].y < y0) y0 = v[i].y; if (v[i].y > y1) y1 = v[i].y; }
		if (x1 - x0 > 24 * 16 && y1 - y0 > 24 * 16) { k = addTable(v[0].c); if (!k) return; if (k > 0) { s_rowFn = rw_add; gs = one = 0; } }
		if (one && !gs) modPalette(v[0].c); }
	if (s_rowFn && gs) for (i = 0; i < n; i++) { u32 c = v[i].c, k = c & 0xfcfcfc; if ((c & 0xff) > 252) c = (c & ~0xffu) | 252; if ((c & 0xff00) > 0xfc00) c = (c & ~0xff00u) | 0xfc00; if ((c & 0xff0000) > 0xfc0000) c = (c & ~0xff0000u) | 0xfc0000; v[i].c = c | 0x020202; (void)k; }              // never below 0 at the corners either
	if (s_noHoles && tm == 1) X.solid = 1;
	s_lit2 = gs && s_rowFn && sm < 0 ? litWay() : 0;
	if (gs && s_boxFn && s_litFast && litPoly(v, n)) { s_dirty |= T.pages; s_drawn = 1; return; }
	if (X.mark && tex && X.clut == X.cl0) modPalette(0x808080);
	if (!tex && !gs && X.dith && (code & 0x10)) { u32 c = v[0].c; for (i = 0; i < 16; i++) s_pat[i] = shade((c & 255) << 16, (c >> 8 & 255) << 16, (c >> 16 & 255) << 16, (int)(s_dw[i >> 2] << (i & 3) * 8) >> 29) | s_patOr; fn = s_patFn[spw == 2][sm + 1]; }
	if (!tex && !gs) { triFlat(&v[0], &v[1], &v[2], fn, flat); if (n == 4) triFlat(&v[1], &v[3], &v[2], fn, flat); s_dirty |= T.pages; s_drawn = 1; return; }
	for (i = 0; i < n - 2; i++) { const Vtx *a = &v[i], *b = &v[i ? 3 : 1]; if (!s_boxFn || !(gs ? tri1(a, b, &v[2]) : tri0(a, b, &v[2]))) tri(a, b, &v[2], fn, tex, gs, flat); }
	s_dirty |= T.pages; s_drawn = 1;
}
static __attribute__((noinline)) void triBig(const Vtx *a, const Vtx *b, const Vtx *c) { s_rowFn = s_rows[0][0]; s_boxFn = 0; tri(a, b, c, 0, 1, 0, 0); }
static void rectp(int x, int y, int w, int h, u32 col, u32 code, int u, int v, int clut) {
	s_dw = s_dit[0];
	if (s_low.on && !(code & 4) && w <= 4 && h <= 4) { int fx = x + T.ofx, fy = y + T.ofy, a = (fx * T.kx + 4095) >> 12, b = ((fx + w) * T.kx + 4095) >> 12, c = (fy * T.ky + 4095) >> 12, d = ((fy + h) * T.ky + 4095) >> 12, k = (code & 2) ? (activeDrawEnv.tpage >> 5) & 3 : -1; Grad G; SpanFn fn = s_spans[SPW][0][0][k + 1];      // a point stays a point
		if (a >= b) { a = fx * T.kx >> 12; b = a + 1; } if (c >= d) { c = fy * T.ky >> 12; d = c + 1; } if (a < T.x0) a = T.x0; if (b > T.x1) b = T.x1; if (c < T.y0) c = T.y0; if (d > T.y1) d = T.y1; memset(&G, 0, sizeof G); g_gs.rects++; if (a < b) for (; c < d; c++) fn(T.base + c * T.stride + a, b - a, &G, flat15(col)); return; }
	if (s_low.on) { Vtx q[4]; int i; for (i = 0; i < 4; i++) { q[i].x = i & 1 ? x + w : x; q[i].y = i & 2 ? y + h : y; q[i].u = i & 1 ? u + w : u; q[i].v = i & 2 ? v + h : v; q[i].c = col; } poly(q, 4, code & 7, activeDrawEnv.tpage, clut); return; }
	int x0, x1, y0, y1, tex = (code & 4) != 0, sm = (code & 2) ? (activeDrawEnv.tpage >> 5) & 3 : -1, tm = 0, gs = 0, spw = SPW; Grad G; SpanFn fn; u16 *row; u32 flat = 0;
	x += T.ofx; y += T.ofy; x0 = (tx(x) + 15) >> 4; x1 = (tx(x + w) + 15) >> 4; y0 = (ty(y) + 15) >> 4; y1 = (ty(y + h) + 15) >> 4;
	memset(&G, 0, sizeof(G)); g_gs.rects++;
	if (tex) {
		Vtx q[2]; setTexture(activeDrawEnv.tpage, clut); tm = X.mode; spw = markWay(sm); q[0].u = u; q[0].v = v; q[1].u = (u + w - 1) & 255; q[1].v = (v + h - 1) & 255;
		if (q[1].u < u) { q[0].u = 0; q[1].u = 255; } if (q[1].v < v) { q[0].v = 0; q[1].v = 255; } if (X.part) texPartV(q, 2);
		if (!(code & 1) && (col & 0xf8f8f8) != 0x808080) { if (tm == 1 || (tm == 2 && w * h >= 1024)) modPalette(col); else { gs = 1; G.r = (col & 255) << 16; G.g = ((col >> 8) & 255) << 16; G.b = ((col >> 16) & 255) << 16; } }
		if (X.mark && X.clut == X.cl0) modPalette(0x808080);
	} else flat = flat15(col);
	if (s_fld.on) { y0 = (y + 1) >> 1; y1 = (y + h + 1) >> 1; }
	if (x1 > T.x1) x1 = T.x1;
	if (y1 > T.y1) y1 = T.y1;
	{ int cx = x0 < T.x0 ? T.x0 : x0, cy = y0 < T.y0 ? T.y0 : y0, du = 65536, dv = 65536;
	int un = (u << 16) + (cx - x0) * du + (du >> 2), vn = (v << 16) + (cy - y0) * dv + (dv >> 2); if (s_fld.on) { dv = 2 << 16; vn = (v << 16) + (cy * 2 - y) * 65536 + 16384; }
	if (cx >= x1 || cy >= y1) return;
	fn = s_spans[spw][tm][gs][sm + 1]; row = T.base + cy * T.stride; G.du = du;
	for (; cy < y1; cy++, row += T.stride, vn += dv) { G.u = un; G.v = vn; g_gs.px += x1 - cx; fn(row + cx, x1 - cx, &G, flat); } }
	s_dirty |= T.pages; s_drawn = 1;
}
static void line(int x0, int y0, u32 c0, int x1, int y1, u32 c1, u32 code) {
	s_dw = s_dit[X.dith];
	int dx, dy, n, i, sm = (code & 2) ? (activeDrawEnv.tpage >> 5) & 3 : -1, X0, Y0, ky = s_fld.on ? 4096 : T.ky; Grad G; SpanFn fn = s_spans[X.mset | X.mchk ? 2 : 0][0][1][sm + 1];
	x0 = (x0 + T.ofx) * T.kx >> 8 << 12; y0 = (y0 + T.ofy) * ky >> 8 << 12; x1 = (x1 + T.ofx) * T.kx >> 8 << 12; y1 = (y1 + T.ofy) * ky >> 8 << 12;
	dx = (x1 - x0) >> 16; dy = (y1 - y0) >> 16; if (dx < 0) dx = -dx; if (dy < 0) dy = -dy; n = dx > dy ? dx : dy;
	if (n > 2048) return;
	memset(&G, 0, sizeof(G)); { int k = n ? n : 1; dx = (x1 - x0) / k; dy = (y1 - y0) / k;
	int r = (c0 & 255) << 16, g = ((c0 >> 8) & 255) << 16, b = ((c0 >> 16) & 255) << 16, dr = ((int)(c1 & 255) - (int)(c0 & 255)) * 65536 / k,
	    dg = ((int)((c1 >> 8) & 255) - (int)((c0 >> 8) & 255)) * 65536 / k, db = ((int)((c1 >> 16) & 255) - (int)((c0 >> 16) & 255)) * 65536 / k;
	for (i = 0; i <= n; i++, x0 += dx, y0 += dy, r += dr, g += dg, b += db) { X0 = (x0 + 0x8000) >> 16; Y0 = (y0 + 0x8000) >> 16; if (s_fld.on) { if (Y0 & 1) continue; Y0 >>= 1; }
		if (X0 < T.x0 || X0 >= T.x1 || Y0 < T.y0 || Y0 >= T.y1) continue;
		G.r = r; G.g = g; G.b = b; fn(T.base + Y0 * T.stride + X0, 1, &G, 0); } }
	g_gs.px += n; s_dirty |= T.pages; s_drawn = 1;
}

// ---- packets -------------------------------------------------------------------------------------------------------
CIN void xy(Vtx *v, u32 w) { v->x = (int)(w << 21) >> 21; v->y = (int)(w << 5) >> 21; }
static int sext11(u32 v) { v &= 0x7ff; return (int)(v ^ 0x400) - 0x400; }
static void lowEnd(void), lowFlat(void);
/* somebody wants a part of VRAM */
#define LOWTOUCH(X, Y, W, H) { if (s_low.keep && (X) < s_low.x + LW && (X) + (W) > s_low.x && (Y) < s_low.y + 240 && (Y) + (H) > s_low.y) lowFlat(); }
static int s_fillAll; static void fill(int x, int y, int w, int h, u32 c) { int i, j; LOWTOUCH(x, y, w, h) if (s_low.on) { if (x <= s_low.x && x + w >= s_low.x + LW && y <= s_low.y && y + h >= s_low.y + activeDrawEnv.clip.h) { fillRow(s_lo, s_lw * s_lh, c); s_low.y0 = 0; s_low.y1 = 240; return; } lowEnd(); }
	 if (x < 0) { w += x; x = 0; } if (y < 0) { h += y; y = 0; } if (x + w > VW) w = VW - x; if (y + h > VH) h = VH - y; if (w <= 0 || h <= 0) return;
	if (s_fld.on && x < 640 && y < 480 && !s_fillAll) { int a = fldRow(y), b = fldRow(y + h); if (b > 240) b = 240; for (; a < b; a++) fillRow(s_vram + a * VW + x, w, c); } else
	for (j = 0; j < h; j++) fillRow(s_vram + (y + j) * VW + x, w, c); palGone(x, y, w, h);
	{ u32 m = 0; for (i = x >> 6; i * 64 < x + w; i++) { if (y < 256) m |= 1u << i; if (y + h > 256) m |= 0x10000u << i; } dirtyLines(m, y, y + h); s_dirty |= m; } s_drawn = 1; }
// a texture that lies in the picture being drawn: it has to be there in full size
static HOT(15) void lowTex(int tp) { int px = (tp & 15) * 64, py = (tp >> 4 & 1) * 256; if (px < s_low.x + LW && px + (64 << (tp >> 7 & 3)) > s_low.x && py < s_low.y + s_low.y1 && py + 256 > s_low.y + s_low.y0 && s_low.y1 - s_low.y0 > 0) { g_lowStat[1]++; lowEnd(); } }
static u32 col15(u32 w) { return (w >> 3 & 31) | (w >> 11 & 31) << 5 | (w >> 19 & 31) << 10; }
static int toobig(const Vtx *a, const Vtx *b) { int dx = a->x - b->x, dy = a->y - b->y; return dx > 1023 || dx < -1023 || dy > 511 || dy < -511; }
// ---- the world in fog -----------------------------------------------------------------------------------------------
// The game draws each polygon of the fogged world twice: the fog's colour, then the texture added to it. Here both in one go (command 0xC0, made in Gfx_MeshDraw, see tools/patches.py):
// pixel = texel * tint * s + fog * f; s (0..2) and f (0..1) run over the polygon. Two tables: the palette at 128 strengths of s, and the fog's colour at 128 strengths of f with the dithering in it.
// The console cuts each of the two to 5 bits, half a step lost on average each time: so half a step less in both tables.
// Their words: red 5.5 bits at 0, blue 5.4 at 11, the mask bit at 20, green 5.5 at 21, so that the sum only needs two masks to be a pixel.
int s_fogFast = 1; int g_fogStat[6];
#define FOGS 128
typedef struct { u32 clut, tint, have[4]; int used, bad; u16 ct[16][3], mx[3], fl; u32 t[128][16]; } FogPal; static NOSAVE FogPal s_fogPal[FOGS] __attribute__((aligned(32))); static int s_fogUse; static u32 s_fogT[4][128][4] __attribute__((aligned(32))), s_fogKey = ~0u; static NOSAVE int s_fogs;
static void fogGone(int x, int y, int w, int h) { int i; if (s_fogs) for (i = 0; i < FOGS; i++) if (s_fogPal[i].clut) { u32 k = (s_fogPal[i].clut & 0xffffff) - 1; int cx = k & 1023, cy = k >> 10; if (cx < x + w && cx + 16 > x && cy < y + h && cy >= y) s_fogPal[i].clut = 0; } }
static void fogTable(u32 col) { int i, k, j, y; if (s_fogKey == (col | (u32)X.dith << 24)) return; s_fogKey = col | (u32)X.dith << 24;
	for (y = 0; y < 4; y++) for (j = 0; j < 4; j++) { int d = X.dith ? (((int)(s_dit[1][y] << j * 8) >> 29) + 4) * 4 : 16; for (i = 0; i < 128; i++) { u32 c[3]; for (k = 0; k < 3; k++) { int v = (int)((col >> k * 8 & 255) * (2 * i + 1) >> 6) + d - 16; c[k] = v < 0 ? 0 : v; } s_fogT[y][i][j] = c[0] | (c[2] >> 1) << 11 | c[1] << 21; } } }
// four places for each palette; the one not used for the longest time makes room. 1: it is there
CIN int fogFind(u32 k, u32 tint, FogPal **o) { FogPal *f = &s_fogPal[(tint * 0x9E3779B1u + k * 0x85EBCA6Bu) >> 27 << 2], *b = f; int i; s_fogUse++; for (i = 0; i < 4; i++) if (f[i].clut == k && f[i].tint == tint) { f[i].used = s_fogUse; *o = &f[i]; return 1; }
	for (i = 1; i < 4; i++) if (!f[i].clut ? b->clut != 0 : b->clut && f[i].used - b->used < 0) b = &f[i]; b->used = s_fogUse; *o = b; return 0; }
static FogPal *fogPal(u32 tint) { u32 k = X.clut - s_vram + 1; FogPal *f; int i, j; if (fogFind(k, tint, &f)) return f;
	g_fogStat[0]++; s_fogs = 1; f->clut = k; f->tint = tint; f->have[0] = f->have[1] = f->have[2] = f->have[3] = 0; f->bad = f->fl = 0; f->mx[0] = f->mx[1] = f->mx[2] = 0;
	for (i = 0; i < 16; i++) { u32 c = X.clut[i]; if (c && !(c & 0x8000)) f->bad = 1; if (c) f->fl |= 1 << i; for (j = 0; j < 3; j++) { f->ct[i][j] = (c >> j * 5 & 31) * (tint >> j * 8 & 255); if (f->ct[i][j] > f->mx[j]) f->mx[j] = f->ct[i][j]; } }
	return f; }
static void fogLevel(FogPal *f, int k) { u32 *o = f->t[k]; int i, m = 2 * k + 1; f->have[k >> 5] |= 1u << (k & 31); g_fogStat[1]++;
	for (i = 0; i < 16; i++) { int r = (f->ct[i][0] * m >> 9) - 16, g = (f->ct[i][1] * m >> 9) - 16, b = (f->ct[i][2] * m >> 9) - 16; if (r > 992) r = 992; if (g > 992) g = 992; if (b > 992) b = 992; if (r < 0) r = 0; if (g < 0) g = 0; if (b < 0) b = 0; o[i] = r | (b >> 1) << 11 | g << 21 | (u32)(f->fl >> i & 1) << 20; } }
typedef struct { u32 duv, dsf; const u8 *tex; const u32 *lit; } FogRun;
#if defined(__arm__)
void run_fog(u16 *d, int n, u32 uv, u32 sf, const FogRun *k, const u32 *fog);
/* r0 fog table of the line r1 pixels r2 uv r3 s and f r5 r6 their steps r7 mask r8 texels r9 palettes; [sp] the last place where two pixels fit */
#define FA "	uxtb r10, r2, ror #8\n	mov r11, r2, lsr #24\n	add r2, r2, r5\n	movs r10, r10, lsr #1\n	add r11, r8, r11, lsl #7\n	ldrb r11, [r11, r10]\n	mov r12, r3, lsr #25\n	and lr, r3, #0x7f00\n	add r12, r9, r12, lsl #6\n	movcs r11, r11, lsr #4\n	andcc r11, r11, #15\n	add lr, r0, lr, lsr #4\n	ldr r12, [r12, r11, lsl #2]\n"
#define FPAIR(a, b) FA "	ldr lr, [lr, #" a "]\n	add r3, r3, r6\n	uxtb r10, r2, ror #8\n	mov r11, r2, lsr #24\n	add r12, r12, lr\n	and r4, r7, r12, lsr #5\n	and r12, r12, #0x7c000000\n	movs r10, r10, lsr #1\n	add r11, r8, r11, lsl #7\n	ldrb r11, [r11, r10]\n	orr r4, r4, r12, lsr #21\n	mov r12, r3, lsr #25\n	and lr, r3, #0x7f00\n	movcs r11, r11, lsr #4\n	andcc r11, r11, #15\n	add r12, r9, r12, lsl #6\n	add lr, r0, lr, lsr #4\n	ldr r12, [r12, r11, lsl #2]\n	ldr lr, [lr, #" b "]\n	add r2, r2, r5\n	ldr r10, [sp]\n	add r12, r12, lr\n	and lr, r7, r12, lsr #5\n	and r12, r12, #0x7c000000\n	orr lr, lr, r12, lsr #21\n	add r3, r3, r6\n	orr r4, r4, lr, lsl #16\n	str r4, [r1], #4\n	cmp r1, r10\n"
#define FONE FA "	and r10, r1, #6\n	add lr, lr, r10, lsl #1\n	ldr lr, [lr]\n	add r3, r3, r6\n	add r12, r12, lr\n	and lr, r7, r12, lsr #5\n	and r12, r12, #0x7c000000\n	orr lr, lr, r12, lsr #21\n	strh lr, [r1], #2\n"
__asm__(".text\n.arm\n.align 5\n.global run_fog\n.type run_fog,%function\nrun_fog:\n	stmfd sp!, {r4-r11, lr}\n	add r12, sp, #36\n	ldmia r12, {r10, r11}\n	add r4, r0, r1, lsl #1\n	mov r1, r0\n	mov r0, r11\n	ldmia r10, {r5, r6, r8, r9}\n	mov r7, #0xfc00\n	orr r7, r7, #0x1f\n	sub r4, r4, #2\n	str r4, [sp, #-8]!\n	tst r1, #2\n	beq 1f\n" FONE
"1:	ldr r10, [sp]\n	cmp r1, r10\n	bhs 4f\n	tst r1, #4\n	bne 3f\n2:" FPAIR("0", "4") "	bhs 4f\n3:" FPAIR("8", "12") "	blo 2b\n4:	bne 5f\n" FONE "5:	add sp, sp, #8\n	ldmfd sp!, {r4-r11, pc}\n");
#else
static void run_fog(u16 *d, int n, u32 uv, u32 sf, const FogRun *k, const u32 *fog) { for (; n > 0; n--, d++, uv += k->duv, sf += k->dsf) { u32 c = k->tex[(uv >> 24) * 128 + (uv >> 9 & 127)], w; c = uv & 0x100 ? c >> 4 : c & 15; w = k->lit[(sf >> 25) * 16 + c] + fog[(sf >> 8 & 127) * 4 + DITX(d)]; *d = (w >> 5 & 0xfc1f) | (w >> 21 & 0x3e0); } }
#endif
// where the sum can pass white
static void run_fogs(u16 *d, int n, u32 uv, u32 sf, const FogRun *k, const u32 *fog) { for (; n > 0; n--, d++, uv += k->duv, sf += k->dsf) { u32 c = k->tex[(uv >> 24) * 128 + (uv >> 9 & 127)], w, m, q; c = uv & 0x100 ? c >> 4 : c & 15; w = k->lit[(sf >> 25) * 16 + c]; q = w & 1 << 20; w = (w ^ q) + fog[(sf >> 8 & 127) * 4 + DITX(d)]; m = w & 0x80100400; w |= m - (m >> 5); *d = (w >> 5 & 0x7c1f) | (w >> 21 & 0x3e0) | q >> 5; } }
// c of the corners: s * 256 + f, 8 bits each
static void fogTri(const Vtx *a, const Vtx *b, const Vtx *c, const u32 *lit, int sat) {
	const Vtx *t; int ax, ay, x1, y1, x2, y2, y, yb, yc, mn, mx, area, sh, i, dx, dy, v0, du, uy, u_, dv, vy, v_, ds, sy, s_, df, fy, f_, d, d02, x02; u32 rc, m, aa; FogRun k; u16 *row;
	if (b->y < a->y) { t = a; a = b; b = t; }
	if (c->y < a->y) { t = a; a = c; c = t; }
	if (c->y < b->y) { t = b; b = c; c = t; }
	ax = a->x; ay = a->y; y = (ay + 15) >> 4; yc = (c->y + 15) >> 4; if (y < T.y0) y = T.y0; if (yc > T.y1) yc = T.y1; if (y >= yc) return;
	mn = ax; mx = b->x; if (mx < mn) { mn = mx; mx = ax; } if (c->x < mn) mn = c->x; if (c->x > mx) mx = c->x;
	if (((mn + 15) >> 4) >= T.x1 || ((mx + 15) >> 4) <= T.x0) return;
	x1 = b->x - ax; y1 = b->y - ay; x2 = c->x - ax; y2 = c->y - ay; area = x1 * y2 - x2 * y1; if (!area) return; g_gs.tris++;
	aa = area; if (area < 0) { aa = -area; x1 = -x1; x2 = -x2; y1 = -y1; } else y2 = -y2;
	sh = __builtin_clz(aa); m = aa << sh; { const u32 *q = s_rcp + (m >> 21) - 1024; u32 r = q[0]; rc = r - (((r - q[1]) * ((m >> 11) & 1023)) >> 10); }
#define GH(p0, p1, p2) { int e0 = p0, e1 = (p1) - e0, e2 = (p2) - e0; dx = gradOf(-(e1 * y2 + e2 * y1), rc, sh); dy = gradOf(e2 * x1 - e1 * x2, rc, sh); v0 = (e0 << 16) + 0x8000 - (int)(((s64)ax * dx + (s64)ay * dy) >> 4) + y * dy; }
	GH(a->u, b->u, c->u) du = dx; uy = dy; u_ = v0; GH(a->v, b->v, c->v) dv = dx; vy = dy; v_ = v0; GH((int)(a->c >> 8), (int)(b->c >> 8), (int)(c->c >> 8)) ds = dx; sy = dy; s_ = v0; GH((int)(a->c & 255), (int)(b->c & 255), (int)(c->c & 255)) df = dx; fy = dy; f_ = v0;
	k.duv = PK(dv, du, 8); k.dsf = PK(ds, df, 9) - ((u32)((ds + 256) >> 9) << 16) + ((u32)((ds + 128) >> 8) << 16); k.tex = X.tex; k.lit = lit;
	yb = (b->y + 15) >> 4; if (yb > yc) yb = yc; d = c->y - ay; d02 = d <= 8192 ? (int)(((s64)(c->x - ax) * s_rcpy[d]) >> 12) : 0; x02 = (ax << 12) + (int)(((s64)d02 * (y * 16 - ay)) >> 4) + 0xffff; row = T.base + y * T.stride;
	for (i = 0; i < 2; i++) { const Vtx *p = i ? b : a, *q = i ? c : b; int ye = i ? yc : yb, de, e; if (y >= ye) continue;
		d = q->y - p->y; de = d <= 8192 ? (int)(((s64)(q->x - p->x) * s_rcpy[d]) >> 12) : 0; e = (p->x << 12) + (int)(((s64)de * (y * 16 - p->y)) >> 4) + 0xffff;
		for (; y < ye; y++, row += T.stride, x02 += d02, e += de, u_ += uy, v_ += vy, s_ += sy, f_ += fy) { int p0 = (area > 0 ? x02 : e) >> 16, p1 = (area > 0 ? e : x02) >> 16; if (p0 < T.x0) p0 = T.x0; if (p1 > T.x1) p1 = T.x1;
			while (p0 < p1) { int n = p1 - p0; u32 uv = ((u32)((v_ + p0 * dv) >> 8) << 16) + ((u32)((u_ + p0 * du) >> 8) & 0xffff), sf = ((u32)((s_ + p0 * ds) >> 8) << 16) + ((u32)((f_ + p0 * df) >> 9) & 0xffff); if (n > 64) n = 64; g_gs.px += n;
				(sat ? run_fogs : run_fog)(row + p0, n, uv, sf, &k, s_fogT[y & 3][0]); p0 += n; } } }
}
// ---- light of one hue --------------------------------------------------------------------------------------------------
// Lamps and dim rooms: the corners of a polygon are the same colour, only stronger or weaker. Then the palette is made ready at 128 strengths, as in the fog, and a pixel is one look-up and the dithering.
// Words as in the fog's palettes; never under 16 nor over 1011, so that the dithering (-16..12) stays inside a colour. 0: a hole.
 int g_litStat[8]; static int s_pic; static struct { u32 h; int born, used; } s_hue[16]; static int s_hueLast; static u32 s_litD[2][4][4]; static int s_litInit;
typedef struct { u32 duv, ds; const u8 *tex; const u32 *lit; } LitRun;
#if defined(__arm__)
void box_l(Box *w); void box_ls(Box *w); void run_l(u16 *d, u32 uv, u32 s, const LitRun *k, const u32 *dit); void run_ls(u16 *d, u32 uv, u32 s, const LitRun *k, const u32 *dit);
#else
static void run_l(u16 *d, u32 uv, u32 s, const LitRun *k, const u32 *dit) { do { u32 c = k->tex[(uv >> 24) * 128 + (uv >> 9 & 127)], w = k->lit[(s >> 25) * 16 + (uv & 0x100 ? c >> 4 : c & 15)]; if (w) { w += dit[DITX(d)]; *d = (w >> 5 & 0xfc1f) | (w >> 21 & 0x3e0); } d++; uv += k->duv; s += k->ds; } while (s & 0xffff); }
#define run_ls run_l
static void box_l(Box *w) { LitRun k; k.duv = w->duv; k.ds = w->drb - 1; k.tex = w->tex; k.lit = (const u32 *)w->clut; do { int p0 = w->xl >> 16, p1 = w->xr >> 16; if (p0 < p1) run_l(w->row + p0, w->uv + p0 * w->duv, w->rb + p0 * w->drb + (p1 - p0), &k, w->dw + ((w->y - w->n) & 3) * 4);
		w->xl += w->dl; w->xr += w->dr; w->uv += w->uvy; w->rb += w->rby; w->row = (u16 *)((char *)w->row + w->stride); } while (--w->n); }
#define box_ls box_l
#endif
static FogPal *litPal(u32 hue) { u32 k = (X.clut - s_vram + 1) | X.mark << 10, tint = hue | 1u << 24; FogPal *f; int i, j; if (fogFind(k, tint, &f)) return f;
	g_litStat[0]++; s_fogs = 1; memset(f, 0, sizeof *f); f->used = s_fogUse; f->clut = k; f->tint = tint;
	for (i = 0; i < 16; i++) { u32 c = X.clut[i]; if (c) f->fl |= 1 << i, c |= X.mark; if (c & 0x8000) f->bad |= 1 << i; for (j = 0; j < 3; j++) { f->ct[i][j] = (c >> j * 5 & 31) * (hue >> j * 8 & 255); if (f->ct[i][j] > f->mx[j]) f->mx[j] = f->ct[i][j]; } }
	return f; }
static __attribute__((noinline)) void litLevel(FogPal *f, int k) { u32 *o = f->t[k]; int i, m = (2 * k + 1) * 257; f->have[k >> 5] |= 1u << (k & 31); g_litStat[1]++;                    // * 257 / 2^18 = / 1020
	for (i = 0; i < 16; i++) { int j, c[3]; if (!(f->fl >> i & 1)) { o[i] = 0; continue; } for (j = 0; j < 3; j++) { int q = (u32)f->ct[i][j] * m >> 18; c[j] = q < 16 ? 16 : q > 1011 ? 1011 : q; } o[i] = c[0] | (c[2] >> 1) << 11 | c[1] << 21 | (u32)(f->bad >> i & 1) << 20; } }
// the hue that all corners have (3 of 255 beside it are not seen: less than one of 32 steps, and it is dithered), 0: none or one not seen in the picture before (light that changes with every picture is not worth its tables)
static u32 hueOf(const Vtx *v, int n, int *s) { int i, j, k, m = 0, q; for (i = 0; i < n; i++) { u32 c = v[i].c; int a = c & 255, b = c >> 8 & 255, d = c >> 16 & 255; if (b > a) a = b; if (d > a) a = d; s[i] = a; if (a > s[m]) m = i; }
	for (k = 0; k < 16; k++) { u32 h; q = (s_hueLast + k) & 15; h = s_hue[q].h; if (!h) continue;
		for (i = 0; i < n; i++) { u32 c = v[i].c; for (j = 0; j < 24; j += 8) { int e = (int)(h >> j & 255) * s[i] - (int)(c >> j & 255) * 255; if (e > 765 || e < -765) goto next; } }
		s_hueLast = q; s_hue[q].used = s_pic; return s_hue[q].born < s_pic ? h : 0;
		next:; }
	if (s[m] < 48) return 0; for (k = 0, q = 0; k < 16; k++) if (s_hue[k].used < s_hue[q].used) q = k; if (s_hue[q].h && s_hue[q].used >= s_pic) return 0;
	{ u32 c = v[m].c, h = 0; for (j = 0; j < 24; j += 8) h |= (((c >> j & 255) * 255 + s[m] / 2) / s[m]) << j; for (k = 0; k < 16; k++) if (s_hue[k].h == h) return 0; s_hue[q].h = h; s_hue[q].born = s_hue[q].used = s_pic; } g_litStat[2]++; return 0; }
static __attribute__((noinline)) void litTri(const Vtx *a, const Vtx *b, const Vtx *c, const u32 *lit, int solid) {
	const Vtx *t; int ax, ay, x1, y1, x2, y2, y, yb, yc, mn, mx, area, sh, i, dx, dy, v0, du, uy, u_, dv, vy, v_, ds, sy, s_, d, d02, x02, bx = 0, box; u32 rc, m, aa; const u32 *dit = s_litD[X.dith != 0][0];
	if (b->y < a->y) { t = a; a = b; b = t; }
	if (c->y < a->y) { t = a; a = c; c = t; }
	if (c->y < b->y) { t = b; b = c; c = t; }
	ax = a->x; ay = a->y; y = (ay + 15) >> 4; yc = (c->y + 15) >> 4; if (y < T.y0) y = T.y0; if (yc > T.y1) yc = T.y1; if (y >= yc) return;
	mn = ax; mx = b->x; if (mx < mn) { mn = mx; mx = ax; } if (c->x < mn) mn = c->x; if (c->x > mx) mx = c->x;
	if (((mn + 15) >> 4) >= T.x1 || ((mx + 15) >> 4) <= T.x0) return;
	x1 = b->x - ax; y1 = b->y - ay; x2 = c->x - ax; y2 = c->y - ay; area = x1 * y2 - x2 * y1; if (!area) return; g_gs.tris++;
	box = yc - y <= 64 && mx - mn <= 63 * 16 && mn >= T.x0 * 16 + 16 && mx <= T.x1 * 16; if (box) bx = mn >> 4;
	aa = area; if (area < 0) { aa = -area; x1 = -x1; x2 = -x2; y1 = -y1; } else y2 = -y2;
	sh = __builtin_clz(aa); m = aa << sh; { const u32 *q = s_rcp + (m >> 21) - 1024; u32 r = q[0]; rc = r - (((r - q[1]) * ((m >> 11) & 1023)) >> 10); }
#define GL(p0, p1, p2) { int e0 = p0, e1 = (p1) - e0, e2 = (p2) - e0; dx = gradOf(-(e1 * y2 + e2 * y1), rc, sh); dy = gradOf(e2 * x1 - e1 * x2, rc, sh); v0 = (e0 << 16) + 0x8000 - (int)(((s64)ax * dx + (s64)ay * dy) >> 4) + y * dy + bx * dx; }
	GL(a->u, b->u, c->u) du = dx; uy = dy; u_ = v0; GL(a->v, b->v, c->v) dv = dx; vy = dy; v_ = v0; GL((int)a->c, (int)b->c, (int)c->c) ds = dx; sy = dy; s_ = v0 - 0x8000;
	yb = (b->y + 15) >> 4; if (yb > yc) yb = yc; d = c->y - ay; d02 = d <= 8192 ? (int)(((s64)(c->x - ax) * s_rcpy[d]) >> 12) : 0; x02 = (ax << 12) + (int)(((s64)d02 * (y * 16 - ay)) >> 4) + 0xffff - (bx << 16);
	if (box) { Box k; k.duv = PK(dv, du, 8); k.uvy = PK(vy, uy, 8); k.drb = (u32)((ds + 128) >> 8) << 16; k.rby = (u32)((sy + 128) >> 8) << 16; k.gg = k.ggy = 0; k.stride = T.stride * 2; k.tex = X.tex; k.clut = (const u16 *)lit; k.dw = dit;
		for (i = 0; i < 2; i++) { const Vtx *p = i ? b : a, *q = i ? c : b; int ye = i ? yc : yb, n = ye - y, de, e; if (n <= 0) continue;
			d = q->y - p->y; de = d <= 8192 ? (int)(((s64)(q->x - p->x) * s_rcpy[d]) >> 12) : 0; e = (p->x << 12) + (int)(((s64)de * (y * 16 - p->y)) >> 4) + 0xffff - (bx << 16);
			if (area > 0) { k.xl = x02; k.dl = d02; k.xr = e; k.dr = de; } else { k.xl = e; k.dl = de; k.xr = x02; k.dr = d02; }
			k.uv = ((u32)(v_ >> 8) << 16) + ((u32)(u_ >> 8) & 0xffff); k.rb = (u32)(s_ >> 8) << 16; k.row = T.base + y * T.stride + bx; k.n = n; k.y = y + n; if (solid) box_ls(&k); else box_l(&k);
			x02 += d02 * n; u_ += uy * n; v_ += vy * n; s_ += sy * n; y = ye; }
		return; }
	{ LitRun k; u16 *row = T.base + y * T.stride; k.duv = PK(dv, du, 8); k.ds = ((u32)((ds + 128) >> 8) << 16) - 1; k.tex = X.tex; k.lit = lit;
	for (i = 0; i < 2; i++) { const Vtx *p = i ? b : a, *q = i ? c : b; int ye = i ? yc : yb, de, e; if (y >= ye) continue;
		d = q->y - p->y; de = d <= 8192 ? (int)(((s64)(q->x - p->x) * s_rcpy[d]) >> 12) : 0; e = (p->x << 12) + (int)(((s64)de * (y * 16 - p->y)) >> 4) + 0xffff;
		for (; y < ye; y++, row += T.stride, x02 += d02, e += de, u_ += uy, v_ += vy, s_ += sy) { int p0 = (area > 0 ? x02 : e) >> 16, p1 = (area > 0 ? e : x02) >> 16; if (p0 < T.x0) p0 = T.x0; if (p1 > T.x1) p1 = T.x1;
			while (p0 < p1) { int n = p1 - p0; u32 uv = ((u32)((v_ + p0 * dv) >> 8) << 16) + ((u32)((u_ + p0 * du) >> 8) & 0xffff); if (n > 64) n = 64; g_gs.px += n;
				(solid ? run_ls : run_l)(row + p0, uv, ((u32)((s_ + p0 * ds) >> 8) << 16) + n, &k, dit + (y & 3) * 4); p0 += n; } } } }
}
// the corners in 1/16 pixels already. 0: not such light
static COLD int litPoly(Vtx *v, int n) { int s[4], i, j, lo = 255, hi = 0; u32 h = hueOf(v, n, s); FogPal *f; if (!h) { g_litStat[3]++; return 0; }
	if (!s_litInit) { s_litInit = 1; for (i = 0; i < 4; i++) for (j = 0; j < 4; j++) { int d = (int)(s_dit[1][i] << j * 8) >> 29; s_litD[1][i][j] = (u32)(d * 4) + ((u32)(d * 2) << 11) + ((u32)(d * 4) << 21); } }
	f = litPal(h); for (i = 0; i < n; i++) { if (s[i] < 1) s[i] = 1; if (s[i] < lo) lo = s[i]; if (s[i] > hi) hi = s[i]; v[i].c = s[i]; } g_litStat[4]++;
	if (f->fl == 0xffff && (f->bad == 0xffff || !f->bad)) { for (j = 0; j < 3; j++) if (f->mx[j] * (hi + 2) >= 19 * 1020) break;
		if (j == 3) { u32 c = f->bad ? 0x8000 : 0; g_litStat[5]++; triFlat(&v[0], &v[1], &v[2], sp_flat, c); if (n == 4) triFlat(&v[1], &v[3], &v[2], sp_flat, c); return 1; } }                // too dark for any colour to show
	for (i = lo > 1 ? (lo - 1) >> 1 : 0; i <= (hi + 1) >> 1; i++) if (!(f->have[i >> 5] >> (i & 31) & 1)) litLevel(f, i);
	litTri(&v[0], &v[1], &v[2], f->t[0], f->fl == 0xffff); if (n == 4) litTri(&v[1], &v[3], &v[2], f->t[0], f->fl == 0xffff); return 1; }
static u32 mulcol(u32 c, int k, int s) { u32 r = (c & 255) * k >> s, g = (c >> 8 & 255) * k >> s, b = (c >> 16 & 255) * k >> s; return (r > 255 ? 255 : r) | (g > 255 ? 255 : g) << 8 | (b > 255 ? 255 : b) << 16; }
// p: 0xC0 | tint, the fog's colour, four s, four f, and for each corner its place and its texel (with palette and page as the console has them)
static __attribute__((noinline)) void fogQuad(const u32 *p) { Vtx v[4]; int i, n = 4, tp = p[7] >> 16, lo = 255, hi = 0, sat = 0, x0 = 1 << 20, x1 = -x0, y0 = x0, y1 = -x0; u32 tint = p[0] & 0xffffff, fog = p[1] & 0xffffff; FogPal *f;
	activeDrawEnv.tpage = (activeDrawEnv.tpage & ~0x9ff) | (tp & 0x9ff); if (s_skipDraw) return; if (s_dirtyEnv) setupTarget();
	for (i = 0; i < 4; i++) { u32 t = p[5 + i * 2]; int s = p[2] >> i * 8 & 255; xy(&v[i], p[4 + i * 2]); v[i].u = t & 255; v[i].v = t >> 8 & 255; v[i].c = s << 8 | (p[3] >> i * 8 & 255); if (s < lo) lo = s; if (s > hi) hi = s; }
	if (toobig(&v[0], &v[1]) || toobig(&v[1], &v[2]) || toobig(&v[0], &v[2])) { if (toobig(&v[1], &v[3]) || toobig(&v[2], &v[3]) || toobig(&v[1], &v[2])) return; v[0] = v[1]; v[1] = v[3]; n = 3; } else if (toobig(&v[1], &v[3]) || toobig(&v[2], &v[3])) n = 3;
	for (i = 0; i < 4; i++) { int x = v[i].x + T.ofx, y = v[i].y + T.ofy; if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; }
	if (T.kx == 4096 && T.ky == 4096 && (x0 >= T.x1 || x1 <= T.x0 || y0 >= T.y1 || y1 <= T.y0)) return;
	if (hi <= 1 && !SPW) { g_fogStat[2]++; for (i = 0; i < 4; i++) v[i].c = mulcol(fog, (v[i].c & 255) + 1, 8); s_patOr = 0x8000; poly(v, n, 0x38, 0, 0); s_patOr = 0; return; }       // nothing left of the texture
	setTexture(tp, p[5] >> 16); if (X.part) texPartV(v, n); f = X.mode == 1 && !SPW && s_fogFast ? fogPal(tint) : 0;
	if (!f || f->bad) { Vtx q[4]; g_fogStat[3]++; memcpy(q, v, sizeof q); for (i = 0; i < 4; i++) q[i].c = mulcol(fog, (v[i].c & 255) + 1, 8); poly(q, n, 0x38, 0, 0); for (i = 0; i < 4; i++) v[i].c = mulcol(tint, v[i].c >> 8, 7); poly(v, n, 0x3e, tp, p[5] >> 16); return; }
	fogTable(fog); for (i = lo >> 1; i <= hi >> 1; i++) if (!(f->have[i >> 5] >> (i & 31) & 1)) fogLevel(f, i);
	for (i = 0; i < 4; i++) { u32 s = v[i].c >> 8, g = v[i].c & 255; int j; for (j = 0; j < 3; j++) { u32 l = f->mx[j] * (s + 2) >> 9; if (l > 992) l = 992; if (l + ((fog >> j * 8 & 255) * (g + 2) >> 6) + 28 > 1022) sat = 1; } }
	for (i = 0; i < 4; i++) { v[i].x = (v[i].x + T.ofx) * T.kx >> 8; v[i].y = (v[i].y + T.ofy) * T.ky >> 8; }
	g_fogStat[4]++; g_fogStat[5] += sat; fogTri(&v[0], &v[1], &v[2], f->t[0], sat); if (n == 4) fogTri(&v[1], &v[3], &v[2], f->t[0], sat);
	s_dirty |= T.pages; s_drawn = 1; }
// a polygon. The usual one of the course has one colour and a texture, everything else takes the long way
static HOT(12) int polyLong(const u32 *p, int left) { u32 w = p[0], code = w >> 24; Vtx v[4];
		int n = (code & 8) ? 4 : 3, tex = code & 4, gs = code & 0x10, i, k = 0, tp = activeDrawEnv.tpage, cl = 0, len = 1 + n + (tex ? n : 0) + (gs ? n - 1 : 0); u32 c = w & 0xffffff;
		if (len > left) return 0;
		for (i = 0; i < n; i++) {
			if (i == 0) k++; else if (gs) c = p[k++] & 0xffffff;
			v[i].c = c; xy(&v[i], p[k++]);
			if (tex) { u32 t = p[k++]; v[i].u = t & 255; v[i].v = (t >> 8) & 255; if (i == 0) cl = t >> 16; else if (i == 1) tp = t >> 16; } }
		if (tex) activeDrawEnv.tpage = (activeDrawEnv.tpage & ~0x9ff) | (tp & 0x9ff);
		if (s_dirtyEnv) setupTarget();
		if (s_skipDraw) return len;
		if (toobig(&v[0], &v[1]) || toobig(&v[1], &v[2]) || toobig(&v[0], &v[2])) { if (n == 3 || toobig(&v[1], &v[3]) || toobig(&v[2], &v[3]) || toobig(&v[1], &v[2])) return len; v[0] = v[1]; v[1] = v[3]; n = 3; }
		else if (n == 4 && (toobig(&v[1], &v[3]) || toobig(&v[2], &v[3]))) n = 3;
		poly(v, n, code, tp, cl); return len; }
CIN int polyFast(const u32 *p, u32 w, int n) { Vtx v[4]; int i, tp = p[4] >> 16, ox = T.ofx, oy = T.ofy, kx = T.kx, ky = T.ky; u32 far = 0, col = w & 0xffffff;
	int x0 = 0x7fffffff, x1 = -x0, y0 = x0, y1 = -x0;
	for (i = 0; i < n; i++) { u32 a = p[1 + i * 2], t = p[2 + i * 2]; int x = (int)(a << 21) >> 21, y = (int)(a << 5) >> 21; far |= (x + 512) | (y + 256) << 1; v[i].x = (x + ox) * kx >> 8; v[i].y = (y + oy) * ky >> 8; v[i].u = t & 255; v[i].v = t >> 8 & 255; x = v[i].x; y = v[i].y; if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; }
	x0 = (x0 + 15) >> 4; x1 = (x1 + 15) >> 4; y0 = (y0 + 15) >> 4; y1 = (y1 + 15) >> 4;                      // between two pixels, or beside the picture: nothing to draw. Figures far away have many of these
	if (x0 >= x1 || y0 >= y1 || x1 <= T.x0 || x0 >= T.x1 || y1 <= T.y0 || y0 >= T.y1) { activeDrawEnv.tpage = (activeDrawEnv.tpage & ~0x9ff) | (tp & 0x9ff); return 1; }
	setTexture(tp, p[2] >> 16); if (X.mode != 1) return 0; X.mark = X.mset; if (X.part) texPartV(v, n);
	if (far & ~1023u) return 0;                                 // a side could be too long
	activeDrawEnv.tpage = (activeDrawEnv.tpage & ~0x9ff) | (tp & 0x9ff); if (!(w >> 24 & 1) && (col & 0xf8f8f8) != 0x808080) modPalette(col); else if (X.mark) modPalette(0x808080);
	if (s_noHoles) X.solid = 1;
	if (!tri0(&v[0], &v[1], &v[2])) triBig(&v[0], &v[1], &v[2]); if (n == 4 && !tri0(&v[1], &v[3], &v[2])) triBig(&v[1], &v[3], &v[2]);
	s_dirty |= T.pages; s_drawn = 1; return 1; }
static HOT(11) int polyCmd(const u32 *p, int left) { u32 w = p[0], c = w >> 24 & 0x16; int quad = w >> 27 & 1;
	if (c == 4 && left >= (quad ? 9 : 7)) { if (s_skipDraw) { activeDrawEnv.tpage = (activeDrawEnv.tpage & ~0x9ff) | (p[4] >> 16 & 0x9ff); return quad ? 9 : 7; } if (s_dirtyEnv) setupTarget(); if (!X.mchk && !X.win && (!X.dith || (w >> 24 & 1) || (w & 0xf8f8f8) == 0x808080) && (quad ? polyFast(p, w, 4) : polyFast(p, w, 3))) return quad ? 9 : 7; }
	return polyLong(p, left); }
// one command; returns its length in words, 0 = unknown
static COLD int cmdRest(const u32 *p, int left) {
	u32 w = p[0], code = w >> 24;
	if (s_low.on && (code >> 5) == 3 && (code & 4)) lowTex(activeDrawEnv.tpage);
	switch (code >> 5) {
	case 0: if (code == 2) { if (!s_skipDraw) fill(p[1] & 0x3f0, p[1] >> 16 & 511, ((p[2] & 0x3ff) + 15) & ~15, p[2] >> 16 & 511, col15(w)); return 3; } return 1;
	case 2: {
		int gs = code & 0x10, k = 1; u32 c0 = w & 0xffffff, c1 = c0, a, b; if (left < (gs ? 4 : 3)) return 0;
		if (s_dirtyEnv) setupTarget(); a = p[k++];
		for (;;) { if (k >= left || ((code & 8) && k > 2 && (p[k] & 0xf000f000) == 0x50005000)) { if (code & 8) k++; break; } if (gs) c1 = p[k++] & 0xffffff; b = p[k++];
			if (!s_skipDraw) line((int)(a << 21) >> 21, (int)(a << 5) >> 21, c0, (int)(b << 21) >> 21, (int)(b << 5) >> 21, c1, code); a = b; c0 = c1; if (!(code & 8)) break; }
		return k; }
	case 3: {
		int tex = code & 4, sz = (code >> 3) & 3, ww, hh, len = 2 + (tex ? 1 : 0) + (sz ? 0 : 1), k = 2, u = 0, vv = 0, cl = 0; if (len > left) return 0;
		if (tex) { u = p[k] & 255; vv = (p[k] >> 8) & 255; cl = p[k] >> 16; k++; }
		if (sz == 0) { ww = p[k] & 1023; hh = p[k] >> 16 & 511; } else ww = hh = sz == 1 ? 1 : sz == 2 ? 8 : 16;
		if (s_dirtyEnv) setupTarget();
		if (!s_skipDraw && ww > 0 && hh > 0) rectp((int)(p[1] << 21) >> 21, (int)(p[1] << 5) >> 21, ww, hh, w & 0xffffff, code, u, vv, cl);
		return len; }
	case 4: { RECT r; if (left < 4) return 0; r.x = p[1] & 1023; r.y = p[1] >> 16 & 511; r.w = p[3]; r.h = p[3] >> 16; MoveImage(&r, p[2] & 1023, p[2] >> 16 & 511); return 4; }
	case 5: { RECT r; int n; if (left < 3) return 0; r.x = p[1] & 1023; r.y = p[1] >> 16 & 511; r.w = p[2]; r.h = p[2] >> 16; n = 3 + (r.w * r.h + 1) / 2; if (n > left) return 0; LoadImage(&r, (u32 *)p + 3); return n; }
	case 6: if (left < 12) return 0; fogQuad(p); return 12;
	case 7: {
		DRAWENV *e = &activeDrawEnv;
		switch (code & 15) {
		case 1: e->tpage = w & 0x9ff; s_dith = w >> 9 & 1 & s_ditherOn; X.dith = s_dith && !s_low.on; return 1;
		case 2: e->tw.w = w & 31; e->tw.h = (w >> 5) & 31; e->tw.x = (w >> 10) & 31; e->tw.y = (w >> 15) & 31; break;
		case 3: e->clip.w += e->clip.x; e->clip.h += e->clip.y; e->clip.x = w & 1023; e->clip.y = (w >> 10) & 1023; e->clip.w -= e->clip.x; e->clip.h -= e->clip.y; break;
		case 4: e->clip.w = (w & 1023) - e->clip.x + 1; e->clip.h = ((w >> 10) & 1023) - e->clip.y + 1; break;
		case 5: e->ofs[0] = sext11(w); e->ofs[1] = sext11(w >> 11); break;
		case 6: X.mset = w & 1 ? 0x8000 : 0; X.mchk = w & 2 ? 0x8000 : 0; return 1;
		default: return 1; }
		s_dirtyEnv = 1; return 1; }
	}
	return 0;
}
static HOT(10) int command(const u32 *p, int left) { u32 c = p[0] >> 24; if (c >> 5 != 1) return cmdRest(p, left); if (s_low.on && (c & 4) && left >= 6) lowTex(p[c & 16 ? 5 : 4] >> 16); return polyCmd(p, left); }
// the small picture into its place. 256 and 192 wide: made smooth, where a pixel lies between two others it is their mean
#ifdef __arm__
// a line of 320 pixels, or two: eight words at a time, twice as fast as smaller pieces on the phone
static __attribute__((noinline)) void rowOut(u32 *d, const u32 *s, int two) { register u32 *d_ __asm__("r0") = d; register const u32 *s_ __asm__("r1") = s; register int n_ __asm__("r2") = 20, two_ __asm__("r3") = two;
	__asm__ volatile("1: ldmia r1!, {r4, r5, r6, r7, r8, r9, r10, r12}\n cmp r3, #0\n add lr, r0, #2048\n stmiane lr, {r4, r5, r6, r7, r8, r9, r10, r12}\n subs r2, r2, #1\n stmia r0!, {r4, r5, r6, r7, r8, r9, r10, r12}\n bne 1b" : "+r"(d_), "+r"(s_), "+r"(n_) : "r"(two_) : "r4", "r5", "r6", "r7", "r8", "r9", "r10", "r12", "lr", "cc", "memory"); }
#else
static void rowOut(u32 *d, const u32 *s, int two) { memcpy(d, s, 640); if (two) memcpy(d + VW / 2, s, 640); }
#endif
/* The middle of two pixels, two pairs at a time: a half is taken up in one pixel and down in the next, the other way round
   in the next line (s_up). Always down made every line with instruments in it darker than the others
   from edge to edge, in stripes, and those lines move with the marks above the players */
#define MEANF(x, y) (((x) & (y)) + ((((x) ^ (y)) & 0x7bde7bdeu) >> 1))
#define MEAN(x, y) (MEANF(x, y) + (((x) ^ (y)) & up))
#define UP(k) ((k) & 1 ? 0x04210000u : 0x0421u)
static NOSAVED u32 s_up = 0x0421;
static __attribute__((noinline)) void wide45(u32 *q, const u32 *s) { int i; u32 up = s_up; for (i = 0; i < 32; i++, q += 5, s += 4) { u32 a = s[0], b = s[1], c = s[2], d = s[3], m = MEAN(a >> 16 | b << 16, b), n = MEAN(c >> 16 | d << 16, d); __builtin_prefetch(s + 20); q[0] = a; q[1] = m; q[2] = b >> 16 | c << 16; q[3] = c >> 16 | n << 16; q[4] = n >> 16 | (d & 0xffff0000u); } }
static __attribute__((noinline)) void wide35(u32 *q, const u32 *s) { int i; u32 up = s_up; for (i = 0; i < 32; i++, q += 5, s += 3) { u32 a = s[0], b = s[1], c = s[2], m = MEAN(a, a >> 16 | b << 16), n = MEAN(b >> 16 | c << 16, c); __builtin_prefetch(s + 20); q[0] = (a & 0xffff) | m << 16; q[1] = a >> 16 | (m & 0xffff0000u); q[2] = b; q[3] = (n & 0xffff) | c << 16; q[4] = n >> 16 | (c & 0xffff0000u); } }
static __attribute__((noinline)) void rowMean(u32 *q, const u32 *a, const u32 *b, u32 up) { int i; for (i = 0; i < 160; i += 4) { u32 x, y; x = a[i]; y = b[i]; q[i] = MEAN(x, y); x = a[i + 1]; y = b[i + 1]; q[i + 1] = MEAN(x, y); x = a[i + 2]; y = b[i + 2]; q[i + 2] = MEAN(x, y); x = a[i + 3]; y = b[i + 3]; q[i + 3] = MEAN(x, y); } }
static __attribute__((noinline)) void wide56(u16 *q, const u16 *s) { int i; int k = s_up >> 16 != 0; for (i = 0; i < 64; i++, q += 6, s += 5) { u32 up = (i ^ k) & 1;  up *= 0x421; q[0] = s[0]; q[1] = s[1]; q[2] = s[2]; q[3] = MEAN(s[2], s[3]); q[4] = s[3]; q[5] = s[4]; } }
static __attribute__((noinline)) void wide23(u32 *q, const u32 *s) { int i; u32 up = s_up; for (i = 0; i < 64; i++, q += 3, s += 2) { u32 a = s[0], b = s[1]; q[0] = (a & 0xffff) | ((MEANF(a, a >> 16) + ((a ^ a >> 16) & up & 0xffff)) & 0xffff) << 16; q[1] = a >> 16 | b << 16; q[2] = ((MEANF(b, b >> 16) + ((b ^ b >> 16) & up >> 16)) & 0xffff) | (b & 0xffff0000u); } }
static __attribute__((noinline)) void wide12(u32 *q, const u32 *s) { int i; u32 up = s_up; u32 a = s[0]; for (i = 1; i <= 96; i++, q += 2) { u32 b = i < 96 ? s[i] : a >> 16, m = MEAN(a, a >> 16 | b << 16); q[0] = (a & 0xffff) | m << 16; q[1] = a >> 16 | (m & 0xffff0000u); a = b; } }
/* line y of the picture in s_lo, 320 or 384 pixels wide. Lines are asked for from top to bottom: the last two are kept */
static NOSAVE u32 s_wRow[2][LW / 2] __attribute__((aligned(32))); static NOSAVED int s_wHave[2] = { -1, -1 }; static NOSAVED int s_wFor;
static HOT(93) void lowLine(int y, u32 *d, int W) { static const u8 L4[5] = { 0, 2, 3, 5, 6 }, L3[5] = { 0, 1, 2, 3, 4 }; int w = s_lw, h = s_lh, g = y / 5, r = y - g * 5, p = h == 240 ? y * 2 : h == 192 ? g * 8 + L4[r] : g * 6 + L3[r], l = p >> 1, i;      // in halves of a line
	if (s_wFor != W) { s_wFor = W; s_wHave[0] = s_wHave[1] = -1; } if (w == W) { memcpy(d, s_lo + l * w, W * 2); return; }
	for (i = l; i <= l + (p & 1); i++) if (s_wHave[i & 1] != i) { const u32 *f = (const u32 *)(s_lo + i * w); u32 *q = s_wRow[i & 1]; s_wHave[i & 1] = i; s_up = UP(i);
		if (W == 320) { if (w == 256) wide45(q, f); else wide35(q, f); } else if (w == 320) wide56((u16 *)q, (const u16 *)f); else if (w == 256) wide23(q, f); else wide12(q, f); }
	if (p & 1) { u32 up = UP(h == 192 ? y : y >> 1); rowMean(d, s_wRow[0], s_wRow[1], up); if (W > 320) for (i = 160; i < W / 2; i++) d[i] = MEAN(s_wRow[0][i], s_wRow[1][i]); } else memcpy(d, s_wRow[l & 1], W * 2); }
/* the same for a screen of 32 bit, 320 wide: the colours are changed before the picture is widened, there are fewer of them then */
#define C32(c) (0xff000000u | ((c) & 31) << 19 | ((c) & 0x3e0) << 6 | ((c) >> 7 & 0xf8))
#define MEAN32(x, y) (((x) & (y)) + ((((x) ^ (y)) & 0xfefefeu) >> 1))
static NOSAVE u32 s_wBig[2][320] __attribute__((aligned(32))); static NOSAVED int s_bHave[2] = { -1, -1 };
static HOT(94) void big35(u32 *q, const u32 *s) { int i; for (i = 0; i < 32; i++, q += 10, s += 3) { u32 v = s[0], w = s[1], x = s[2], a, b, c; __builtin_prefetch(s + 20); a = C32(v); v >>= 16; b = C32(v); c = C32(w); q[0] = a; q[1] = MEAN32(a, b); q[2] = b; q[3] = MEAN32(b, c); q[4] = c; w >>= 16; a = C32(w); q[5] = a; b = C32(x); x >>= 16; c = C32(x); q[6] = MEAN32(a, b); q[7] = b; q[8] = MEAN32(b, c); q[9] = c; } }
static HOT(94) void big45(u32 *q, const u32 *s) { int i; for (i = 0; i < 64; i++, q += 5, s += 2) { u32 v = s[0], w = s[1], a, b, c, d; __builtin_prefetch(s + 20); a = C32(v); v >>= 16; b = C32(v); c = C32(w); w >>= 16; d = C32(w); q[0] = a; q[1] = b; q[2] = MEAN32(b, c); q[3] = MEAN32(c, d); q[4] = d; } }
static HOT(94) void bigMean(u32 *d, const u32 *a, const u32 *b) { const u32 *e = a + 320; for (; a < e; a += 4, b += 4, d += 4) { u32 p = a[0], q = a[1], x = b[0], y = b[1]; p = MEAN32(p, x); q = MEAN32(q, y); d[0] = p; d[1] = q; p = a[2]; q = a[3]; x = b[2]; y = b[3]; p = MEAN32(p, x); q = MEAN32(q, y); d[2] = p; d[3] = q; } }
/* 0: not such a line */
int gpu_line32(u32 *d, const u16 *s, int w) { static const u8 L4[5] = { 0, 2, 3, 5, 6 }; u32 o, y; int g, r, p, l, i; if (!s_low.keep || w != LW || s_lw == 320) return 0; o = s - s_vram - s_low.x - s_low.y * VW; y = o >> 10; if (y >= 240 || (o & 1023) || s_low.hud[y]) return 0;
	g = y / 5; r = y - g * 5; p = s_lh == 192 ? g * 8 + L4[r] : g * 6 + r; l = p >> 1;
	for (i = l; i <= l + (p & 1); i++) if (s_bHave[i & 1] != i) { s_bHave[i & 1] = i; (s_lw == 256 ? big45 : big35)(s_wBig[i & 1], (const u32 *)(s_lo + i * s_lw)); }
	if (p & 1) bigMean(d, s_wBig[0], s_wBig[1]); else memcpy(d, s_wBig[l & 1], 1280); return 1; }
/* lines to VRAM: those of the instruments, or all that are not there yet */
static COLD void lowOut(int all) { int y, a = 240, b = 0; for (y = 0; y < 240; y++) if (all ? !s_low.hud[y] : s_low.hud[y]) { lowLine(y, (u32 *)(s_vram + (s_low.y + y) * VW + s_low.x), LW); if (y < a) a = y; b = y + 1; }
	if (b > a) { u32 m = 0; int x; for (x = s_low.x >> 6; x * 64 < s_low.x + LW; x++) m |= (s_low.y < 256 ? 1u : 0x10000u) << x; if (s_low.y < 256 && s_low.y + 240 > 256) m |= m << 16; dirtyLines(m, s_low.y + a, s_low.y + b); s_dirty |= m; } }
static COLD void lowFlat(void) { if (!s_low.keep) return; s_low.keep = 0; lowOut(1); }
/* the picture as a whole to VRAM, what follows is drawn there */
static COLD void lowEnd(void) { if (!s_low.on) return; s_low.on = 0; s_dirtyEnv = 1; X.dith = s_dith; memset(s_low.hud, 0, sizeof s_low.hud); lowOut(1); s_drawn = 1; }
static COLD void lowBegin(void) { const RECT *c = &activeDrawEnv.clip; s_low.keep = 0; if (c->w != LW || c->h != 240 || (c->x & 1) || c->x < 0 || c->y < 0 || c->x + LW > VW || c->y + 240 > VH) return;
	s_lw = g_optW; s_lh = g_optH; s_low.on = 1; X.dith = 0; s_low.x = c->x; s_low.y = c->y; s_low.y0 = 240; s_low.y1 = 0; s_dirtyEnv = 1; s_wHave[0] = s_wHave[1] = s_bHave[0] = s_bHave[1] = -1; if (activeDrawEnv.isbg) memset(s_lo, 0, s_lw * s_lh * 2); }
CIN void hudMark(int a, int b) { a -= s_low.y; b -= s_low.y; if (a < 0) a = 0; if (b > 240) b = 240; while (a < b) s_low.hud[a++] = 1; }
static int hudPage(int tp) { int px = (tp & 15) * 64, py = (tp >> 4 & 1) * 256; return px < s_low.x + LW && px + (64 << (tp >> 7 & 3)) > s_low.x && py < s_low.y + 240 && py + 256 > s_low.y; }
/* which lines the third list touches. 0: something in it that needs the whole picture */
static COLD int hudLines(const u32 *p) { const u32 hi = (u32)g_ram; int guard = 0, oy = activeDrawEnv.ofs[1], page = hudPage(activeDrawEnv.tpage); memset(s_low.hud, 0, sizeof s_low.hud);
	for (;;) { u32 t = *p, a = t & 0xffffff; int n = t >> 24, i = 1; while (i <= n) { u32 w = p[i], c = w >> 24; int k, y, y0 = 9999, y1 = -9999, len;
			if (c >> 5 == 1) { int v = c & 8 ? 4 : 3, st = 1 + (c >> 2 & 1) + (c >> 4 & 1); len = 1 + v * (1 + (c >> 2 & 1)) + (c & 16 ? v - 1 : 0); if (i + len > n + 1) return 0; for (k = 0; k < v; k++) { y = sext11(p[i + 1 + k * st] >> 16); if (y < y0) y0 = y; if (y > y1) y1 = y; } if ((c & 4) && hudPage(p[i + (c & 16 ? 5 : 4)] >> 16)) return 0; hudMark(y0 + oy, y1 + oy + 1); }
			else if (c >> 5 == 2) { if (c & 8) return 0; len = c & 16 ? 4 : 3; y0 = sext11(p[i + 1] >> 16); y1 = sext11(p[i + len - 1] >> 16); if (y0 > y1) { y = y0; y0 = y1; y1 = y; } hudMark(y0 + oy, y1 + oy + 1); }
			else if (c >> 5 == 3) { int z = c >> 3 & 3; len = 2 + (c >> 2 & 1) + !z; if (i + len > n + 1 || ((c & 4) && page)) return 0; y0 = sext11(p[i + 1] >> 16); hudMark(y0 + oy, y0 + oy + (z == 1 ? 1 : z == 2 ? 8 : z == 3 ? 16 : (int)(p[i + len - 1] >> 16 & 1023))); }
			else if (c >> 5 == 7) { len = 1; if (c == 0xe1) page = hudPage(w & 0x1ff); else if (c == 0xe5) oy = sext11(w >> 11); } else if (c == 0 || c == 1) len = 1; else return 0;
			i += len; }
		if (a & 3 || !a) return 1; if (++guard > 20000) return 0; p = (const u32 *)(hi + (a & 0x1fffff)); } }
static COLD void lowHud(const u32 *p) { if (!s_low.on) return; if (!hudLines(p)) { lowEnd(); return; } s_low.on = 0; s_low.keep = 1; s_dirtyEnv = 1; X.dith = s_dith; lowOut(0); s_drawn = 1; }
/* which of a match's three lists comes next, 0: something else */
extern int g_view; void gpu_stage(int k) { s_low.stage = k; }

/* ---- what will be covered is not drawn ------------------------------------------------------------------------------
   The lists go from the back to the front, up to half of all pixels are covered again later. So the list is read once and every polygon noted (scan), then the notes are gone through from the
   front to the back with one bit for each pixel: covered by a polygon without holes (cover). A polygon with no free pixel is left out, of the others only the lines from the first to the last free one are drawn.
   A polygon that reads the picture itself needs all that lies behind it: the bits start anew there. */
#define RECS 5000
typedef struct { const u32 *p; u8 len, kind, env, solid; u32 xy[4]; u8 y0, y1, pad[6]; } Rec;    // kind: 0 anything, 3 or 4 corners, 8 | corners: left out, 16: from here on the bits are void
typedef struct { int ofx, ofy, x0, x1, y0, y1, kx, ky; } CEnv;
static NOSAVE Rec s_rec[RECS] __attribute__((aligned(32))); static NOSAVE u32 s_cov[256][10] __attribute__((aligned(32))); static NOSAVE CEnv s_cenv[16];
static NOSAVE struct { u32 key, uv; u16 used; } s_used[4096]; int g_cull = 0 /* never works here: a match is 384 wide */, g_cullStat[8]; static int s_cullWait;
// which of the 16 colours the texels of a rectangle use
static COLD u32 usedMake(int blk, int u0, int v0, int u1, int v1) { u32 m = 0; int x, y; const u8 *t = s_tex + blk * 32768; for (y = v0; y <= v1 && m != 0xffff; y++) for (x = u0; x <= u1; x++) { u32 b = t[y * 128 + (x >> 1)]; m |= 1u << (x & 1 ? b >> 4 : b & 15); } return m; }
CIN u32 usedIn(int blk, u32 uv) { u32 key = 0x80000000u | (u32)blk << 8 | s_bver[blk], h = (uv * 0x9E3779B1u ^ blk * 0x3C6EF372u) >> 20; if (s_used[h].uv != uv || s_used[h].key != key) { s_used[h].uv = uv; s_used[h].key = key; s_used[h].used = usedMake(blk, uv & 255, uv >> 8 & 255, uv >> 16 & 255, uv >> 24); } return s_used[h].used; }
// which of its 16 colours are transparent; kept for one picture. A list that loads a palette on its way (command 0x80, 0xa0) starts anew: see scan
static NOSAVE struct { u32 key; u32 z; } s_holes[256];
static COLD u32 holesMake(u32 clut) { const u16 *c = s_vram + (clut >> 6 & 511) * VW + (clut & 63) * 16; u32 z = 0; int i; for (i = 0; i < 16; i++) if (!c[i]) z |= 1u << i; return z; }
CIN u32 holesOf(u32 clut) { u32 key = clut << 16 | (s_pic & 0xffff), h = (clut ^ clut >> 6) & 255; if (s_holes[h].key != key) { s_holes[h].key = key; s_holes[h].z = holesMake(clut); } return s_holes[h].z; }
static int cmdLen(const u32 *p, int left) { u32 c = p[0] >> 24; int k;
	switch (c >> 5) { case 0: return c == 2 ? 3 : 1; case 1: { int n = c & 8 ? 4 : 3; return 1 + n + (c & 4 ? n : 0) + (c & 16 ? n - 1 : 0); }
	case 2: if (!(c & 8)) return c & 16 ? 4 : 3; for (k = 3; k < left && (p[k] & 0xf000f000) != 0x50005000; k++) ; return k + 1;
	case 3: return 2 + (c & 4 ? 1 : 0) + (c >> 3 & 3 ? 0 : 1); case 6: return 12; case 7: return 1; } return 0; }
CIN u32 pageBlocks(int tp) { int md = tp >> 7 & 3; u32 m = (md == 0 ? 1u : md == 1 ? 3u : 15u) << (tp & 15); return (m & 0xffff) << (tp >> 4 & 1) * 16; }
CIN int covLine(u32 *m, int a, int b, int mark) { int i = a >> 5, j = (b - 1) >> 5; u32 l = ~0u << (a & 31), h = ~0u >> (31 - ((b - 1) & 31)), v; if (i == j) { l &= h; v = l & ~m[i]; if (mark) m[i] |= l; return v != 0; }
	v = l & ~m[i]; if (mark) m[i] |= l; else if (v) return 1; for (i++; i < j; i++) { v |= ~m[i]; if (mark) m[i] = ~0u; else if (v) return 1; } v |= h & ~m[j]; if (mark) m[j] |= h; return v != 0; }
// the lines of a triangle exactly as tri and triFast have them. lo, hi: first and last line + 1 with a free pixel
static COLD void covTri(int ax, int ay, int bx, int by, int cx, int cy, const CEnv *e, int mark, int *lo, int *hi) { int t, y, yc, yb, area, d, d02, x02, i;
#define SW(p, q) { t = p##x; p##x = q##x; q##x = t; t = p##y; p##y = q##y; q##y = t; }
	if (by < ay) SW(a, b) if (cy < ay) SW(a, c) if (cy < by) SW(b, c)
	y = (ay + 15) >> 4; yc = (cy + 15) >> 4; if (y < e->y0) y = e->y0; if (yc > e->y1) yc = e->y1; if (y >= yc) return;
	area = (bx - ax) * (cy - ay) - (cx - ax) * (by - ay); if (!area) return;
	d = cy - ay; d02 = d <= 8192 ? (int)(((s64)(cx - ax) * s_rcpy[d]) >> 12) : 0; x02 = (ax << 12) + (int)(((s64)d02 * (y * 16 - ay)) >> 4) + 0xffff; yb = (by + 15) >> 4; if (yb > yc) yb = yc;
	for (i = 0; i < 2; i++) { int px = i ? bx : ax, py = i ? by : ay, qx = i ? cx : bx, qy = i ? cy : by, ye = i ? yc : yb, de, x, l, r, dl, dr; if (ye <= y) continue;
		d = qy - py; de = d <= 8192 ? (int)(((s64)(qx - px) * s_rcpy[d]) >> 12) : 0; x = (px << 12) + (int)(((s64)de * (y * 16 - py)) >> 4) + 0xffff;
		if (area > 0) { l = x02; dl = d02; r = x; dr = de; } else { l = x; dl = de; r = x02; dr = d02; }
		x02 += d02 * (ye - y);
		for (; y < ye; y++, l += dl, r += dr) { int p0 = l >> 16, p1 = r >> 16; if (p0 < e->x0) p0 = e->x0; if (p1 > e->x1) p1 = e->x1; if (p0 >= p1) continue;
			if (covLine(s_cov[y], p0 - e->x0, p1 - e->x0, mark)) { if (y < *lo) *lo = y; if (y >= *hi) *hi = y + 1; if (!mark) return; } } } }
// notes for the whole list. 0: not possible, the list has to be drawn the plain way
static COLD int scan(const u32 *p, const u32 *low, int *full) { DRAWENV e = activeDrawEnv; int n = 0, ne = -1, newEnv = 1, off = 0, lo = s_low.on, barrier = 0; const u32 hi = (u32)g_ram; u32 pages = 0; int cy0 = 0, cy1 = 0, guard = 0; *full = -1;
	for (;;) { u32 t = *p; int len; while (t < 0x1000000 && !(t & 3) && t && p != low && guard < 100000) { if (!(t & 28)) __builtin_prefetch((const char *)(hi + (t & 0x1fffff)) - 32); p = (const u32 *)(hi + (t & 0x1fffff)); guard++; t = *p; }
		if (++guard > 100000) return 0; len = t >> 24;
		if (p == low) { if (lo) { barrier = 1; lo = 0; newEnv = 1; off = 0; } }
		if (len || p == low) { const u32 *q = p + 1; u32 c = q[0] >> 24; Rec *k = &s_rec[n]; if (n >= RECS - 1) return 0; n++; k->p = p; k->len = len; k->kind = barrier << 4; k->solid = 0; barrier = 0;
			if (len && c >> 5 == 1 && cmdLen(q, len) == len && p != low) { int nc = c & 8 ? 4 : 3, tex = c >> 2 & 1, st = 1 + tex + (c >> 4 & 1), i, tp = e.tpage;
				if (newEnv) { DRAWENV sv = activeDrawEnv; int a = s_low.y0, b = s_low.y1, on = s_low.on; if (++ne > 15) return 0; activeDrawEnv = e; s_low.on = lo; setupTarget(); { CEnv *w = &s_cenv[ne]; w->ofx = T.ofx; w->ofy = T.ofy; w->x0 = T.x0; w->x1 = T.x1; w->y0 = T.y0; w->y1 = T.y1; w->kx = T.kx; w->ky = T.ky; }
					activeDrawEnv = sv; s_low.on = on; s_low.y0 = a; s_low.y1 = b; s_dirtyEnv = 1; newEnv = 0; pages = 0; for (i = e.clip.x >> 6; i * 64 < e.clip.x + e.clip.w; i++) pages |= 1u << (i & 15); cy0 = e.clip.y; cy1 = e.clip.y + e.clip.h; if (cy1 > 256 || T.x1 - T.x0 > 320) off = 2; }
				for (i = 0; i < nc; i++) k->xy[i] = q[1 + i * st];
				if (tex) { u32 u = q[2] & 255, v = q[2] >> 8 & 255, u1 = u, v1 = v, m; tp = q[2 + st] >> 16; e.tpage = (e.tpage & ~0x9ff) | (tp & 0x9ff); m = pageBlocks(tp);
					for (i = 1; i < nc; i++) { u32 w = q[2 + i * st], a = w & 255, b = w >> 8 & 255; if (a < u) u = a; if (a > u1) u1 = a; if (b < v) v = b; if (b > v1) v1 = b; }
					if ((e.tw.w | e.tw.h) && (m & 0xffff & pages)) v = 0, v1 = 255;
					if ((m & 0xffff & pages) && (int)v < cy1 + 1 && (int)v1 + 1 >= cy0) { k->kind |= 16; if (lo) off |= 1; continue; }      // it reads the picture
					if (!(tp >> 7 & 3) && !(e.tw.w | e.tw.h) && !(c & 2)) { int blk = (tp & 15) | (tp >> 4 & 1) << 4; u32 z = holesOf(q[2] >> 16); if (!z) k->solid = 1; else { if (!(s_dirty >> blk & 1) && !(usedIn(blk, u | v << 8 | u1 << 16 | v1 << 24) & z)) k->solid = 3; } }
				} else if (!(c & 2)) k->solid = 1;
				if (!off) { k->kind |= nc; k->env = ne; } }
			else { int i = 0; while (i < len) { u32 w = q[i]; int c1 = w >> 24, l = cmdLen(q + i, len - i); if (!l) return 0;
					switch (c1 >> 5) { case 0: if (c1 == 2) { if (n < 40 && *full < 0) *full = n - 1; else { k->kind |= 16; } } break;
					case 1: if (c1 & 4) { int tp = q[i + (c1 & 16 ? 5 : 4)] >> 16; e.tpage = (e.tpage & ~0x9ff) | (tp & 0x9ff); if (pageBlocks(tp) & 0xffff & 0x3ff) k->kind |= 16; if (lo && (k->kind & 16)) off |= 1; } break;
					case 3: if ((c1 & 4) && (pageBlocks(e.tpage) & 0xffff & pages) && !(e.tpage >> 4 & 1)) { int v = q[i + 2] >> 8 & 255; if (v < cy1 + 1) { k->kind |= 16; if (lo) off |= 1; } } break;
					case 6: k->kind |= 16; break;
					case 7: switch (c1 & 15) { case 1: e.tpage = w & 0x9ff; break; case 2: e.tw.w = w & 31; e.tw.h = w >> 5 & 31; newEnv = 1; break;
						case 3: e.clip.w += e.clip.x; e.clip.h += e.clip.y; e.clip.x = w & 1023; e.clip.y = w >> 10 & 1023; e.clip.w -= e.clip.x; e.clip.h -= e.clip.y; newEnv = 1; break;
						case 4: e.clip.w = (w & 1023) - e.clip.x + 1; e.clip.h = (w >> 10 & 1023) - e.clip.y + 1; newEnv = 1; break;
						case 5: e.ofs[0] = sext11(w); e.ofs[1] = sext11(w >> 11); newEnv = 1; break; case 6: if (w & 2) return 0; break; } break; }
					i += l; } } }
		t &= 0xffffff; if ((t & 3) || !t) break; p = (const u32 *)(hi + (t & 0x1fffff)); }
	return n; }
static COLD void cover(int n, int full) { int i, all = 0, left = 0, gain = 0; memset(s_cov, 0, sizeof s_cov);
	for (i = n - 1; i >= 0; i--) { Rec *k = &s_rec[i]; int nc = k->kind & 7;
		if (i == full) break;                                          // the picture is wiped here
		if (nc) { const CEnv *e = &s_cenv[k->env]; int x[4], y[4], j, lo = 1 << 20, hi = 0, big = 0; all++;
			for (j = 0; j < nc; j++) { x[j] = (int)(k->xy[j] << 21) >> 21; y[j] = (int)(k->xy[j] << 5) >> 21; big |= (x[j] + 512) | (y[j] + 256) << 1; } big &= ~1023;
			k->y0 = 0; k->y1 = 255;
			if (!big) { for (j = 0; j < nc; j++) { x[j] = (x[j] + e->ofx) * e->kx >> 8; y[j] = (y[j] + e->ofy) * e->ky >> 8; }
				covTri(x[0], y[0], x[1], y[1], x[2], y[2], e, k->solid, &lo, &hi); if (nc == 4 && (k->solid || !hi)) covTri(x[1], y[1], x[3], y[3], x[2], y[2], e, k->solid, &lo, &hi);
				if (!hi) { int a = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]); if (nc == 4) a += (x[3] - x[1]) * (y[2] - y[1]) - (x[2] - x[1]) * (y[3] - y[1]); k->kind |= 8; left++; gain += 700 + (a < 0 ? -a : a) / 512 * 14; } else if (k->solid) { k->y0 = lo; k->y1 = hi > 255 ? 255 : hi; } } }
		if (k->kind & 16) memset(s_cov, 0, sizeof s_cov); }
	g_cullStat[0]++; g_cullStat[1] += all; g_cullStat[2] += left; s_cullWait = gain < all * 4500 ? 60 : 0; }
int g_gpuBad, g_listLog;
// the list to come: its 3D part ends before the entry end; place of the picture in VRAM. 0: a list without one
void gpu_lowList(void *end) { s_lowEnd = (u32)end; }                          // from this entry on the list is drawn in full size: the figures
// before and after the list with the 3D world. on: the game itself is running (not its menus, its map, a title)
void gpu_low(int on) { s_lowWant = on > 0 && g_lowWorld && !g_lowFlat; if (on < 0) g_lowWorld = g_lowFlat = 0; }
static HOT(16) void drawNotes(int n, const u32 *low) { int j;
			for (j = 0; j < n; j++) { const Rec *k = &s_rec[j]; const u32 *q = k->p + 1; int i = 0, len = k->len; if (k->p == low) lowEnd();
				if (j + 6 < n) __builtin_prefetch(s_rec[j + 6].p);
				if (k->kind & 8) { u32 c = q[0] >> 24; if (c & 4) activeDrawEnv.tpage = (activeDrawEnv.tpage & ~0x9ff) | (q[c & 16 ? 5 : 4] >> 16 & 0x9ff); continue; }
				if ((k->kind & 7) && (k->y0 || k->y1 < 255)) { int a, b; if (s_dirtyEnv) setupTarget(); a = T.y0; b = T.y1; if (k->y0 > a) T.y0 = k->y0; if (k->y1 < b) T.y1 = k->y1; s_noHoles = k->solid; command(q, len); s_noHoles = 0; T.y0 = a; T.y1 = b; continue; }
				while (i < len) { int c = command(q + i, len - i); if (!c) { g_gpuBad++; break; } i += c; } }
}
HOT(09) void DrawOTag(void *p_) { const u32 *p = p_, *low = (const u32 *)s_lowEnd;
	int guard = 0; const u32 hi = (u32)g_ram;             // the lists hold only 24 bits, places in the console's 2 MB
	if (s_fld.on && !s_skipDraw) s_fld.news = 1;
	s_pic++;                                                            // this game sets its drawing environment inside the lists, PutDrawEnv is hardly called
	if (s_low.stage < 2) { const DRAWENV *e = &activeDrawEnv; g_view = s_low.stage && e->clip.w == LW && e->clip.h == 240 && e->ofs[0] == e->clip.x + 192 && e->ofs[1] == e->clip.y + 120; }
	if (!s_skipDraw) { if (s_low.stage == 1 && g_optW < LW) { lowBegin(); g_lowStat[0] += s_low.on; } else if (s_low.stage == 3) lowHud(p); else if (s_low.stage != 2) { lowEnd(); lowFlat(); } }
	if (g_cull && !s_skipDraw && !(s_cullWait && s_cullWait--)) { int full, n = scan(p, low, &full); if (n > 0) { cover(n, full);
			drawNotes(n, low);
			lowEnd(); return; } }
	for (;;) { u32 t = *p, a; int n, i = 0; while (t < 0x1000000 && !(t & 3) && t && p != low && guard < 100000) { if (!(t & 28)) __builtin_prefetch((const char *)(hi + (t & 0x1fffff)) - 32); p = (const u32 *)(hi + (t & 0x1fffff)); guard++; t = *p; }        // the empty ones, four of five
		a = t & 0xffffff; n = t >> 24; if (p == low) lowEnd();
#ifdef LISTS
		if (n && g_listLog) { hle_log("gp %x:", (u32)p); for (i = 0; i < n && i < 16; i++) hle_log(" %08x", p[1 + i]); hle_log("\n"); i = 0; }
#endif
		if (n) { do { int k = command(p + 1 + i, n - i); if (!k) { if (g_gpuBad++ < 20) hle_log("gpu: command %08x at %x (%d of %d)\n", p[1 + i], (u32)p, i, n); break; } i += k; } while (i < n); }
		if (a & 3 || !a) { if (a != 0xffffff && g_gpuBad++ < 20) hle_log("gpu: broken list %x\n", a); break; }
		if (++guard > 100000) { hle_log("gpu: endless list\n"); break; }
		p = (const u32 *)(hi + (a & 0x1fffff)); }
	if (s_low.stage != 1 && s_low.stage != 2) lowEnd(); }

// ---- libgpu --------------------------------------------------------------------------------------------------------
int ClearImage(RECT *r, u8 cr, u8 cg, u8 cb) { s_fillAll = 1; if (s_fld.on && r->x < 640 && r->y < 480) s_fld.news = 1; fill(r->x, r->y, r->w, r->h, (cr >> 3) | (cg >> 3) << 5 | (cb >> 3) << 10); s_fillAll = 0; return 0; }
/* the program itself reads or writes the picture: whole pictures for the next two seconds */
CIN void fldTouch(int x, int y) { if (s_fld.on && x < 640 && y < 480) { s_fld.hold = 120; g_fldStat[1]++; } }
int LoadImage(RECT *r, void *src) {
	const u8 *s = (const u8 *)src; int j, x = r->x, y = r->y, w = r->w, h = r->h, cw; if (!s || w <= 0 || h <= 0 || x < 0 || y < 0 || x >= VW) return 0;
	fldTouch(x, y); LOWTOUCH(x, y, w, h) cw = x + w > VW ? VW - x : w; if (y + h > VH) h = VH - y;
	for (j = 0; j < h; j++) memcpy(s_vram + (y + j) * VW + x, s + j * w * 2, cw * 2);
	texSync(x, y, cw, h); palGone(x, y, cw, h); s_drawn = 1; return 0;
}
int MoveImage(RECT *r, int dx, int dy) {
	int j, w = r->w, h = r->h, k; if (s_low.on && ((r->x < s_low.x + LW && r->x + w > s_low.x && r->y < s_low.y + 240 && r->y + h > s_low.y) || (dx < s_low.x + LW && dx + w > s_low.x && dy < s_low.y + 240 && dy + h > s_low.y))) lowEnd();      // out of or into the picture being drawn
	LOWTOUCH(r->x, r->y, w, h) LOWTOUCH(dx, dy, w, h)
	if (w <= 0 || h <= 0 || r->x < 0 || r->y < 0 || dx < 0 || dy < 0 || r->x + w > VW || dx + w > VW) return 0;
	fldTouch(r->x, r->y); fldTouch(dx, dy); if (r->y + h > VH) h = VH - r->y;
	if (dy + h > VH) h = VH - dy;
	for (j = 0; j < h; j++) { k = dy > r->y ? h - 1 - j : j; memmove(s_vram + (dy + k) * VW + dx, s_vram + (r->y + k) * VW + r->x, w * 2); }
	texSync(dx, dy, w, h); palGone(dx, dy, w, h); s_drawn = 1; return 0;
}
int StoreImage(RECT *r, u32 *p) { u8 *d = (u8 *)p; int j; fldTouch(r->x, r->y); lowEnd(); LOWTOUCH(r->x, r->y, r->w, r->h) for (j = 0; j < r->h && r->y + j < VH; j++) memcpy(d + j * r->w * 2, s_vram + (r->y + j) * VW + r->x, r->w * 2); return 0; }
int DrawSync(int mode) { hle_poll(); return 0; }
extern short GEnv[];                               /* SetDrawArea keeps to the size of the picture memory written there */
int ResetGraph(int mode) { GEnv[2] = 1024; GEnv[3] = 512; return 0; }
void gpu_init(void) { initTables(); }
int GetVideoMode(void) { return 0; } int GetGraphDebug(void) { return 0; } int SetVideoMode(int m) { return 0; }
u32 *ClearOTagR(u32 *ot, int n) { int i; u32 t = (u32)ot & 0xffffff; ot[0] = 0xffffff; for (i = 1; i < n; i++, t += 4) ot[i] = t; return ot; }
static RECT s_frame; static DRAWENV s_env;                                                   // the picture being drawn; lists change the clip of activeDrawEnv
static void fldBegin(void) { int on = g_optField && s_frame.w == 640 && s_frame.h == 480 && !s_frame.x && !s_frame.y; if (!on) s_fld.have = 0; else if (s_fld.hold) { if (!s_skipDraw) s_fld.hold--; on = 0; s_fld.have = 0; } s_fld.on = on; s_dirtyEnv = 1; }
DRAWENV *PutDrawEnv(DRAWENV *e) { RECT w = e->tw; s_pic++; g_litStat[6]++; s_dith = e->dtd && s_ditherOn; X.dith = s_dith && !s_low.on; s_env = activeDrawEnv = *e; s_frame = e->clip; fldBegin();                       // window in units of 8, as the command has it
	activeDrawEnv.tw.w = (256 - w.w) >> 3 & 31; activeDrawEnv.tw.h = (256 - w.h) >> 3 & 31; activeDrawEnv.tw.x = w.x >> 3 & 31; activeDrawEnv.tw.y = w.y >> 3 & 31;
	s_dirtyEnv = 1; if (e->isbg && !s_skipDraw) fill(e->clip.x, e->clip.y, e->clip.w, e->clip.h, (e->r0 >> 3) | (e->g0 >> 3) << 5 | (e->b0 >> 3) << 10); return e; }
DRAWENV *GetDrawEnv(DRAWENV *e) { *e = s_env; return e; }
void DrawPrim(void *p) { const u32 *q = p; int n = q[0] >> 24, i = 0; lowEnd(); lowFlat(); while (i < n) { int k = command(q + 1 + i, n - i); if (!k) break; i += k; } }
int ClearImage2(RECT *r, u8 cr, u8 cg, u8 cb) { return ClearImage(r, cr, cg, cb); }
int MoveImage2(RECT *r, int dx, int dy) { return MoveImage(r, dx, dy); }
int StoreImage2(RECT *r, u32 *p) { return StoreImage(r, p); } int LoadImage2(RECT *r, void *p) { return LoadImage(r, p); }
u32 DrawSyncCallback(void (*f)(void)) { return 0; }

// ---- showing a picture ---------------------------------------------------------------------------------------------
#define OW 320
#define OH 240
static NOSAVE u16 s_view[OW * OH]; static NOSAVE const u16 *s_shown; static NOSAVE int s_shW, s_shH, s_shSt;
const u16 *gpu_last(int *w, int *h, int *st) { lowFlat(); *w = s_shW; *h = s_shH; *st = s_shSt; return s_shown; }
CIN void present(const u16 *p, int w, int h, int st) { s_shown = p; s_shW = w; s_shH = h; s_shSt = st; plat_present(p, w, h, st); } static int s_quiet;
CIN u32 avg(u32 a, u32 b) { return (a & b & 0x7fff) + (((a ^ b) & 0x7bde) >> 1); }
CIN u32 avg2(u32 a, u32 b) { return (a & b & 0x7fff7fffu) + (((a ^ b) & 0x7bde7bdeu) >> 1); }
/* a match is 384 wide: of six pixels the third and fourth become one, the others stay sharp */
static HOT(90) void line384(u16 *d_, const u16 *s_) { u32 *d = (u32 *)d_; const u32 *s = (const u32 *)s_, *e = s + 192; for (; s < e; s += 6, d += 5) { u32 b, c, f; __builtin_prefetch(s + 24); b = s[1]; c = s[2]; d[0] = s[0]; b = avg(b & 0xffff, b >> 16); d[1] = b | c << 16; b = s[3]; d[2] = c >> 16 | b << 16; c = s[4]; f = s[5]; c = avg(c & 0xffff, c >> 16); d[3] = b >> 16 | c << 16; d[4] = f; } }
/* menus are 640 x 480 */
static HOT(91) void line640(u16 *d_, const u16 *s_) { u32 *d = (u32 *)d_; const u32 *s = (const u32 *)s_, *e = s + 320; for (; s < e; s += 4, d += 2) { u32 a, b, c, f; __builtin_prefetch(s + 24); __builtin_prefetch(s + 24 + VW / 2); a = avg2(s[0], s[VW / 2]); b = avg2(s[1], s[VW / 2 + 1]); c = avg2((a & 0xffff) | b << 16, a >> 16 | (b & 0xffff0000u)); a = avg2(s[2], s[VW / 2 + 2]); b = avg2(s[3], s[VW / 2 + 3]); f = avg2((a & 0xffff) | b << 16, a >> 16 | (b & 0xffff0000u)); d[0] = c; d[1] = f; } }
/* this half, brought to 320 pixels a line, with the other half from the picture before */
static NOSAVE u16 s_half[2][OW * OH] __attribute__((aligned(32)));
static HOT(92) void fldLine(u32 *o, u32 *m, const u32 *r, const u32 *s) { const u32 *e = s + 320; for (; s < e; s += 4, o += 2, m += 2, r += 2) { u32 a = s[0], b = s[1], c, d; __builtin_prefetch(s + 24); c = avg2((a & 0xffff) | b << 16, a >> 16 | (b & 0xffff0000u)); a = s[2]; b = s[3]; d = avg2((a & 0xffff) | b << 16, a >> 16 | (b & 0xffff0000u)); m[0] = c; m[1] = d; o[0] = avg2(c, r[0]); o[1] = avg2(d, r[1]); } }
static void fldShow(void) { int j; if (s_fld.news) { u16 *m = s_half[s_fld.f], *r = s_fld.have ? s_half[s_fld.f ^ 1] : m; for (j = 0; j < OH; j++) fldLine((u32 *)(s_view + j * OW), (u32 *)(m + j * OW), (const u32 *)(r + j * OW), (const u32 *)(s_vram + j * VW)); if (!s_fld.have) memcpy(s_half[s_fld.f ^ 1], m, sizeof s_half[0]); s_fld.have = 1; s_fld.news = 0; s_fld.f ^= 1; s_dirtyEnv = 1; g_fldStat[0]++; } present(s_view, OW, OH, OW); }
/* the phone's screen code shrinks the picture itself, line by line on its way to the screen: g_direct */
NOSAVED int g_direct; void gpu_line(u16 *d, const u16 *s, int w) { if (s_low.keep && w == LW) { u32 o = s - s_vram - s_low.x - s_low.y * VW, y = o >> 10; if (y < 240 && !(o & 1023) && !s_low.hud[y]) { lowLine(y, (u32 *)d, 320); return; } } if (w == 384) line384(d, s); else line640(d, s); }
static void show(void) { int x = s_disp.disp.x, y = s_disp.disp.y, w = s_disp.disp.w, h = s_disp.disp.h, i, j; s_drawn = s_quiet = 0; if (!s_dispOn) { static int black; memset(s_view, 0, sizeof s_view); present(s_view, OW, OH, OW); (void)black; return; } if (w <= 0 || h <= 0) return;
	if (w == OW && h <= OH && !s_disp.isrgb24 && x + w <= VW && y + h <= VH) { present(s_vram + y * VW + x, OW, h, VW); return; }        // 224 lines: in the middle, not stretched
	if (s_fld.on && w == 640 && h == 480 && !x && !y && !s_disp.isrgb24) { fldShow(); return; }
	if (g_direct && ((w == 384 && h == OH) || (w == 640 && h == 480)) && !(x & 1) && !s_disp.isrgb24 && x + w <= VW && y + h <= VH) { present(s_vram + y * VW + x, w, h, VW); return; }
	if (w == 384 && h == OH && !(x & 1) && !s_disp.isrgb24 && x + w <= VW && y + h <= VH) { for (j = 0; j < OH; j++) gpu_line(s_view + j * OW, s_vram + (y + j) * VW + x, w); present(s_view, OW, OH, OW); return; }
	if (w == 640 && h == 480 && !(x & 1) && !s_disp.isrgb24 && x + w <= VW && y + h <= VH) { for (j = 0; j < OH; j++) line640(s_view + j * OW, s_vram + (y + j * 2) * VW + x); present(s_view, OW, OH, OW); return; }
	for (j = 0; j < OH; j++) { int sy = y + j * h / OH; const u16 *s = s_vram + (sy & 511) * VW + x, *s2 = h > 256 ? s_vram + ((sy + 1) & 511) * VW + x : s; u16 *d = s_view + j * OW;
		if (s_disp.isrgb24) { for (i = 0; i < OW; i++) { const u8 *q = (const u8 *)s + i * w / OW * 3; d[i] = q[0] >> 3 | (q[1] >> 3) << 5 | (q[2] >> 3) << 10; } continue; }
		if (w == OW * 2) for (i = 0; i < OW; i++, s += 2, s2 += 2) d[i] = avg(avg(s[0], s2[1]), avg(s[1], s2[0]));
		else { int st = w * 256 / OW, p = 0; for (i = 0; i < OW; i++, p += st) { int a = p >> 8, f = p & 255; u32 c = avg(s[a], s2[a]); if (w > OW) { int e = (p + st - 1) >> 8; if (e < w && e != a) c = avg(c, avg(s[e], s2[e])); } d[i] = c; (void)f; } } }
	present(s_view, OW, OH, OW); }
void SetDispMask(int m) { if (s_dispOn != m) { s_dispOn = m; s_drawn = 1; s_quiet = 100; } }
DISPENV *PutDispEnv(DISPENV *e) { s_disp = *e; if (s_noShow) s_drawn = 0; else show(); return e; }
// a race: the picture just drawn, without waiting for the flip
void gpu_showNow(void) { if (s_frame.w == 320 && s_frame.h == 240) { s_disp.disp = s_frame; s_disp.isrgb24 = 0; } show(); }
void gpu_showDrawn(void) { if (s_frame.w == s_disp.disp.w && s_frame.h == s_disp.disp.h) s_disp.disp = s_frame; show(); }
// films: the two pages they are decoded into, and the one to be seen
u16 *gpu_filmPage(int k) { return s_vram + k * 240 * VW; }
void gpu_filmShow(int k) { s_disp.disp.x = 0; s_disp.disp.y = k * 240; s_disp.disp.w = 320; s_disp.disp.h = 240; s_disp.isrgb24 = 0; s_dispOn = 1; show(); }
// pictures that change without a page flip (films, stills)
void gpu_vblank(void) { static int last; int v = VSync(-1); if (v != last) { s_quiet += v - last; last = v; if (s_quiet > 5 && s_drawn) show(); } }
/* save states: before the picture memory changes, and after it */
void gpu_forget(void) { palGone(0, 0, VW, VH); }
void gpu_restored(void) { s_dirty = ~0u; memset(s_dl0, 0, sizeof s_dl0); memset(s_dl1, 255, sizeof s_dl1); s_dirtyEnv = 1; X.key = ~0u; s_low.on = s_low.keep = 0; s_fogKey = ~0u; X.dith = s_env.dtd && s_ditherOn; s_drawn = 1; }
int gpu_dump(u16 *d) { lowFlat(); memcpy(d, s_vram, VW * VH * 2); return 0; }

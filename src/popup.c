/* The save state window: a small panel over the stopped game, opened with a key of its own (PAD_STATE). Drawn into a picture of 320 x 240. */
#include "plat_api.h"
#include "state.h"
#include "u_font.h"
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned u32; void *memcpy(void *, const void *, __SIZE_TYPE__); int hle_sprintf(char *o, const char *f, ...);
enum { SW = 320, SH = 240, PX = 40, PY = 44, PW = 240, PH = 152, CY = PY + 36, CW = 72, CH = 64 };
static NOSAVE u16 s_bg[SW * SH], s_pop[2][SW * SH]; static NOSAVE u16 *D; static NOSAVE StHead s_h[SLOTS]; static NOSAVE int s_st[SLOTS], s_tab, s_sel, s_prev;
NOSAVE volatile int g_popup, g_stateKey; NOSAVED volatile int g_touch = -1;      /* open now; the key was pressed (a press may be shorter than a picture); touched place: y * 320 + x */
/* where: the number of the overlay, 2 = the first piece of the way */
static const char *placeName(int l) { return l ? "Match" : "Menu"; }

/* ---- drawing; colours are 0xRRGGBB, a = 0 .. 256 ---------------------------------------------------------------------------- */
static void px(int x, int y, u32 c, int a) { u16 *d; int r, g, b, R = c >> 16 & 255, G = c >> 8 & 255, B = c & 255; static const u8 di[4] = { 0, 4, 6, 2 }; if ((unsigned)x >= SW || (unsigned)y >= SH || a <= 0) return; d = D + y * SW + x;
	r = (*d & 31) << 3; g = (*d >> 5 & 31) << 3; b = (*d >> 10 & 31) << 3; r += (R - r) * a >> 8; g += (G - g) * a >> 8; b += (B - b) * a >> 8; { int k = di[(x & 1) + (y & 1) * 2] ; r += k; g += k; b += k; } if (r > 255) r = 255; if (g > 255) g = 255; if (b > 255) b = 255; if (a < 256 || 1) *d = r >> 3 | (g >> 3) << 5 | (b >> 3) << 10; }
static u32 mix(u32 a, u32 b, int t) { int i; u32 o = 0; for (i = 0; i < 24; i += 8) { int p = a >> i & 255, q = b >> i & 255; o |= (u32)((p + ((q - p) * t >> 8)) & 255) << i; } return o; }
static int isq(int v) { int r = 0; while ((r + 1) * (r + 1) <= v) r++; return r; }
static int cover(int x, int y, int w, int h, int r) {                    // how much of the pixel lies in a box with round corners
	int dx = x < r ? r - x : x >= w - r ? x - (w - r - 1) : 0, dy = y < r ? r - y : y >= h - r ? y - (h - r - 1) : 0, d; if (x < 0 || y < 0 || x >= w || y >= h) return 0; if (!dx || !dy) return 256;
	d = isq(((2 * dx - 1) * (2 * dx - 1) + (2 * dy - 1) * (2 * dy - 1)) * 64); d = 16 * r + 8 - d; d *= 16; return d < 0 ? 0 : d > 256 ? 256 : d; }
static void box(int x, int y, int w, int h, int r, u32 c0, u32 c1, int a) { int i, j; for (j = 0; j < h; j++) { u32 c = mix(c0, c1, j * 256 / h); for (i = 0; i < w; i++) px(x + i, y + j, c, (j >= r && j < h - r) || (i >= r && i < w - r) ? a : cover(i, j, w, h, r) * a >> 8); } }
static void frame(int x, int y, int w, int h, int r, u32 c0, u32 c1, int a) { int i, j; for (j = 0; j < h; j++) { u32 c = mix(c0, c1, j * 256 / h); for (i = 0; i < w; i++) { int k; if (j > r && j < h - r - 1 && i == 1) i = w - 1; k = cover(i, j, w, h, r) - cover(i - 1, j - 1, w - 2, h - 2, r > 0 ? r - 1 : 0); if (k > 0) px(x + i, y + j, c, k * a >> 8); } } }
typedef struct { const u8 *d; const u16 *o; const u8 *w; int h; } Font; static const Font FS = { f_s_d, f_s_o, f_s_w, F_S_H }, FM = { f_m_d, f_m_o, f_m_w, F_M_H }, FB = { f_b_d, f_b_o, f_b_w, F_B_H };
static int width(const Font *f, const char *s) { int w = 0; for (; *s; s++) if (*s >= 32 && *s < 127) w += f->w[*s - 32]; return w; }
static void put(const Font *f, int x, int y, const char *s, u32 c0, u32 c1) { int i, j; for (; *s; s++) { int c = *s - 32, st; if (c < 0 || c > 94) continue; st = (f->w[c] + 3) >> 1; for (j = 0; j < f->h; j++) { u32 k = mix(c0, c1, j * 256 / f->h); for (i = 0; i < f->w[c] + 2; i++) { int a = f->d[f->o[c] + j * st + (i >> 1)] >> (i & 1) * 4 & 15; if (a) px(x + i, y + j, k, a * 256 / 15); } } x += f->w[c]; } }
static void text(const Font *f, int x, int y, const char *s, u32 c0, u32 c1, int al, int shadow) { if (al) x -= al == 1 ? width(f, s) / 2 : width(f, s); if (shadow) { put(f, x + 1, y + 1, s, 0, 0); } put(f, x, y, s, c0, c1); }
static void dot(int x, int y, const char *key, u32 c, const char *label, int *end) { int w = width(&FS, key) + 8; box(x, y, w, 13, 6, mix(c, 0xffffff, 60), c, 256); text(&FS, x + w / 2, y + 1, key, 0x10131f, 0x10131f, 1, 0); text(&FS, x + w + 4, y + 1, label, 0xb9c0d6, 0xb9c0d6, 0, 0); *end = x + w + 4 + width(&FS, label); }

static int cardX(int i) { return PX + 8 + i * (CW + 4); }
static void draw(int t, const char *msg, u32 mc, int ask) {              // t: running time in steps, for the light
	int i, j, x, y, e, p = t % 40; static const char *const tn[2] = { "SAVE", "LOAD" }; u32 gold = 0xffc53d, org = 0xf07a12; p = p < 20 ? p : 40 - p;
	D = s_pop[t & 1]; memcpy(D, s_bg, sizeof s_bg);
	for (i = 4; i > 0; i--) box(PX - i + 2, PY - i + 4, PW + i * 2 - 4, PH + i * 2 - 4, 10 + i, 0, 0, 44);          /* shadow */
	box(PX, PY, PW, PH, 10, 0x243a66, 0x0c1226, 244); box(PX + 2, PY + 2, PW - 4, 28, 8, 0x3b5a94, 0x223560, 150); frame(PX, PY, PW, PH, 10, 0xffd873, 0xb4560c, 256); frame(PX + 1, PY + 1, PW - 2, PH - 2, 9, 0x7a4a10, 0x3a2008, 170);
	text(&FB, PX + 12, PY + 8, "STATES", 0xfff2a8, 0xff9a1e, 0, 1);
	for (i = 0; i < 2; i++) { x = PX + PW - 134 + i * 62; if (i == s_tab) { box(x, PY + 7, 58, 19, 9, gold, org, 256); frame(x, PY + 7, 58, 19, 9, 0xfff0b0, 0xffb040, 200); text(&FM, x + 29, PY + 9, tn[i], 0x331400, 0x331400, 1, 0); } else { box(x, PY + 7, 58, 19, 9, 0x101a36, 0x18264a, 220); text(&FM, x + 29, PY + 9, tn[i], 0x8f9cc4, 0x8f9cc4, 1, 0); } }
	for (i = 0; i < SLOTS; i++) { char n[8]; int on = i == s_sel; x = cardX(i); y = CY;
		if (on) for (j = 3; j > 0; j--) box(x - j, y - j, CW + j * 2, CH + j * 2, 5 + j, gold, org, 40 + p * 3);
		box(x, y, CW, CH, 5, on ? 0x5a3510 : 0x1b2a50, on ? 0x2c1705 : 0x101a34, 256); frame(x, y, CW, CH, 5, on ? 0xffe27a : 0x3d548c, on ? 0xf08a1c : 0x263866, 256);
		if (s_st[i] == 1) { const u16 *s = s_h[i].thumb; int a, b; for (b = 0; b < TH; b++) for (a = 0; a < TW; a++) if (cover(a, b, TW, TH, 3) > 128) { u32 c = s[b * TW + a]; if (!on) c = (c >> 1 & 0x3def) + (c >> 2 & 0x1ce7); D[(y + 4 + b) * SW + x + 4 + a] = c; } }
		else { box(x + 4, y + 4, TW, TH, 3, 0x0a1024, 0x0e1630, 256); if (s_st[i] == 2) { text(&FS, x + CW / 2, y + 16, "OTHER", 0xd07a6a, 0xd07a6a, 1, 0); text(&FS, x + CW / 2, y + 27, "VERSION", 0xd07a6a, 0xd07a6a, 1, 0); } else text(&FS, x + CW / 2, y + 22, "EMPTY", on ? 0xc9a878 : 0x5d6c98, on ? 0xc9a878 : 0x5d6c98, 1, 0); }
		n[0] = '1' + i; n[1] = 0; box(x + CW / 2 - 9, y + CH - 14, 18, 13, 6, on ? gold : 0x3a4f86, on ? org : 0x27386a, 256); text(&FS, x + CW / 2, y + CH - 13, n, on ? 0x331400 : 0xd4dcf4, on ? 0x331400 : 0xd4dcf4, 1, 0); }
	y = CY + CH + 6; if (msg) text(&FM, PX + PW / 2, y + 1, msg, mc, mc, 1, 1);
	else if (ask) text(&FM, PX + PW / 2, y + 1, "Replace this save?", 0xffd873, 0xffd873, 1, 1);
	else if (s_st[s_sel] == 1) { text(&FM, PX + 11, y + 1, placeName(s_h[s_sel].map), 0xffffff, 0xe4e9fa, 0, 1); text(&FS, PX + PW - 11, y + 3, s_h[s_sel].date, 0xffc862, 0xffc862, 2, 0); }
	else text(&FM, PX + PW / 2, y + 1, s_st[s_sel] == 2 ? "Made by another version" : s_tab ? "Nothing saved here" : "Free slot", 0xaab4d4, 0xaab4d4, 1, 0);
	for (x = PX + 11; x < PX + PW - 11; x++) px(x, PY + PH - 22, 0x4a64a4, 130);
	dot(PX + 11, PY + PH - 17, "OK", 0x5fd06a, ask ? "Replace" : s_tab ? "Load" : "Save", &e); dot(e + 12, PY + PH - 17, "< >", 0x9fb0e0, "Slot", &e); dot(e + 12, PY + PH - 17, "^ v", 0x9fb0e0, "Tab", &e); if (!ask) dot(e + 12, PY + PH - 17, "C", 0xf0806a, "Exit", &e);
}
static void show(int *t, const char *msg, u32 c, int ask) { draw(*t, msg, c, ask); plat_present(D, SW, SH, SW); ++*t; }
static void hold(int *t, const char *msg, u32 c, int ms) { for (; ms > 0 && !plat_quit(); ms -= 40) { show(t, msg, c, 0); plat_sleep_us(38000); } }
static void letGo(void) { int i; for (i = 0; i < 25 && plat_buttons() && !plat_quit(); i++) plat_sleep_us(20000); }          // the key that closed the window is not for the game

static void run(int map) {
	static NOSAVE u16 th[TW * TH]; int W, H, st, x, y, i, t = 0, ask = 0, r = 0, prev = ~0; const u16 *s = gpu_last(&W, &H, &st);
	for (y = 0; y < SH; y++) for (x = 0; x < SW; x++) { u32 c = s ? s[y * H / SH * st + x * W / SW] : 0; s_bg[y * SW + x] = (c >> 1 & 0x3def) + (c >> 3 & 0x0c63); }
	for (y = 0; y < TH; y++) for (x = 0; x < TW; x++) { int R = 0, G = 0, B = 0, a, b, n = 0, x0 = x * W / TW, x1 = (x + 1) * W / TW, y0 = y * H / TH, y1 = (y + 1) * H / TH; for (b = y0; s && b < y1; b++) for (a = x0; a < x1; a++) { u32 c = s[b * st + a]; R += c & 31; G += c >> 5 & 31; B += c >> 10 & 31; n++; } if (!n) n = 1;
		R = R * 8 / n; G = G * 8 / n; B = B * 8 / n; { static const u8 di[4] = { 0, 4, 6, 2 }; int k = di[(x & 1) + (y & 1) * 2]; R = (R + k) >> 3; G = (G + k) >> 3; B = (B + k) >> 3; } th[y * TW + x] = (R > 31 ? 31 : R) | (G > 31 ? 31 : G) << 5 | (B > 31 ? 31 : B) << 10; }
	for (i = 0; i < SLOTS; i++) s_st[i] = state_head(i, &s_h[i]); g_touch = -1;
	while (!plat_quit()) { int b = plat_buttons(), d, ok, tc = g_touch; d = b & ~prev; prev = b; ok = d & (PAD_X | PAD_CIR | PAD_START | PAD_SQR); if (g_stateKey && t) d |= PAD_STATE; g_stateKey = 0;
		if (tc >= 0) { int tx = tc % SW, ty = tc / SW; g_touch = -1; if (tx < PX || ty < PY || tx >= PX + PW || ty >= PY + PH) d |= PAD_TRI; else if (ty < CY - 4) { if (tx >= PX + PW - 134) { s_tab = tx >= PX + PW - 72; ask = 0; } } else if (ty < CY + CH + 4) { i = (tx - PX - 6) / (CW + 4); if (i >= 0 && i < SLOTS) { if (i == s_sel) ok = 1; else { s_sel = i; ask = 0; } } } else if (ty >= PY + PH - 22) { if (tx < PX + 90) ok = 1; else if (tx > PX + PW - 50) d |= PAD_TRI; } }
		if (d & (PAD_TRI | PAD_STATE)) { if (ask && !(d & PAD_STATE)) ask = 0; else break; }
		if (d & PAD_LEFT) { s_sel = (s_sel + SLOTS - 1) % SLOTS; ask = 0; } if (d & PAD_RIGHT) { s_sel = (s_sel + 1) % SLOTS; ask = 0; } if (d & (PAD_UP | PAD_DOWN | PAD_L1 | PAD_R1)) { s_tab ^= 1; ask = 0; }
		if (ok && !s_tab) { if (s_st[s_sel] && !ask) ask = 1; else { ask = 0; show(&t, "Saving...", 0xffd873, 0); r = state_save(s_sel, th, map); s_st[s_sel] = state_head(s_sel, &s_h[s_sel]); if (r) { hold(&t, "The card cannot be written", 0xff8a70, 1800); prev = ~0; } else { hold(&t, "Saved!", 0x7cf08a, 700); break; } } }
		else if (ok) { if (s_st[s_sel] != 1) hold(&t, s_st[s_sel] ? "Made by another version" : "Nothing saved here", 0xff8a70, 700), prev = ~0; else { show(&t, "Loading...", 0xffd873, 0); r = state_load(s_sel); if (!r) break; hold(&t, "The file is damaged", 0xff8a70, 1800); prev = ~0; } }
		show(&t, 0, 0, ask); plat_sleep_us(38000); }
	letGo(); }
/* the game waits meanwhile, see hle_wantState in rt.c */
void popup_open(int where) { hle_idle(); hle_away(1); snd_lock(); g_popup = 1; snd_unlock(); run(where); g_stateKey = 0; hle_idle(); hle_away(0); snd_lock(); g_popup = 0; snd_unlock(); }

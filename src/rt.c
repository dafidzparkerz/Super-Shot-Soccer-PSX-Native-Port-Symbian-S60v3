/* The console around the translated program: clock and picture interrupt, disc, pads, sound chip, drawing.  H(name): stands in for the function of that name
   in Sony's library, HA(address): for one without a name (tools/rec.py leaves them out). Arguments as on the console: r4-r7, then the stack; result in r2. */
#include <sys/types.h>
#include <libgte.h>
#include <libgpu.h>
#include "plat_api.h"
#include "rec.h"
#include "spad.h"
#include "state.h"
typedef unsigned long long u64; typedef long long s64;
void *memcpy(void *, const void *, __SIZE_TYPE__); void *memset(void *, int, __SIZE_TYPE__); int memcmp(const void *, const void *, __SIZE_TYPE__);
#define H(n) void h_##n(C *c)
#define HA(a) void h_##a(C *c)
#define HW(a) void h_##a(C *c)      /* the translated function stays as f_a */
#define A0 c->r[4]
#define A1 c->r[5]
#define A2 c->r[6]
#define A3 c->r[7]
#define ST(n) L32(c->r[29] + 4 * (n))
#define V0 c->r[2]
#define HP(a) ((a) ? (void *)P(a) : 0)
NOSAVE u8 g_ram[0x200000 + 4096] __attribute__((aligned(4096)));
#ifndef PHONE
u8 *memBad(u32 a, const char *f) { static int n; if (n++ < 60) hle_log("bad address %x in %s\n", a, (u32)f); return g_ram + (a & 0x1fffff); }
#endif
short GEnv[8]; NOSAVE char g_dir[256]; static C s_c;
#include <stdarg.h>
static int fmt(char *o, int cap, const char *f, const u32 *a) { int n = 0;
#define PUT(c) { if (n < cap - 1) o[n] = c; n++; }
	for (; *f; f++) { int w = 0, z = 0, i = 0, neg = 0; char t[16]; u32 v; if (*f != '%') { PUT(*f); continue; } f++; if (*f == '0') z = 1; while (*f >= '0' && *f <= '9') w = w * 10 + *f++ - '0'; while (*f == 'l') f++;
		if (!*f) break; if (*f == '%') { PUT('%'); continue; } if (*f == 'c') { PUT((char)*a++); continue; }
		if (*f == 's') { const char *s = (const char *)*a++; if (!s) s = "(null)"; while (*s) { PUT(*s); s++; } continue; }
		v = *a++; if (*f == 'd' && (int)v < 0) { neg = 1; v = -v; }
		if (*f == 'x' || *f == 'X') do t[i++] = "0123456789abcdef"[v & 15]; while (v >>= 4); else do t[i++] = '0' + v % 10; while (v /= 10);
		if (neg) t[i++] = '-'; for (; w > i; w--) PUT(z ? '0' : ' '); while (i) PUT(t[--i]); }
	o[n < cap ? n : cap - 1] = 0; return n; }
void hle_log(const char *f, ...) { char b[300]; va_list a; va_start(a, f); fmt(b, sizeof b, f, (const u32 *)a); plat_log(b); }
int hle_sprintf(char *o, const char *f, ...) { va_list a; int n; va_start(a, f); n = fmt(o, 1000, f, (const u32 *)a); return n; }
void BRK(u32 a) { static int n; if (n++ < 40) hle_log("stop instruction at %x (ra %x)\n", a, s_c.r[31]); }

/* ---- calls by address ---- */
extern const OvlEnt g_ovl[]; extern const int g_novl; 
#define OVL_BASE 0x80123000u
static int s_ov = -1;                                                   /* the overlay at OVL_BASE: number in g_ovl */
static struct { u32 a; Fn f; } s_dc[256];
static Fn find(const OvlEnt *o, u32 a) { int l = 0, h = *o->cnt - 1; while (l <= h) { int m = (l + h) >> 1; u32 x = o->t[m].a; if (x == a) return o->t[m].f; if (x < a) l = m + 1; else h = m - 1; } return 0; }
void DYN(C *c, u32 a) { u32 k = a >> 2 & 255; Fn f; if (s_dc[k].a == a) { s_dc[k].f(c); return; }
	f = a < OVL_BASE ? find(&g_ovl[0], a) : s_ov >= 0 ? find(&g_ovl[s_ov], a) : 0;
	if (!f) { static int n; if (n++ < 60) hle_log("no function at %x (called near %x, overlay %s)\n", a, c->r[31], (u32)(s_ov < 0 ? "none" : g_ovl[s_ov].n)); V0 = 0; return; }
	s_dc[k].a = a; s_dc[k].f = f; f(c); }
/* pieces 562 (films) and 563 (memory card) of BIN/CDALL.BIN, which begins at sector 464 */
static void ovl_loaded(int lba, u32 to) { int j; if (to != OVL_BASE) return; s_ov = lba == 6031 ? 1 : lba == 6227 ? 2 : -1; memset(s_dc, 0, sizeof s_dc); hle_log("overlay %s\n", (u32)(s_ov < 0 ? "?" : g_ovl[s_ov].n)); (void)j; }
/* the program's own functions called from here, e.g. as an interrupt: with registers of their own, on the free part of the stack */
static u32 guest(u32 f, u32 a, u32 b) { static u32 sp; C x = s_c; u32 was = sp; x.r[29] = (sp ? sp : x.r[29]) - 512; sp = x.r[29]; x.r[4] = a; x.r[5] = b; x.r[31] = 0; DYN(&x, f); sp = was; return x.r[2]; }

#ifndef PHONE
void hle_stacks(void);
u32 hle_guest(u32 f, u32 a, u32 b) { return guest(f, a, b); }
#endif

/* ---- clock and picture interrupt ---- */
#define VB_US 16718
static u64 s_next; static int s_vb, s_seen, in_irq, s_ssOn; static u32 s_vbCb; static void pad_put(void); static void pad_step(void); static NOSAVE int s_vbReal; static void cdda_poll(void), cd_report(void), card_done(void); static int s_padOn;
static NOSAVE int s_stop; static NOSAVE u64 s_held; static NOSAVE s64 s_off;      /* the clock stands still while a state is saved or loaded, and goes on from the state's time */
static u64 now(void) { return s_stop ? s_held : plat_us() + s_off; }
u64 hle_now(void) { return now(); } void hle_setNow(u64 t) { s_held = t; } void hle_away(int begin) { if (begin) { s_held = now(); s_stop = 1; } else if (s_stop) { s_off = s_held - plat_us(); s_stop = 0; } }
static void wantState(void);
#define SEQ_FN 0x800c3d94u                                              /* libsnd: SsSeqCalledTbyT */
static void vblank(void) { s_vb++; s_vbReal++; pad_put(); if (s_vbCb) guest(s_vbCb, 0, 0); if (s_ssOn) guest(SEQ_FN, 0, 0); cd_report(); card_done(); spu_sync(); }
void hle_poll(void) { u64 n; if (in_irq) return; if (plat_quit()) p_exit(0); in_irq = 1; n = now(); if (!s_next) s_next = n + VB_US; if (n > s_next + 30 * VB_US) s_next = n; while (n >= s_next) { vblank(); s_next += VB_US; } cdda_poll(); gpu_vblank(); in_irq = 0; }
void hle_wait(void) { u64 n; hle_poll(); if (in_irq) return; n = now(); if (n < s_next) plat_sleep_us((unsigned)(s_next - n)); hle_poll(); }
int VSync(int mode) { int t; if (mode < 0) { hle_poll(); return s_vb; } if (mode == 1) return (int)((now() / 64) & 0xffff); hle_poll(); if (in_irq) return 0;
	if (mode == 0) t = s_vb + 1; else { t = s_seen + mode; if (t < s_vb - 3) t = s_vb; } while (s_vb < t) hle_wait(); s_seen = mode ? t : s_vb; return 0; }
/* A step of the game that comes too late is not drawn: the game keeps its speed. Never two in a row. Only what follows the main loop's VSync(2) */
NOSAVED int g_optSkip = 1; int g_steps, g_skipped; static int s_skNow; extern int s_skipDraw, s_noShow;
/* This game builds three lists for each step of 2 blanks. When a step's wait begins too late, the pictures of the next one are left out */
int g_tHollow;
/* menus: a step for every blank, matches: one for two. The game's own loop is not to lose time when a step was late */
static int pace(C *c) { int k = A0 == 2 ? 2 : 1, t = s_seen + k; if (in_irq) return 0; hle_poll(); if (s_vb > t + 4) { VSync(0); return 0; } if (s_vb > t) { s_seen = t; return 1; } while (s_vb < t) hle_wait(); s_seen = t; return 0; }
static void step(C *c) { int menu = A0 != 2, late = pace(c); s_skNow = !s_skNow && (g_tHollow || (late && (g_optSkip || menu))); g_steps++; g_skipped += s_skNow; wantState(); if (!in_irq) pad_step(); }
/* The game reads the pad, thinks, waits, draws, and shows the picture after the next wait. Here the wait comes first, right before the pad is read, and the picture is shown as soon as it is drawn: two steps less between key and picture */
static int s_paced, s_lists; void gpu_showDrawn(void); void f_80013d98(C *); NOSAVED int g_tOld;      /* g_tOld: tests, the old order */
HW(80013d98) { if (!g_tOld && c->r[31] - 0x80012d0cu < 0x500u) { u32 a = A0; A0 = L8(0x800f7c58u); step(c); A0 = a; s_paced = 1; } f_80013d98(c); }
H(VSync) { V0 = 0; if (A0 != 0 && A0 != 2) { V0 = VSync(A0); return; } if (s_paced) { s_paced = 0; hle_poll(); return; } step(c); V0 = 0; }
H(VSyncCallback) { V0 = s_vbCb; s_vbCb = A0; }
H(InterruptCallback) { hle_log("InterruptCallback %x %x\n", A0, A1); V0 = 0; }
H(ResetCallback) { V0 = 0; } H(StopCallback) { V0 = 0; } H(DMACallback) { V0 = 0; } H(SetIntrMask) { V0 = 0; }
H(SpuInitHot) { s_ssOn = 1; V0 = 0; } H(SpuInit) { s_ssOn = 1; V0 = 0; } H(SsEnd) { s_ssOn = 0; V0 = 0; }      /* really SsStart, SsStart2: the music's step, once for each picture tick */
HA(800aaa0c) { V0 = 0; } H(GetODE) { V0 = 0; } H(GetRCnt) { V0 = 0; }    /* GetVideoMode: NTSC */
HA(800a0da8) { V0 = 1; } HA(800a2858) { hle_poll(); }                   /* EnterCriticalSection, ExitCriticalSection */
H(FlushCache) { } H(ChangeClearPAD) { } H(ChangeClearRCnt) { V0 = 0; } H(ResetRCnt) { V0 = 1; } H(SetRCnt) { V0 = 1; } H(InitHeap) { V0 = 0; } H(_patch_gte) { } H(SystemError) { hle_log("system error %c %d, called at %x\n", A0, A1, c->r[31]); } H(Exec) { V0 = 0; }
/* ---- small functions of the system ---- */
H(bzero) { if (A0 && (int)A1 > 0) { if (A0 - 0x80000000u + A1 > 0x200000u) hle_log("bzero %x %x\n", A0, A1); else memset(P(A0), 0, A1); } V0 = A0; }
H(memcpy) { if (A0) memcpy(P(A0), P(A1), A2); V0 = A0; }
static u32 s_seed = 1; H(rand) { s_seed = s_seed * 0x41C64E6Du + 0x3039; V0 = s_seed >> 16 & 0x7fff; }
H(strcmp) { const u8 *a = P(A0), *b = P(A1); while (*a && *a == *b) a++, b++; V0 = *a - *b; }
H(strncmp) { const u8 *a = P(A0), *b = P(A1); int n = A2; V0 = 0; for (; n > 0; n--, a++, b++) { if (*a != *b) { V0 = *a - *b; return; } if (!*a) return; } }
H(memset) { if (A0) memset(P(A0), A1, A2); V0 = A0; } H(strlen) { const u8 *a = P(A0); int n = 0; if (A0) while (a[n]) n++; V0 = n; } H(strcat) { u8 *d = P(A0); const u8 *s = P(A1); while (*d) d++; while ((*d++ = *s++)) ; V0 = A0; }
H(memmove) { u8 *d = P(A0); const u8 *s = P(A1); int n = A2; if (d < s) while (n-- > 0) *d++ = *s++; else while (n-- > 0) d[n] = s[n]; V0 = A0; } H(memchr) { const u8 *s = P(A0); int i; V0 = 0; for (i = 0; i < (int)A2; i++) if (s[i] == (u8)A1) { V0 = A0 + i; return; } }
H(strncpy) { u8 *d = P(A0); const u8 *s = P(A1); int n = A2; while (n > 0) { n--; if (!(*d++ = *s++)) break; } while (n-- > 0) *d++ = 0; V0 = A0; }
H(strcpy) { u8 *d = P(A0); const u8 *s = P(A1); while ((*d++ = *s++)) ; V0 = A0; }
H(printf) { char b[300]; u32 a[8]; int i, k = 0; const char *f = (const char *)P(A0); a[0] = A1; a[1] = A2; a[2] = A3; for (i = 3; i < 8; i++) a[i] = ST(i + 1); for (i = 0; f[i] && k < 8; i++) if (f[i] == '%') { i++; while ((f[i] >= '0' && f[i] <= '9') || f[i] == 'l') i++; if (!f[i]) break; if (f[i] == 's') a[k] = a[k] ? (u32)P(a[k]) : 0; if (f[i] != '%') k++; } fmt(b, sizeof b, f, a); plat_log("game: "); plat_log(b); V0 = 0; }
H(FntLoad) { } H(FntOpen) { V0 = 0; } H(FntPrint) { V0 = 0; }
/* ---- events, memory card ---- */
H(OpenEvent) { static int n; V0 = 0xf1000000u + n++; } H(CloseEvent) { V0 = 1; } H(EnableEvent) { V0 = 1; } H(DisableEvent) { V0 = 1; } H(TestEvent) { hle_poll(); V0 = 1; } H(WaitEvent) { V0 = 1; } H(DeliverEvent) { }
H(_bu_init) { } H(_card_info) { V0 = 1; } H(_card_load) { V0 = 1; } H(_card_clear) { V0 = 1; } H(_card_write) { V0 = 1; } H(_card_read) { V0 = 1; } H(_new_card) { }
HA(800cd3e4) { } HA(800cd414) { } H(MemCardStop) { } H(InitCARD) { } H(StartCARD) { } H(StopCARD) { } HA(800d0654) { }                     /* MemCardInit, MemCardEnd */
/* the card is a folder with a file for each saved game. Results: 0 good, 5 no such file, 6 it is there already, 1 no card (the phone's card cannot be written) */
static int s_mc, s_mcr, s_mcTold; static u32 s_mcCb; H(MemCardCallback) { V0 = s_mcCb; s_mcCb = A0; } static void card_done(void) { if (!s_mc) s_mcTold = 0; else if (s_mcCb && !s_mcTold) { s_mcTold = 1; guest(s_mcCb, s_mc, s_mcr); } }
 static void cardName(char *o, u32 n) { int k = 0; const char *p = (const char *)P(n); hle_sprintf(o, "%s/card", g_dir); p_mkdir(o); while (o[k]) k++; o[k++] = '/'; for (; *p && *p > 32 && k < 280; p++) o[k++] = (*p >= '0' && *p <= '9') || (*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || *p == '-' ? *p : '_'; o[k] = 0; }
H(MemCardStart) { } H(MemCardExist) { s_mc = 1; s_mcTold = 0; s_mcr = 0; V0 = 1; } H(MemCardAccept) { s_mc = 2; s_mcTold = 0; s_mcr = 0; V0 = 1; } H(MemCardFormat) { V0 = 0; }
H(MemCardReadFile) { char n[300]; int f, z = ST(4); cardName(n, A1); f = p_open(n, 0); s_mc = 3; s_mcTold = 0; s_mcr = 5; if (f >= 0) { s_mcr = p_read(f, A3, P(A2), z) == z ? 0 : 2; p_close(f); } hle_log("card: read %s, %d bytes: %d\n", (u32)n, z, s_mcr); V0 = 1; }
H(MemCardWriteFile) { static NOSAVE u8 b[8192]; char n[300], t[310]; int f, i, k, z = ST(4), at = A3, have = 0, bad = 0; cardName(n, A1); hle_sprintf(t, "%s.tmp", n); s_mc = 4; s_mcTold = 0; s_mcr = 5;
	if (p_stat(n, &have) == 1) { f = p_open(t, 1); if (f < 0) bad = 1; else { int o = p_open(n, 0); for (i = 0; !bad && i < have; i += k) { k = have - i < 8192 ? have - i : 8192; bad = o < 0 || p_read(o, i, b, k) != k || p_write(f, i, b, k) != k; } if (o >= 0) p_close(o); if (!bad) bad = p_write(f, at, P(A2), z) != z; p_close(f); if (!bad) { p_remove(n); bad = p_rename(t, n) != 0; } else p_remove(t); } s_mcr = bad ? 2 : 0; }
	hle_log("card: write %s, %d bytes at %d: %d\n", (u32)n, z, at, s_mcr); V0 = 1; }
static void cardAdd(u32 name);
H(MemCardCreateFile) { static NOSAVE u8 b[8192]; char n[300]; int f, i, z; cardName(n, A1); if (p_stat(n, &z) == 1) V0 = 6; else { f = p_open(n, 1); V0 = f < 0 ? 1 : 0; for (i = 0; f >= 0 && i < (int)A2; i++) if (p_write(f, i * 8192, b, 8192) != 8192) V0 = 1; if (f >= 0) p_close(f); if (V0) p_remove(n); else cardAdd(A1); } hle_log("card: new %s, %d blocks: %d\n", (u32)n, A2, V0); }
/* the names lie in card/LIST, 32 bytes each, written when a file is made; the game always asks for all (*) */
static void listName(char *o) { hle_sprintf(o, "%s/card", g_dir); p_mkdir(o); hle_sprintf(o, "%s/card/LIST", g_dir); }
static void cardAdd(u32 name) { char l[300], r[32], m[32]; const char *p = (const char *)P(name); int f, z = 0, i, k; listName(l); memset(r, 0, 32); for (k = 0; k < 20 && *p > 32; k++) r[k] = *p++; if (p_stat(l, &z) != 1) z = 0; z &= ~31; f = p_open(l, z ? 2 : 1); if (f < 0) return; for (i = 0; i < z; i += 32) if (p_read(f, i, m, 32) == 32 && !memcmp(m, r, 32)) break; if (i >= z) p_write(f, z, r, 32); p_close(f); }
H(MemCardGetDirentry) { char l[300], r[32]; int f, i, k, z = 0, n = 0, at = 0, ofs = ST(4), max = ST(5), y; u32 d; listName(l); f = p_stat(l, &z) == 1 ? p_open(l, 0) : -1;
	for (i = 0; f >= 0 && i + 32 <= z; i += 32) { if (p_read(f, i, r, 32) != 32) break; r[20] = 0; hle_sprintf(l, "%s/card/%s", g_dir, r); for (k = 0; r[k]; k++) if (r[k] == '/') break; if (r[k] || p_stat(l, &y) != 1) continue; if (at++ < ofs || n >= max) continue;
		if (A2) { d = A2 + n * 40; memset(P(d), 0, 40); for (k = 0; r[k]; k++) S8(d + k, r[k]); S32(d + 20, 0x50); S32(d + 24, y); } n++; }
	if (f >= 0) p_close(f); if (A3) S32(A3, n); V0 = 0; hle_log("card: %d files\n", n); }
H(MemCardSync) { hle_poll(); if (!s_mc) { V0 = -1; return; } if (A1) S32(A1, s_mc); if (A2) S32(A2, s_mcr); s_mc = 0; V0 = 1; }
H(open) { V0 = -1; } H(close) { V0 = -1; } H(read) { V0 = -1; } H(write) { V0 = -1; } H(lseek) { V0 = -1; } H(firstfile) { V0 = 0; } H(nextfile) { V0 = 0; }
/* ---- pads ---- */
static u32 s_pad[2];
static NOSAVE u32 s_padNow; static NOSAVE int s_padEnd;
static void pad_put(void) { u32 b; if (!s_padOn || !s_pad[0]) return; b = ~(s_vbReal < s_padEnd ? s_padNow : plat_buttons()); S8(s_pad[0], 0); S8(s_pad[0] + 1, 0x41); S8(s_pad[0] + 2, b); S8(s_pad[0] + 3, b >> 8); if (s_pad[1]) S8(s_pad[1], 0xff); }
/* The game looks at the pad once a step, 33 ms or more apart. Called right before it: a key pressed and let go in between still counts for this step, one let go and pressed again is let go now and pressed in the next (as in the CTR port) */
u32 volatile g_macKey;
/* macro keys: L1 held and one button pressed anew every other step for as long as the key is down (at least four steps), so the shot comes as soon as the game allows it */
static u32 macro(u32 b, u32 last) { static NOSAVE int n; static NOSAVE u32 btn; u32 m = (plat_buttons() | g_macKey) & PAD_MACS; g_macKey = 0; if (m) { n = 4; btn = m & PAD_MAC1 ? PAD_TRI : m & PAD_MAC2 ? PAD_SQR : PAD_X; } else if (n > 0) n--; if (n <= 0) return b;
	return (b & (PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT | PAD_START)) | PAD_L1 | (last & btn ? 0 : btn); }
static void pad_step(void) { static NOSAVE u8 h0[16], r0[16]; static NOSAVE u32 last, carry; const volatile unsigned char *n = plat_key_counts(); u32 hit = 0, rel = 0, b, again; int i;
	for (i = 0; n && i < 16; i++) { u8 h = n[i], r = n[16 + i]; if ((signed char)(h - h0[i]) > 0) hit |= 1u << i; if (r != r0[i]) rel |= 1u << i; h0[i] = h; r0[i] = r; }
	b = plat_buttons() | hit | carry; again = last & rel & hit; b &= ~again; carry = again; last = b; { static NOSAVE u32 sent; b = macro(b, sent); sent = b; } s_padNow = b; s_padEnd = s_vbReal + 6; pad_put(); }
H(PadInitDirect) { s_pad[0] = A0; s_pad[1] = A1; S8(A0, 0xff); S8(A1, 0xff); } H(PadStartCom) { s_padOn = 1; } H(PadStopCom) { s_padOn = 0; }
H(PadGetState) { V0 = A0 ? 0 : 6; } H(PadInfoMode) { V0 = A0 == 0 && A1 == 1 ? 4 : 0; } H(PadSetAct) { } H(PadSetActAlign) { V0 = 1; } H(PadSetMainMode) { V0 = 1; }

/* ---- disc ---- */
#define BCD(v) ((v) / 10 << 4 | (v) % 10)
#define UNB(v) (((v) >> 4) * 10 + ((v) & 15))
#include "disc.h"
static int s_set; static NOSAVE int s_trkH[10], s_trk0[11];      /* first sector of each track on the disc, its 150 of silence included */ static u32 s_rdyCb; static NOSAVE u8 s_sec[16][2352];
static int msf(u32 p) { return (UNB(L8(p)) * 60 + UNB(L8(p + 1))) * 75 + UNB(L8(p + 2)) - 150; }
static void setmsf(u32 p, int i) { i += 150; S8(p + 2, BCD(i % 75)); i /= 75; S8(p + 1, BCD(i % 60)); S8(p, BCD(i / 60)); }
static int discRead(int lba, u32 to, int n) { while (n > 0) { int k = n < 16 ? n : 16, i; if (d_read(lba * 2352, s_sec, k * 2352) < k * 2352) { hle_log("disc: read error at %d\n", lba); return 0; } for (i = 0; i < k; i++) memcpy(P(to + i * 2048), s_sec[i] + 24, 2048); lba += k; to += k * 2048; n -= k; cdda_poll(); } return 1; }
static void cd_play(int lba), cd_pause(void);
static void ctl(C *c) { int k = A0 & 255; if (A1 && (k == 2 || k == 3 || k == 6 || k == 0x15 || k == 0x16)) s_set = msf(A1); if (k == 3) cd_play(s_set); if (k == 8 || k == 9) cd_pause(); if (A2) memset(P(A2), 0, 8), S8(A2, 2); V0 = 1; }
H(CdInit) { V0 = 1; } H(CdReset) { V0 = 1; } H(CdControl) { ctl(c); } H(CdControlF) { A2 = 0; ctl(c); } H(CdControlB) { ctl(c); } HA(800a4e08) { hle_poll(); if (A1) S8(A1, 2); V0 = 2; } HA(800a4e28) { hle_poll(); if (A1) S8(A1, 2); V0 = 0; }      /* CdSync, CdReady */
H(CdRead) { cd_pause(); if (discRead(s_set, A1, A0)) ovl_loaded(s_set, A1); else hle_log("read %d + %d -> %x failed\n", s_set, A0, A1); V0 = 1; } H(CdReadSync) { hle_poll(); if (A1) S8(A1, 2); V0 = 0; } H(CdReadBreak) { V0 = 1; }
HA(800a4e68) { V0 = s_rdyCb; s_rdyCb = A0; } HA(800a4e48) { V0 = 0; } HA(800a4dc8) { } HA(800a4de8) { V0 = 0; }      /* CdReadyCallback, CdSyncCallback, CdFlush, CdSetDebug */
H(DsMix) { V0 = 1; }
/* the table of contents: number of tracks, places 0 the end, 1 ... the tracks */
H(CdGetToc) { int i; for (i = 1; i < 8; i++) setmsf(A0 + i * 4, s_trk0[i] + (i > 1 ? 150 : 0)); setmsf(A0, s_trk0[8]); V0 = 7; }
/* CD music. Track n: a file of 2352 byte sectors with 150 sectors of silence first */
int cdda_room(void); void cdda_push(const short *, int), cdda_push2(const short *, int); static struct { int on, track, at, end, skip; } s_cd;
/* read in the background: the game never waits for the card. At the end of a track the place stays there: the game sees it in the next report and starts the piece again */
static NOSAVE int busy; static void cdda_poll(void) { static NOSAVE u8 b[8 * 2352]; static int n, no, from; if (busy) { int got; if (!p_read_ready()) return; busy = 0;
	if (s_isCdz) { const short *q = m_done(from); if (s_cd.on && no == s_cd.skip) { if (!q) { hle_log("music: read error\n"); s_cd.on = 0; return; } s_cd.at += n; cdda_push2(q, n * 294); } }
	else { got = p_read_wait(); if (s_cd.on && no == s_cd.skip) { if (got < n * 2352) { hle_log("music: read error\n"); s_cd.on = 0; return; } s_cd.at += n; cdda_push((short *)b, n * 588); } } }
	if (!s_cd.on || cdda_room() < 588 * 8) return; n = s_cd.end - s_cd.at; if (n <= 0) return; no = s_cd.skip; busy = 1; if (s_isCdz) { int k = m_start(s_cd.track, from = s_cd.at); if (n > k) n = k; return; } if (n > 8) n = 8; p_read_start(s_trkH[s_cd.track], s_cd.at * 2352, b, n * 2352); }
static void cd_pause(void) { if (s_cd.on) xa_stop(); s_cd.on = 0; }
static void cd_play(int lba) { int t, was = s_cd.on; for (t = 2; t < 8 && lba >= s_trk0[t + 1]; t++) ; if (t > 7 || lba < s_trk0[2] || (s_isCdz ? m_secs(t) : s_trkH[t]) < 0) { cd_pause(); hle_log("music: no track at %d\n", lba); return; } if (!was) xa_start(8000); s_cd.skip++; s_cd.track = t; s_cd.at = lba - s_trk0[t]; s_cd.end = s_trk0[t + 1] - s_trk0[t]; s_cd.on = 1; hle_log("music: track %d at %d\n", t, s_cd.at); }
/* where the music is, some times a second, for the game's function (report mode of the console's drive) */
#define REP 0x8000e000u
static void cd_report(void) { int p; if (!s_cd.on || !s_rdyCb || s_vb % 10) return; p = s_trk0[s_cd.track] + s_cd.at + (s_cd.at >= s_cd.end ? 2 : 0); S8(REP, 2); S8(REP + 1, s_cd.track); S8(REP + 2, 1); setmsf(REP + 3, p); guest(s_rdyCb, 1, REP); }
/* a file of the disc: \\FOLDER\\NAME;1 */
static int isoFind(const char *n, int *size) { static NOSAVE u8 d[2352]; int l, p, i, k; u32 at, z = 4096; if (d_read(16 * 2352, d, 2352) < 2352) return 0; at = d[24 + 158] | d[24 + 159] << 8 | d[24 + 160] << 16;
	for (;;) { int hit = 0; if (*n == '\\') n++; for (k = 0; !hit && k < (int)(z >> 11); k++) { if (d_read((at + k) * 2352, d, 2352) < 2352) return 0; for (p = 24; !hit && p < 24 + 2048 && (l = d[p]); p += l) { for (i = 0; i < d[p + 32] && n[i] == (char)d[p + 33 + i]; i++) ; if (i == d[p + 32] && (!n[i] || n[i] == '\\')) { hit = 1; z = d[p + 10] | d[p + 11] << 8 | d[p + 12] << 16 | d[p + 13] << 24; at = d[p + 2] | d[p + 3] << 8 | d[p + 4] << 16; n += i; } } }
		if (!hit) return 0; if (!*n) { *size = z; return at; } } }
/* the film overlay: a0 number in its table (name, .., number of pictures), a3 may be ended with a key */
NOSAVED int g_optFilm = 1; int film_play(int lba, int secs, int last);
HA(801230bc) { int lba, z = 0; u32 e = 0x80123d90u + A0 * 32; const char *n = (const char *)P(L32(e)); u16 v = g_spureg[0xd8], w = g_spureg[0xd9], a = g_spureg[0xd5];
#ifndef PHONE
	{ extern const char *g_filmTest; if (g_filmTest) n = g_filmTest; }
#endif
	hle_log("film %s\n", (u32)n); V0 = 0; if (!g_optFilm) return; lba = isoFind(n, &z); if (!lba) return;
	{ RECT r = { 0, 0, 640, 480 }; cd_pause(); if (busy) { p_read_wait(); busy = 0; } ClearImage(&r, 0, 0, 0); g_spureg[0xd8] = g_spureg[0xd9] = 0x3fff; g_spureg[0xd5] |= 1; V0 = film_play(lba, z >> 11, L32(e + 12)); ClearImage(&r, 0, 0, 0); g_spureg[0xd8] = v; g_spureg[0xd9] = w; g_spureg[0xd5] = a; s_seen = s_vb; } }

/* ---- drawing ---- */
/* the library's own functions that build commands (SetDrawEnv) keep areas inside the picture memory: they need its size */
H(ResetGraph) { V0 = ResetGraph(A0); S16(0x800e235cu, 1024); S16(0x800e235eu, 512); } H(SetGraphDebug) { V0 = 0; } H(DrawSyncCallback) { V0 = 0; } H(DrawSync) { V0 = DrawSync(A0); } H(SetDispMask) { SetDispMask(A0); }
H(ClearImage) { V0 = ClearImage(HP(A0), A1, A2, A3); } H(ClearImage2) { V0 = ClearImage(HP(A0), A1, A2, A3); } H(LoadImage2) { V0 = LoadImage(HP(A0), HP(A1)); } H(StoreImage2) { V0 = StoreImage(HP(A0), HP(A1)); } H(MoveImage2) { V0 = MoveImage(HP(A0), A1, A2); }
H(LoadImage) { V0 = LoadImage(HP(A0), HP(A1)); } H(StoreImage) { V0 = StoreImage(HP(A0), HP(A1)); } H(MoveImage) { V0 = MoveImage(HP(A0), A1, A2); }
extern int g_lowWorld; void gpu_low(int), gpu_lowList(void *);
#ifndef PHONE
extern int g_noDraw;
#else
int g_noDraw;                                                            /* tests: the pictures nobody looks at are not drawn */
#endif
void gpu_stage(int); H(DrawOTag) { if (g_noDraw) return; s_skipDraw = s_skNow; gpu_stage(s_lists ? 4 - s_lists : 0); DrawOTag(HP(A0)); s_skipDraw = 0; if (s_lists && !--s_lists && !s_skNow) gpu_showDrawn(); } H(DrawPrim) { DrawPrim(HP(A0)); } H(PutDrawEnv) { PutDrawEnv(HP(A0)); V0 = A0; } H(PutDispEnv) { s_lists = !g_tOld && L8(0x800f77adu) && c->r[31] - 0x80010000u < 0xd0000u ? 3 : 0; s_noShow = s_skNow || s_lists; PutDispEnv(HP(A0)); s_noShow = 0; V0 = A0; } H(GetDrawEnv) { GetDrawEnv(HP(A0)); V0 = A0; }
H(ClearOTagR) { int n = A1, i; u32 a = A0; if (n > 0x8000 || (a & 0x1fffff) + n * 4u > 0x200000u) { static int k; if (k++ < 20) hle_log("ClearOTagR %x %x from %x\n", a, n, c->r[31]); V0 = a; return; } w32 *o = (w32 *)P(a); o[0] = 0xffffff; for (i = 1; i < n; i++, a += 4) o[i] = a & 0xffffff; V0 = A0; }
/* ---- sound chip: what touches its registers directly. The rest of the library is the translated one ---- */
int SpuClearReverbWorkArea(int); int _spu_rev_startaddr[10]; extern u16 _spu_tsa; u32 SpuWrite(u8 *, u32); void SpuSetKey(int, u32); void SpuInit(void);
#define V_TSA 0x800e7dccu
#define V_IDLE 0x800e7de8u
H(_spu_init) { SpuInit(); S16(V_TSA, 0x200); S32(0x800e7dd0u, 0); S32(0x800e7dd4u, 0); S32(0x800e7dd8u, 2); S32(0x800e7ddcu, 3); S32(0x800e7de0u, 8); S32(0x800e7de4u, 7); S32(V_IDLE, 1); S32(0x800e7decu, 0); S32(0x800e7df0u, 0); V0 = 0; }
H(SpuStart) { } H(_spu_Fw1ts) { }
H(_spu_t) { V0 = 0; if (A0 == 1) S32(0x800e7e04u, 0); else if (A0 == 0) S32(0x800e7e04u, 1); else if (A0 == 2) S16(V_TSA, A1 >> 3); else if (A0 == 3) { if (L32(0x800e7e04u)) hle_log("sound memory read\n"); else { _spu_tsa = L16(V_TSA); snd_lock(); SpuWrite(P(A1), A2); snd_unlock(); } S32(V_IDLE, 1); if (L32(0x800e7decu)) guest(L32(0x800e7decu), 0, 0); } }
H(SpuIsTransferCompleted) { S32(V_IDLE, 1); V0 = 1; }
H(SpuSetKey) { SpuSetKey(A0, A1); }
H(SpuClearReverbWorkArea) { int i; for (i = 0; i < 10; i++) _spu_rev_startaddr[i] = L32(0x800e8344u + 4 * i); V0 = SpuClearReverbWorkArea(A0); }

/* ---- start ---- */
/* disc: track 1 and its folder with track2.bin ..., or the names of all tracks with | between them */
static void openTracks(const char *disc, const char *dir) { static NOSAVE char p[300]; int i, k; const char *f = disc; for (i = 2; i < 10; i++) s_trkH[i] = -1; for (k = 0; *f && *f != '|'; ) p[k++] = *f++; p[k] = 0; s_disc = d_open(p);
	if (s_isCdz) ; else if (*f) for (i = 2; *f == '|' && i < 10; i++) { f++; for (k = 0; *f && *f != '|' && k < 299; ) p[k++] = *f++; p[k] = 0; if (k) s_trkH[i] = p_open(p, 0); } else for (i = 2; i < 8; i++) { hle_sprintf(p, "%s/track%d.bin", dir, i); s_trkH[i] = p_open(p, 0); }
	s_trk0[1] = 0; for (i = 1; i < 8; i++) s_trk0[i + 1] = s_trk0[i] + (i == 1 ? 141729 : s_isCdz ? (m_secs(i) > 0 ? m_secs(i) : 0) : s_trkH[i] >= 0 ? p_size(s_trkH[i]) / 2352 : 0); }
/* for the phone's log: the overlay and the piece of music */
const char *hle_where(int k) { static char m[8]; if (!k) return s_ov < 0 ? "none" : g_ovl[s_ov].n; hle_sprintf(m, "%d", s_cd.on ? s_cd.track : 0); return m; }
/* The game has a stack of its own: so all it knows lies in variables, and a state can be saved and loaded from the thread's own stack while the game waits */
/* The game's tasks: 40 places in a table at 0x800f9598 (32 bytes: state, blanks to sleep, stack, function, 4 arguments), run one after the other once a step; each has a stack of its own here as well.
   States: 0 free, 0x80 asleep, 0x180 held, 0xa0 to be started, 0x90 running. These functions stand in for the assembler ones that change the stack */
enum { TASKS = 40, TSTK = 0x2000 }; static u32 s_tst[TASKS][TSTK / 4] __attribute__((aligned(16))), s_tsp[TASKS], s_sched, s_tfn; static int s_inTask;
#define T_AT L32(0x800f9590u)
#define T_NO (L16(0x800f9594u))
static u32 s_stack[0x20000 / 4] __attribute__((aligned(16))), s_gameSp; static int s_ended; static NOSAVE u32 s_mainSp; static NOSAVE int s_ask, s_keyWas; extern int g_optW, g_optH, g_lowWorld; void gpu_low(int), popup_open(int);
void co_switch(u32 *from, u32 to);
#if defined(__arm__)
__asm__(".text\n.arm\n.align 2\n.global co_switch\n.type co_switch, %function\nco_switch:\n stmfd sp!, {r4-r11, lr}\n str sp, [r0]\n mov sp, r1\n ldmfd sp!, {r4-r11, pc}\n");
enum { COREGS = 8 };
#else
__asm__(".text\n.global co_switch\nco_switch:\n mov 4(%esp), %eax\n mov 8(%esp), %ecx\n push %ebp\n push %ebx\n push %esi\n push %edi\n mov %esp, (%eax)\n mov %ecx, %esp\n pop %edi\n pop %esi\n pop %ebx\n pop %ebp\n ret\n");
enum { COREGS = 4 };
#endif
#ifndef PHONE
void hle_stacks(void) { int i, k, m = TSTK; for (i = 0; i < TASKS; i++) if (s_tst[i][0]) { for (k = 1; k < TSTK / 4 && !s_tst[i][k]; k++) ; if (k * 4 < m) m = k * 4; } hle_log("task stacks: at least %d of %d bytes free\n", m, TSTK); }
#endif
static void task_gone(void) { static u32 junk; s_inTask = 0; co_switch(&junk, s_sched); }
static void task_main(void) { DYN(&s_c, s_tfn); S16(T_AT, 0); task_gone(); }
static void task_go(C *c, int i) { C k = *c; s_inTask = 1; co_switch(&s_sched, s_tsp[i]); s_inTask = 0; *c = k; }
static void task_wait(C *c, int state) { C k = *c; u32 t = T_AT; int i = T_NO; if (!s_inTask || i >= TASKS) { hle_log("sleep outside a task, from %x\n", c->r[31]); hle_wait(); return; } S32(t + 4, c->r[29] - 0x34); S16(t, state); s_inTask = 0; co_switch(&s_tsp[i], s_sched); *c = k; }
/* start: a0, a1 the first arguments, a2 the function, a3 its stack */
HA(80014850) { C k = *c; u32 t = T_AT, *q; int i = T_NO; S16(t, 0x90); s_tfn = A2; c->r[29] = A3; c->r[31] = 0x800147e4u; A2 = L32(t + 0x18); A3 = L32(t + 0x1c); if (s_tst[i][0] && s_tst[i][0] != 0x51ac4) hle_log("task %d: stack too small\n", i); s_tst[i][0] = 0x51ac4; q = s_tst[i] + TSTK / 4 - 8 - COREGS - 1; q[COREGS] = (u32)task_main; s_tsp[i] = (u32)q; task_go(c, i); *c = k; }
HA(80014914) { S16(T_AT, 0x90); task_go(c, T_NO); }                      /* go on after a sleep */
HA(800149ac) { S16(T_AT + 2, A0); task_wait(c, 0x80); }                  /* sleep a0 steps */
HA(80014a48) { task_wait(c, 0x180); }
HA(80014ae0) { S16(T_AT, 0); task_gone(); }                              /* end */
HA(80014b34) { task_gone(); }                                           /* start anew with what the table says */
static void game(void) { DYN(&s_c, 0x800c339cu); s_ended = 1; for (;;) co_switch(&s_gameSp, s_mainSp); }
static void wantState(void) { int b = plat_buttons() & PAD_STATE, hit = g_stateKey || (b && !s_keyWas); s_keyWas = b; g_stateKey = 0; if (!hit || in_irq || s_mc) return; s_ask = 1; co_switch(&s_gameSp, s_mainSp); }
void hle_idle(void) { if (busy) { p_read_wait(); busy = 0; } }
#ifdef PHONE
extern char st_c0[], st_c1[]; void hle_code(char **a, char **b) { *a = st_c0; *b = st_c1; }
#else
void hle_code(char **a, char **b) { *a = *b = 0; }
#endif
void hle_stack(unsigned *low, unsigned *top) { *low = (u32)s_stack; *top = *low + sizeof s_stack; }
static void sizes(void) { g_lowWorld = 0; gpu_low(0); }                       /* the 3D picture smaller; the user's choice, not the state's */
static int place(void) { return L8(0x800f7c74u) == 0; }
int gt_run(const char *disc, const char *dir, int x) { static NOSAVE u8 h[2352]; u32 a, n, i; C *c = &s_c; (void)x; for (i = 0; dir[i] && i < sizeof g_dir - 1; i++) g_dir[i] = dir[i]; g_dir[i] = 0;
	openTracks(disc, dir); if (s_disc < 0) { hle_log("no disc image\n"); return 1; }
	sizes();
	gte_start(); gpu_init(); spu_init(); d_read(24 * 2352, h, 2352); if (memcmp(h + 24, "PS-X EXE", 8)) { hle_log("not the disc SLUS-01464\n"); return 2; }
	a = *(w32 *)(h + 24 + 0x18); n = *(w32 *)(h + 24 + 0x1c); discRead(25, a, n >> 11); for (i = 0x800e0000u; i < 0x800e9000u; i += 4) if (L32(i) >> 13 == 0x1f800000u >> 13) S32(i, 0x80000000u | (L32(i) & 0xffff));       /* addresses of chip registers: see rec.py */
	S32(0x800e7bc0u, 0x200000); c->r[29] = 0x801fff00u; { u32 *t = s_stack + sizeof s_stack / 4 - 8 - COREGS - 1; s_stack[0] = 0x51ac4; t[COREGS] = (u32)game; s_gameSp = (u32)t; }
	while (!s_ended) { co_switch(&s_mainSp, s_gameSp); if (s_stack[0] != 0x51ac4) { hle_log("stack too small\n"); return 3; } if (s_ask) { s_ask = 0; popup_open(place()); s_keyWas = plat_buttons() & PAD_STATE; sizes(); } } return 0; }

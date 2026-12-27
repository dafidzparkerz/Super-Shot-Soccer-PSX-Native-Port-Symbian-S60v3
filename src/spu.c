/* The sound chip: 24 voices, reverb and the disc's XA streams, mixed in blocks at 22050 Hz (half the chip's clock).
   The game writes the chip's registers into g_spureg; spu_sync hands them over after every interrupt. snd_render runs in the sound thread. */
#include "plat_api.h"
#include "spad.h"
#include "gauss.h"
#include "state.h"
typedef unsigned char u8; typedef signed char s8; typedef unsigned short u16; typedef short s16; typedef unsigned u32; typedef long long s64;
void *memcpy(void *, const void *, __SIZE_TYPE__); void *memset(void *, int, __SIZE_TYPE__);
#define AI static __inline__ __attribute__((always_inline))
#define BLK 32
#define TICKS (BLK * 2)
static RAW u8 s_ram[0x80000 + 64] __attribute__((aligned(16)));
/* what the rest of Sony's sound library (tools/objc.py) expects from the parts written here */
/* OWN: SpuQuit SpuWrite SpuIsTransferCompleted SpuSetKey SpuGetKeyStatus SpuClearReverbWorkArea */
u16 _spu_tsa, _spu_RQ[10], _spu_voice_centerNote[24]; int _spu_transMode, _spu_trans_mode, _spu_env, _spu_EVdma, _spu_inTransfer = 1, _spu_IRQCallback, _spu_isCalled, _spu_keystat, _spu_mem_mode, _spu_mem_mode_plus = 3, _spu_mem_mode_unit = 8, _spu_mem_mode_unitM = 7, _spu_rev_flag, _spu_rev_offsetaddr = 0xfffe, _spu_rev_reserve_wa, _spu_rev_attr[5], _spu_RQmask, _spu_RQvoice, _spu_transferCallback; u16 *_spu_RXX ;
void _spu_FsetRXX(int r, u32 v, int f) { g_spureg[r] = f ? v >> 3 : v; } u32 _spu_FsetRXXa(int r, u32 v) { v = (v + 7) & ~7u; if (r == -1) return v >> 3; if (r == -2) return v; g_spureg[r] = v >> 3; return v; }
u32 _spu_FgetRXXa(int r, int m) { u32 v = g_spureg[r]; return m == -1 ? v : v << 3; } int _SpuDataCallback(int f) { return 0; } void _spu_FsetPCR(int v) {} void _spu_Fw1ts(void) {}
AI int clamp16(int v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }
typedef struct { int phase, env, cnt, addr, loop, h1, h2; u32 pos; s16 dec[32], odd[32]; u16 pitch, a1, a2; s16 vl, vr; u8 rev; } Voice;  /* dec: the 3 samples before, then the block's 28; odd: the same one place further on, so that any four in a row can be read as two words */
enum { OFF, ATTACK, DECAY, SUSTAIN, RELEASE };
static Voice s_v[24]; static u16 s_reg[256]; static int s_on;
static s16 gt[256][4]; static const int s_pw[5] = { 0, 60, 115, 98, 122 }, s_nw[5] = { 0, 0, -52, -55, -60 };

static int s_sampled; static void block(Voice *v) { const u8 *p = s_ram + (v->addr & 0x7fff8); int sh = p[0] & 15, f = p[0] >> 4, fl = p[1], a, b, i, w0, w1; s16 *d = v->dec + 3;
	if (f > 4) f = 4; if (sh > 12) sh = 9; w0 = s_pw[f]; w1 = s_nw[f]; a = v->h1; b = v->h2; v->dec[0] = v->dec[28]; v->dec[1] = v->dec[29]; v->dec[2] = v->dec[30]; p += 2; s_sampled++; v->odd[0] = v->dec[1]; v->odd[1] = v->dec[2];
	for (i = 0; i < 14; i++) { int c = *p++, s; s = ((s16)(c << 12) >> sh) + ((a * w0 + b * w1 + 32) >> 6); b = a; a = clamp16(s); d[31] = a; *d++ = a; s = ((s16)((c & 0xf0) << 8) >> sh) + ((a * w0 + b * w1 + 32) >> 6); b = a; a = clamp16(s); d[31] = a; *d++ = a; }
	v->h1 = a; v->h2 = b; if (fl & 4) v->loop = v->addr; if (fl & 1) { v->addr = v->loop; if (!(fl & 2)) v->phase = -1; } else v->addr += 16; }          /* phase -1: silent once this block is over (the chip mutes it at once) */

/* ---- the game's side ---- */
void spu_init(void) { int i; for (i = 0; i < 256; i++) { gt[i][0] = s_gauss[0xff - i]; gt[i][1] = s_gauss[0x1ff - i]; gt[i][2] = s_gauss[0x100 + i]; gt[i][3] = s_gauss[i]; } }
static u32 s_qw, s_qr, s_kon, s_koff;
void SpuInit(void) { int i; snd_lock(); s_qr = s_qw; memset(s_v, 0, sizeof s_v); memset(g_spureg, 0, 512); g_spureg[0xd5] = 0xc000; s_on = 1; _spu_keystat = 0; for (i = 0; i < 24; i++) _spu_voice_centerNote[i] = 0xc000; snd_unlock(); }
void SpuQuit(void) { snd_lock(); s_qr = s_qw; memset(s_v, 0, sizeof s_v); g_spureg[0xd5] &= 0x7fff; snd_unlock(); }
u32 SpuWrite(u8 *a, u32 n) { u32 t = _spu_tsa << 3; if (t + n > 0x80000) n = 0x80000 - t; memcpy(s_ram + t, a, n); _spu_tsa += (n + 7) >> 3; return n; }
u32 _spu_Fw(u8 *a, u32 n) { return SpuWrite(a, n); } int _spu_t(int a, int b, int c) { return 0; }
int SpuIsTransferCompleted(int f) { _spu_inTransfer = 1; return 1; }     /* 1: idle. Left at 0 the library refuses to open the next sound bank */
int SpuClearReverbWorkArea(int m) { extern int _spu_rev_startaddr[]; u32 a = (u32)_spu_rev_startaddr[m] << 3; if ((u32)m > 9) return -1; if (m == 0) a = 0x7fff0; snd_lock(); memset(s_ram + a, 0, 0x80000 - a); snd_unlock(); return 0; }
/* several calls between two picture ticks: the chip would have seen each of them */
void SpuSetKey(int on, u32 v) { int i; v &= 0xffffff; if (on == 1) { s_kon |= v; s_koff &= ~v; _spu_keystat |= v; for (i = 0; i < 24; i++) if (v >> i & 1) g_spureg[i * 8 + 6] = 1; } else if (!on) { s_koff |= v; s_kon &= ~v; _spu_keystat &= ~v; } }
int SpuGetKeyStatus(u32 v) { int i; for (i = 0; i < 24; i++) if (v >> i & 1) { int e = g_spureg[i * 8 + 6]; return _spu_keystat >> i & 1 ? e ? 1 : 3 : e ? 2 : 0; } return -1; }
/* The registers after each picture tick wait in a queue, and the sound thread takes them at the pace of its own samples: the game runs its ticks in bursts, one picture at a time, and played at once the music would stumble.
   s_q[i].on, off: voices to start and stop. A voice whose start is still in the queue counts as sounding. */
#define QN 16
#define TICK 94370                                                      /* samples of one tick x 256: 16718 us at 22050 Hz */
static struct { u16 r[256]; u32 on, off; } s_q[QN]; static int s_qt;    /* s_qt: samples x 256 until the next entry is due */
static void applyRegs(const u16 *r, u32 on, u32 off) { int i; memcpy(s_reg, r, sizeof s_reg);
	for (i = 0; i < 24; i++) { Voice *v = &s_v[i]; const u16 *q = r + i * 8; if (off >> i & 1 && v->phase > 0) { v->phase = RELEASE; v->cnt = 0; }
#ifdef SPULOG
		if (on >> i & 1) { extern void hle_log(const char *, ...); const u8 *m = s_ram + (q[3] << 3); int e = 0; while (e < 0x20000 && !(m[e + 1] & 1)) e += 16; hle_log("ON voice %d addr %x pitch %x vol %x %x adsr %x %x off %d | %x %x %x %x %x %x | %d bytes, end flag %x\n", i, q[3] << 3, q[2], q[0], q[1], q[4], q[5], off >> i & 1, m[0], m[1], m[2], m[3], m[16], m[17], e + 16, m[e + 1]); }
		if (off >> i & 1) { extern void hle_log(const char *, ...); hle_log("OFF voice %d phase %d env %d\n", i, v->phase, v->env); }
#endif
		if (on >> i & 1) { v->phase = ATTACK; v->env = v->cnt = 0; v->addr = v->loop = q[3] << 3; v->h1 = v->h2 = 0; v->pos = 0; memset(v->dec, 0, sizeof v->dec); memset(v->odd, 0, sizeof v->odd); block(v); if (v->phase < 0) v->phase = ATTACK; }
		v->vl = q[0] << 1; v->vr = q[1] << 1; v->pitch = q[2] > 0x4000 ? 0x4000 : q[2]; v->a1 = q[4]; v->a2 = q[5]; v->rev = (r[0xcc] | r[0xcd] << 16) >> i & 1; } }
static void applyNext(void) { u32 k = s_qr++ & (QN - 1); applyRegs(s_q[k].r, s_q[k].on, s_q[k].off); }
/* one block further (sound thread, locked) */
static void queueStep(void) { u32 n = s_qw - s_qr; if (!n) { if (s_qt > 0) s_qt -= BLK * 256; if (s_qt < 0) s_qt = 0; return; }
	s_qt -= BLK * 256; if (n > 4) s_qt -= BLK * 16; while (s_qt <= 0 && s_qw != s_qr) { applyNext(); s_qt += TICK; } }
void spu_sync(void) { u16 *r = g_spureg; int i; u32 k, on, off, wait = 0; snd_lock(); on = s_kon; off = s_koff; s_kon = s_koff = 0;
	if (s_qw == s_qr && s_qt < TICK) s_qt += TICK;                    /* ran dry: from now on one tick later */
	if (s_qw - s_qr == QN) applyNext(); k = s_qw++ & (QN - 1); memcpy(s_q[k].r, r, sizeof s_reg); s_q[k].on = on; s_q[k].off = off;
	for (k = s_qr; k != s_qw; k++) wait |= s_q[k & (QN - 1)].on;
	for (i = 0; i < 24; i++) { Voice *v = &s_v[i]; r[i * 8 + 6] = wait >> i & 1 ? 1 : v->phase ? v->env > 0 ? v->env : 1 : 0; }
	snd_unlock(); }

/* ---- XA ---- */
#define XR 32768
static RAW s16 xr[XR][2]; static volatile u32 xw, xp; static u32 xf; static int xh[2][2], xrate, xgo, xpre;
void xa_stop(void) { snd_lock(); xw = xp = 0; xf = 0; xgo = 0; snd_unlock(); }
void xa_start(int video) { xa_stop(); memset(xh, 0, sizeof xh); xpre = video > 1 ? video : video ? 1000 : 4000; }
static void unit(const u8 *f, int n, int *h, s16 *out, int step) { int prm = f[4 + ((n & 3) | (n & 4) << 1)], sh = prm & 15, w = prm >> 4 & 3, o = h[0], p = h[1], i, up = n & 1 ? 0 : 4, w0 = s_pw[w], w1 = s_nw[w]; const u8 *d = f + 16 + (n >> 1); if (sh > 12) sh = 9;
	for (i = 0; i < 28; i++, d += 4, out += step) { int s = ((s16)((d[0] << up & 0xf0) << 8) >> sh) + ((o * w0 + p * w1 + 32) >> 6); s = clamp16(s); p = o; o = s; *out = s; } h[0] = o; h[1] = p; }
void xa_sector(const u8 *raw) { int fr, u, k, st = raw[19] & 1; u32 w = xw; s16 t[28]; xrate = raw[19] & 4 ? 18900 : 37800; if (raw[19] & 0x10) return; if (w - xp > XR - 4100) return;
	for (fr = 0; fr < 18; fr++) { const u8 *f = raw + 24 + fr * 128; for (u = 0; u < 8; u += 1 + st) {
			if (st && (w & (XR - 1)) <= XR - 28) { unit(f, u, xh[0], xr[w & (XR - 1)], 2); unit(f, u + 1, xh[1], xr[w & (XR - 1)] + 1, 2); }
			else for (k = 0; k <= st; k++) { int i; unit(f, u + k, xh[k], t, 1); for (i = 0; i < 28; i++) { xr[(w + i) & (XR - 1)][k] = t[i]; if (!st) xr[(w + i) & (XR - 1)][1] = t[i]; } }
			w += 28; } }
	xw = w; }

/* CD audio: place for so many frames, and frames of 44100 Hz */
int cdda_room(void) { return XR - 64 - (int)(xw - xp); }
void cdda_push(const short *a, int n) { u32 w = xw; xrate = 44100; for (; n > 0; n--, a += 2, w++) { xr[w & (XR - 1)][0] = a[0]; xr[w & (XR - 1)][1] = a[1]; } xw = w; }
/* the same from every second frame: the mixer goes two frames a step from an even place and takes no other (n: frames given) */
void cdda_push2(const short *a, int n) { u32 w = xw; xrate = 44100; for (; n > 0; n--, a += 2, w += 2) { xr[w & (XR - 1)][0] = xr[(w + 1) & (XR - 1)][0] = a[0]; xr[w & (XR - 1)][1] = xr[(w + 1) & (XR - 1)][1] = a[1]; } xw = w; }

/* ---- mixing: 1 = 1/32 of an output step ---- */
static int mixb[BLK * 2][2];                                            /* what is heard, then what goes to the reverb */
#define revb (mixb + BLK)
static void xaMix(void) { int i, gl, gr, rv = s_reg[0xd5] & 4; u32 p = xp, f = xf, step; if (!xgo) { if (xw - xp < (u32)xpre) return; xgo = 1; } if (xw - p < 60) return;
	gl = (int)(s16)s_reg[0xd8] * (s16)(s_reg[0xc0] << 1) >> 15; gr = (int)(s16)s_reg[0xd9] * (s16)(s_reg[0xc1] << 1) >> 15; if (!(s_reg[0xd5] & 1)) gl = gr = 0; step = xrate == 44100 ? 131072 : xrate == 18900 ? 56174 : 112347;
	for (i = 0; i < BLK; i++) { const s16 *a = xr[p & (XR - 1)], *b = xr[(p + 1) & (XR - 1)]; int k = f >> 2, l = (a[0] + ((b[0] - a[0]) * k >> 14)) * gl >> 10, q = (a[1] + ((b[1] - a[1]) * k >> 14)) * gr >> 10; mixb[i][0] += l; mixb[i][1] += q; if (rv) { revb[i][0] += l; revb[i][1] += q; } f += step; p += f >> 16; f &= 0xffff; }
	xp = p; xf = f; }
/* the envelope TICKS further; ticks that only count are taken in one go */
static void envelope(Voice *v) { int n = TICKS;
	while (n > 0 && v->phase) { int sh, st, ex, dn = 0, il = 15, k, lv;                  /* il: the counter's step is 1 << il */
		switch (v->phase) { case ATTACK: sh = v->a1 >> 10 & 31; st = 7 - (v->a1 >> 8 & 3); ex = v->a1 >> 15; if ((v->a1 >> 8 & 127) == 127) return; break;
		case DECAY: sh = v->a1 >> 4 & 15; st = -8; ex = dn = 1; break;
		case SUSTAIN: case -1: sh = v->a2 >> 8 & 31; dn = v->a2 >> 14 & 1; ex = v->a2 >> 15; st = dn ? -8 + (v->a2 >> 6 & 3) : 7 - (v->a2 >> 6 & 3); if ((v->a2 >> 6 & 127) == 127 || (dn ? v->env == 0 : v->env >= 0x7fff)) return; break;
		default: sh = v->a2 & 31; dn = 1; ex = v->a2 >> 5 & 1; st = -8; if (sh == 31) return; }
		if (sh < 11) st <<= 11 - sh; else il -= sh - 11; if (ex && !dn && v->env > 0x6000) { if (sh < 10) st >>= 2; else if (sh >= 11) il -= 2; else { st >>= 1; il--; } } if (il < 0) il = 0;
		k = (0x8000 - v->cnt + (1 << il) - 1) >> il; if (k > n) { v->cnt += n << il; return; } n -= k; v->cnt = 0; if (ex && dn) st = st * v->env >> 15; lv = v->env + st;
		if (v->phase == ATTACK) { if (lv >= 0x7fff) { lv = 0x7fff; v->phase = DECAY; } } else if (v->phase == DECAY) { int s = ((v->a1 & 15) + 1) << 11; if (lv <= s) { if (lv < 0) lv = 0; v->phase = SUSTAIN; } }
		else if (lv <= 0) { lv = 0; if (v->phase == RELEASE) v->phase = OFF; } else if (lv > 0x7fff) lv = 0x7fff;
		v->env = lv; } }
#define SPAN (28u << 12)
typedef struct { int (*m)[2]; int n; u32 c, step, lr, dlr; const s16 *dec, *gt; } Mix;                   /* lr: both volumes, left in the high half; dec: 2 rows of 32 */
#if defined(__arm__)
void mix_0(Mix *x); void mix_1(Mix *x);                                 /* until n outputs are made or the block is used up; mix_1: into the reverb as well */
#define MIX(name, rev) ".align 5\n.global " name "\n.type " name ",%function\n" name ":\n stmfd sp!, {r0, r4-r11, lr}\n ldmia r0, {r0-r7}\n" \
	"1: mov lr, r2, lsr #12\n tst lr, #1\n add lr, r6, lr, lsl #1\n addne lr, lr, #62\n ldmia lr, {r8, r9}\n and lr, r2, #0xff0\n add lr, r7, lr, lsr #1\n ldmia lr, {r10, r11}\n" \
	" smuad r12, r8, r10\n smlad r12, r9, r11, r12\n ldmia r0, {r10, r11}\n smulwt r8, r12, r4\n smulwb r9, r12, r4\n add r2, r2, r3\n add r4, r4, r5\n add r10, r10, r8, asr #9\n add r11, r11, r9, asr #9\n" rev \
	" stmia r0!, {r10, r11}\n subs r1, r1, #1\n beq 2f\n cmp r2, #0x1c000\n blo 1b\n2: ldr lr, [sp], #4\n stmia lr, {r0-r4}\n ldmfd sp!, {r4-r11, pc}\n"
__asm__(".text\n.arm\n" MIX("mix_0", "") MIX("mix_1", " ldr r12, [r0, #256]\n ldr lr, [r0, #260]\n add r12, r12, r8, asr #9\n add lr, lr, r9, asr #9\n str r12, [r0, #256]\n str lr, [r0, #260]\n"));
#else
AI void mixc(Mix *x, int rev) { do { const s16 *p = x->dec + (x->c >> 12), *k = x->gt + (x->c >> 4 & 255) * 4; int s = p[0] * k[0] + p[1] * k[1] + p[2] * k[2] + p[3] * k[3], a = (int)((s64)s * ((int)x->lr >> 16) >> 16) >> 9, b = (int)((s64)s * (s16)x->lr >> 16) >> 9;
		x->m[0][0] += a; x->m[0][1] += b; if (rev) { x->m[BLK][0] += a; x->m[BLK][1] += b; } x->m++; x->c += x->step; x->lr += x->dlr; } while (--x->n && x->c < 28u << 12); }
static void mix_0(Mix *x) { mixc(x, 0); } static void mix_1(Mix *x) { mixc(x, 1); }
#endif
static void voice(Voice *v) { int e0 = v->env, e1, i = 0, ml = (s16)(s_reg[0xc0] << 1), mr = (s16)(s_reg[0xc1] << 1), vl = v->vl * ml >> 15, vr = v->vr * mr >> 15, l, r, dl, dr, quiet; u32 step = v->pitch * 2, c = v->pos;
	envelope(v); e1 = v->env; l = e0 * vl >> 7; r = e0 * vr >> 7; dl = ((e1 * vl >> 7) - l) / BLK; dr = ((e1 * vr >> 7) - r) / BLK; quiet = !(l | r | dl | dr); if (!step) return;
	{ Mix x; x.lr = (u32)(l >> 8) << 16 | (r >> 8 & 0xffff); x.dlr = ((u32)((dl + 128) >> 8) << 16) + (u32)((dr + 128) >> 8); x.step = step; x.dec = v->dec; x.gt = gt[0]; x.m = mixb;
	for (;;) {
		if (quiet) while (i < BLK && c < SPAN) { c += step; i++; }
		else if (i < BLK && c < SPAN) { x.n = BLK - i; x.c = c; if (v->rev) mix_1(&x); else mix_0(&x); c = x.c; i = BLK - x.n; }
		while (c >= SPAN) { c -= SPAN; if (v->phase < 0) { v->phase = OFF; v->env = 0; return; } block(v); if (v->phase == RELEASE && !v->env) return; }
		if (i >= BLK) break; } }
	v->pos = c; }
static int s_cur;
#define MU(a, b) ((int)((a) * (b)) >> 15)
static __attribute__((noinline)) void revLoop(s16 *buf, const int *a, const s16 *V, const int *vol, int i, int n) { int j;
	for (n += i; i < n; i++, buf++) { int in[2]; in[0] = MU(clamp16(revb[i][0] >> 5), V[30]); in[1] = MU(clamp16(revb[i][1] >> 5), V[31]);
#define WALL(m, d, w) { s16 *q = buf + a[m]; int p = q[-1], x = clamp16(in[w] + MU(buf[a[d]], V[7])); *q = clamp16(MU(x - p, V[2]) + p); }
		WALL(10, 16, 0) WALL(11, 17, 1) WALL(18, 25, 0) WALL(19, 24, 1)
		for (j = 0; j < 2; j++) { int x = clamp16(MU(buf[a[12 + j]], V[3]) + MU(buf[a[14 + j]], V[4]) + MU(buf[a[20 + j]], V[5]) + MU(buf[a[22 + j]], V[6])), k; for (k = 0; k < 2; k++) { int y = buf[a[k * 2 + j]]; x = clamp16(x - MU(y, V[8 + k])); buf[a[26 + k * 2 + j]] = x; x = clamp16(MU(x, V[8 + k]) + y); } mixb[i][j] += MU(x, vol[j]) << 5; } } }
NOSAVED int g_optEcho = 1;                                               /* 0: slow phones, no echo on the effects (the music comes from the disc and has none) */
static void reverb(void) { if (!g_optEcho) return; const u16 *R = s_reg + 0xe0; const s16 *V = (const s16 *)R; s16 *buf = (s16 *)s_ram; int base = s_reg[0xd1] << 2, size = 0x40000 - base, i, j, vol[2], cur = s_cur, o[32], on = s_reg[0xd5] >> 7 & 1;
	vol[0] = (s16)s_reg[0xc2]; vol[1] = (s16)s_reg[0xc3]; if (size < 64 || !on || !(vol[0] | vol[1])) return; if (cur >= size) cur = 0;
	for (i = 0; i < 32; i++) { o[i] = R[i] * 4; if (o[i] >= size) o[i] %= size; }
	{ int a[32], b[32], done = 0; for (i = 10; i < 30; i++) a[i] = o[i]; for (j = 0; j < 2; j++) for (i = 0; i < 2; i++) { int d = o[26 + i * 2 + j] - o[i]; a[i * 2 + j] = d < 0 ? d + size : d; }       /* 0-3: the taps of the all pass filters */
	while (done < BLK) { int n = BLK - done, p, low = 0; if (size - cur < n) n = size - cur;
		for (i = 0; i < 30; i++) { if (i >= 4 && i < 10) continue; p = a[i] + cur; if (p >= size) p -= size; b[i] = p; if (p < 1) low = 1; if (size - p < n) n = size - p; }
		if (low) { static const u8 mm[4] = { 10, 11, 18, 19 }; s16 *z = buf + base; int k = z[-1]; for (i = 0; i < 4; i++) if (!b[mm[i]]) { z[-1] = z[size - 1]; break; } revLoop(z, b, V, vol, done, 1); if (i < 4) z[-1] = k; n = 1; }       /* a wall at the first place looks one back: that is the last one */
		else revLoop(buf + base, b, V, vol, done, n);
		done += n; cur += n; if (cur >= size) cur = 0; } }
	s_cur = cur; }
void snd_render(short *out, int frames) { int i;
	for (; frames >= BLK; frames -= BLK, out += BLK * 2) { if (!s_on) { memset(out, 0, BLK * 4); continue; }
		snd_lock(); if (g_popup) { snd_unlock(); memset(out, 0, BLK * 4); continue; } queueStep(); memset(mixb, 0, sizeof mixb); xaMix(); if (s_reg[0xd5] & 0x8000) for (i = 0; i < 24; i++) if (s_v[i].phase) voice(&s_v[i]); reverb(); snd_unlock();
		for (i = 0; i < BLK; i++) { out[i * 2] = clamp16(mixb[i][0] >> 5); out[i * 2 + 1] = clamp16(mixb[i][1] >> 5); } } }

// ARM side of the emulator test: system calls are SVCs answered by run.c

#include "../src/plat_api.h"
#define STUB(n, k) __asm__(".text\n.align 2\n.arm\n.global " #n "\n.type " #n ",%function\n" #n ":\n svc #" #k "\n bx lr\n")
STUB(p_open, 1); STUB(p_read, 2); STUB(p_write, 3); STUB(p_size, 4); STUB(p_close, 5); STUB(p_remove, 6); STUB(p_rename, 7); STUB(p_mkdir, 8); STUB(p_stat, 9); STUB(p_list, 10); STUB(p_exit, 11);
STUB(plat_us, 20); STUB(e_sleep, 21); STUB(e_present, 22); STUB(plat_buttons, 23); STUB(plat_log, 24); STUB(t_opt, 25); STUB(e_pcm, 27);
void plat_date(char *o, int cap) { const char *s = "23.12.2026 20:15"; while (cap-- > 1 && *s) *o++ = *s++; *o = 0; } void t_round(int n) {}
int plat_quit(void) { return 0; } const volatile unsigned char *plat_key_counts(void) { return 0; } int t_opt(int k); void snd_lock(void) {} void snd_unlock(void) {} void plat_snd_wait(void) {}
static int s_rr; void p_read_start(int h, int pos, void *b, int n) { s_rr = p_read(h, pos, b, n); } int p_read_wait(void) { return s_rr; } int p_read_ready(void) { return 1; }
void e_present(const unsigned short *, int, int, int); void e_sleep(unsigned); void e_pcm(short *, int); static void sound(void) { static short b[512]; static unsigned long long n; unsigned long long t = plat_us(); while (n < t) { snd_render(b, 256); e_pcm(b, 1024); n += 11610; } }
void plat_present(const unsigned short *p, int w, int h, int st) { static unsigned scr[320 * 240]; sound(); gt_show(scr, 1280, 32, 320, 240, p, w, h, st); e_present(p, w, h, st); } void plat_sleep_us(unsigned u) { e_sleep(u); sound(); }
static unsigned s_top = 0x1f000000; void *p_alloc(unsigned n) { unsigned p = s_top; s_top += (n + 4 + 15) & ~15; *(unsigned *)p = n; return (void *)(p + 8); } void p_free(void *p) { unsigned a = (unsigned)p - 8, n = *(unsigned *)a; if (a + ((n + 4 + 15) & ~15) == s_top) s_top = a; }
#ifndef PHONEMEM
void *memcpy(void *d, const void *s, unsigned n) { unsigned char *a = d; const unsigned char *b = s; if (!(((unsigned)a | (unsigned)b) & 3)) { for (; n >= 4; n -= 4, a += 4, b += 4) *(unsigned *)a = *(unsigned *)b; } while (n--) { *a++ = *b++; __asm__(""); } return d; }
void *memmove(void *d, const void *s, unsigned n) { unsigned char *a = d; const unsigned char *b = s; if (a <= b || a >= b + n) return memcpy(d, s, n); while (n--) { a[n] = b[n]; __asm__(""); } return d; }
void *memset(void *d, int c, unsigned n) { unsigned char *a = d; unsigned w = (c & 255) * 0x01010101u; while (n && ((unsigned)a & 3)) { *a++ = c; n--; __asm__(""); } for (; n >= 4; n -= 4, a += 4) { *(unsigned *)a = w; __asm__(""); } while (n--) { *a++ = c; __asm__(""); } return d; }
int memcmp(const void *a, const void *b, unsigned n) { const unsigned char *p = a, *q = b; for (; n; n--, p++, q++) if (*p != *q) return *p - *q; return 0; }
void __aeabi_memcpy(void *d, const void *s, unsigned n) { memcpy(d, s, n); } void __aeabi_memcpy4(void *d, const void *s, unsigned n) { memcpy(d, s, n); } void __aeabi_memcpy8(void *d, const void *s, unsigned n) { memcpy(d, s, n); }
void __aeabi_memset(void *d, unsigned n, int c) { memset(d, c, n); } void __aeabi_memset4(void *d, unsigned n, int c) { memset(d, c, n); } void __aeabi_memclr(void *d, unsigned n) { memset(d, 0, n); } void __aeabi_memclr4(void *d, unsigned n) { memset(d, 0, n); } void __aeabi_memclr8(void *d, unsigned n) { memset(d, 0, n); } void __aeabi_memmove(void *d, const void *s, unsigned n) { memmove(d, s, n); } void __aeabi_memmove4(void *d, const void *s, unsigned n) { memmove(d, s, n); }
#endif
#ifndef STUBONLY
int t_opt(int k); void t_main(void) { extern int g_optW, g_optH; g_optW = t_opt(0); g_optH = t_opt(1); { extern int g_optFilm, s_ditherOn; s_ditherOn = !t_opt(6); { extern int g_cull; extern int g_direct; g_cull = t_opt(5); g_direct = !t_opt(5); } g_optFilm = t_opt(2) == 1; } p_exit(gt_run("/d/track1.bin", "/d", 0)); }
#endif

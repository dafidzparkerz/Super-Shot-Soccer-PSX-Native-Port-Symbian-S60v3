/* The disc: seven .bin tracks of 2352 byte sectors, or all of them in one packed .cdz (cdz.h, music: cda.h), told apart by what is inside. Included by rt.c.
   Data of the packed one is read and unpacked at once, also where the .bin would be read in the background; its music is read in the background like the .bin's */
#include "cdz.h"
#include "cda.h"
enum { DTAB = 8192, MTAB = 8192 };
static NOSAVE Cdz s_cdz; static NOSAVE u32 s_dtab[DTAB]; static NOSAVE int s_mtab[MTAB], s_isCdz, s_musH; static NOSAVED int s_disc = -1; static NOSAVE struct { int pos, n; void *b; } s_dq;
NOSAVE unsigned s_dskUs, s_dskN, s_dskMax;                               /* time, bytes and longest read since the last line of the log */
#ifdef PHONE
#define DCLOCK (unsigned)plat_us()
#else
#define DCLOCK 0                                                         /* tests: asking for the time moves the clock on */
#endif
static int d_open(const char *p) { int h = p_open(p, 0), n; s_isCdz = 0; if (h < 0) return -1; n = cdz_tabsize(p_read, h); if (n < 0) return h;
	if (n > (int)sizeof s_dtab || cdz_open(&s_cdz, p_read, h, s_dtab) || (int)s_cdz.hd[12] != p_size(h)) { hle_log("disc: the packed file is damaged or not complete\n"); p_close(h); return -1; }
	n = s_cdz.hd[14]; s_mtab[0] = 0; if (n > 0 && (n > MTAB || p_read(h, s_cdz.hd[13], s_mtab, n * 4) != n * 4 || s_mtab[0] > 8)) { hle_log("disc: the music's table is damaged\n"); s_mtab[0] = 0; }
	s_musH = s_mtab[0] ? p_open(p, 0) : -1; s_isCdz = 1; hle_log("disc: packed, %d sectors, %d tracks of music\n", s_cdz.nsec, s_mtab[0]); return h; }
int d_read(int pos, void *b, int n) { unsigned t; int r; if (!s_isCdz) return p_read(s_disc, pos, b, n); t = DCLOCK; r = cdz_read(&s_cdz, pos, b, n); t = DCLOCK - t; s_dskUs += t; if (t > s_dskMax) s_dskMax = t; s_dskN += n; return r; }
void d_read_start(int pos, void *b, int n) { if (s_isCdz) { s_dq.pos = pos; s_dq.b = b; s_dq.n = n; } else p_read_start(s_disc, pos, b, n); }
int d_read_ready(void) { return s_isCdz || p_read_ready(); }
int d_packed(void) { return s_isCdz; }
int d_read_wait(void) { return s_isCdz ? d_read(s_dq.pos, s_dq.b, s_dq.n) : p_read_wait(); }
/* music of the packed disc. Sectors of track t (2 ...), -1: no such track */
static int m_secs(int t) { return t >= 2 && t - 2 < s_mtab[0] && s_musH >= 0 ? s_mtab[t * 2 - 3] : -1; }
static NOSAVE u8 s_min[CDA_MAX + 16]; static NOSAVE int s_mn;
/* starts to read the block with sector at; how many sectors from there on it holds */
static int m_start(int t, int at) { int f = s_mtab[t * 2 - 2], b = (at + 2) / CDA_SEC, *o = s_mtab + 1 + 2 * s_mtab[0]; s_mn = f < 0 ? 0 : o[f + b + 1] - o[f + b]; if (s_mn < 0 || s_mn > CDA_MAX) s_mn = -1; else if (s_mn) p_read_start(s_musH, o[f + b], s_min, s_mn); return CDA_SEC - (at + 2) % CDA_SEC; }
/* the block is there: frames of 22050 Hz, from sector at on; 0: error */
static const short *m_done(int at) { static NOSAVE short o[CDA_FR * 2]; int n = s_mn; if (n < 0 || (n && p_read_wait() != n)) return 0; memset(s_min + n, 0, 8); return cda_decode(s_min, n, o) ? 0 : o + (at + 2) % CDA_SEC * 588; }

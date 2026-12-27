/* What the game needs from the phone (symbian/) or the test program (pc/) */
#ifndef PLAT_API_H
#define PLAT_API_H
#ifdef __cplusplus
extern "C" {
#endif
unsigned long long plat_us(void);                 /* running clock */
void plat_sleep_us(unsigned us);
void plat_present(const unsigned short *px, int w, int h, int stride); /* picture ready, PS1 colours (xBGR 1555) */
unsigned plat_buttons(void);                      /* PS1 pad bits, 1 = pressed (PAD_*) */
const volatile unsigned char *plat_key_counts(void); /* 16 counters of presses and 16 of releases, one per PAD_ bit, only ever changed by the phone's key code; 0: none */
void plat_log(const char *s);
int plat_quit(void);                              /* 1: leave the game */
void gt_show(void *dst, int pitch, int bits, int W, int H, const unsigned short *px, int w, int h, int stride);
int gt_run(const char *disc, const char *carddir, int mhz_unused); /* the game: the disc image (2352 byte sectors) and the folder for card1.mcr */
void snd_render(short *out, int frames);          /* called by the sound thread: 22050 Hz stereo, frames a multiple of 32 */
void snd_lock(void); void snd_unlock(void);
void hle_log(const char *f, ...);
/* files */
int p_open(const char *path, int mode);           /* 0 read, 1 write new, 2 read + write; < 0 = failed */
int p_read(int h, int pos, void *b, int n); int p_write(int h, int pos, const void *b, int n);
void p_read_start(int h, int pos, void *b, int n); int p_read_wait(void); int p_read_ready(void);   /* the same in the background, one at a time */
int p_size(int h); void p_close(int h);
int p_stat(const char *path, int *size);          /* 0 nothing there, 1 a file, 2 a folder */
int p_mkdir(const char *path); int p_remove(const char *path); int p_rename(const char *a, const char *b);
void plat_date(char *o, int cap);
void p_exit(int code);
/* between our own files */
void gte_start(void); void gpu_init(void); void gpu_vblank(void); void spu_sync(void); void spu_init(void);
int xa_room(void); void xa_sector(const unsigned char *raw); void xa_start(int prefill); void xa_stop(void); int disc_read(int lba, unsigned char *raw);
void hle_poll(void);
#ifdef __cplusplus
}
#endif
enum { PAD_SELECT=1, PAD_L3=2, PAD_R3=4, PAD_START=8, PAD_UP=0x10, PAD_RIGHT=0x20, PAD_DOWN=0x40, PAD_LEFT=0x80,
       PAD_L2=0x100, PAD_R2=0x200, PAD_L1=0x400, PAD_R1=0x800, PAD_TRI=0x1000, PAD_CIR=0x2000, PAD_X=0x4000, PAD_SQR=0x8000,
       PAD_STATE=0x10000,
       PAD_MAC1=0x20000, PAD_MAC2=0x40000, PAD_MAC3=0x80000, PAD_MACS=0xe0000 };                       /* no button of the console: the save state window */
#endif

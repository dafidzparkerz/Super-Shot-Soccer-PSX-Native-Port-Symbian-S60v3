#ifndef STATE_H
#define STATE_H
enum { TW = 64, TH = 48, SLOTS = 3 };
typedef struct { unsigned magic, where, code, map, w, h, len, check; char date[20]; unsigned short thumb[TW * TH]; unsigned pad[3]; } StHead;
int state_head(int slot, StHead *h); int state_save(int slot, const unsigned short *thumb, int map); int state_load(int slot);      /* 0 good, -1 the card, -2 empty or damaged, -4 another version */
unsigned state_sums(unsigned *o);                 /* tests: a sum for each part */
/* parts of the state, see hle.c, gpu.c. NOSAVE: not part of it. RAW: never holds an address */
#define NOSAVE __attribute__((section(".bss.ns")))
#define NOSAVED __attribute__((section(".data.ns")))
#define RAW __attribute__((section(".bss.raw")))
void hle_idle(void);                              /* nothing is on its way from the disc any more */
void hle_away(int begin);                         /* the clock stands still between hle_away(1) and hle_away(0) */
unsigned long long hle_now(void); void hle_setNow(unsigned long long t);
void hle_unload(void);                            /* the variables of all screens and maps as they were at the start */
int hle_part(int k, char **a, char **b);          /* the variables of the loaded screen (0, 1: values and zeros) and map (2, 3) */
void hle_reload(void);                            /* the copies of the first values made anew */
void hle_code(char **a, char **b);
int hle_cardBusy(void);
void gpu_forget(void); void gpu_restored(void);
const unsigned short *gpu_last(int *w, int *h, int *stride);      /* the picture on the screen */
extern volatile int g_popup, g_touch, g_stateKey;
#endif

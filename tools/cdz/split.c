/* split IN.bin DIR: finds the kind of every sector and keeps each content once -> DIR/{map,pal,data,voice,raw} */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include "cdecc.h"
typedef unsigned char u8; typedef unsigned u32;
static u8 *d; static u32 *map; static int n, npal; static u8 pal[4096][12];
typedef struct { int size, n, *tab; const u8 **at; FILE *f; } Pool;
static void pool(Pool *p, int size, const char *dir, const char *nm) { char b[512]; p->size = size; p->n = 0; p->tab = calloc(1 << 20, 4); p->at = malloc(n * sizeof *p->at); snprintf(b, 512, "%s/%s", dir, nm); if (!(p->f = fopen(b, "wb"))) exit(1); }
static int put(Pool *p, const u8 *s) { unsigned long long h = 14695981039346656037ull; int i, k; for (i = 0; i < p->size; i++) h = (h ^ s[i]) * 1099511628211ull; for (k = (h ^ h >> 32) & 0xfffff; (i = p->tab[k]); k = (k + 1) & 0xfffff) if (!memcmp(p->at[i - 1], s, p->size)) return i - 1; p->at[p->n] = s; p->tab[k] = ++p->n; fwrite(s, 1, p->size, p->f); return p->n - 1; }
static int cmp(const void *a, const void *b) { int x = *(int *)a, y = *(int *)b, i = d[x * 2352 + 16] << 8 | d[x * 2352 + 17], j = d[y * 2352 + 16] << 8 | d[y * 2352 + 17]; return i != j ? i - j : x - y; }
int main(int c, char **v) { struct stat st; int f = open(v[1], O_RDONLY), i, k, *vo, nv = 0, cnt[5] = {0}; Pool D, V, R; char b[512]; FILE *o; u8 *kind; (void)c;
	fstat(f, &st); n = st.st_size / 2352; if (st.st_size % 2352) return puts("not 2352 byte sectors"), 1; d = mmap(0, st.st_size, PROT_READ, MAP_PRIVATE, f, 0);
	map = malloc(n * 4); vo = malloc(n * 4); kind = malloc(n); ecc_init(); pool(&D, 2048, v[2], "data"); pool(&V, 2324, v[2], "voice"); pool(&R, 2352, v[2], "raw");
	for (i = 0; i < n; i++) { const u8 *s = d + i * 2352; u8 t[2352]; int a = i + 150, try[3], m = 0, no = 0; u8 e[12] = {0};
#define BCD(x) (u8)((x) / 10 << 4 | (x) % 10)
		if (s[18] & 32) { try[m++] = 2; try[m++] = 3; } else try[m++] = 1;
		for (k = 0; k < m; k++) { memcpy(t, s, 2352); memset(t, 0, 12); memset(t + 1, 255, 10); t[12] = BCD(a / 4500); t[13] = BCD(a / 75 % 60); t[14] = BCD(a % 75); t[15] = 2; sum_put(t, try[k]); if (!memcmp(t, s, 2352)) break; }
		kind[i] = k < m ? try[k] : 4; cnt[kind[i]]++; e[0] = kind[i]; if (e[0] < 4) memcpy(e + 1, s + 16, 8);
		for (k = 0; k < npal && memcmp(pal[k], e, 12); k++) ; if (k == npal) { if (npal == 4096) return puts("palette full"), 1; memcpy(pal[npal++], e, 12); }
		if (e[0] == 1) no = put(&D, s + 24); else if (e[0] == 4) no = put(&R, s); else vo[nv++] = i;
		map[i] = (u32)k << 20 | no; }
	qsort(vo, nv, 4, cmp); for (i = 0; i < nv; i++) map[vo[i]] |= put(&V, d + vo[i] * 2352 + 24);      /* one channel after the other */
	fclose(D.f); fclose(V.f); fclose(R.f); snprintf(b, 512, "%s/map", v[2]); o = fopen(b, "wb"); fwrite(map, 4, n, o); fclose(o); snprintf(b, 512, "%s/pal", v[2]); o = fopen(b, "wb"); fwrite(pal, 12, npal, o); fclose(o);
	printf("%d sectors: %d data, %d+%d voice, %d raw; kept once: %d data, %d voice, %d raw; palette %d\n", n, cnt[1], cnt[2], cnt[3], cnt[4], D.n, V.n, R.n, npal); return 0; }

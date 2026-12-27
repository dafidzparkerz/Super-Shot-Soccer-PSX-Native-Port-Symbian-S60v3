/* cdz test FILE.cdz TRACK1.bin [PART PARTS]   every sector equal to the original, checksums included
 * cdz rand FILE.cdz TRACK1.bin N              N reads at random places and lengths
 * cdz out FILE.cdz TRACK1.bin [TRACK2.bin]    makes the original files again
 * cdz time FILE.cdz                           reads the whole disc in order */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>
#include <sys/stat.h>
#include "cdecc.h"
#include "../../src/cdz.h"
static Cdz z; static int rd(int h, int p, void *b, int n) { return pread(h, b, n, p); }
int main(int c, char **v) { int h, i, k, a = 0, b, f; unsigned char s[2352], t[2352]; if (c < 3) return 2; ecc_init(); h = open(v[2], O_RDONLY); i = cdz_tabsize(rd, h); if (i < 0 || cdz_open(&z, rd, h, malloc(i))) return puts("bad file"), 1;
	b = z.nsec; if (*v[1] == 't' && v[1][1] == 'i') { clock_t q = clock(); for (i = 0; i < b; i++) if (cdz_sector(&z, i, s) < 0) return printf("error at %d\n", i), 1; printf("tables %d bytes, struct %d; %d blocks unpacked, %.2f s\n", cdz_tabsize(rd, h), (int)sizeof z, z.unpacked, (clock() - q) / (double)CLOCKS_PER_SEC); return 0; }
	if (*v[1] == 'o') { FILE *o = fopen(v[3], "wbx"); if (!o) return puts("exists already"), 1; for (i = 0; i < b; i++) { if ((k = cdz_sector(&z, i, s)) < 0) return 1; sum_put(s, k); fwrite(s, 1, 2352, o); } fclose(o); if (c > 4 && (o = fopen(v[4], "wbx"))) { memset(s, 0, 2352); for (i = 0; i < z.silent; i++) fwrite(s, 1, 2352, o); fclose(o); } return 0; }
	f = open(v[3], O_RDONLY); { struct stat st; fstat(f, &st); if (st.st_size != (off_t)b * 2352) return puts("other size"), 1; }
	if (*v[1] == 'r') { static unsigned char x[70000], y[70000]; int m = atoi(v[4]); srand(7); for (i = 0; i < m; i++) { long p = ((long)rand() << 12 ^ rand()) % ((long)b * 2352); int n = 1 + rand() % 60000, g, r, j; if (i & 1) p -= p % 2352, n = 2352 * (1 + rand() % 25); g = cdz_read(&z, p, x, n); r = pread(f, y, n, p); if (g != r) return printf("length %d %d at %ld\n", g, r, p), 1;
			for (j = 0; j < g; j++) if (x[j] != y[j]) { long q = p + j; int in = q % 2352; unsigned char w[24]; pread(f, w, 24, q - in); if (in < (w[18] & 32 ? 2348 : 2072) || x[j]) return printf("differs at %ld\n", q), 1; } } printf("%d random reads equal\n", m); return 0; }
	if (c > 5) { a = (long)b * atoi(v[4]) / atoi(v[5]); b = (long)b * (atoi(v[4]) + 1) / atoi(v[5]); }
	for (i = a; i < b; i++) { if ((k = cdz_sector(&z, i, s)) < 0) return printf("error at %d\n", i), 1; sum_put(s, k); if (pread(f, t, 2352, i * 2352L) != 2352 || memcmp(s, t, 2352)) return printf("sector %d differs\n", i), 1; } printf("sectors %d-%d equal\n", a, b - 1); return 0; }

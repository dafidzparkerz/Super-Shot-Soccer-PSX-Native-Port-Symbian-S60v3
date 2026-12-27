/* Checksums of mode 2 sectors */
static unsigned edcT[256]; static unsigned char eF[256], eB[256];
static void ecc_init(void) { int i, k; for (i = 0; i < 256; i++) { unsigned e = i, j = i << 1 ^ (i & 128 ? 0x11d : 0); eF[i] = j; eB[(i ^ j) & 255] = i; for (k = 0; k < 8; k++) e = e >> 1 ^ (e & 1 ? 0xd8018001 : 0); edcT[i] = e; } }
static void edc_put(unsigned char *s, int a, int n) { unsigned e = 0; int i; for (i = 0; i < n; i++) e = e >> 8 ^ edcT[(e ^ s[a + i]) & 255]; for (i = 0; i < 4; i++) s[a + n + i] = e >> i * 8; }
static void ecc_blk(const unsigned char *s, int maj, int min, int mul, int inc, unsigned char *d) { int size = maj * min, i, j; for (i = 0; i < maj; i++) { int x = (i >> 1) * mul + (i & 1); unsigned char a = 0, b = 0; for (j = 0; j < min; j++) { unsigned char t = s[x]; x += inc; if (x >= size) x -= size; a ^= t; b ^= t; a = eF[a]; } a = eB[eF[a] ^ b]; d[i] = a; d[i + maj] = a ^ b; } }
static void ecc_put(unsigned char *s) { unsigned char h[4]; memcpy(h, s + 12, 4); memset(s + 12, 0, 4); ecc_blk(s + 12, 86, 24, 2, 86, s + 2076); ecc_blk(s + 12, 52, 43, 86, 88, s + 2248); memcpy(s + 12, h, 4); }
/* makes the end of a sector of this kind */
static void sum_put(unsigned char *s, int kind) { if (kind == 1) { edc_put(s, 16, 2056); ecc_put(s); } else if (kind == 2) edc_put(s, 16, 2332); else if (kind == 3) memset(s + 2348, 0, 4); }

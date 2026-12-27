/* The phone's ARM code in Unicorn, with an ARM11 time estimate.  run <elf> <data dir> <script> <out dir> [from picture] [to picture]
   Cost: 1 cycle per instruction + a stall per load from a 16 KB / 4 way data cache miss. */
#include <unicorn/unicorn.h>
#include <elf.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <dirent.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/wait.h>
typedef uint32_t u32; typedef uint8_t u8; typedef uint16_t u16;
#ifndef B0
#define B0 0x10000000u
#endif
#define SZ 0x11000000u
#define CS 0x1000000
#define G(a) ((void *)(gm + ((u32)(a) - B0)))
static u8 *gm; static uc_engine *uc; static FILE *ft[64]; static char *root, *out; static Elf32_Sym *sy; static char *st; static int ns;
static struct { int t; unsigned b; char shot[32]; int end; } ev[4096]; static int nev, cur; static unsigned btn; static unsigned long long now; static char want[32]; static int pics, from = 1 << 30, to = 1 << 30, on;
static int go[32][8], ngo; static u32 envsym; static u32 nosym; static int W = 320, H = 240; static u32 *ins, *mis; static long tins, tmis; static double mhz = 600, stall = 100;
static u32 reg(int r) { u32 v; uc_reg_read(uc, r <= 12 ? UC_ARM_REG_R0 + r : r == 13 ? UC_ARM_REG_SP : r == 14 ? UC_ARM_REG_LR : UC_ARM_REG_PC, &v); return v; }
static void stackUse(void) { static unsigned b[0x100000 / 4]; int i; uc_mem_read(uc, 0x10000000 + 0x0f000000 - 0x100000, b, sizeof b); for (i = 0; i < 0x40000 && !b[i]; i++) ; printf("stack used: %d bytes\n", 0x100000 - 0x1000 - i * 4); }
static void wreg(int r, u32 v) { uc_reg_write(uc, UC_ARM_REG_R0 + r, &v); }
static int cmp(const void *a, const void *b) { u32 x = ((Elf32_Sym *)a)->st_value, y = ((Elf32_Sym *)b)->st_value; return x < y ? -1 : x > y; }
static int fidx(u32 a) { int l = 0, h = ns - 1; while (l < h) { int m = (l + h + 1) / 2; if (sy[m].st_value <= a) l = m; else h = m - 1; } return l; }
static void die(const char *m) { u32 sp = reg(13), i, n; printf("STOP: %s\n pc %s+%x lr %s\n", m, st + sy[fidx(reg(15))].st_name, reg(15) - sy[fidx(reg(15))].st_value, st + sy[fidx(reg(14))].st_name); for (i = 0; i < 13; i++) printf(" r%d=%x", i, reg(i)); puts(""); for (i = n = 0; i < 900 && n < 16; i++) { u32 v = *(u32 *)G(sp + i * 4); if (v > B0 && v < sy[ns - 1].st_value) { printf("  %s\n", st + sy[fidx(v)].st_name); n++; } } fflush(stdout); exit(2); }
/* FORKS=file FORKAT=blank: at that moment one copy of the emulator for every line "name map x word z", four at a time; each jumps to its place and writes <out>/name.txt */
static int forkAt, fromVb, nPic; static void forks(void) { FILE *f = fopen(getenv("FORKS"), "r"); char l[200], n[60], p[300]; int k = 0, st; int m, x, z; unsigned w; int d0 = to - from, off = getenv("OFF") ? atoi(getenv("OFF")) : 150; fflush(stdout);
	while (fgets(l, 200, f)) { if (sscanf(l, "%59s %d %d %u %d", n, &m, &x, &w, &z) != 5) continue; if (k == 4) { wait(&st); k--; } k++; if (fork()) continue;
		snprintf(p, 300, "%s/%s.txt", out, n); freopen(p, "w", stdout); snprintf(p, 300, "%s/%s", out, n); mkdir(p, 0755); out = strdup(p); memmove(go + 1, go, sizeof go - sizeof *go); ngo++; go[0][0] = 1; go[0][1] = 0; go[0][2] = m; go[0][3] = x; go[0][4] = w; go[0][5] = z; if (d0 > 0) { fromVb = now / 16718 + off; nPic = d0; from = 1 << 30; } fclose(f);
		for (k = 0; k < (int)(sizeof ft / sizeof *ft); k++) if (ft[k]) { long at = ftell(ft[k]); snprintf(p, 300, "/proc/self/fd/%d", fileno(ft[k])); ft[k] = fopen(p, "rb"); fseek(ft[k], at, 0); }   /* an own place in the file */
		return; }
	while (wait(&st) > 0) ; exit(0); }
static unsigned ramsym; static int poked;       /* POKE="blank addr=value ...": hexadecimal, into the console's memory; h before the value: 16 bits */
static void poke(int vb) { static char *p; char *q; if (poked) return; if (!p) { p = getenv("POKE"); if (!p) { poked = 1; return; } } if (vb < atoi(p)) return; poked = 1; for (q = strchr(p, ' '); q; q = strchr(q, ' ')) { unsigned a = strtoul(++q, &q, 16) & 0x1fffff, v; int h = q[1] == 'h'; v = strtoul(q + 1 + h, &q, 16); if (h) *(unsigned short *)G(ramsym + a) = v; else *(unsigned *)G(ramsym + a) = v; } printf("poked at %d\n", vb); }
static u32 nosym; static void step(void) { int vb = now / 16718; if (nosym && nPic) *(u32 *)G(nosym) = fromVb && vb < fromVb - 12; poke(vb); if (forkAt && vb >= forkAt) { forkAt = 0; forks(); } if (fromVb && vb >= fromVb) { fromVb = 0; from = pics + 4; to = from + nPic; } while (cur < nev && ev[cur].t <= vb) { if (ev[cur].end) { stackUse(); printf("end: %d pictures\n", pics); exit(0); } if (ev[cur].shot[0]) strcpy(want, ev[cur].shot); else btn = ev[cur].b; cur++; } }
static void path(char *o, u32 a) { char *s = G(a); if (strncmp(s, "/d", 2)) { printf("relative name refused, as on the phone: %s\n", s); sprintf(o, "/nonexistent/%s", s); return; } sprintf(o, "%s/%s", root, s + 2); }
static u32 tag[128][4]; static u8 rr[128]; static uc_hook hb, hm; static int restart;
static u32 tlb[32][2]; static u8 tlr[32]; static long tmd, tmc, nst; static u32 *tmi; static int tlbm(u32 a) { u32 p = a >> 12, s = p & 31; if (tlb[s][0] == p || tlb[s][1] == p) return 0; tlb[s][tlr[s]++ & 1] = p; return 1; }      /* 64 entries, 2 ways, code and data */
static u32 *imi, *wmi, itag[128][4]; static u8 irr[128]; static long timi, twmi;
/* TREE=1: instructions of every function with all it calls, by a shadow stack; who called it */
static int fidx(u32 a); static int tree; static struct { int f; u32 sp, lr; } ss[400]; static int sn; static double inc[60000]; static u32 calls[60000]; static struct { int f, by; double n; u32 c; } edge[8192];
static int edgeOf(int f, int by) { u32 h = (f * 31 + by * 7919) & 8191; while (edge[h].c && (edge[h].f != f || edge[h].by != by)) h = (h + 1) & 8191; edge[h].f = f; edge[h].by = by; if (!edge[h].c) edge[h].c = 1, edge[h].n = 0; return h; }
static void treeBlock(u32 a, u32 n) { u32 sp = reg(13); int i, f; while (sn && (sp > ss[sn - 1].sp || (sp == ss[sn - 1].sp && a == (ss[sn - 1].lr & ~1u)))) sn--; f = fidx(a); if (sy[f].st_value == a && sn < 399) { ss[sn].f = f; ss[sn].sp = sp; ss[sn].lr = reg(14); edge[edgeOf(f, sn ? ss[sn - 1].f : 0)].c++; sn++; calls[f]++; }
	for (i = 0; i < sn; i++) { int j; for (j = 0; j < i && ss[j].f != ss[i].f; j++) ; if (j == i) inc[ss[i].f] += n; if (i) edge[edgeOf(ss[i].f, ss[i - 1].f)].n += n; else edge[edgeOf(ss[0].f, 0)].n += n; } }
static void onblock(uc_engine *u, uint64_t a, uint32_t sz, void *d) { u32 l, k = (a - B0) >> 2; int i; ins[k] += sz >> 2; if (tree) treeBlock(a, sz >> 2); if (tlbm(a)) tmc++; for (l = a >> 5; l <= (a + sz - 1) >> 5; l++) { u32 s = l & 127; for (i = 0; i < 4 && itag[s][i] != l; i++) ; if (i == 4) { itag[s][irr[s]++ & 3] = l; imi[k]++; } } }
static void onmem(uc_engine *u, uc_mem_type t, uint64_t a, int sz, int64_t v, void *d) { u32 l = a >> 5, s = l & 127; int i; if (tlbm(a)) { tmd++; tmi[(reg(15) - B0) >> 2]++; } if (t == UC_MEM_WRITE) nst++; for (i = 0; i < 4; i++) if (tag[s][i] == l) return; if (t == UC_MEM_WRITE) { wmi[(reg(15) - B0) >> 2]++; return; } tag[s][rr[s]++ & 3] = l; { u32 pc = reg(15); mis[(pc - B0) >> 2]++; } }
static void report(void) {
	static double fi[60000], fm[60000], fc[60000], fw[60000]; double tc = 0, tw = 0; static int ord[60000]; int i, j, n = to - from; u32 lim = CS / 4; double ti = 0, tm = 0;
	for (u32 a = 0; a < lim; a++) if (ins[a] | mis[a] | imi[a] | wmi[a]) { int f = fidx(B0 + a * 4); fi[f] += ins[a]; fm[f] += mis[a]; fc[f] += imi[a]; fw[f] += wmi[a]; tc += imi[a]; tw += wmi[a]; }
	for (i = 0; i < ns; i++) { ord[i] = i; ti += fi[i]; tm += fm[i]; }
	printf("%d pictures: %.2f M instructions, %.0f misses each -> %.1f ms at %.0f MHz (E63 369 MHz: %.1f ms)\n", n, ti / n / 1e6, tm / n, (ti + tm * stall) / n / mhz / 1e3, mhz, (ti + tm * stall * 0.65) / n / 369e3);
	printf("code misses %.0f, writes past the cache %.0f of %.0f, page misses: data %.0f code %.0f\n", tc / n, tw / n, (double)nst / n, (double)tmd / n, (double)tmc / n);
	{ static double ft[60000]; for (u32 a = 0; a < lim; a++) if (tmi[a]) ft[fidx(B0 + a * 4)] += tmi[a]; printf("page misses:"); for (int q = 0; q < 14; q++) { int b = 0; for (i = 0; i < ns; i++) if (ft[i] > ft[b]) b = i; printf(" %s %.0f", st + sy[b].st_name, ft[b] / n); ft[b] = 0; } puts(""); }
	for (i = 0; i < 45; i++) { int b = i; for (j = i; j < ns; j++) if (fi[ord[j]] + fm[ord[j]] * stall > fi[ord[b]] + fm[ord[b]] * stall) b = j; j = ord[i]; ord[i] = ord[b]; ord[b] = j; j = ord[i]; printf("%6.2f ms  %7.0f ins %6.0f miss %6.0f code %6.0f wr  %s\n", (fi[j] + fm[j] * stall) / n / mhz / 1e3, fi[j] / n, fm[j] / n, fc[j] / n, fw[j] / n, st + sy[j].st_name); }
	if (getenv("HOT")) for (i = 0; i < ns; i++) if (!strcmp(st + sy[i].st_name, getenv("HOT"))) for (u32 a = (sy[i].st_value - B0) >> 2; a < (sy[i + 1].st_value - B0) >> 2; a++) if (ins[a]) printf("HOT %x %.0f\n", B0 + a * 4, (double)ins[a] / n);
	if (tree) for (i = 0; i < 90; i++) { int b = 0; for (j = 0; j < ns; j++) if (inc[j] > inc[b]) b = j; if (inc[b] <= 0) break; printf("TREE %8.0f ins %6.1f calls  %s <-", inc[b] / n, (double)calls[b] / n, st + sy[b].st_name); inc[b] = 0; for (j = 0; j < 8192; j++) if (edge[j].c && edge[j].f == b && edge[j].n > 2000 * n) printf(" %s(%.0f)", st + sy[edge[j].by].st_name, edge[j].n / n); puts(""); }
	fflush(stdout); }
static void svc(uc_engine *u, uint32_t no, void *d) {
	u32 k, a = reg(0), b = reg(1), c = reg(2), e = reg(3), r = 0; char p[600], q[600]; struct stat sb; int i; if (no != 2) die("exception"); k = *(u32 *)G(reg(15) - 4) & 0xffffff;
	switch (k) {
	case 1: path(p, a); for (i = 1; ft[i]; i++) ; ft[i] = fopen(p, b == 0 ? "rb" : b == 1 ? "wb+" : "rb+"); if (ft[i] && !stat(p, &sb) && S_ISDIR(sb.st_mode)) { fclose(ft[i]); ft[i] = 0; } r = ft[i] ? i : -1; break;
	case 2: fseek(ft[a], b, 0); r = fread(G(c), 1, e, ft[a]); break; case 3: fseek(ft[a], b, 0); r = fwrite(G(c), 1, e, ft[a]); break;
	case 4: fseek(ft[a], 0, 2); r = ftell(ft[a]); break; case 5: fclose(ft[a]); ft[a] = 0; break; case 6: path(p, a); r = remove(p); break; case 7: path(p, a); path(q, b); r = rename(p, q); break; case 8: path(p, a); r = mkdir(p, 0755); break;
	case 9: path(p, a); if (stat(p, &sb)) r = 0; else { r = S_ISDIR(sb.st_mode) ? 2 : 1; *(u32 *)G(b) = sb.st_size; } break;
	case 10: { DIR *D; struct dirent *x; char *o = G(b); int n = 0; path(p, a); D = opendir(p); if (D) { while ((x = readdir(D))) if (n + strlen(x->d_name) + 1 < c) { strcpy(o + n, x->d_name); n += strlen(x->d_name) + 1; } closedir(D); } r = n; break; }
	case 11: printf("exit %d after %d pictures\n", a, pics); fflush(stdout); exit(0);
	case 20: now += 3; if (now / 16718 != (now - 3) / 16718) step(); r = now; wreg(1, now >> 32); break; case 21: now += a; step(); break;
	case 22: if (nosym) { int near = 0, vb = now / 16718; for (i = cur; i < nev && ev[i].t <= vb + 10; i++) near |= ev[i].shot[0]; *(u32 *)G(nosym) = !near && !want[0] && !(from < 1 << 30 && !forkAt && pics + 3 >= from); } case 26: pics += k == 22; now += 1000; step(); if (!forkAt && pics == from) { memset(ins, 0, CS); memset(mis, 0, CS); memset(imi, 0, CS); memset(wmi, 0, CS); memset(tmi, 0, CS); tmd = tmc = nst = 0; on = 1; restart = 1; tree = getenv("TREE") != 0; } if (!forkAt && pics == to) { report(); stackUse(); exit(0); }
		if (want[0]) { FILE *f; int x, y; u16 *px = G(a); sprintf(p, "%s/%s.ppm", out, want); f = fopen(p, "wb"); fprintf(f, "P6\n%d %d\n255\n", b, c); for (y = 0; y < c; y++) for (x = 0; x < b; x++) { u32 v = px[y * e + x]; fputc((v & 31) << 3, f); fputc((v >> 5 & 31) << 3, f); fputc((v >> 10 & 31) << 3, f); } fclose(f); if (envsym) { u8 *q = G(envsym); int *w = (int *)q; printf("env: light %d fog %d power %d max %d near %d far %d shift %d intensity %d fogcolour %d %d %d tint %d %d %d f20 %d\n", q[0], q[1], q[2], q[3], w[3], w[4], w[5], w[6], q[28], q[29], q[30], q[40], q[41], q[42], w[8]); } printf("shot %s = picture %d\n", want, pics); want[0] = 0; } break;
	case 23: r = btn; break; case 24: fputs(G(a), stdout); break; case 25: if (a >= 16) r = go[(a - 16) >> 3 & 31][a & 7]; else if (a == 4) r = getenv("AUTO") != 0; else if (a == 5) r = getenv("OURS") != 0; else if (a == 6) r = getenv("PLAIN") != 0; else if (a == 7) r = getenv("CHEAT") ? atoi(getenv("CHEAT")) : 0; else r = a == 0 ? W : a == 1 ? H : a == 2 ? (getenv("LEV") ? strtol(getenv("LEV"), 0, 16) : 0) : (getenv("MODE") ? strtol(getenv("MODE"), 0, 16) : 0x400000); break; case 27: { static FILE *f; if (getenv("SND")) { if (!f) f = fopen(getenv("SND"), "wb"); fwrite(G(a), 1, b, f); } } break; default: die("svc?"); }
	wreg(0, r); if (restart) uc_emu_stop(uc); }
static bool bad(uc_engine *u, uc_mem_type t, uint64_t a, int s, int64_t v, void *d) { char m[60]; sprintf(m, "bad address %llx", (long long)a); die(m); return false; }
int main(int c, char **v) {
	FILE *f; u8 *e; long n; Elf32_Ehdr *eh; Elf32_Phdr *ph; Elf32_Shdr *sh; int i, k; uc_hook h; char l[128]; u32 x, pc; uc_err er; if (c < 5) return 1; root = v[2]; out = v[4]; if (getenv("FORKS")) forkAt = atoi(getenv("FORKAT")); if (getenv("FROMVB")) { fromVb = atoi(getenv("FROMVB")); nPic = atoi(getenv("NPIC")); } if (c > 6) { from = atoi(v[5]); to = atoi(v[6]); } if (getenv("W")) W = atoi(getenv("W")); if (getenv("H")) H = atoi(getenv("H"));
	f = fopen(v[3], "r"); while (fgets(l, sizeof l, f)) { char a[64] = "", b[32] = ""; int t; if (sscanf(l, "%d %63s %31s", &t, a, b) < 2) continue; if (strchr(a, ':')) { char *q = strchr(a, ':'); go[ngo][0] = a[0] == 's' ? 3 : a[0] == 'f' ? 4 : a[1] == 'o' ? 1 : 2; go[ngo][1] = t; for (i = 2; i < 6 && q; i++, q = strchr(q, ':')) go[ngo][i] = strtoul(++q, 0, 10); ngo++; continue; } ev[nev].t = t; if (!strcmp(a, "shot")) strcpy(ev[nev].shot, b); else if (!strcmp(a, "end")) ev[nev].end = 1; else ev[nev].b = strtoul(a, 0, 16); nev++; } fclose(f);
	f = fopen(v[1], "rb"); fseek(f, 0, 2); n = ftell(f); rewind(f); e = malloc(n); fread(e, 1, n, f); eh = (void *)e; ph = (void *)(e + eh->e_phoff); sh = (void *)(e + eh->e_shoff);
	gm = calloc(1, SZ); ins = calloc(1, CS); mis = calloc(1, CS); imi = calloc(1, CS); wmi = calloc(1, CS); tmi = calloc(1, CS); if (uc_open(UC_ARCH_ARM, UC_MODE_ARM, &uc)) return 3; uc_ctl_set_cpu_model(uc, UC_CPU_ARM_1136); uc_mem_map_ptr(uc, B0 ? B0 : 0x8000, B0 ? SZ : SZ - 0x8000, UC_PROT_ALL, B0 ? gm : gm + 0x8000);
	for (i = 0; i < eh->e_phnum; i++) if (ph[i].p_type == PT_LOAD) { memcpy(G(ph[i].p_vaddr), e + ph[i].p_offset, ph[i].p_filesz); if (!(ph[i].p_flags & PF_W)) uc_mem_protect(uc, ph[i].p_vaddr & ~0xfff, (ph[i].p_filesz + (ph[i].p_vaddr & 0xfff) + 0xfff) & ~0xfff, UC_PROT_READ | UC_PROT_EXEC); }
	for (i = 0; i < eh->e_shnum; i++) if (sh[i].sh_type == SHT_SYMTAB) { Elf32_Sym *s = (void *)(e + sh[i].sh_offset); int m = sh[i].sh_size / 16; st = (char *)e + sh[sh[i].sh_link].sh_offset; sy = malloc(m * 16); for (k = 0; k < m; k++) { if (!strcmp(st + s[k].st_name, "g_ram")) ramsym = s[k].st_value; if (!strcmp(st + s[k].st_name, "g_noDraw")) nosym = s[k].st_value; if (!strcmp(st + s[k].st_name, "g_WorldEnvRenderWork")) envsym = s[k].st_value; if (ELF32_ST_TYPE(s[k].st_info) == STT_FUNC && s[k].st_shndx) sy[ns++] = s[k]; } }
	qsort(sy, ns, sizeof *sy, cmp); uc_hook_add(uc, &h, UC_HOOK_INTR, svc, 0, 1, 0); uc_hook_add(uc, &h, UC_HOOK_MEM_INVALID, bad, 0, 1, 0);
	x = B0 + 0x0f000000 - 0x1000; uc_reg_write(uc, UC_ARM_REG_SP, &x); pc = eh->e_entry; setvbuf(stdout, 0, _IOLBF, 0);
	for (;;) { er = uc_emu_start(uc, pc, 0xffffffff, 0, 0); if (er && !restart) die(uc_strerror(er)); if (!restart) break; restart = 0; pc = reg(15); uc_hook_add(uc, &hb, UC_HOOK_BLOCK, onblock, 0, 1, 0); uc_hook_add(uc, &hm, UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, onmem, 0, 1, 0); uc_ctl_flush_tb(uc); }
	return 0; }

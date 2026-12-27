/* CDZ: a PlayStation disc in one packed file, readable at any sector without unpacking it first.
 * Little endian. Head (16 words): "CDZ1", sectors, palette entries, data blocks, voice blocks, raw sectors, offsets of
 * palette, map, data table, voice table, raw sectors; silent audio sectors after the data track; file size; music (cda.h): place of its table, words in it; 0.
 * Palette: 12 bytes each: kind, 8 bytes sub header, 3 spare.   Kind: 1 = 2048 bytes, 2 = 2324 bytes, 3 = 2324 without checksum, 4 = raw 2352.
 * Map: one word per sector (palette << 20 | number of its content), 1024 words a page; first the table of page offsets (pages + 1).
 * Same contents are kept once.  Block = 16 contents of 2048 or 14 of 2324; pages and blocks are raw deflate, or stored when that is not smaller. */
#ifndef CDZ_H
#define CDZ_H
#define CDZ_PAGES 4
#define CDZ_BLOCKS 6
#define CDZ_BSIZE 32768
typedef int (*CdzRead)(int h, int pos, void *b, int n);
typedef struct {
	CdzRead rd; int h, nsec, silent; unsigned hd[16]; unsigned char pal[4096][12];
	unsigned *tab[3];                 /* offsets: map pages, data blocks, voice blocks (memory given by the caller) */
	int pno[CDZ_PAGES], bno[CDZ_BLOCKS]; unsigned puse[CDZ_PAGES], buse[CDZ_BLOCKS], tick;
	unsigned page[CDZ_PAGES][1024]; unsigned char blk[CDZ_BLOCKS][CDZ_BSIZE]; unsigned char in[CDZ_BSIZE + 16];
	int unpacked;                     /* blocks unpacked so far, for the log */
} Cdz;
int cdz_tabsize(CdzRead rd, int h);                     /* bytes needed for the tables, < 0 = not a CDZ */
int cdz_open(Cdz *z, CdzRead rd, int h, void *tab);     /* 0 = good */
const unsigned char *cdz_sub(Cdz *z, int lba);        /* the sub header of a sector, 8 bytes; 0 = none */
int cdz_sector(Cdz *z, int lba, unsigned char *out);    /* 2352 bytes without checksums; returns the kind, < 0 = error */
int cdz_read(Cdz *z, int pos, void *b, int n);          /* like p_read on the .bin (checksums are 0); bytes read or -1 */
int cdz_inflate(const unsigned char *in, int n, unsigned char *out, int max); /* in needs 8 spare bytes; bytes made or -1 */
#endif

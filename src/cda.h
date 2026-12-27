/* The disc's music inside a .cdz (cdz.h), written by tools/cdz/cdaenc.c. Only every second frame is kept, those the mixer (spu.c, 22050 Hz) takes; they come back exactly.
 * Head of the .cdz: word 13 = place of the table, word 14 = its size in words.  Table: number of tracks (track 2 is the first), for each its sectors and the number of its first block
 * (or -1: silent), then the places of all blocks and the end of the last.
 * Block = CDA_SEC sectors, counted so that sector 150 (after the silence before each piece) starts one. No bytes = silence.
 * Bits from the top: 2 stereo (0 left right, 1 left side, 2 side right); each channel: 4 order, 4 shift, coefficients of 14, first samples of 17, then parts of 147 with 4 bits of Rice number. */
#ifndef CDA_H
#define CDA_H
#define CDA_SEC 8
#define CDA_FR (294 * CDA_SEC)
#define CDA_PART 147
#define CDA_ESC 24                                       /* so many zeros: 18 bits follow as they are */
#define CDA_MAX (CDA_FR * 4 + 64)
int cda_decode(const unsigned char *in, int n, short *out);   /* CDA_FR frames; in needs 8 spare bytes after n; 0 = good */
#endif

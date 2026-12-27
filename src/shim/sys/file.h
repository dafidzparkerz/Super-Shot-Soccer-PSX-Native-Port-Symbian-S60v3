#include <sys/types.h>
#ifndef SHIM_FILE_H
#define SHIM_FILE_H
#define FREAD 1
#define FWRITE 2
#define O_RDONLY FREAD
#define O_WRONLY FWRITE
#define O_RDWR (FREAD|FWRITE)
#define O_CREAT 0x200
#define O_NOWAIT 0x8000
#endif

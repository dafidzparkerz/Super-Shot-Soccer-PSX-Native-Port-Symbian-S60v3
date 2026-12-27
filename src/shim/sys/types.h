#ifndef SHIM_TYPES_H
#define SHIM_TYPES_H
typedef unsigned char u_char, u8; typedef unsigned short u_short, u16, ushort; typedef unsigned int u_int, u32; typedef unsigned long u_long;
typedef signed char s8; typedef short s16; typedef int s32; typedef long long s64; typedef unsigned long long u64;
#ifndef NULL
#define NULL 0
#endif
#ifndef SHIM_SIZE_T
#define SHIM_SIZE_T
typedef __SIZE_TYPE__ size_t;
#endif
#endif

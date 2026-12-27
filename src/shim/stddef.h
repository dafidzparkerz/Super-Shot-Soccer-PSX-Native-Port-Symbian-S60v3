#ifndef SHIM_STDDEF_H
#define SHIM_STDDEF_H
#include <sys/types.h>
#define offsetof(t, m) __builtin_offsetof(t, m)
#endif

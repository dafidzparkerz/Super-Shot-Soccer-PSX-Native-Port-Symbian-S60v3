#ifndef SHIM_STDARG_H
#define SHIM_STDARG_H
typedef char *va_list;                              /* the game hands it on as a pointer to the arguments, one word each */
#define va_start(ap, x) do { __builtin_va_list t__; __builtin_va_start(t__, x); (ap) = *(char **)&t__; } while (0)
#define va_arg(ap, t) (*(t *)(((ap) += 4) - 4))
#define va_end(ap) ((void)0)
#endif

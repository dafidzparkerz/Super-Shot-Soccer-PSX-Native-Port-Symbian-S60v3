#include <sys/types.h>
#define gte_nop() ((void)0)
#define gte_ldlzc(v) GTE_D30((unsigned)(v))
#define gte_stlzc(p) (*(unsigned *)(p) = GTE_RD31())
#define gte_ldv0(p) do { GTE_D0(((gte_w *)(p))[0]); GTE_D1(((gte_w *)(p))[1]); } while (0)

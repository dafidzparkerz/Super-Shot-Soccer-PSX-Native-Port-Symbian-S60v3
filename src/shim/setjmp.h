typedef int jmp_buf[12]; int setjmp(jmp_buf); void longjmp(jmp_buf, int);

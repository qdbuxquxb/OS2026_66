#include <stdio.h>
#include <ulib.h>

int zero;

int
main(void) {
    long value;
    // C division by zero is undefined. Test the RISC-V instruction itself.
    asm volatile("div %0, %1, %2" : "=r"(value) : "r"(1L), "r"((long)zero));
    cprintf("value is %ld.\n", value);
    return 0;
}

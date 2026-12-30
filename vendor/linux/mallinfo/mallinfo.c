/* libmallinfo.so for Linux programs on SDOS (LD_PRELOAD): mallinfo() counts in int, which overflows above
   2 GB. Chromium's memory statistics stop the browser when a sum is negative. Too large becomes INT_MAX. */
#include <limits.h>
struct Info { int arena, ordblks, smblks, hblks, hblkhd, usmblks, fsmblks, uordblks, fordblks, keepcost; };
extern struct Info __libc_mallinfo(void);      /* glibc before 2.34 */
__attribute__((visibility("default"))) struct Info mallinfo(void) {
    struct Info i = __libc_mallinfo();
    if (i.arena < 0) i.arena = INT_MAX;
    if (i.hblkhd < 0 || i.hblkhd > INT_MAX - i.arena) i.hblkhd = INT_MAX - i.arena;
    if (i.uordblks < 0) i.uordblks = INT_MAX;
    if (i.fordblks < 0) i.fordblks = INT_MAX;
    return i;
}

/* In place of the small program a Unity game starts with. That one only runs at 0x200000, where the
   kernel of SDOS is; all it does is call PlayerMain() of the UnityPlayer.so next to it. LINUX.BIN loads
   this file (/usr/lib/sdos/unity-player) instead and keeps the name of the game's program, so that
   $ORIGIN and /proc/self/exe still are the folder of the game. No start files: they would ask for the
   newest C library.

   Built with the host's compiler, see unity.sh. */
extern int PlayerMain(int n, char** v) __asm__("_Z10PlayerMainiPPc");
extern int old_start(int (*)(int, char**, char**), int, char**, void (*)(void), void (*)(void), void (*)(void), void*);
__asm__(".symver old_start,__libc_start_main@GLIBC_2.2.5");
static int run(int n, char** v, char** e) { (void)e; return PlayerMain(n, v); }
__attribute__((used)) static void begin(long* stack, void (*end)(void)) { old_start(run, (int)stack[0], (char**)(stack + 1), 0, 0, end, stack); }
__asm__(".globl _start\n_start: xor %ebp,%ebp\n mov %rsp,%rdi\n mov %rdx,%rsi\n and $-16,%rsp\n call begin\n hlt\n");
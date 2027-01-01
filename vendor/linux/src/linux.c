/* LINUX.BIN: runs unchanged x86_64 Linux programs on SDOS.

   No virtual machine: the program runs at full speed on the processor. Its SYSCALL
   instructions come back here (KernelApi.thread_set_syscall_handler) and are carried
   out by the same code that serves programs ported to SDOS (posix.c). This file adds
   what only a real Linux program needs: loading its ELF file and dynamic linker,
   the calls the C library of SDOS never makes, unix sockets, shared memory, and a
   folder that looks like the root of a Linux system. x11.h and wayland.h are the
   display servers such programs connect to; both draw into an SDOS window. */
#define SDOS_LINUX 1
#define _GNU_SOURCE
#include <stddef.h>
struct Open; struct Saved; struct kstat;
static void* lx_share(void* p); struct Shared; static int world_has(const struct Shared* s);
static struct World* W;                          /* what a program shares with those it starts */
static char lx_own[512];                         /* this program: starts others */
static void lx_path(char* path), lx_from(char* folder); static unsigned long lx_device(const char* path); static int lx_apart(const char* a, const char* b);
static int lx_native(const char* path), lx_ready(struct Open* o, int write);
static struct Saved* lx_keep(struct Saved* m); static unsigned long area_back(int shared); static void area_done(int shared, unsigned long top), lx_leave(int status);
static void lx_drop(struct Open* o), lx_stat(struct Open* o, struct kstat* k), lx_service(void);
static void lx_mode(struct kstat* k);
struct CpuFault; static void lx_fault(const struct CpuFault* f);
static int lx_call(long n, long a, long b, long c, long d, long e, long f, long* result);
static void lx_file_read(const struct Open* o, char* s, long n, long at), lx_file_wrote(const struct Open* o, const char* s, long n, long at), lx_file_cut(const char* path, long size), lx_file_gone(const char* path), lx_file_moved(const char* from, const char* to);
#define LX_READ(o, s, n, at) lx_file_read(o, s, n, at)
#define LX_WROTE(o, s, n, at) lx_file_wrote(o, s, n, at)
#define LX_CUT(p, size) lx_file_cut(p, size)
#define LX_GONE(p) lx_file_gone(p)
#define LX_MOVED(from, to) lx_file_moved(from, to)
#define LX_PATH(p) lx_path(p)
#define LX_FROM(p) lx_from(p)
#define LX_DEVICE(p) lx_device(p)
#define LX_APART(a, b) lx_apart(a, b)
#define LX_NATIVE(p) lx_native(p)
#define LX_LOADER(p) (lx_native(p) ? (p) : lx_own)
#define LX_SHELL 0
#define LX_KEEP(m) lx_keep(m)
#define LX_BACK(shared) area_back(shared)
#define LX_DONE(shared, note) area_done(shared, note)
#define LX_LEAVE(status) lx_leave(status)
#define LX_READY(o, w) do { int lx = lx_ready(o, w); if (lx >= 0) return lx; } while (0)
#define LX_DROP(o) lx_drop(o)
#define LX_SHARE(p) lx_share(p)
#define LX_HOMELESS(p) (!world_has((p)->home))
#define LX_STAT(o, k) lx_stat(o, k)
#define LX_MODE(k) lx_mode(k)
#define LX_FAULT(f) lx_fault(f)
#define LX_GIVE(x) ((x)->world = W)
#define LX_SERVICE() lx_service()
#define LX_CALL { long lx; if (lx_call(n, a, b, c, d, e, f, &lx)) return lx; }
#define LX_STATIC
struct Thread; static void own_signals(void), thread_born(struct Thread* t), thread_goes(struct Thread* t); static const volatile void* seats[256]; static unsigned seat(const void* tls) { unsigned long v = (unsigned long)tls; return (unsigned)(v >> 6 ^ v >> 12) & 255; }
#define LX_OWN() own_signals()
#define LX_SEAT(at) (seats[seat(self())] = (at))
#define LX_BORN(t) thread_born(t)
#define LX_GOES(t) thread_goes(t)
#include "posix.c"
#include <stdlib.h>
#include <sys/un.h>
#include <sys/timerfd.h>

/* Nothing here may use errno, stdio or other thread-local data of the C library:
   the thread pointer belongs to the Linux program. */
enum { F_MEM = 100, F_TIMER, F_SIGNAL, F_SOUND };
#define FIXED_LOW 0x400000UL                     /* unused by SDOS, see mem_window(): programs that cannot be moved */
#define FIXED_HIGH 0x7ff000UL
static char lx_root[256] = "/LINUX"; static size_t lx_root_size = 6;
static size_t lx_fixed;                          /* bytes in use from FIXED_LOW */
static int lx_trace; static char* const* lx_argv;

static char* put_text(char* q, const char* s) { while (*s) *q++ = *s++; *q = 0; return q; }
static char* put_number(char* q, unsigned long v) { char t[24]; int n = 0; do t[n++] = (char)('0' + v % 10); while (v /= 10); while (n) *q++ = t[--n]; *q = 0; return q; }
static char* put_hex(char* q, unsigned long v) { char t[20]; int n = 0; do t[n++] = "0123456789abcdef"[v & 15]; while (v >>= 4); while (n) *q++ = t[--n]; *q = 0; return q; }
static void say(const char* a, const char* b, const char* c) { api->print("LINUX: "); api->print(a); api->print(b); api->print(c); api->print("\n"); }

static int lib_place(char** q, unsigned long at);
/* With -w: the last 16 calls of each thread. */
static struct { void* who; long n, a, b, c, r; unsigned long ip, sp; } past[256][16]; static unsigned past_at[256];
static void past_report(const void* who) {
    char t[400]; for (unsigned j = 0; j < 256; j++) for (unsigned i = 0; i < 16; i++) {
        if (past[j][(past_at[j] + i) & 15].who != who) continue;
        char* q = put_text(t, "LINUX: before that "); q = put_number(q, (unsigned long)past[j][(past_at[j] + i) & 15].n); q = put_text(q, "("); q = put_hex(q, (unsigned long)past[j][(past_at[j] + i) & 15].a); q = put_text(q, ","); q = put_hex(q, (unsigned long)past[j][(past_at[j] + i) & 15].b); q = put_text(q, ","); q = put_hex(q, (unsigned long)past[j][(past_at[j] + i) & 15].c); q = put_text(q, ") = "); q = put_hex(q, (unsigned long)past[j][(past_at[j] + i) & 15].r); q = put_text(q, " stack "); q = put_hex(q, past[j][(past_at[j] + i) & 15].sp); q = put_text(q, " from"); (void)lib_place(&q, past[j][(past_at[j] + i) & 15].ip); put_text(q, "\n"); api->print(t);
    }
}
static void lx_fault(const struct CpuFault* f) {
    if (!lx_trace) return;
    char t[300], *q = put_text(t, "LINUX: fault "); q = put_number(q, f->vector); q = put_text(q, " error "); q = put_hex(q, f->error); q = put_text(q, " at "); q = put_hex(q, f->ip); q = put_text(q, " address "); q = put_hex(q, f->address);
    q = put_text(q, " stack "); q = put_hex(q, f->sp); q = put_text(q, " thread "); q = put_hex(q, (unsigned long)self()); q = put_text(q, " code");
    if (f->ip > 4096 && !(f->vector == 14 && f->address == f->ip)) for (int i = -16; i < 16; i++) { q = put_text(q, i ? " " : " > "); q = put_hex(q, ((const unsigned char*)f->ip)[i]); }
    put_text(q, "\n"); api->print(t);
    if (f->vector == 14 && f->address == f->ip && f->sp > 4096) {      /* a jump into nothing: what lies on the stack, and who called */
        const unsigned long* s = (const unsigned long*)f->sp; q = put_text(t, "LINUX: stack from -6:"); for (int i = -6; i < 12; i++) { q = put_text(q, " "); q = put_hex(q, s[i]); } put_text(q, "\n"); api->print(t);
        q = put_text(t, "LINUX: in"); for (int i = -6, k = 0; i < 400 && k < 16; i++) if (s[i] >= 0x1000000 && !(s[i] >> 40) && lib_place(&q, s[i])) { k++; if (q > t + 220) { put_text(q, "\n"); api->print(t); q = put_text(t, "LINUX: in"); } } put_text(q, "\n"); api->print(t);
        q = put_text(t, "LINUX: registers"); for (int i = 0; i < 15; i++) { q = put_text(q, " "); q = put_hex(q, f->regs[i]); } put_text(q, "\n"); api->print(t);
    }
    if (lx_trace >= 3) past_report(self());
    const unsigned long* b = (const unsigned long*)f->regs[8];                 /* rbp: programs with frame pointers */
    for (int i = 0; i < 40 && (unsigned long)b >= f->sp && (unsigned long)b < f->sp + 0x40000 && !((unsigned long)b & 7); i++) { q = put_text(t, "LINUX: call 0x"); q = put_hex(q, b[1]); put_text(q, "\n"); api->print(t); if (b[0] <= (unsigned long)b) break; b = (const unsigned long*)b[0]; }
}

/* ---- permissions ----------------------------------------------------------- */
/* FAT has none. Programs look whether what they set is there (Chromium with its private
   folder), so it is remembered until the program ends, by the number of the file. */
static struct { ino_t file; mode_t mode; } modes[256]; static unsigned modes_next;
static void lx_mode(struct kstat* k) { for (int i = 0; i < 256; i++) if (modes[i].file == k->st_ino) { k->st_mode = modes[i].mode & S_IFMT ? modes[i].mode : (k->st_mode & S_IFMT) | modes[i].mode; return; } }
static void set_mode(ino_t file, mode_t mode) {
    lock(); int at = -1; for (int i = 0; i < 256; i++) if (modes[i].file == file) at = i;
    if (at < 0) at = (int)(modes_next++ & 255);
    modes[at].mode = (mode & S_IFMT) == S_IFIFO ? mode : mode & 07777; modes[at].file = file; unlock();
}

/* ---- the root folder ---------------------------------------------------- */
static int there(const char* p) { return api->fs_is_file(p) || api->fs_is_dir(p); }
static int lx_native(const char* p) { return !strncasecmp(p, "/SDOS/", 6); }
/* "/etc/fstab" is /LINUX/etc/fstab if that exists, else the file of SDOS with this
   name, else (a new file) again below /LINUX if its folder is there. */
static const char* host_path(const char* p);
static void lx_path(char* p) {
    char t[512]; const char* host = host_path(p); if (host) { strcpy(t, host); strcpy(p, t); return; }
    if (!strncmp(p, "/dev/", 5) || lx_native(p) || !strcmp(p, "/etc/resolv.conf")) return;
    if (!strcmp(p, "/proc/self/exe")) { strcpy(p, self_path); return; }
    if (!strncmp(p, lx_root, lx_root_size) && (!p[lx_root_size] || p[lx_root_size] == '/')) return;
    if (strlen(p) + lx_root_size >= 500) return;
    strcpy(t, lx_root); if (p[1]) strcpy(t + lx_root_size, p);
    if (!there(t)) {
        if (there(p)) return;
        char* slash = strrchr(t, '/'); *slash = 0; int folder = api->fs_is_dir(t); *slash = '/'; if (!folder) return;
    }
    strcpy(p, t);
}
static const char* lx_link(const char* p) { return !strncmp(p, lx_root, lx_root_size) && (!p[lx_root_size] || p[lx_root_size] == '/') ? p[lx_root_size] ? p + lx_root_size : "/" : p; }

/* ---- shared memory (memfd_create) and timers ------------------------------ */
struct Mem { int refs, folder; volatile int lock; char *raw, *base; size_t size, room; struct Shared *by, *raw_by; };     /* by: who may free it */
/* One table for a program and all that it starts: they live in the same address space, and
   a program stays until its children are gone. */
struct World { unsigned long memory_told;
    volatile int lock; int trace, first; char root[256];                        /* first: the process that outlives the others */
    struct { struct Pipe* p; struct Open* o; } passing[64];                     /* descriptors on their way through a socket (SCM_RIGHTS) */
    struct { char name[100]; struct Mem* m; struct Shared* by; } shm[64];       /* /dev/shm and XDG_RUNTIME_DIR */
    struct { char name[110]; struct Open* o; struct Shared* by; } names[64];    /* sockets that others connect to */
    struct { int used, key, count, waiting; struct Shared* by; volatile int value[16]; } sems[32];      /* semget() */
    struct { int pid; unsigned real; int up, line_size, window; char name[16], line[480]; } live[64];                             /* the programs of this start, and the process of each */
    struct { struct { struct Open* o; struct Shared* by; int pid, up, fd; struct sockaddr_in at; } end[2]; } links[128];     /* TCP inside the tree, see /proc/sdos/tcp; one end: listens */
    struct { struct Shared* s; unsigned real; } owners[64];                      /* who runs: a program that crashes does not clean up */
    unsigned short port;                                                        /* the next one for bind() without a number */
    volatile int mem_lock; char mem_at[4][300]; struct MNode* mem_files; size_t mem_used;       /* memfolder.h */
    char fifos[8][120], fifo_read[8];                                                         /* mknod() */
    struct { int pid, group, session; } groups[128];                                          /* setpgid(), setsid() */
    struct Sound* sounds[32]; int mixers[16]; volatile int sound_lock, sound_by, sound_state; u32 sound_queued; unsigned long sound_last, sound_tried, sound_start, sound_sent;      /* sound.h; state: 1 driver, 2 none */
    struct Volume* volumes; int volume_count, host; unsigned volume_next; volatile int volumes_lock; unsigned long volumes_when;                      /* host.h */
    volatile int quit, closed, forced, desk; unsigned long empty_at, quit_at;                               /* LINUX -q, see quit_look(): 1 wanted, 2 under way */
    volatile int front;                                                                       /* the process whose window gets the keys, see keys_follow() */
};
static void w_lock(void) { while (__sync_lock_test_and_set(&W->lock, 1)) api->yield(); }
static void w_unlock(void) { __sync_lock_release(&W->lock); }
/* Memory that other programs may use: it must not go when this one ends. */
static void* lx_share(void* p) { if (p && W && api->mem_give && api->mem_give(p, W->first)) (void)api->mem_give(p, api->proc_getpid()); return p; }
static int world_has(const struct Shared* s) { if (!W || !api->mem_give) return 1; for (int i = 0; i < 64; i++) if (W->owners[i].s == s) return 1; return 0; }
static int may_free(const struct Shared* by) { return api->mem_give || by == S; }
struct Timer { unsigned long next, every; };
static struct { char* at; size_t size; struct Mem* m; } mapped[1024];       /* see mem_map() */
static struct Mem* mem_of(const struct Open* o) { struct Mem* m; memcpy(&m, o->path, sizeof(m)); return m; }
static void mem_drop(struct Mem* m) { if (m && !__sync_sub_and_fetch(&m->refs, 1)) { if (may_free(m->raw_by)) api->mem_free(m->raw); if (may_free(m->by)) api->mem_free(m); } }
static struct Open* mem_open(void) {
    struct Open* o = open_new(F_MEM, O_RDWR); struct Mem* m = lx_share(api->mem_alloc(sizeof(*m))); if (!o || !m) { api->mem_free(o); api->mem_free(m); return 0; }
    memset(m, 0, sizeof(*m)); m->refs = 1; m->by = m->raw_by = S; memcpy(o->path, &m, sizeof(m)); return o;
}
static void mem_lock(struct Mem* m) { while (__sync_lock_test_and_set(&m->lock, 1)) api->yield(); }
static void mem_unlock(struct Mem* m) { __sync_lock_release(&m->lock); }
static int mem_grow(struct Mem* m, size_t size, size_t spare) {      /* with mem_lock(): the memory moves */
    if (size > m->room) {
        size_t room = (size + spare + 4095) & ~4095UL; char* raw = lx_share(api->mem_alloc(room + 4096)); if (!raw && spare) { room = (size + 4095) & ~4095UL; raw = lx_share(api->mem_alloc(room + 4096)); } if (!raw) return -ENOMEM;
        for (int i = 0; i < 1024; i++) if (mapped[i].m == m) { api->mem_free(raw); return -ENOMEM; }     /* it cannot move any more */
        char* base = (char*)(((uintptr_t)raw + 4095) & ~4095UL); memset(base, 0, room); if (m->base) memcpy(base, m->base, m->size);
        if (may_free(m->raw_by)) api->mem_free(m->raw); m->raw_by = S; m->raw = raw; m->base = base; m->room = room;
    } else if (size < m->size) memset(m->base + size, 0, m->size - size);
    m->size = size; return 0;
}
static int mem_resize(struct Mem* m, size_t size) { mem_lock(m); int rc = mem_grow(m, size, 0); mem_unlock(m); return rc; }
static long mem_io_held(struct Mem* m, char* s, size_t n, off_t* at, int write) {
    if (write) { if ((size_t)*at + n > m->size) { int rc = mem_grow(m, (size_t)*at + n, m->room / 2); if (rc) return rc; } memcpy(m->base + *at, s, n); }
    else { if ((size_t)*at >= m->size) return 0; if (n > m->size - (size_t)*at) n = m->size - (size_t)*at; memcpy(s, m->base + *at, n); }
    *at += (off_t)n; return (long)n;
}
static long mem_io(struct Mem* m, char* s, size_t n, off_t* at, int write) { mem_lock(m); long r = mem_io_held(m, s, n, at, write); mem_unlock(m); return r; }
/* Programs may map the same memory more than once and tell the mappings apart by
   their addresses (Chromium does): only the first one is where the memory lies. */
static long mem_map_held(struct Mem* m, size_t size, off_t at) {
    if ((size_t)at >= m->room) return -EINVAL;
    char* to = m->base + at; int slot = -1, twice = 0; lock();
    for (int i = 0; i < 1024; i++) if (!mapped[i].m) { if (slot < 0) slot = i; } else if (mapped[i].at == to) twice = 1;
    if (slot < 0) { unlock(); return -ENOMEM; }
    if (twice && api->mem_reserve) {
        size_t all = (size + 4095) & ~4095UL; if (all > m->room - (size_t)at) all = m->room - (size_t)at; char* other = api->mem_reserve((size + 4095) & ~4095UL, 0);
        if (other && api->mem_alias(other, to, all)) { (void)api->mem_release(other, (size + 4095) & ~4095UL, MEM_RELEASE_ADDRESSES); other = 0; }
        if (other) to = other;
    }
    mapped[slot].at = to; mapped[slot].size = size; mapped[slot].m = m; (void)__sync_fetch_and_add(&m->refs, 1); unlock(); return (long)to;
}
static long mem_map(struct Mem* m, size_t size, off_t at) { mem_lock(m); long r = mem_map_held(m, size, at); mem_unlock(m); return r; }
static int shown(const char* at) { for (int i = 0; i < 1024; i++) if (mapped[i].m && at >= mapped[i].at && at < mapped[i].at + mapped[i].size) return 1; return 0; }      /* shared memory */
static int mem_unmap(char* at) {
    for (int i = 0; i < 1024; i++) if (mapped[i].m && mapped[i].at == at) { struct Mem* m = mapped[i].m; mapped[i].m = 0; if ((long)at >= 1L << 41) (void)api->mem_release(at, (mapped[i].size + 4095) & ~4095UL, MEM_RELEASE_ADDRESSES); mem_drop(m); return 1; }
    return 0;
}
/* Files in memory: /dev/shm (shm_open) and the folder XDG_RUNTIME_DIR, where programs
   make the memory they share with a display server; also files without a name. */
static int shm_folder(const char* p) { return p && ((!strncmp(p, "/dev/shm/", 9) && p[9]) || (!strncmp(p, "/run/user/0/", 12) && p[12])) && strlen(p) < sizeof(W->shm[0].name); }
static int shm_find(const char* p) { for (int i = 0; i < 64; i++) if (W->shm[i].m && !strcmp(W->shm[i].name, p)) return i; return -1; }
static int shm_open_locked(const char* p, int flags, struct Open** out) {
    int i = shm_find(p); if (i < 0 && !(flags & O_CREAT)) return -ENOENT;
    if (i >= 0 && (flags & O_CREAT) && (flags & O_EXCL)) return -EEXIST;
    struct Open* o = mem_open(); if (!o) return -ENOMEM;
    if (i >= 0) { struct Mem* m = mem_of(o); mem_drop(m); m = W->shm[i].m; (void)__sync_fetch_and_add(&m->refs, 1); memcpy(o->path, &m, sizeof(m)); if (flags & O_TRUNC) (void)mem_resize(m, 0); }
    else { for (i = 0; i < 64 && W->shm[i].m; i++); if (i == 64) { open_drop(o); return -ENOSPC; } strcpy(W->shm[i].name, p); W->shm[i].by = S; W->shm[i].m = mem_of(o); (void)__sync_fetch_and_add(&W->shm[i].m->refs, 1); }
    o->flags = flags & (O_ACCMODE | O_NONBLOCK | O_APPEND); *out = o; return 0;
}
static int shm_open_name(const char* p, int flags, struct Open** out) { w_lock(); int rc = shm_open_locked(p, flags, out); w_unlock(); return rc; }
static int shm_unlink_name(const char* p) { w_lock(); int i = shm_find(p); if (i >= 0) { mem_drop(W->shm[i].m); W->shm[i].m = 0; } w_unlock(); return i < 0 ? -ENOENT : 0; }
/* What a program that ends has made goes with it. */
static void fm_range(char* a, size_t size, int drop);
static void world_forget(struct Shared* s) {      /* with w_lock(): its memory is gone or goes */
    for (int i = 0; i < 64; i++) { if (!api->mem_give && W->shm[i].m && W->shm[i].by == s) W->shm[i].m = 0; if (W->names[i].by == s) W->names[i].o = 0; if (i < 32 && W->sems[i].by == s) W->sems[i].used = 0; if (W->owners[i].s == s) W->owners[i].s = 0; }
    for (int i = 0; i < 128; i++) for (int k = 0; k < 2; k++) if (W->links[i].end[k].by == s) W->links[i].end[k].o = 0;
}
static void world_leave(void) { fm_range((char*)4096, 1UL << 46, 0); w_lock(); world_forget(S); w_unlock(); }
static void world_join(void) { w_lock(); world_forget(S); for (int i = 0; i < 64; i++) if (!W->owners[i].s) { W->owners[i].s = S; W->owners[i].real = (unsigned)api->proc_getpid(); break; } w_unlock(); }
static void world_clean(void) {                   /* programs that ended without world_leave() */
    struct ProcessInfo* p = api->mem_alloc(sizeof(*p)); if (!p) return;
    for (int i = 0; i < 64; i++) {
        struct Shared* s = W->owners[i].s; unsigned real = W->owners[i].real; int runs = !s || s == S; for (usize k = 0; !runs && api->proc_list(k, p) > 0; k++) runs = (unsigned)p->pid == real;
        if (!runs) { w_lock(); if (W->owners[i].s == s && W->owners[i].real == real) world_forget(s); w_unlock(); }
    }
    api->mem_free(p);
}
/* ---- mapped files ----------------------------------------------------------- */
/* A file mapped with MAP_SHARED is a copy in memory. What is written to the file goes into
   the copy too, and reads see what was written into a copy that may be written; such a copy
   goes back to the file with msync(), munmap() and at the end of the program. SQLite reads
   its databases this way. Two mappings of one file do not see each other's writes. */
static struct FileMap { char* at; size_t size; off_t from; int write; char path[512]; } filemaps[256]; static int filemaps_used; static volatile int filemaps_lock;
static void fm_lock(void) { while (__sync_lock_test_and_set(&filemaps_lock, 1)) api->yield(); }
static void fm_unlock(void) { __sync_lock_release(&filemaps_lock); }
static void fm_copy(const char* path, char* s, long n, off_t at, int in) {      /* in: into the mappings; else out of those that may be written */
    if (!filemaps_used) return;
    fm_lock(); for (int i = 0; i < 256; i++) {
        struct FileMap* m = &filemaps[i]; if (!m->at || (!in && !m->write) || strcasecmp(m->path, path)) continue;
        off_t a = at > m->from ? at : m->from, z = at + n < m->from + (off_t)m->size ? at + n : m->from + (off_t)m->size; if (a >= z) continue;
        if (in) { if (s) memcpy(m->at + (a - m->from), s + (a - at), (size_t)(z - a)); else memset(m->at + (a - m->from), 0, (size_t)(z - a)); } else memcpy(s + (a - at), m->at + (a - m->from), (size_t)(z - a));
    }
    fm_unlock();
}
static void lx_file_read(const struct Open* o, char* s, long n, off_t at) { fm_copy(o->path, s, n, at, 0); }
static void lx_file_wrote(const struct Open* o, const char* s, long n, off_t at) { fm_copy(o->path, (char*)s, n, at, 1); }
static void lx_file_cut(const char* path, long size) { fm_copy(path, 0, 1L << 40, size, 1); }
static void fm_save(const struct FileMap* m) {
    if (!m->write || !m->path[0]) return;
    struct Open* o = api->mem_alloc(sizeof(*o)); char* b = api->mem_alloc(65536); long all;
    if (o && b) {
        memset(o, 0, sizeof(*o)); o->type = F_FILE; o->flags = O_RDWR; strcpy(o->path, m->path); all = file_size(o) - m->from; if (all > (long)m->size) all = (long)m->size;
        for (long i = 0; i < all; i += 65536) { long n = all - i < 65536 ? all - i : 65536; off_t at = m->from + i; long got = read_it(o, b, (size_t)n, &at); if (got == n && !memcmp(b, m->at + i, (size_t)n)) continue; at = m->from + i; (void)write_it(o, m->at + i, (size_t)n, &at); }
    }
    api->mem_free(o); api->mem_free(b);
}
static long fm_map(struct Open* o, size_t size, int prot, off_t from) {
    long to = sys(SYS_mmap, 0, (long)size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, (long)modes); if (to < 0 && to > -4096) return to;
    fm_lock(); for (int i = 0; i < 256; i++) if (!filemaps[i].at) { struct FileMap* m = &filemaps[i]; m->size = size; m->from = from; m->write = !!(prot & PROT_WRITE); strcpy(m->path, o->path); m->at = (char*)to; filemaps_used = 1; break; } fm_unlock();
    off_t at = from; return do_read(o, (char*)to, size, &at) < 0 ? -EIO : to;
}
/* drop: munmap(); else msync() */
static void fm_range(char* a, size_t size, int drop) {
    if (!filemaps_used) return;
    for (int i = 0; i < 256; i++) {
        struct FileMap* m = &filemaps[i]; if (!m->at || m->at >= a + size || a >= m->at + m->size) continue;
        fm_save(m); if (!drop) continue;
        fm_lock(); if (a > m->at) m->size = (size_t)(a - m->at); else m->at = 0; fm_unlock();
    }
}
static long fm_remap(char* a, size_t old, size_t size, int flags) {
    struct FileMap* m = 0; for (int i = 0; i < 256; i++) if (filemaps[i].at == a) m = &filemaps[i];
    if (!a || !m) return 0;
    if (((size + 4095) & ~4095UL) <= ((old + 4095) & ~4095UL)) { fm_lock(); if (size < m->size) m->size = size; fm_unlock(); return (long)a; }
    if (!(flags & MREMAP_MAYMOVE)) return -ENOMEM;
    struct Open* o = api->mem_alloc(sizeof(*o)); if (!o) return -ENOMEM; memset(o, 0, sizeof(*o)); o->type = F_FILE; strcpy(o->path, m->path);
    fm_save(m); long to = fm_map(o, size, m->write ? PROT_WRITE : 0, m->from); api->mem_free(o);
    if (to > 0 || to < -4095) { m->write = 0; (void)sys(SYS_munmap, (long)a, (long)old, 0, 0, 0, 0); }
    return to;
}
/* A file that is deleted or replaced while it is open: whoever has it open keeps it, in memory. */
static void lx_file_gone(const char* path) {
    if (filemaps_used) { fm_lock(); for (int i = 0; i < 256; i++) if (filemaps[i].at && !strcasecmp(filemaps[i].path, path)) filemaps[i].path[0] = 0; fm_unlock(); }
    struct Mem* m = 0;
    for (int i = 0; i < FDS; i++) {
        struct Open* o = fds[i].open; if (!o || o->type != F_FILE || strcasecmp(o->path, path)) continue;
        if (!m) {
            long size = file_size(o); if (size < 0 || size > 64L << 20) return;
            if (!(m = lx_share(api->mem_alloc(sizeof(*m))))) return; memset(m, 0, sizeof(*m)); m->by = m->raw_by = S; off_t at = 0;
            if (mem_resize(m, (size_t)size) || (size && read_it(o, m->base, (size_t)size, &at) != size)) { api->mem_free(m->raw); api->mem_free(m); return; }
        }
        (void)__sync_fetch_and_add(&m->refs, 1); memcpy(o->path, &m, sizeof(m)); __sync_synchronize(); o->type = F_MEM;
    }
}
static void lx_file_moved(const char* from, const char* to) {
    for (int i = 0; i < FDS; i++) { struct Open* o = fds[i].open; if (o && o->type == F_FILE && !strcasecmp(o->path, from)) strcpy(o->path, to); }
    if (filemaps_used) { fm_lock(); for (int i = 0; i < 256; i++) if (filemaps[i].at && !strcasecmp(filemaps[i].path, from)) strcpy(filemaps[i].path, to); fm_unlock(); }
}
static struct Timer* timer_of(struct Open* o) { return (struct Timer*)(void*)o->path; }
/* signalfd(): blocked signals are read like a file. */
static unsigned long signals_due(const struct Open* o) { unsigned long mask; memcpy(&mask, o->path, 8); return mask & *(volatile unsigned long*)&pending; }
static long signals_read(struct Open* o, char* to, size_t room) {
    size_t used = 0; unsigned long due;
    while (used + 128 <= room && (due = signals_due(o))) {
        int signal = __builtin_ctzl(due) + 1, info[32] = {signal}; if (!(__sync_fetch_and_and(&pending, ~(1UL << (signal - 1))) & 1UL << (signal - 1))) continue;
        info[3] = self_pid; if (signal == SIGCHLD) { lock(); for (struct Child* c = S->children; c; c = c->next) if (c->depth == S->depth && !c->run && !c->busy) { info[2] = (c->status & 127) ? 2 : 1; info[3] = c->pid; info[10] = (c->status & 127) ? c->status & 127 : c->status >> 8 & 255; break; } unlock(); }
        memcpy(to + used, info, 128); used += 128;
    }
    return (long)used;
}
static int timer_due(struct Open* o) { struct Timer* t = timer_of(o); return t->next && now_ms() >= t->next; }
/* PID PARENT FD LOCAL REMOTE of the TCP sockets between the programs of this tree; - as REMOTE: listens. For lsof. */
static struct Open* list_links(void) {
    struct Open* o = mem_open(); off_t at = 0; if (!o) return 0;
    for (int i = 0; i < 128; i++) for (int k = 0; k < 2; k++) {
        w_lock(); __typeof__(W->links[0]) l = W->links[i]; w_unlock(); if (!l.end[k].o) continue;
        char text[160], host[20], *q = put_number(text, (unsigned long)l.end[k].pid); q = put_text(q, " "); q = put_number(q, (unsigned long)l.end[k].up); q = put_text(q, " "); q = put_number(q, (unsigned long)l.end[k].fd);
        q = put_text(q, " "); q = put_text(q, dotted(&l.end[k].at, host)); q = put_text(q, ":"); q = put_number(q, ntohs(l.end[k].at.sin_port)); q = put_text(q, " ");
        if (l.end[!k].at.sin_port) { q = put_text(q, dotted(&l.end[!k].at, host)); q = put_text(q, ":"); q = put_number(q, ntohs(l.end[!k].at.sin_port)); } else q = put_text(q, "-");
        q = put_text(q, "\n"); (void)mem_io(mem_of(o), text, (size_t)(q - text), &at, 1);
    }
    return o;
}
static int live_known(int pid); static int group_of(int pid, int* session);
static struct Open* text_file(const char* text, size_t n) { struct Open* o = mem_open(); off_t at = 0; if (o) (void)mem_io(mem_of(o), (char*)text, n, &at, 1); return o; }
#include "host.h"
/* The folder /proc: its records as getdents64() gives them. */
static struct Open* list_programs(void) {
    static const char* const others[] = {".", "..", "self", "cpuinfo", "filesystems", "meminfo", "mounts", "uptime", "version"};
    struct Open* o = mem_open(); if (!o) return 0; off_t at = 0; mem_of(o)->folder = 1;
    for (int i = 0; i < 9 + 64; i++) {
        char name[256]; if (i < 9) strcpy(name, others[i]); else { int pid = W->live[i - 9].pid; if (!pid || !live_known(pid)) continue; put_number(name, (unsigned long)pid); }
        union { struct dirent d; char all[320]; } u; memset(&u, 0, sizeof(u)); size_t n = strlen(name), size = (offsetof(struct dirent, d_name) + n + 8) & ~7UL;
        u.d.d_ino = (ino_t)i + 1; u.d.d_off = at + (off_t)size; u.d.d_reclen = (unsigned short)size; u.d.d_type = i < 3 || i >= 9 ? DT_DIR : DT_REG; memcpy(u.d.d_name, name, n + 1); (void)mem_io(mem_of(o), u.all, size, &at, 1);
    }
    return o;
}
static long list_records(struct Open* o, char* out, size_t room) {
    struct Mem* m = mem_of(o); size_t used = 0; if (!m->folder) return -ENOTDIR;
    while ((size_t)*o->at < m->size) { struct dirent* d = (void*)(m->base + *o->at); if (used + d->d_reclen > room) return used ? (long)used : -EINVAL; memcpy(out + used, d, d->d_reclen); used += d->d_reclen; *o->at += d->d_reclen; }
    return (long)used;
}
/* /proc/PID/WHAT of another program. */
static struct Open* other_program(int pid, const char* what) {
    if (!live_known(pid)) return 0;
    char name[16], line[480], text[700], *q = text; int up = 0, size = -1;
    w_lock(); for (int i = 0; i < 64; i++) if (W->live[i].pid == pid) { up = W->live[i].up ? W->live[i].up : 1; size = W->live[i].line_size; memcpy(name, W->live[i].name, 16); memcpy(line, W->live[i].line, sizeof(line)); break; } w_unlock();
    if (size < 0) return 0;
    if (!strcmp(what, "cmdline")) return text_file(line, (size_t)size);
    if (!strcmp(what, "comm")) { q = put_text(q, name); q = put_text(q, "\n"); }
    else if (!strcmp(what, "status")) {
        q = put_text(q, "Name:\t"); q = put_text(q, name); q = put_text(q, "\nUmask:\t0022\nState:\tS (sleeping)\nTgid:\t"); q = put_number(q, (unsigned long)pid); q = put_text(q, "\nNgid:\t0\nPid:\t"); q = put_number(q, (unsigned long)pid);
        q = put_text(q, "\nPPid:\t"); q = put_number(q, (unsigned long)up); q = put_text(q, "\nTracerPid:\t0\nUid:\t0\t0\t0\t0\nGid:\t0\t0\t0\t0\nFDSize:\t1024\n");
    } else if (!strcmp(what, "stat")) {
        q = put_number(q, (unsigned long)pid); q = put_text(q, " ("); q = put_text(q, name); q = put_text(q, ") S "); q = put_number(q, (unsigned long)up); int in, group = group_of(pid, &in); q = put_text(q, " "); q = put_number(q, (unsigned long)group); q = put_text(q, " "); q = put_number(q, (unsigned long)in);
        q = put_text(q, " 0 -1"); for (int i = 9; i <= 52; i++) q = put_text(q, i == 18 ? " 20" : i == 20 || i == 22 ? " 1" : " 0"); q = put_text(q, "\n");
    } else return 0;
    return text_file(text, (size_t)(q - text));
}
/* The name of the system: the tree's own file with ours in it. The rest stays, programs look there for what their libraries are. */
#define SYSTEM_NAME "SDOS Linux Translation Layer"
static struct Open* os_release(const char* p) {
    char old[1500], text[1800], path[512], *q = text; usize got = 0; if (absolute(AT_FDCWD, p, path) || api->fs_read_area(path, 0, old, sizeof(old) - 1, &got)) got = 0; old[got] = 0;
    q = put_text(q, "PRETTY_NAME=\"" SYSTEM_NAME "\"\nNAME=\"" SYSTEM_NAME "\"\n"); if (!got) q = put_text(q, "ID=sdos\n");
    for (char* s = old; *s;) { char* e = strchr(s, '\n'); size_t n = e ? (size_t)(e - s) + 1 : strlen(s); if (strncmp(s, "PRETTY_NAME=", 12) && strncmp(s, "NAME=", 5)) { memcpy(q, s, n); q += n; } s += n; }
    return text_file(text, (size_t)(q - text));
}
/* Steam starts games in a container of its own (pressure-vessel), made of parts of the Linux kernel that are
   not here. What the container is for is there without it: the tree has the libraries. "ENTRY ... -- PROGRAM".
   Steam itself runs in one too and asks a program outside to start games: "steam-runtime-launch-client OPTIONS -- PROGRAM". */
static char* const* without_container(const char* p, char* const* v) {
    const char* base = p ? strrchr(p, '/') : 0; if (!base || !v || (strcmp(base, "/_v2-entry-point") && strcmp(base, "/steam-runtime-launch-client") && strncmp(base, "/scout-on-soldier-entry-point", 29))) return 0;
    for (int i = 1; v[i]; i++) if (!strcmp(v[i], "--")) return v[i + 1] ? v + i + 1 : 0;
    return 0;
}
/* open("/proc/self/fd/N"), "/dev/fd/N": a file is opened once more, with a position of its own; the rest is shared. -1: another path. */
static int fd_path(const char* p) {
    if (!strcmp(p, "/dev/stdin")) return 0; if (!strcmp(p, "/dev/stdout")) return 1; if (!strcmp(p, "/dev/stderr")) return 2;
    if (!strncmp(p, "/dev/fd/", 8)) p += 8; else if (!strncmp(p, "/proc/self/fd/", 14)) p += 14;
    else { if (strncmp(p, "/proc/", 6)) return -1; int pid = 0; for (p += 6; *p >= '0' && *p <= '9' && pid < 100000000; p++) pid = pid * 10 + *p - '0'; if (pid != self_pid || strncmp(p, "/fd/", 4)) return -1; p += 4; }
    if (!*p) return -1; int n = 0; for (; *p; p++) { if (*p < '0' || *p > '9' || n > 100000) return -1; n = n * 10 + *p - '0'; } return n;
}
static long fd_again(int fd, int flags) {
    struct Open *o = at_fd(fd), *c; if (!o) return -ENOENT;
    if (o->type == F_FILE || o->type == F_DIR) return sys(SYS_openat, AT_FDCWD, (long)o->path, flags & ~(O_CREAT | O_EXCL), 0, 0, 0);
    if (o->type != F_MEM) return sys(SYS_fcntl, fd, flags & O_CLOEXEC ? F_DUPFD_CLOEXEC : F_DUPFD, 0, 0, 0, 0);
    if (!(c = open_new(F_MEM, flags & (O_ACCMODE | O_NONBLOCK | O_APPEND)))) return -ENOMEM;
    memcpy(c->path, o->path, sizeof(c->path)); (void)__sync_fetch_and_add(&mem_of(c)->refs, 1); return fd_new(c, 0, !!(flags & O_CLOEXEC));
}
/* /proc/self/maps: the C library looks for the main thread's stack in it (pthread_getattr_np), which the
   garbage collector of Unity's games needs. Pieces that programs asked for; all can be read and written. */
struct Piece { unsigned long from, to; };
static int piece_order(const void* a, const void* b) { unsigned long x = ((const struct Piece*)a)->from, y = ((const struct Piece*)b)->from; return x < y ? -1 : x > y; }
static struct Open* list_memory(void) {
    unsigned long stack_end = ((unsigned long)stack_top + 4095) & ~4095UL, stack_from = ((unsigned long)stack_top - STACK_SIZE + 4096) & ~4095UL; int n = 0, room = 16;
    lock(); for (struct Region* r = S->regions.next; r; r = r->next) room++; unlock();
    struct Piece* v = api->mem_alloc((usize)room * sizeof(*v)); char* text = api->mem_alloc((usize)room * 80); struct Open* o = 0;
    if (v && text) {
        lock(); for (struct Region* r = S->regions.next; r && n < room - 1; r = r->next) if (!r->dead && r->size) v[n++] = (struct Piece){(unsigned long)r->base & ~4095UL, ((unsigned long)r->base + r->size + 4095) & ~4095UL}; unlock();
        v[n++] = (struct Piece){stack_from, stack_end}; qsort(v, (size_t)n, sizeof(*v), piece_order); char* q = text;
        for (int i = 0; i < n; i++) {
            int own = v[i].from == stack_from && v[i].to == stack_end; q = put_hex(q, v[i].from); q = put_text(q, "-"); q = put_hex(q, v[i].to); q = put_text(q, own ? " rw-p 00000000 00:00 0 [stack]\n" : " rwxp 00000000 00:00 0\n");
        }
        o = text_file(text, (size_t)(q - text));
    }
    if (v) api->mem_free(v); if (text) api->mem_free(text); return o;
}
/* How many processors threads can use, and the same as a number with that many bits. */
static int processor_count(void) { unsigned long set = 0; return sys(SYS_sched_getaffinity, 0, sizeof(set), (long)&set, 0, 0, 0) > 0 && set ? __builtin_popcountl(set) : 1; }
/* Text files that Linux makes up (/proc). */
static struct Open* made_up(const char* p) {
    char text[8192], *q = text, own_name[64]; if (!strcmp(p, "/proc") || !strcmp(p, "/proc/")) return list_programs();
    /* sysconf(_SC_NPROCESSORS_ONLN) of glibc reads this one. */
    if (!strncmp(p, "/sys/devices/system/cpu/", 24)) {
        if (strcmp(p + 24, "online") && strcmp(p + 24, "present") && strcmp(p + 24, "possible")) return 0;
        q = put_text(q, "0"); if (processor_count() > 1) { q = put_text(q, "-"); q = put_number(q, (unsigned long)processor_count() - 1); }
        q = put_text(q, "\n"); return text_file(text, (size_t)(q - text));
    }
    if (strncmp(p, "/proc/", 6)) return 0;
    p += 6; if (!strcmp(p, "sdos/tcp")) return list_links();
    if (*p >= '0' && *p <= '9') {
        int pid = 0; while (*p >= '0' && *p <= '9' && pid < 100000000) pid = pid * 10 + *p++ - '0'; if (*p != '/' || strlen(p) > 40) return 0;
        if (pid != self_pid) return other_program(pid, p + 1); strcpy(own_name, "self"); strcat(own_name, p); p = own_name;
    }
    if (!strcmp(p, "self/maps")) return list_memory(); if (!strcmp(p, "mounts") || !strcmp(p, "self/mounts")) return list_mounts(0); if (!strcmp(p, "self/mountinfo")) return list_mounts(1);
    struct SystemUsage u; memset(&u, 0, sizeof(u)); (void)api->system_usage(&u, sizeof(u));
    if (!strcmp(p, "meminfo")) { q = put_text(q, "MemTotal: "); q = put_number(q, u.heap_total / 1024); q = put_text(q, " kB\nMemFree: "); q = put_number(q, u.heap_free / 1024); q = put_text(q, " kB\nMemAvailable: "); q = put_number(q, u.heap_free / 1024); q = put_text(q, " kB\nBuffers: 0 kB\nCached: 0 kB\nSwapTotal: 0 kB\nSwapFree: 0 kB\n"); }
    else if (!strcmp(p, "uptime")) { q = put_number(q, now_ms() / 1000); q = put_text(q, ".00 0.00\n"); }
    else if (!strcmp(p, "version")) q = put_text(q, "Linux version 6.1.0-sdos (" SYSTEM_NAME ")\n");
    else if (!strcmp(p, "cpuinfo")) for (int i = 0, n = processor_count(); i < n; i++) {
        q = put_text(q, "processor\t: "); q = put_number(q, (unsigned long)i); q = put_text(q, "\nvendor_id\t: SDOS\nmodel name\t: x86_64 processor\nphysical id\t: 0\nsiblings\t: "); q = put_number(q, (unsigned long)n);
        q = put_text(q, "\ncore id\t\t: "); q = put_number(q, (unsigned long)i); q = put_text(q, "\ncpu cores\t: "); q = put_number(q, (unsigned long)n); q = put_text(q, "\n\n");
    }
    else if (!strcmp(p, "self/cmdline")) { for (char* const* v = lx_argv; v && *v && q + strlen(*v) + 2 < text + sizeof(text); v++) q = put_text(q, *v) + 1; }
    else if (!strcmp(p, "self/comm")) { const char* name = strrchr(self_path, '/'); name = name ? name + 1 : self_path; strncpy(q, name, 15); q[15] = 0; q += strlen(q); q = put_text(q, "\n"); }
    else if (!strcmp(p, "filesystems")) q = put_text(q, "nodev\tproc\nnodev\ttmpfs\n\tvfat\n");
    else if (!strcmp(p, "self/status") || !strcmp(p, "self/stat") || !strcmp(p, "self/statm")) {
        unsigned long used = 0, n = 1; const char* name = strrchr(self_path, '/'); name = name ? name + 1 : self_path; char own[16]; strncpy(own, name, 15); own[15] = 0;
        lock(); for (struct Region* r = S->regions.next; r; r = r->next) used += r->size; for (struct Thread* h = threads; h; h = h->next) n++; unlock();
        if (p[9] == 'u') {
            q = put_text(q, "Name:\t"); q = put_text(q, own); q = put_text(q, "\nUmask:\t0022\nState:\tR (running)\nTgid:\t"); q = put_number(q, (unsigned long)self_pid); q = put_text(q, "\nNgid:\t0\nPid:\t"); q = put_number(q, (unsigned long)self_pid);
            q = put_text(q, "\nPPid:\t"); q = put_number(q, (unsigned long)parent_pid); q = put_text(q, "\nTracerPid:\t0\nUid:\t0\t0\t0\t0\nGid:\t0\t0\t0\t0\nFDSize:\t1024\nVmPeak:\t"); q = put_number(q, used / 1024); q = put_text(q, " kB\nVmSize:\t"); q = put_number(q, used / 1024); q = put_text(q, " kB\nVmHWM:\t"); q = put_number(q, used / 1024);
            q = put_text(q, " kB\nVmRSS:\t"); q = put_number(q, used / 1024); q = put_text(q, " kB\nVmSwap:\t0 kB\nThreads:\t"); q = put_number(q, n); q = put_text(q, "\nNoNewPrivs:\t0\nSeccomp:\t0\nCpus_allowed:\t"); q = put_hex(q, (1UL << processor_count()) - 1);
            q = put_text(q, "\nCpus_allowed_list:\t0"); if (processor_count() > 1) { q = put_text(q, "-"); q = put_number(q, (unsigned long)processor_count() - 1); } q = put_text(q, "\n");
        } else if (p[9]) { q = put_number(q, used / 4096); q = put_text(q, " "); q = put_number(q, used / 4096); q = put_text(q, " 0 0 0 0 0\n"); }
        else {
            q = put_number(q, (unsigned long)self_pid); q = put_text(q, " ("); q = put_text(q, own); q = put_text(q, ") R "); q = put_number(q, (unsigned long)parent_pid); int in, group = group_of(self_pid, &in); q = put_text(q, " "); q = put_number(q, (unsigned long)group); q = put_text(q, " "); q = put_number(q, (unsigned long)in); q = put_text(q, " 0 -1 0 0 0 0 0 ");
            q = put_number(q, now_ms() / 10); q = put_text(q, " 0 0 0 20 0 "); q = put_number(q, n); q = put_text(q, " 0 1 "); q = put_number(q, used); q = put_text(q, " "); q = put_number(q, used / 4096); q = put_text(q, " 18446744073709551615 0 0 "); q = put_number(q, (unsigned long)stack_top);
            for (int i = 0; i < 24; i++) q = put_text(q, " 0"); q = put_text(q, "\n");
        }
    }
    else return 0;
    struct Open* o = mem_open(); off_t at = 0; if (o) (void)mem_io(mem_of(o), text, (size_t)(q - text), &at, 1);
    return o;
}

#include "sound.h"
static int lx_ready(struct Open* o, int write) { return o->type == F_MEM ? 1 : o->type == F_SOUND ? sound_ready(o, write) : o->type == F_TIMER ? !write && timer_due(o) : o->type == F_SIGNAL ? !write && signals_due(o) : -1; }
static void unix_gone(const struct Open* o);
static void lx_drop(struct Open* o) { if (o->type == F_MEM) mem_drop(mem_of(o)); if (o->type == F_SOUND) sound_drop(o); if (o->type == F_SOCKET) unix_gone(o); }
static void lx_stat(struct Open* o, struct kstat* k) {
    if (o->type == F_MEM) { k->st_mode = mem_of(o)->folder ? S_IFDIR | 0555 : S_IFREG | 0600; k->st_size = (off_t)mem_of(o)->size; k->st_blocks = (k->st_size + 511) / 512; k->st_ino = (ino_t)mem_of(o); }
}
/* ---- the area for mappings -------------------------------------------------------- */
/* Anonymous mappings lie in one large reservation: a page takes memory when it is
   touched, and any part of a mapping can be given back. holes: what is free in it below
   area_top, sorted. All of this is in our data segment, which fork() saves. */
#define AREA_SIZE (256UL << 30)
#define HOLES 8192
static uintptr_t area, area_top; static int hole_count;
static struct { uintptr_t low, high; } holes[HOLES];
static int in_area(uintptr_t a) { return area && a >= area && a < area + AREA_SIZE; }
static void hole_drop(int i) { memmove(&holes[i], &holes[i + 1], (size_t)(--hole_count - i) * sizeof(holes[0])); }
/* With lock(). [low, high) is free from now on; parts of it may have been before. */
static void area_free(uintptr_t low, uintptr_t high) {
    if (high > area_top) high = area_top;
    if (low >= high) return;
    (void)api->mem_release((void*)low, high - low, MEM_RELEASE_MEMORY);
    int i = 0, n = hole_count; while (i < n) { int m = (i + n) / 2; if (holes[m].high < low) i = m + 1; else n = m; }
    while (i < hole_count && holes[i].low <= high) { if (holes[i].low < low) low = holes[i].low; if (holes[i].high > high) high = holes[i].high; hole_drop(i); }
    if (high == area_top) { area_top = low; return; }
    if (hole_count == HOLES) return;             /* these addresses are lost, their memory is not */
    memmove(&holes[i + 1], &holes[i], (size_t)(hole_count++ - i) * sizeof(holes[0])); holes[i].low = low; holes[i].high = high;
}
/* With lock(). [low, high) is in use from now on, whatever it was. */
static void area_take(uintptr_t low, uintptr_t high) {
    if (high > area_top) { uintptr_t was = area_top; area_top = high; if (low > was) area_free(was, low); }
    for (int i = 0; i < hole_count;) {
        uintptr_t a = holes[i].low, b = holes[i].high; if (b <= low) { i++; continue; } if (a >= high) break;
        if (a < low && b > high) { if (hole_count == HOLES) { holes[i].high = low; return; } memmove(&holes[i + 1], &holes[i], (size_t)(hole_count++ - i) * sizeof(holes[0])); holes[i].high = low; holes[i + 1].low = high; return; }
        if (a < low) holes[i++].high = low; else if (b > high) { holes[i].low = high; break; } else hole_drop(i);
    }
}
static long area_map(size_t size) {
    static int tried; size = (size + 4095) & ~4095UL; if (!size || size > AREA_SIZE / 4 || !api->mem_present || !api->mem_reserve) return -ENOMEM;
    lock(); if (!area && !tried) { tried = 1; area = area_top = (uintptr_t)api->mem_reserve(AREA_SIZE, 0); } if (!area) { unlock(); return -ENOMEM; }
    uintptr_t align = !(size & (size - 1)) && size >= 65536 ? (size > 4UL << 20 ? 4UL << 20 : size) : 4096, at = 0;       /* many programs want blocks at a multiple of their size */
    for (int i = 0; i < hole_count && !at; i++) { uintptr_t a = (holes[i].low + align - 1) & ~(align - 1); if (a < holes[i].high && holes[i].high - a >= size) at = a; }
    if (!at) at = (area_top + align - 1) & ~(align - 1);
    if (at + size > area + AREA_SIZE) at = 0; else area_take(at, at + size);
    unlock(); return at ? (long)at : -ENOMEM;
}
static long area_remap(uintptr_t a, size_t was, size_t size, int flags) {
    was = (was + 4095) & ~4095UL; size = (size + 4095) & ~4095UL; if (!size || (flags & ~MREMAP_MAYMOVE)) return -EINVAL;
    if (size <= was) { lock(); area_free(a + size, a + was); unlock(); return (long)a; }
    lock(); int grows = a + was >= area_top && a + size <= area + AREA_SIZE;
    for (int i = 0; i < hole_count && !grows; i++) grows = holes[i].low == a + was && holes[i].high >= a + size;
    if (grows) area_take(a + was, a + size);
    unlock(); if (grows) return (long)a;
    if (!(flags & MREMAP_MAYMOVE)) return -ENOMEM;
    long to = area_map(size); if (to < 0) return to;
    for (size_t at = 0; at < was;) { usize run = 0; int there = api->mem_present((void*)(a + at), was - at, &run); if (there < 0 || !run) break; if (there) memcpy((char*)to + at, (void*)(a + at), run); at += run; }
    lock(); area_free(a, a + was); unlock(); return to;
}
static struct Saved* area_keep(struct Saved* m) {
    for (uintptr_t at = area; at < area_top && m != (void*)-1;) {
        usize run = 0; int there = api->mem_present((void*)at, area_top - at, &run); if (there < 0 || !run) break;
        if (there) m = keep(m, (char*)at, run);
        at += run;
    }
    return m;
}
/* The child may have touched pages that had no memory, and mapped more: all goes, then our pages come back. */
static unsigned long area_back(int shared) { if (area && !shared) (void)api->mem_release((void*)area, AREA_SIZE, MEM_RELEASE_MEMORY); return area_top; }
/* A child in our memory: only what it mapped itself goes, that is what is free for us. */
static void area_done(int shared, unsigned long top) {
    if (!area || !shared) return;
    for (int i = 0; i < hole_count; i++) (void)api->mem_release((void*)holes[i].low, holes[i].high - holes[i].low, MEM_RELEASE_MEMORY);
    if (top > area_top) (void)api->mem_release((void*)area_top, top - area_top, MEM_RELEASE_MEMORY);
}
static void lx_leave(int status) {
    if (!lx_trace) return;
    const char* name = strrchr(self_path, '/'); char t[200], *q = put_text(t, "LINUX: "); size_t n = strlen(name ? name + 1 : self_path); if (n > 60) n = 60;
    memcpy(q, name ? name + 1 : self_path, n); q += n; q = put_text(q, " ends, pid "); q = put_number(q, (unsigned long)self_pid);
    q = put_text(q, status & 127 ? ", signal " : ", exit code "); q = put_number(q, (unsigned long)(status & 127 ? status & 127 : status >> 8 & 255)); q = put_text(q, "\n"); *q = 0; api->print(t);
}
static struct Saved* lx_keep(struct Saved* m) { if (lx_fixed && m != (void*)-1) m = keep(m, (char*)FIXED_LOW, lx_fixed); return m != (void*)-1 && area ? area_keep(m) : m; }

/* ---- unix sockets ---------------------------------------------------------- */
static int pass(struct Pipe* p, struct Open* o) {
    w_lock(); for (int i = 0; i < 64; i++) if (!W->passing[i].p) { W->passing[i].p = p; W->passing[i].o = o; (void)__sync_fetch_and_add(&o->refs, 1); w_unlock(); return 0; }
    w_unlock(); return -ETOOMANYREFS;
}
static struct Open* passed(struct Pipe* p) {       /* in the order they were sent */
    struct Open* o = 0; w_lock();
    for (int i = 0; i < 64; i++) if (W->passing[i].p == p) { o = W->passing[i].o; for (int k = i; k < 63; k++) W->passing[k] = W->passing[k + 1]; W->passing[63].p = 0; break; }
    w_unlock(); return o;
}
/* News of the kernel about devices (netlink): there never are any. libudev wants to listen, and SDL
   takes back its whole start, windows too, if it cannot. */
static int is_news(const struct Open* o) { return o->path[0] == 'N' && !o->path[1]; }
static long news_call(long n, long fd, struct Open* o, long b, long c) {
    if (n == SYS_bind || n == SYS_setsockopt || n == SYS_connect) return 0;
    if (n == SYS_getsockname) { unsigned a[3] = {AF_NETLINK, (unsigned)self_pid, 1}; socklen_t* size = (void*)c; if (!b || !size) return -EFAULT; memcpy((void*)b, a, *size < 12 ? *size : 12); *size = 12; return 0; }
    if (n == SYS_recvmsg || n == SYS_recvfrom) { long none; return o->flags & O_NONBLOCK ? -EAGAIN : sys(SYS_read, fd, (long)&none, 8, 0, 0, 0); }
    return n == SYS_sendmsg || n == SYS_sendto ? -ECONNREFUSED : -EOPNOTSUPP;
}
static int is_unix(const struct Open* o) { return o->type == F_SOCKET && o->path[0] == 'U'; }
#include "display.h"

static long unix_name(struct Open* o, char* to, socklen_t* size) {
    struct sockaddr_un u; memset(&u, 0, sizeof(u)); u.sun_family = AF_UNIX; strncpy(u.sun_path, o->path + 1, sizeof(u.sun_path) - 1);
    socklen_t n = (socklen_t)(o->path[1] ? 3 + strlen(u.sun_path) : 2); if (!to || !size) return -EFAULT;
    memcpy(to, &u, *size < n ? *size : n); *size = n; return 0;
}
static size_t unix_text(const struct sockaddr_un* a, socklen_t size, char* name);
static int unix_join(struct Open* o, const char* name);
static int unix_connect(struct Open* o, const struct sockaddr_un* to, socklen_t size) {
    char name[sizeof(to->sun_path) + 1]; size_t n = size > 2 ? size - 2 : 0; if (n > sizeof(to->sun_path)) n = sizeof(to->sun_path);
    memcpy(name, to->sun_path, n); name[n] = 0; const char* p = name[0] ? name : name + 1; int kind = display_kind(p);
    if (o->net->state != S_NEW) return -EISCONN;
    if (!kind) { char text[120]; (void)unix_text(to, size, text); int rc = unix_join(o, text); return rc == 1 ? name[0] ? -ENOENT : -ECONNREFUSED : rc; }
    struct Open* c = socket_new(SOCK_STREAM, 0); if (!c) return -ENOMEM;
    c->path[0] = 'U'; int rc = socket_join(o, c); if (rc) { open_drop(c); return rc; }
    strncpy(o->path + 1, p, 200); if (!display_add(kind, c)) { open_drop(c); return -ECONNREFUSED; }
    return 0;
}
static long unix_send(struct Open* o, const struct msghdr* m, int flags) {
    struct Pipe* out = o->net->out; if (!out) return -EPIPE;
    for (struct cmsghdr* h = CMSG_FIRSTHDR(m); h; h = CMSG_NXTHDR((struct msghdr*)m, h)) if (h->cmsg_level == SOL_SOCKET && h->cmsg_type == SCM_RIGHTS)
        for (size_t i = 0; i < (h->cmsg_len - CMSG_LEN(0)) / 4; i++) { struct Open* t = at_fd(((int*)CMSG_DATA(h))[i]); if (!t) return -EBADF; int rc = pass(out, t); if (rc) return rc; }
    long all = 0; int none = (flags & MSG_DONTWAIT) || (o->flags & O_NONBLOCK);
    for (size_t i = 0; i < (size_t)m->msg_iovlen; i++) { if (!m->msg_iov[i].iov_len) continue; long r = pipe_write(out, m->msg_iov[i].iov_base, m->msg_iov[i].iov_len, none); if (r < 0) return all ? all : r; all += r; if ((size_t)r < m->msg_iov[i].iov_len) break; }
    return all;
}
static long unix_receive(struct Open* o, struct msghdr* m, int flags) {
    long all = 0; size_t room = m->msg_controllen; m->msg_flags = 0; m->msg_namelen = 0;
    for (size_t i = 0; i < (size_t)m->msg_iovlen; i++) {
        if (!m->msg_iov[i].iov_len) continue;
        long r = socket_read(o, m->msg_iov[i].iov_base, m->msg_iov[i].iov_len, 0, all ? flags | MSG_DONTWAIT : flags);
        if (r < 0) { if (all) break; return r; }
        all += r; if ((size_t)r < m->msg_iov[i].iov_len) break;
    }
    size_t n = 0; struct cmsghdr* h = m->msg_control;
    if (h && o->pipe) while (room >= CMSG_SPACE((n + 1) * 4)) { struct Open* t = passed(o->pipe); if (!t) break; int fd = fd_new(t, 0, !!(flags & MSG_CMSG_CLOEXEC)); if (fd < 0) break; ((int*)CMSG_DATA(h))[n++] = fd; }
    if (n) { memset(h, 0, sizeof(*h)) /* glibc: 64 bits for the length */; h->cmsg_len = CMSG_LEN(n * 4); h->cmsg_level = SOL_SOCKET; h->cmsg_type = SCM_RIGHTS; m->msg_controllen = CMSG_SPACE(n * 4); } else m->msg_controllen = 0;
    return all;
}

/* Sockets that keep messages apart: each one stands in the pipe with its length and the number of
   descriptors that came with it. */
struct Message { unsigned size, fds; };
static volatile int message_lock;
static int is_message(const struct Open* o) { return o->type == F_SOCKET && o->net && o->net->state == S_PAIR && o->net->kind == SOCK_SEQPACKET; }
static long message_send(struct Open* o, const struct msghdr* m, int flags) {
    struct Pipe* p = o->net->out; if (!p) return -EPIPE; struct Message h = {0, 0}; int none = (flags & MSG_DONTWAIT) || (o->flags & O_NONBLOCK);
    for (size_t i = 0; i < (size_t)m->msg_iovlen; i++) h.size += (unsigned)m->msg_iov[i].iov_len;
    if (h.size > PIPE_LIMIT / 2) return -EMSGSIZE;
    for (;;) {
        while (__sync_lock_test_and_set(&message_lock, 1)) api->yield();
        pipe_lock(p); int gone = p->refs == p->writers, fits = p->home == S ? p->bytes + h.size + 65536 < PIPE_LIMIT : (size_t)p->spares * sizeof(p->first->data) > h.size + sizeof(h); if (!gone && !fits && !p->want) p->want = 1; pipe_unlock(p);
        if (!gone && fits) {
            int rc = 0;
            for (struct cmsghdr* c = CMSG_FIRSTHDR(m); c && !rc; c = CMSG_NXTHDR((struct msghdr*)m, c)) if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS)
                for (size_t i = 0; !rc && i < (c->cmsg_len - CMSG_LEN(0)) / 4; i++) { struct Open* t = at_fd(((int*)CMSG_DATA(c))[i]); if (!t) rc = -EBADF; else if (!(rc = pass(p, t))) h.fds++; }
            if (!rc) { pipe_lock(p); (void)pipe_put(p, (char*)&h, sizeof(h)); for (size_t i = 0; i < (size_t)m->msg_iovlen; i++) if (m->msg_iov[i].iov_len) (void)pipe_put(p, m->msg_iov[i].iov_base, m->msg_iov[i].iov_len); pipe_unlock(p); stir(); }
            __sync_lock_release(&message_lock); return rc ? rc : (long)h.size;
        }
        __sync_lock_release(&message_lock); if (gone) return -EPIPE; if (none) return -EAGAIN; if (deliver()) return -EINTR; rest();
    }
}
/* n bytes after the first skip ones, which stay there */
static void pipe_look(const struct Pipe* p, size_t skip, char* to, size_t n) {
    for (const struct Chunk* c = p->first; c && n; c = c->next) { size_t have = c->used - c->read; if (skip >= have) { skip -= have; continue; } size_t part = have - skip; if (part > n) part = n; memcpy(to, c->data + c->read + skip, part); to += part; n -= part; skip = 0; }
}
static long message_receive(struct Open* o, struct msghdr* m, int flags) {
    struct Pipe* p = o->pipe; struct Message h; char rest_of[512]; size_t room = m->msg_controllen, all = 0, n = 0; struct cmsghdr* c = m->msg_control; m->msg_flags = 0; m->msg_namelen = 0; m->msg_controllen = 0;
    for (;;) {
        if ((flags & MSG_DONTWAIT) && !ready(o, 0)) return -EAGAIN;
        int rc = await(o, 0, o->net->receive_ms); if (rc) return rc;
        pipe_lock(p); if (p->bytes) break;
        pipe_unlock(p); if (!p->writers || (p->writer && !live(p->writer))) return 0;
    }
    pipe_look(p, 0, (char*)&h, sizeof(h)); size_t left = h.size, at = sizeof(h); if (!(flags & MSG_PEEK)) (void)pipe_take(p, (char*)&h, sizeof(h));
    for (size_t i = 0; i < (size_t)m->msg_iovlen && left; i++) {
        size_t part = m->msg_iov[i].iov_len; if (part > left) part = left; if (!part) continue;
        if (flags & MSG_PEEK) pipe_look(p, at, m->msg_iov[i].iov_base, part); else (void)pipe_take(p, m->msg_iov[i].iov_base, part);
        at += part; left -= part; all += part;
    }
    if (left) m->msg_flags |= MSG_TRUNC;
    if (!(flags & MSG_PEEK)) while (left) { size_t part = left > sizeof(rest_of) ? sizeof(rest_of) : left; (void)pipe_take(p, rest_of, part); left -= part; }
    pipe_unlock(p); stir(); if (flags & MSG_PEEK) return (long)all;
    for (unsigned i = 0; i < h.fds; i++) {
        struct Open* t = passed(p); if (!t) break;
        int fd = c && room >= CMSG_SPACE((n + 1) * 4) ? fd_new(t, 0, !!(flags & MSG_CMSG_CLOEXEC)) : (open_drop(t), -1); if (fd < 0) m->msg_flags |= MSG_CTRUNC; else ((int*)CMSG_DATA(c))[n++] = fd;
    }
    if (n) { memset(c, 0, sizeof(*c)); c->cmsg_len = CMSG_LEN(n * 4); c->cmsg_level = SOL_SOCKET; c->cmsg_type = SCM_RIGHTS; m->msg_controllen = CMSG_SPACE(n * 4); }
    return (long)((flags & MSG_TRUNC) ? h.size : all);
}
/* Sockets of this program that others of it connect to by name. */
static size_t unix_text(const struct sockaddr_un* a, socklen_t size, char* name) {      /* an abstract name starts with '@' here */
    size_t n = size > 2 ? size - 2 : 0; if (n > sizeof(a->sun_path)) n = sizeof(a->sun_path);
    memcpy(name, a->sun_path, n); name[n] = 0; if (n && !name[0]) name[0] = '@'; return strlen(name);
}
static int unix_find(const char* name) { for (int i = 0; i < 64; i++) if (W->names[i].o && !strcmp(W->names[i].name, name)) return i; return -1; }
static int unix_bind(struct Open* o, const struct sockaddr_un* a, socklen_t size) {
    char name[120]; if (!unix_text(a, size, name)) return 0; world_clean();
    w_lock(); int free = -1, rc = 0; if (unix_find(name) >= 0) rc = -EADDRINUSE; else { for (int i = 0; i < 64; i++) if (!W->names[i].o) { free = i; break; } if (free < 0) rc = -ENOBUFS; else { strcpy(W->names[free].name, name); W->names[free].by = S; W->names[free].o = o; strcpy(o->path + 1, name); } }
    w_unlock(); return rc;
}
static void unix_gone(const struct Open* o) {
    for (int i = 0; i < 64; i++) if (W->names[i].o == o) W->names[i].o = 0;
    for (int i = 0; i < 128; i++) for (int k = 0; k < 2; k++) if (W->links[i].end[k].o == o) W->links[i].end[k].o = 0;
}
/* o and the other end (0: o listens) belong to the list; the other one's program is the one that listens until it accepts. */
static void link_add(struct Open* o, int fd, struct Open* c) {
    w_lock(); int i = 0; while (i < 128 && (W->links[i].end[0].o || W->links[i].end[1].o)) i++;
    if (i < 128) {
        memset(&W->links[i], 0, sizeof(W->links[i])); W->links[i].end[0].o = o; W->links[i].end[0].by = S; W->links[i].end[0].pid = self_pid; W->links[i].end[0].up = parent_pid; W->links[i].end[0].fd = fd; W->links[i].end[0].at = o->net->here;
        if (c) { W->links[i].end[1] = W->links[i].end[0]; W->links[i].end[1].o = c; W->links[i].end[1].at = o->net->there; for (int k = 0; k < 128; k++) if (W->links[k].end[0].o && !W->links[k].end[1].at.sin_port && W->links[k].end[0].at.sin_port == o->net->there.sin_port) { W->links[i].end[1].pid = W->links[k].end[0].pid; W->links[i].end[1].up = W->links[k].end[0].up; W->links[i].end[1].fd = W->links[k].end[0].fd; } }
    }
    w_unlock();
}
static void link_taken(struct Open* o, int fd) { w_lock(); for (int i = 0; i < 128; i++) if (W->links[i].end[1].o == o) { W->links[i].end[1].pid = self_pid; W->links[i].end[1].up = parent_pid; W->links[i].end[1].fd = fd; } w_unlock(); }
static int unix_join(struct Open* o, const char* name) {        /* 1: nobody has this name */
    world_clean(); w_lock(); int i = unix_find(name); struct Open* to = i < 0 ? 0 : W->names[i].o; w_unlock(); if (!to) return 1;
    if (to->net->state != S_LISTEN || to->net->waiting >= 16) return -ECONNREFUSED;
    struct Open* c = socket_new(SOCK_STREAM, 0); if (!c) return -ENOMEM; c->path[0] = 'U'; int rc = socket_join(o, c); if (rc) { open_drop(c); return rc; }
    c->net->kind = o->net->kind = to->net->kind; w_lock(); to->net->queue[to->net->waiting++] = c; w_unlock(); stir(); return 0;
}

/* Internet sockets: a port that listens has a name too, so that other programs of the tree find it at 127.0.0.1. */
static void port_name(const struct sockaddr_in* a, char* name) { put_number(put_text(name, "@tcp:"), ntohs(a->sin_port)); }
static long port_bind(int fd, struct Open* o, const struct sockaddr_in* a) {
    struct sockaddr_in to = *a; if (o->net->kind == SOCK_STREAM && !to.sin_port) { w_lock(); to.sin_port = htons((unsigned short)(48001 + W->port++ % 999)); w_unlock(); }
    if (o->net->state != S_NEW) return -EINVAL;
    long rc = socket_call(SYS_bind, fd, (long)&to, sizeof(to), 0, 0, 0); if (rc && o->net->kind == SOCK_DGRAM) memset(&o->net->here.sin_port, 0, 2);
    return rc == -EINVAL ? -EADDRINUSE : rc;        /* a port that SDOS keeps for itself */
}
static long port_listen(int fd, struct Open* o, int waiting) {
    int again = o->net->state == S_LISTEN; char name[120]; world_clean(); if (!again && o->net->here.sin_port) { port_name(&o->net->here, name); w_lock(); int taken = unix_find(name) >= 0; w_unlock(); if (taken) return -EADDRINUSE; }
    long rc = socket_call(SYS_listen, fd, waiting, 0, 0, 0, 0); if (rc || again) return rc;
    port_name(&o->net->here, name); w_lock(); for (int i = 0; i < 64; i++) if (!W->names[i].o) { strcpy(W->names[i].name, name); W->names[i].by = S; W->names[i].o = o; break; } w_unlock(); link_add(o, fd, 0); return 0;
}
static long port_connect(int fd, struct Open* o, const struct sockaddr_in* a, socklen_t size) {
    long rc = socket_call(SYS_connect, fd, (long)a, size, 0, 0, 0);
    if (!rc && o->net->state == S_PAIR) { struct Open* c = 0; lock(); for (int i = 0; i < 32 && !c; i++) if (listening[i] && listening[i]->net->here.sin_port == a->sin_port) for (int k = 0; k < listening[i]->net->waiting; k++) if (listening[i]->net->queue[k]->net->there.sin_port == o->net->here.sin_port) c = listening[i]->net->queue[k]; unlock(); if (c) link_add(o, fd, c); }
    if (rc != -ECONNREFUSED || !local(a)) return rc;
    char name[120]; port_name(a, name); world_clean(); w_lock(); int i = unix_find(name); struct Open* to = i < 0 ? 0 : W->names[i].o; w_unlock(); if (!to || to->net->state != S_LISTEN || to->net->waiting >= 16) return rc;
    struct Open* c = socket_new(SOCK_STREAM, 0); if (!c) return -ENOMEM; int bad = socket_join(o, c); if (bad) { open_drop(c); return bad; }
    struct Socket *n = o->net, *m = c->net; w_lock(); n->here.sin_port = htons((unsigned short)(40000 + W->port++ % 8000)); w_unlock();
    n->here.sin_addr.s_addr = m->here.sin_addr.s_addr = n->there.sin_addr.s_addr = htonl(INADDR_LOOPBACK); n->there.sin_port = m->here.sin_port = a->sin_port; m->there = n->here;
    link_add(o, fd, c); w_lock(); to->net->queue[to->net->waiting++] = c; w_unlock(); stir(); return 0;
}

/* ---- calls ------------------------------------------------------------------ */
/* Locks "with priority inheritance": the word has the owner's number, and its top bit if somebody
   waits. The priorities stay as they are. glibc asks for UNLOCK first, to see whether there are any. */
static long lock_pi(int* at, int own, const struct timespec* until, int try) {
    unsigned me = (unsigned)sys(SYS_gettid, 0, 0, 0, 0, 0, 0), more = 0;
    for (;;) {
        unsigned v = *(volatile unsigned*)at; if (!(v & 0x3fffffff)) { if (__sync_bool_compare_and_swap((unsigned*)at, v, me | (v & 0x80000000u) | more)) return 0; continue; }
        if ((v & 0x3fffffff) == me) return -EDEADLK; if (try) return -EAGAIN;
        if (!(v & 0x80000000u) && !__sync_bool_compare_and_swap((unsigned*)at, v, v | 0x80000000u)) continue;
        struct timespec left; if (until) { struct timespec now; (void)clock_now(CLOCK_REALTIME, &now); long ns = (until->tv_sec - now.tv_sec) * 1000000000L + until->tv_nsec - now.tv_nsec; if (ns <= 0) return -ETIMEDOUT; left = (struct timespec){ns / 1000000000L, ns % 1000000000L}; }
        long r = futex(at, own, (int)(v | 0x80000000u), until ? &left : 0); if (r == -EINTR) return r;
        more = 0x80000000u;                    /* others may wait as well: whoever unlocks wakes only one */
    }
}
static long unlock_pi(int* at, int own) {
    unsigned v = *(volatile unsigned*)at; if ((v & 0x3fffffff) != (unsigned)sys(SYS_gettid, 0, 0, 0, 0, 0, 0)) return -EPERM;
    __sync_lock_test_and_set(at, 0); (void)futex(at, 1 | own, 1, 0); return 0;
}
static long lx_futex(int* at, int op, int value, const struct timespec* t, int bits) {
    struct timespec left; int real = op & 256, own = op & 128; op &= 127; (void)bits;
    if (op == 6 || op == 8 || op == 13) return lock_pi(at, own, t, op == 8);
    if (op == 7) return unlock_pi(at, own);
    if (op == 10) op = 1;
    if (op == 9) {
        op = 0;
        if (t) {
            struct timespec now; (void)clock_now(real ? CLOCK_REALTIME : CLOCK_MONOTONIC, &now); long ns = (t->tv_sec - now.tv_sec) * 1000000000L + t->tv_nsec - now.tv_nsec;
            if (ns <= 0) return *(volatile int*)at != value ? -EAGAIN : -ETIMEDOUT;
            left = (struct timespec){ns / 1000000000L, ns % 1000000000L}; t = &left;
        }
    }
    return futex(at, op | own, value, t);
}
/* System V semaphores, common to all programs of a tree. */
struct SemOp { unsigned short at; short op, flags; };
static long sem_get(int key, int count, int flags) {
    if (count < 0 || count > 16) return -EINVAL; long rc = -ENOSPC; int free = -1; w_lock();
    for (int i = 0; i < 32; i++) {
        if (!W->sems[i].used) { if (free < 0) free = i; continue; }
        if (key && W->sems[i].key == key) { rc = (flags & 01000) && (flags & 02000) ? -EEXIST : count > W->sems[i].count ? -EINVAL : i + 1; free = -2; break; }
    }
    if (free >= -1) { if (key && !(flags & 01000)) rc = -ENOENT; else if (free >= 0 && count) { memset(&W->sems[free], 0, sizeof(W->sems[0])); W->sems[free].key = key; W->sems[free].count = count; W->sems[free].by = S; W->sems[free].used = 1; rc = free + 1; } }
    w_unlock(); return rc;
}
static long sem_op(int id, const struct SemOp* ops, size_t n, const struct timespec* limit) {
    if (id < 1 || id > 32 || !n || n > 32) return -EINVAL; id--; unsigned long start = now_ms(), most = limit ? (unsigned long)limit->tv_sec * 1000 + (unsigned long)limit->tv_nsec / 1000000 : 0;
    for (unsigned tries = 0;; tries++) {
        int v[16], fits = 1, none = 0; w_lock(); if (!W->sems[id].used) { w_unlock(); return tries ? -EIDRM : -EINVAL; }
        for (int i = 0; i < 16; i++) v[i] = W->sems[id].value[i];
        for (size_t i = 0; i < n && fits; i++) {
            if (ops[i].at >= W->sems[id].count) { w_unlock(); return -EFBIG; }
            int* x = &v[ops[i].at]; if (ops[i].op ? *x + ops[i].op < 0 : *x != 0) { fits = 0; none = ops[i].flags & 04000; } else *x += ops[i].op;
        }
        if (fits) for (int i = 0; i < 16; i++) W->sems[id].value[i] = v[i];
        w_unlock(); if (fits) { stir(); return 0; } if (none || (limit && now_ms() - start >= most)) return -EAGAIN;
        if (deliver()) return -EINTR; if (tries < 50) rest(); else { long rc = nap(1); if (rc) return rc; park(); }
    }
}
static long sem_control(int id, int at, int command, long arg) {
    if (id < 1 || id > 32) return -EINVAL; id--; long rc = 0; w_lock(); if (!W->sems[id].used) { w_unlock(); return -EINVAL; } int n = W->sems[id].count;
    switch (command & 0xff) {
    case 0: W->sems[id].used = 0; break;
    case 1: break;
    case 2: { memset((void*)arg, 0, 104); int* perm = (void*)arg; perm[0] = W->sems[id].key; perm[5] = 0666; ((long*)arg)[6] = 1; ((long*)arg)[8] = 1; ((long*)arg)[10] = n; break; }
    case 11: rc = self_pid; break;
    case 12: rc = at < 0 || at >= n ? -EINVAL : W->sems[id].value[at]; break;
    case 13: for (int i = 0; i < n; i++) ((unsigned short*)arg)[i] = (unsigned short)W->sems[id].value[i]; break;
    case 14: case 15: break;
    case 16: if (at < 0 || at >= n) rc = -EINVAL; else W->sems[id].value[at] = (int)arg; break;
    case 17: for (int i = 0; i < n; i++) W->sems[id].value[i] = ((unsigned short*)arg)[i]; break;
    default: rc = -EINVAL;
    }
    w_unlock(); stir(); return rc;
}
/* A named pipe: programs make one so that another copy of them can send commands. Nothing ever comes. */
static void live_add(void) {
    int i = 0; w_lock(); while (i < 64 && W->live[i].pid != self_pid) i++;
    if (i == 64) { for (i = 0; i < 64 && W->live[i].pid; i++); if (i < 64) W->live[i].up = 0; }
    if (i < 64) {
        W->live[i].window = 0; W->live[i].pid = self_pid; W->live[i].real = (unsigned)api->proc_getpid(); if (parent_pid > 1) W->live[i].up = parent_pid; else if (W->live[i].up) parent_pid = W->live[i].up;
        const char* name = strrchr(self_path, '/'); name = name ? name + 1 : self_path; strncpy(W->live[i].name, name, 15); W->live[i].name[15] = 0; int n = 0;
        for (char* const* v = lx_argv; v && *v; v++) { size_t k = strlen(*v) + 1; if (n + k > sizeof(W->live[i].line)) break; memcpy(W->live[i].line + n, *v, k); n += (int)k; } W->live[i].line_size = n;
    }
    w_unlock(); (void)group_of(self_pid, 0);
}
/* A child whose exec failed is no program of its own. */
static void live_drop(void) { w_lock(); for (int i = 0; i < 64; i++) if (W->live[i].pid == self_pid && W->live[i].real == (unsigned)api->proc_getpid()) { W->live[i].pid = 0; W->live[i].up = 0; } w_unlock(); }
static int live_known(int pid) {
    unsigned real = 0; int found = 0; for (int i = 0; i < 64 && !found; i++) if (W->live[i].pid == pid) { real = W->live[i].real; found = 1; } if (!found) return 0;
    if (!real) return 0; struct ProcessInfo* pi = api->mem_alloc(sizeof(*pi)); if (!pi) return 1; int yes = 0; for (usize i = 0; !yes && api->proc_list(i, pi) > 0; i++) yes = (unsigned)pi->pid == real;
    api->mem_free(pi); if (!yes) { w_lock(); for (int i = 0; i < 64; i++) if (W->live[i].pid == pid && W->live[i].real == real) { W->live[i].pid = 0; W->live[i].up = 0; } w_unlock(); } return yes;
}
/* Process groups. A program without a record has the group of the one that started it; the first
   is a group of its own in the session 1, like a program that a shell started. */
static int group_at(int pid) { for (int i = 0; i < 128; i++) if (W->groups[i].pid == pid) return i; return -1; }      /* with w_lock() */
static int group_of(int pid, int* session) {
    for (int round = 0; round < 2; round++) {
        w_lock(); int i = group_at(pid), up;
        if (i < 0 && pid == self_pid && (i = group_at(0)) >= 0) {
            up = parent_pid > 1 ? group_at(parent_pid) : -1; W->groups[i].group = up < 0 ? pid : W->groups[up].group; W->groups[i].session = up < 0 ? 1 : W->groups[up].session; W->groups[i].pid = pid;
        }
        int g = i < 0 ? 0 : W->groups[i].group; if (session) *session = i < 0 ? 0 : W->groups[i].session; w_unlock(); if (g || pid != self_pid) return g;
        for (i = 0; i < 128; i++) { int old = W->groups[i].pid; if (old && old != parent_pid && !live_known(old)) { w_lock(); if (W->groups[i].pid == old) W->groups[i].pid = 0; w_unlock(); } }     /* full: those that ended */
    }
    if (session) *session = 1; return pid;
}
static int is_child(int pid) { int yes = 0; lock(); for (struct Child* c = S->children; c; c = c->next) if (c->pid == pid && c->depth == S->depth) yes = 1; unlock(); return yes; }
static long group_set(int pid, int group) {
    if (group < 0 || pid < 0) return -EINVAL; int own, his, rc = 0; (void)group_of(self_pid, &own); if (!pid) pid = self_pid; if (!group) group = pid;
    if (pid != self_pid && !is_child(pid)) return -ESRCH; if (!group_of(pid, &his)) return -ESRCH; if (his != own || his == pid) return -EPERM;
    w_lock(); int i = group_at(pid), found = group == pid; for (int k = 0; k < 128 && !found; k++) found = W->groups[k].pid && W->groups[k].group == group && W->groups[k].session == own;
    if (i < 0) rc = -ESRCH; else if (!found) rc = -EPERM; else W->groups[i].group = group; w_unlock(); return rc;
}
static long session_new(void) {
    (void)group_of(self_pid, 0); w_lock(); int i = group_at(self_pid), leads = 0; for (int k = 0; k < 128; k++) if (W->groups[k].pid && W->groups[k].group == self_pid) leads = 1;
    if (i >= 0 && !leads) W->groups[i].group = W->groups[i].session = self_pid; w_unlock(); return leads ? -EPERM : self_pid;
}
static int harmless(int signal) { return !signal || signal == SIGCHLD || signal == SIGCONT || signal == SIGURG || signal == SIGWINCH; }      /* what a program ignores unless it asks */
static long group_kill(int group, int signal) {
    int own = group_of(self_pid, 0), me = 0; long rc = -ESRCH; if (signal < 0 || signal > 64) return -EINVAL; if (!group) group = own;
    for (int i = 0; i < 128; i++) {
        w_lock(); int pid = W->groups[i].group == group ? W->groups[i].pid : 0; w_unlock(); if (!pid) continue; if (pid == self_pid) { me = 1; continue; }
        if (!live_known(pid)) continue; if (harmless(signal)) { rc = 0; continue; } long one = end_child(pid, signal); if (!one) rc = 0; else if (rc == -ESRCH) rc = -EPERM;
    }
    if (me) rc = signal ? sys(SYS_tkill, self_pid, signal, 0, 0, 0, 0) : 0;        /* last: it may end us */
    return rc;
}
static const char fifo_mark[] = "SDOS named pipe\n";
static int fifo_known(const char* p) { for (int i = 0; i < 8; i++) if (W->fifos[i][0] && !strcmp(W->fifos[i], p)) return i + 1; return 0; }
/* The file that stands for one, from now or from before a restart. */
static int fifo_file(const char* p) {
    char s[32]; long fd = sys(SYS_openat, AT_FDCWD, (long)p, O_RDONLY, 0, 0, 0); if (fd < 0) return 0;
    long n = sys(SYS_read, fd, (long)s, sizeof(s), 0, 0, 0); (void)sys(SYS_close, fd, 0, 0, 0, 0, 0); return n == sizeof(fifo_mark) - 1 && !memcmp(s, fifo_mark, sizeof(fifo_mark) - 1);
}
static long fifo_make(const char* p, mode_t mode) {
    if (strlen(p) >= sizeof(W->fifos[0])) return -ENAMETOOLONG;
    long fd = sys(SYS_openat, AT_FDCWD, (long)p, O_CREAT | O_EXCL | O_WRONLY, 0600, 0, 0); if (fd < 0 && (fd != -EEXIST || !fifo_file(p))) return fd;
    if (fd >= 0) { (void)sys(SYS_write, fd, (long)fifo_mark, sizeof(fifo_mark) - 1, 0, 0, 0); (void)sys(SYS_close, fd, 0, 0, 0, 0, 0); }
    struct kstat k; if (!sys(SYS_newfstatat, AT_FDCWD, (long)p, (long)&k, 0, 0, 0)) set_mode(k.st_ino, mode);
    w_lock(); if (!fifo_known(p)) for (int i = 0; i < 8; i++) if (!W->fifos[i][0]) { strcpy(W->fifos[i], p); W->fifo_read[i] = 0; break; } w_unlock(); return fd < 0 ? fd : 0;
}
/* A program outside this start cannot write to our named pipes. What it puts into the file /tmp/.sdos-pipe
   (written under another name first) goes into the pipe that was opened last for reading. Steam gets its
   -applaunch from a second STEAM like this. */
#define HANDED "/tmp/.sdos-pipe"
static int handed_fd = -1;
/* The reading end. An empty pipe that nobody writes to ends (0) and does not say EAGAIN: Steam uses what it has
   read only after that 0. Our own writing end is not a writer that a program may see. */
static int is_handed(const struct Open* o) { return o->path[0] == 'P' && !o->path[1]; }
static long handed_open(int flags) {
    int two[2]; long rc = sys(SYS_pipe2, (long)two, flags & (O_NONBLOCK | O_CLOEXEC), 0, 0, 0, 0); if (rc) return rc;
    if (handed_fd >= 0) (void)sys(SYS_close, handed_fd, 0, 0, 0, 0, 0);
    handed_fd = two[1]; (void)sys(SYS_fcntl, two[1], F_SETFD, FD_CLOEXEC, 0, 0, 0); struct Open* o = at_fd(two[0]); if (o) strcpy(o->path, "P"); return two[0];
}
static void handed_look(void) {
    static unsigned long looked; unsigned long now = now_ms(); char s[1024]; if (handed_fd < 0 || now - looked < 700) return;
    looked = now; long fd = sys(SYS_openat, AT_FDCWD, (long)HANDED, O_RDONLY | O_CLOEXEC, 0, 0, 0); if (fd < 0) return;
    long n = sys(SYS_read, fd, (long)s, sizeof(s), 0, 0, 0); (void)sys(SYS_close, fd, 0, 0, 0, 0, 0); (void)sys(SYS_unlink, (long)HANDED, 0, 0, 0, 0, 0);
    if (n > 0) (void)sys(SYS_write, handed_fd, (long)s, n, 0, 0, 0);
}
/* What a symbolic link stands for, as Linux programs see it; 0: it is none. */
static int link_of(int dir, const char* name, char* to) {
    char p[512], s[512]; if (!name || !name[0] || absolute(dir, name, p)) return 0;
    if (c_on() && c_plain(p)) return 0;
    if (api->fs_readlink(p, s, sizeof(s)) < 0) { if (c_on()) c_no_link(p); return 0; }
    strcpy(to, lx_link(s)); return 1;
}
static int link_stat(int dir, const char* name, struct kstat* k) {
    char p[512], to[512]; if (!link_of(dir, name, to) || absolute(dir, name, p)) return 0; unsigned long h = 5381; for (const char* q = p; *q; q++) h = h * 33 + (unsigned char)*q;
    memset(k, 0, sizeof(*k)); k->st_mode = S_IFLNK | 0777; k->st_nlink = 1; k->st_ino = h | 1; k->st_dev = lx_device(p); k->st_blksize = 4096; k->st_size = (off_t)strlen(to); return 1;
}
static long lx_waitid(int type, int id, int* info, int options) {
    for (;;) {
        int any = 0, pid = 0, status = 0; service(); lock();
        for (struct Child* c = S->children; c; c = c->next) if (c->depth == S->depth && (type != 1 || c->pid == id)) { any = 1; if (!c->run && !c->busy) { pid = c->pid; status = c->status; break; } }
        unlock(); if (!any) return -ECHILD;
        if (info) memset(info, 0, 128);
        if (pid) {
            if (info) { info[0] = SIGCHLD; info[2] = (status & 127) ? 2 : 1; info[4] = pid; info[6] = (status & 127) ? status & 127 : status >> 8 & 255; }
            if (!(options & 0x1000000 /* WNOWAIT */)) (void)do_wait(pid, 0, WNOHANG);
            return 0;
        }
        if (options & WNOHANG) return 0;
        if (deliver()) return -EINTR;
        rest();
    }
}
static long lx_statx(int dir, const char* name, int flags, struct statx* x) {
    struct kstat k; long rc = (flags & AT_SYMLINK_NOFOLLOW) && link_stat(dir, name, &k) ? 0 : sys(SYS_newfstatat, dir, (long)name, (long)&k, flags & AT_EMPTY_PATH, 0, 0); if (rc) return rc;
    memset(x, 0, sizeof(*x)); x->stx_mask = 0x7ff; x->stx_blksize = (uint32_t)k.st_blksize; x->stx_nlink = (uint32_t)k.st_nlink; x->stx_mode = (uint16_t)k.st_mode; x->stx_ino = k.st_ino;
    x->stx_size = (uint64_t)k.st_size; x->stx_blocks = (uint64_t)k.st_blocks; x->stx_atime.tv_sec = k.st_atime_sec; x->stx_ctime.tv_sec = k.st_ctime_sec; x->stx_mtime.tv_sec = k.st_mtime_sec;
    x->stx_rdev_major = (uint32_t)(k.st_rdev >> 8 & 255); x->stx_rdev_minor = (uint32_t)(k.st_rdev & 255); x->stx_dev_minor = (uint32_t)(k.st_dev & 255); return 0;
}
/* The data segment: 16 MiB in one piece. A C library that wants more goes on with mmap(). */
#define BRK_SIZE (16UL << 20)
static char *brk_low, *brk_at;
static long lx_brk(char* to) {
    lock(); if (!brk_low && (brk_low = map(BRK_SIZE, 1))) brk_at = brk_low;
    if (brk_low && to >= brk_low && to <= brk_low + BRK_SIZE) { if (to < brk_at) memset(to, 0, (size_t)(brk_at - to)); brk_at = to; }
    unlock(); return (long)brk_at;
}
/* ---- address space without memory ------------------------------------------------ */
/* Browsers and Java VMs reserve gigabytes and use a little of them. The kernel puts
   memory behind such addresses when they are touched; they all lie above RESERVED.
   A forked child runs in the memory of its parent, and these are not saved for that
   time: so not for stacks. */
#define RESERVED (1L << 41)
static long lx_reserve(size_t size) {
    size_t align = 4096; while (align < size && align < 1UL << 40) align <<= 1;      /* programs that need an alignment ask for one of their size */
    void* p = api->mem_reserve ? api->mem_reserve(size, align) : 0; return p ? (long)p : -ENOMEM;
}
/* Signals to one thread. It runs them at its next system call or while it waits in one, the places where it
   would stop for a fork(), too; one that only computes is not interrupted. The garbage collector of Unity's
   games stops all threads this way. The first thread keeps its mask in "blocked", as signals to the whole
   program run there. */
static unsigned long main_due; static unsigned main_ran; static volatile int dues; static void* main_tls;
static struct Thread* me(void) { return self() ? current() : 0; }
static void thread_born(struct Thread* t) { struct Thread* m = me(); t->mask = m ? m->mask : blocked; if (!m) main_tls = self(); }
static void thread_goes(struct Thread* t) { if (t->due) (void)__sync_sub_and_fetch(&dues, __builtin_popcountl(t->due)); }
static void own_signals(void) {
    if (!dues || S->fork) return;
    struct Thread* t = me(); volatile unsigned long *due = t ? &t->due : &main_due, *mask = t ? &t->mask : &blocked;
    for (int s = 1; s < 65; s++) {
        unsigned long bit = 1UL << (s - 1); if (!(*due & bit) || (*mask & bit) || !(__sync_fetch_and_and(due, ~bit) & bit)) continue;
        (void)__sync_sub_and_fetch(&dues, 1); void (*h)(int) = actions[s].handler; if (h == SIG_IGN || (h == SIG_DFL && harmless(s))) continue; if (h == SIG_DFL) leave(s);
        unsigned long old = *mask; *mask = old | actions[s].mask | (actions[s].flags & SA_NODEFER ? 0 : bit); if (actions[s].flags & SA_RESETHAND) actions[s].handler = SIG_DFL;
        if (actions[s].flags & SA_SIGINFO) { siginfo_t info; static char none[1024]; memset(&info, 0, sizeof(info)); info.si_signo = s; info.si_code = -6 /* SI_TKILL */; info.si_pid = self_pid; ((void (*)(int, siginfo_t*, void*))h)(s, &info, none); } else h(s);
        *mask = old; ++*(t ? &t->ran : &main_ran);
    }
}
static int own_send(int tid, int s, long* r) {
    if (s < 0 || s > 64) { *r = -EINVAL; return 1; } struct Thread *m = me(), *t = 0; if (!m) main_tls = self(); if (!m && tid == self_pid) return 0;
    if (s && actions[s].handler == SIG_DFL && !harmless(s)) return 0;       /* the end of the program */
    unsigned long bit = s ? 1UL << (s - 1) : 0; void* tls = main_tls; lock(); if (tid != self_pid) { for (t = threads; t && t->tid != tid; t = t->next); if (!t) { unlock(); *r = -ESRCH; return 1; } tls = t->tls; }
    if (bit && !(__sync_fetch_and_or(t ? &t->due : &main_due, bit) & bit)) (void)__sync_add_and_fetch(&dues, 1);
    unlock(); if (bit && t != m) { const volatile void* at = seats[seat(tls)]; if (at) (void)api->thread_wake(at, 0x7fffffff); } *r = 0; return 1;
}
static long own_suspend(const unsigned long* wanted) {
    struct Thread* t = me(); volatile unsigned long* mask = t ? &t->mask : &blocked; volatile unsigned* ran = t ? &t->ran : &main_ran; unsigned long old = *mask; unsigned was = *ran, tries = 0;
    *mask = *wanted; for (;;) { own_signals(); if (*ran != was || (!t && deliver())) break; linger(&tries, 1); } *mask = old; return -EINTR;
}
/* Links in /proc and folders that are no links. 1: to is filled, 0: there and no link, -1: another path or not there.
   realpath() asks for every part of a path; Unity looks for its own program this way. */
static int proc_link(const char* p, char* to) {
    if (!strcmp(p, "/proc") || !strcmp(p, "/proc/") || !strcmp(p, "/dev") || !strcmp(p, "/dev/") || !strcmp(p, "/proc/self/fd")) return 0;
    if (strncmp(p, "/proc/", 6)) return -1;
    if (!strcmp(p + 6, "self")) { *put_number(to, (unsigned long)self_pid) = 0; return 1; }
    p += 6; if (!strncmp(p, "self/", 5)) p += 5;
    else { int pid = 0; if (*p < '0' || *p > '9') return -1; while (*p >= '0' && *p <= '9' && pid < 100000000) pid = pid * 10 + *p++ - '0';
        if (!*p) return pid == self_pid || live_known(pid) ? 0 : -1; if (pid != self_pid || *p++ != '/') return -1; }
    if (!strcmp(p, "exe")) { (void)lx_outside(self_path, to); return 1; }
    if (!strcmp(p, "root")) { strcpy(to, "/"); return 1; }
    if (!strcmp(p, "cwd")) return sys(SYS_getcwd, (long)to, 512, 0, 0, 0, 0) > 0 ? 1 : -1;
    if (!strcmp(p, "fd")) return 0;
    if (!strncmp(p, "fd/", 3) && p[3] >= '0' && p[3] <= '9') { int fd = 0; for (p += 3; *p >= '0' && *p <= '9' && fd < 100000; p++) fd = fd * 10 + *p - '0'; struct Open* o = *p ? 0 : at_fd(fd);
        if (o && (o->type == F_FILE || o->type == F_DIR)) { (void)lx_outside(o->path, to); return 1; } }
    return -1;
}
static int lx_call(long n, long a, long b, long c, long d, long e, long f, long* r) {
    struct Open* o; (void)f;
    switch (n) {
    case SYS_arch_prctl:
        if (a == 0x1002) { *r = api->thread_set_tls((void*)b) ? -EPERM : 0; if (!*r) lx_tls = 1; return 1; }
        *r = -EINVAL; return 1;
    case SYS_sysinfo: { if (f == (long)modes) return 0; struct sysinfo i; *r = sys(SYS_sysinfo, (long)&i, 0, 0, 0, 0, (long)modes); if (!*r) memcpy((void*)a, &i, 112); return 1; }   /* ours has room for more behind it */
    case SYS_brk: *r = lx_brk((char*)a); return 1;
    case SYS_mprotect: *r = 0; return 1;           /* everything can be read, written and run */
    case SYS_mmap:
        if (f == (long)modes) return 0;
        if ((d & MAP_FIXED) && a >= RESERVED) {
            if (api->mem_release((void*)a, (size_t)b, MEM_RELEASE_MEMORY)) { *r = -ENOMEM; return 1; }
            if (in_area((uintptr_t)a)) { lock(); area_take((uintptr_t)a, ((uintptr_t)a + (size_t)b + 4095) & ~4095UL); unlock(); }
            if (d & MAP_ANONYMOUS) { *r = a; return 1; }
            if (!(o = at_fd((int)e)) || o->type == F_MEM) { *r = o ? -EINVAL : -EBADF; return 1; }
            off_t at = f; *r = do_read(o, (char*)a, (size_t)b, &at) < 0 ? -EIO : a; return 1;
        }
        if ((d & MAP_ANONYMOUS) && !(d & (MAP_FIXED | MAP_STACK | MAP_SHARED))) {
            if (b >= 64L << 20 || (c == PROT_NONE && b >= 4L << 20)) { *r = lx_reserve((size_t)b); if (*r > 0) return 1; }
            if ((*r = area_map((size_t)b)) > 0) return 1;
            *r = sys(SYS_mmap, a, b, c, d, e, (long)modes); if (*r == -ENOMEM) *r = lx_reserve((size_t)b);
            return 1;
        }
        if (!(d & MAP_ANONYMOUS) && (o = at_fd((int)e)) && o->type == F_MEM) { *r = mem_map(mem_of(o), (size_t)b, f); return 1; }
        if ((d & 15) != MAP_PRIVATE && !(d & (MAP_FIXED | MAP_ANONYMOUS)) && (o = at_fd((int)e)) && o->type == F_FILE) { *r = fm_map(o, (size_t)b, (int)c, f); return 1; }
        if ((d & MAP_FIXED) && !(d & MAP_ANONYMOUS) && (o = at_fd((int)e))) { off_t at = f; memset((void*)a, 0, ((size_t)b + 4095) & ~4095UL); *r = do_read(o, (char*)a, (size_t)b, &at) < 0 ? -EIO : a; return 1; }
        return 0;
    case SYS_madvise: if (a >= RESERVED && (c == 4 || (c == 8 && in_area((uintptr_t)a))) && !shown((char*)a)) (void)api->mem_release((void*)a, (size_t)b, MEM_RELEASE_MEMORY); *r = 0; return 1;     /* 4: MADV_DONTNEED, 8: MADV_FREE */
    case SYS_mincore: memset((void*)c, 1, ((size_t)b + 4095) / 4096); *r = 0; return 1;
    case SYS_msync: fm_range((char*)a, (size_t)b, 0); *r = 0; return 1;
    case SYS_mremap: if (in_area((uintptr_t)a)) { *r = area_remap((uintptr_t)a, (size_t)b, (size_t)c, (int)d); return 1; }
        *r = fm_remap((char*)a, (size_t)b, (size_t)c, (int)d); return *r != 0;
    case SYS_munmap: if (in_area((uintptr_t)a)) { lock(); area_free((uintptr_t)a, ((uintptr_t)a + (size_t)b + 4095) & ~4095UL); unlock(); *r = 0; return 1; }
        fm_range((char*)a, (size_t)b, 1); if (a >= RESERVED) { lock(); int alias = mem_unmap((char*)a); unlock(); if (alias) { *r = 0; return 1; } (void)api->mem_release((void*)a, (size_t)b, MEM_RELEASE_ADDRESSES); *r = 0; return 1; } lock(); int was = mem_unmap((char*)a); unlock(); *r = 0; return was;
    case SYS_rt_sigprocmask: { struct Thread* t = me(); if (!t) return 0; if (c) *(unsigned long*)c = t->mask; if (b) { unsigned long m = *(unsigned long*)b; t->mask = a == SIG_BLOCK ? t->mask | m : a == SIG_UNBLOCK ? t->mask & ~m : m; } *r = 0; return 1; }
    case SYS_tkill: return own_send((int)a, (int)b, r);
    case SYS_tgkill: return (int)a == self_pid ? own_send((int)b, (int)c, r) : 0;
    case SYS_rt_sigsuspend: *r = own_suspend((const unsigned long*)a); return 1;
    case SYS_statfs: case SYS_fstatfs: { char p[512]; if (n == SYS_statfs) { if (a && !strncmp((char*)a, "/dev/shm", 8)) strcpy(p, "/dev/shm"); else { if ((*r = absolute(AT_FDCWD, (char*)a, p))) return 1; if (strncmp((char*)a, "/proc", 5) && !device(p) && !there(p)) { *r = -ENOENT; return 1; } } }
        else { if (!(o = at_fd((int)a))) { *r = -EBADF; return 1; } strcpy(p, o->type == F_FILE || o->type == F_DIR ? o->path : lx_root); } *r = lx_statfs(p, (void*)b); return 1; }
    case 436: { unsigned first = (unsigned)a, last = (unsigned)b; if (first > last || (c & ~6L)) { *r = -EINVAL; return 1; }      /* close_range */
        for (unsigned i = first; i <= last && i < FDS; i++) if (fds[i].open) { if (c & 4) fds[i].cloexec = 1; else (void)sys(SYS_close, i, 0, 0, 0, 0, 0); } *r = 0; return 1; }
    case SYS_memfd_create: *r = fd_new(mem_open(), 0, b & 1); return 1;
    case SYS_ftruncate: if (!(o = at_fd((int)a)) || o->type != F_MEM) return 0; *r = b < 0 ? -EINVAL : mem_resize(mem_of(o), (size_t)b); return 1;
    case SYS_fallocate: if (!(o = at_fd((int)a))) { *r = -EBADF; return 1; }
        if (o->type == F_FILE && !b) { struct kstat k; *r = sys(SYS_fstat, a, (long)&k, 0, 0, 0, 0); if (!*r && k.st_size < c + d) *r = sys(SYS_ftruncate, a, c + d, 0, 0, 0, 0); return 1; }
        if (o->type != F_MEM) { *r = -EOPNOTSUPP; return 1; } *r = (size_t)(c + d) > mem_of(o)->size ? mem_resize(mem_of(o), (size_t)(c + d)) : 0; return 1;
    case SYS_read: case SYS_write: case SYS_pread64: case SYS_pwrite64: {
        if (!(o = at_fd((int)a))) return 0;
        if (n == SYS_read && is_handed(o) && (o->flags & O_NONBLOCK)) { o->path[0] = 0; *r = sys(SYS_read, a, b, c, 0, 0, 0); o->path[0] = 'P'; if (*r == -EAGAIN) *r = 0; return 1; }      /* sys() comes here again: now for a plain pipe */
        if (o->type == F_SOUND) { *r = n == SYS_write ? sound_write(o, (const char*)b, (size_t)c) : -EINVAL; return 1; }
        if (o->type == F_MEM) { off_t at = d; *r = mem_io(mem_of(o), (char*)b, (size_t)c, n == SYS_read || n == SYS_write ? o->at : &at, n == SYS_write || n == SYS_pwrite64); return 1; }
        if (is_message(o) && (n == SYS_read || n == SYS_write)) { struct iovec v = {(void*)b, (size_t)c}; struct msghdr m = {.msg_iov = &v, .msg_iovlen = 1}; *r = n == SYS_write ? message_send(o, &m, 0) : message_receive(o, &m, 0); return 1; }
        if (o->type == F_SIGNAL) { if (n != SYS_read || c < 128) { *r = -EINVAL; return 1; } do { if ((*r = await(o, 0, -1))) return 1; } while (!(*r = signals_read(o, (char*)b, (size_t)c))); return 1; }
        if (o->type != F_TIMER) return 0;
        if (n != SYS_read || c < 8) { *r = -EINVAL; return 1; }
        if ((*r = await(o, 0, -1))) return 1;
        struct Timer* t = timer_of(o); unsigned long count = 1, now = now_ms(); if (t->every) { count += (now - t->next) / t->every; t->next += count * t->every; } else t->next = 0;
        memcpy((void*)b, &count, 8); *r = 8; return 1; }
    case SYS_lseek: if (!(o = at_fd((int)a)) || o->type != F_MEM) return 0; { off_t to = b + (c == SEEK_CUR ? *o->at : c == SEEK_END ? (off_t)mem_of(o)->size : 0); *r = to < 0 ? -EINVAL : (*o->at = to); return 1; }
    case SYS_signalfd: case SYS_signalfd4: { if (c != 8 || !b) { *r = -EINVAL; return 1; } unsigned long mask = *(unsigned long*)b & ~(1UL << (SIGKILL - 1) | 1UL << (SIGSTOP - 1)); int flags = n == SYS_signalfd4 ? (int)d : 0;
        if ((int)a >= 0) { if (!(o = at_fd((int)a)) || o->type != F_SIGNAL) { *r = o ? -EINVAL : -EBADF; return 1; } memcpy(o->path, &mask, 8); *r = (int)a; return 1; }
        if ((o = open_new(F_SIGNAL, O_RDWR | (flags & O_NONBLOCK)))) memcpy(o->path, &mask, 8); *r = fd_new(o, 0, !!(flags & O_CLOEXEC)); return 1; }
    case SYS_ioprio_set: case SYS_ioprio_get: *r = 0; return 1;
    case SYS_timerfd_create: if ((o = open_new(F_TIMER, O_RDWR | (b & TFD_NONBLOCK ? O_NONBLOCK : 0)))) { o->pos = a; } *r = fd_new(o, 0, !!(b & TFD_CLOEXEC)); return 1;
    case SYS_timerfd_settime: case SYS_timerfd_gettime: {
        if (!(o = at_fd((int)a)) || o->type != F_TIMER) { *r = -EINVAL; return 1; }
        struct Timer* t = timer_of(o); struct itimerspec* old = (void*)(n == SYS_timerfd_settime ? d : b); unsigned long now = now_ms();
        if (old) { unsigned long left = t->next > now ? t->next - now : 0; old->it_interval = (struct timespec){(time_t)(t->every / 1000), (long)(t->every % 1000) * 1000000}; old->it_value = (struct timespec){(time_t)(left / 1000), (long)(left % 1000) * 1000000}; }
        if (n == SYS_timerfd_settime) {
            const struct itimerspec* s = (void*)c; unsigned long ms = (unsigned long)s->it_value.tv_sec * 1000 + (unsigned long)(s->it_value.tv_nsec + 999999) / 1000000;
            t->every = (unsigned long)s->it_interval.tv_sec * 1000 + (unsigned long)(s->it_interval.tv_nsec + 999999) / 1000000;
            if (ms && (b & TFD_TIMER_ABSTIME)) { struct timespec v; (void)clock_now((int)o->pos, &v); unsigned long at = (unsigned long)v.tv_sec * 1000 + (unsigned long)v.tv_nsec / 1000000; ms = ms > at ? ms - at : 1; }
            t->next = ms ? now + ms : 0; stir();
        }
        *r = 0; return 1; }
    case SYS_open: case SYS_openat: { const char* p = (char*)(n == SYS_open ? a : b); int flags = (int)(n == SYS_open ? b : c);
        if ((flags & O_TMPFILE) == O_TMPFILE) { *r = fd_new(mem_open(), 0, !!(flags & O_CLOEXEC)); return 1; }
        int known = p ? fd_path(p) : -1; if (known >= 0) { *r = fd_again(known, flags); return 1; }
        int pipe = p ? fifo_known(p) : 0, send = (flags & (O_ACCMODE | O_NONBLOCK)) == (O_WRONLY | O_NONBLOCK);
        if (send && p && (pipe ? !W->fifo_read[pipe - 1] : strncmp(p, "/proc/", 6) && strncmp(p, "/dev/", 5) && fifo_file(p))) { *r = -ENXIO; return 1; }
        if (pipe) { if ((flags & O_ACCMODE) != O_WRONLY) W->fifo_read[pipe - 1] = 1; *r = (flags & O_ACCMODE) == O_WRONLY ? sys(SYS_eventfd2, 0, flags & (O_NONBLOCK | O_CLOEXEC), 0, 0, 0, 0) : handed_open(flags); return 1; }
        if (p && (!strcmp(p, "/dev/shm") || !strcmp(p, "/dev/shm/"))) { *r = sys(SYS_openat, AT_FDCWD, (long)"/run/shm", flags, 0, 0, 0); return 1; }     /* its list of names: empty */
        if (p && (flags & O_ACCMODE) == O_RDONLY && (!strcmp(p, "/etc/os-release") || !strcmp(p, "/usr/lib/os-release"))) { if ((o = os_release(p))) o->flags = O_RDONLY | (flags & O_NONBLOCK); *r = fd_new(o, 0, !!(flags & O_CLOEXEC)); return 1; }
        if (p && !strcmp(p, "/etc/mtab") && (flags & O_ACCMODE) == O_RDONLY) { *r = fd_new(list_mounts(0), 0, !!(flags & O_CLOEXEC)); return 1; }
        if (p && !strcmp(p, "/dev/dsp")) { *r = sound_open(flags); return 1; }
        if (shm_folder(p)) { int rc = shm_open_name(p, flags, &o); *r = rc ? rc : fd_new(o, 0, !!(flags & O_CLOEXEC)); return 1; }
        if (!p || (strncmp(p, "/proc", 5) && strncmp(p, "/sys/", 5)) || !(o = made_up(p))) return 0; o->flags = O_RDONLY | (flags & O_NONBLOCK); *r = fd_new(o, 0, !!(flags & O_CLOEXEC)); return 1; }     /* Chromium checks that it cannot write */
    case SYS_unlink: case SYS_unlinkat: { const char* p = (char*)(n == SYS_unlink ? a : b); if (!shm_folder(p)) return 0; *r = shm_unlink_name(p); return 1; }
    case SYS_mkdir: case SYS_mkdirat: case SYS_chmod: case SYS_fchmodat: case SYS_fchmod: {
        int made = n == SYS_mkdir || n == SYS_mkdirat, at = n == SYS_mkdirat || n == SYS_fchmodat; const char* p = (char*)(at ? b : a); mode_t mode = (mode_t)(at ? c : b); struct kstat k;
        if (made && f == (long)modes) return 0;         /* the call in the next line, which comes through here too */
        if (made && (*r = sys(SYS_mkdirat, at ? a : AT_FDCWD, (long)p, mode, 0, 0, (long)modes))) return 1;
        *r = n == SYS_fchmod ? sys(SYS_fstat, a, (long)&k, 0, 0, 0, 0) : sys(SYS_newfstatat, at ? a : AT_FDCWD, (long)p, (long)&k, 0, 0, 0);
        if (!*r) set_mode(k.st_ino, made ? mode & ~umask_value : mode);
        return 1; }
    case SYS_accept: case SYS_accept4: if ((o = at_fd((int)a)) && !o->net) { (void)api->thread_wait(0, 0, 20); *r = -ENOTSOCK; return 1; }     /* Steam asks on and on */
        if (!o || is_unix(o)) return 0; *r = socket_call(n, a, b, c, d, 0, 0); if (*r >= 0) link_taken(at_fd((int)*r), (int)*r); return 1;
    case SYS_statx: *r = lx_statx((int)a, (char*)b, (int)c, (void*)e); return 1;
    case SYS_readlinkat: if (a != AT_FDCWD && ((char*)b)[0] != '/') { char p[512]; int bad = absolute((int)a, (char*)b, p); *r = bad ? bad : sys(SYS_readlink, (long)p, c, d, 0, 0, 0); return 1; } *r = sys(SYS_readlink, b, c, d, 0, 0, 0); return 1;
    case SYS_lstat: if (!link_stat(AT_FDCWD, (char*)a, (void*)b)) return 0; *r = 0; return 1;
    case SYS_newfstatat: if (!(d & AT_SYMLINK_NOFOLLOW) || !link_stat((int)a, (char*)b, (void*)c)) return 0; *r = 0; return 1;
    case SYS_utime: case SYS_utimes: case SYS_futimesat: *r = 0; return 1;     /* times stay as they are */
    case SYS_link: case SYS_linkat: *r = -EPERM; return 1;     /* FAT32 has no second names; programs then use another way */
    case SYS_getdents64: if (!(o = at_fd((int)a)) || o->type != F_MEM) return 0; *r = list_records(o, (char*)b, (size_t)c); return 1;
    case SYS_execve: if (lx_trace && a) { char t[400], *q = put_text(t, "LINUX: starts "); strncpy(q, (char*)a, 300); q[300] = 0; q += strlen(q); put_text(q, "\n"); api->print(t); }
        { char* const* v = without_container((char*)a, (void*)b); if (v) {
            if (lx_trace) { char t[700], *q = put_text(t, "LINUX: without the container:"); for (int i = 0; v[i] && q + strlen(v[i]) < t + 690; i++) { q = put_text(q, " "); q = put_text(q, v[i]); } put_text(q, "\n"); api->print(t); } *r = sys(SYS_execve, (long)v[0], (long)v, c, 0, 0, 0); return 1; } }
        live_add(); return 0;           /* the new program asks for its parent */
    case SYS_setpgid: *r = group_set((int)a, (int)b); return 1;
    case SYS_setsid: *r = session_new(); return 1;
    case SYS_getpgrp: *r = group_of(self_pid, 0); return 1;
    case SYS_getpgid: case SYS_getsid: { int s, g = group_of(a ? (int)a : self_pid, &s); *r = !g ? -ESRCH : n == SYS_getsid ? s : g; return 1; }
    case SYS_ioctl: if ((o = at_fd((int)a)) && o->type == F_SOUND) { *r = sound_ioctl(o, (unsigned long)(unsigned)b, (void*)c); return 1; } if (b != TIOCGPGRP || !(o = at_fd((int)a)) || o->type != F_TTY) return 0; *(int*)c = group_of(self_pid, 0); *r = 0; return 1;     /* who asks is in front */
    case SYS_kill: if ((int)a <= 0 && (int)a != -1) { *r = group_kill(-(int)a, (int)b); return 1; } if ((int)a != self_pid && harmless((int)b) && b && (is_child((int)a) || live_known((int)a))) { *r = 0; return 1; }
        if ((int)b || (int)a <= 0 || (int)a == self_pid || !live_known((int)a)) return 0; *r = 0; return 1;
    case SYS_waitid: *r = lx_waitid((int)a, (int)b, (void*)c, (int)d); return 1;
    case SYS_readlink: { char s[512]; int kind = proc_link((char*)a, s); if (!kind) { *r = -EINVAL; return 1; }
        if (kind < 0 && !strncmp((char*)a, "/proc/", 6)) { long fd = sys(SYS_open, a, O_RDONLY, 0, 0, 0, 0); if (fd >= 0) (void)sys(SYS_close, fd, 0, 0, 0, 0, 0); *r = fd >= 0 ? -EINVAL : -ENOENT; return 1; }
        if (kind < 0 && !link_of(AT_FDCWD, (char*)a, s)) { struct kstat k; *r = sys(SYS_stat, a, (long)&k, 0, 0, 0, 0); if (!*r) *r = -EINVAL; return 1; }
        size_t l = strlen(s); if (l > (size_t)c) l = (size_t)c; memcpy((void*)b, s, l); *r = (long)l; return 1; }
    case SYS_getcwd: { char p[512]; if (api->cwd_get(p, sizeof(p))) { *r = -ENOENT; return 1; } char out[512]; const char* q = lx_outside(p, out); if (strlen(q) + 1 > (size_t)b) { *r = -ERANGE; return 1; } strcpy((char*)a, q); *r = (long)strlen(q) + 1; return 1; }
    case SYS_uname: { struct utsname* u = (void*)a; memset(u, 0, sizeof(*u)); strcpy(u->sysname, "Linux"); strcpy(u->nodename, "sdos"); strcpy(u->release, "6.1.0-sdos"); strcpy(u->version, SYSTEM_NAME); strcpy(u->machine, "x86_64"); *r = 0; return 1; }
    case SYS_getrlimit: if (a != RLIMIT_STACK) return 0; ((struct rlimit*)b)->rlim_cur = ((struct rlimit*)b)->rlim_max = 1UL << 20; *r = 0; return 1;     /* the size of thread stacks */
    case SYS_futex: *r = lx_futex((int*)a, (int)b, (int)c, (void*)d, (int)f); return 1;
    case SYS_sendmmsg: case SYS_recvmmsg: {         /* many at once: one after the other; glibc asks for names so */
        struct mmsghdr { struct msghdr h; unsigned size; }* m = (void*)b; long k = 0, rc = 0; if (!m) { *r = -EFAULT; return 1; }
        for (; k < (long)(unsigned)c && k < 1024; k++) { rc = __sdos_syscall(n == SYS_sendmmsg ? SYS_sendmsg : SYS_recvmsg, a, (long)&m[k].h, (d & ~0x10000L) | (k && n == SYS_recvmmsg ? MSG_DONTWAIT : 0), 0, 0, 0); if (rc < 0) break; m[k].size = (unsigned)rc; }
        *r = k ? k : rc; return 1; }
    case SYS_sendfile: {
        char* t = api->mem_alloc(65536); off_t* at = (void*)c; long all = 0, rc = 0; if (!t) { *r = -ENOMEM; return 1; }
        while ((size_t)all < (size_t)d) { size_t k = (size_t)d - (size_t)all; if (k > 65536) k = 65536; rc = at ? sys(SYS_pread64, b, (long)t, (long)k, *at, 0, 0) : sys(SYS_read, b, (long)t, (long)k, 0, 0, 0); if (rc <= 0) break;
            long got = rc, done = 0; while (done < got && (rc = sys(SYS_write, a, (long)t + done, got - done, 0, 0, 0)) > 0) done += rc;
            if (at) *at += done; else if (done < got) (void)sys(SYS_lseek, b, done - got, SEEK_CUR, 0, 0, 0);
            all += done; if (rc < 0) break; }
        api->mem_free(t); *r = all ? all : rc; return 1; }
    case SYS_fcntl: if (b < 1031 || b > 1034) return 0; *r = at_fd((int)a) ? 0 : -EBADF; return 1;       /* seals, pipe size */
    case SYS_socket: if (a == AF_NETLINK && c == 15) { *r = sys(SYS_eventfd2, 0, b & (SOCK_NONBLOCK | SOCK_CLOEXEC), 0, 0, 0, 0); if (*r >= 0 && (o = at_fd((int)*r))) strcpy(o->path, "N"); return 1; }
        if (a != AF_UNIX) return 0;
        if ((o = socket_new(SOCK_STREAM, b & SOCK_NONBLOCK ? O_NONBLOCK : 0))) { o->path[0] = 'U'; if ((b & 15) != SOCK_STREAM) o->net->kind = SOCK_SEQPACKET; }
        *r = fd_new(o, 0, !!(b & SOCK_CLOEXEC)); return 1;
    case SYS_socketpair: if ((b & 15) != SOCK_SEQPACKET && (b & 15) != SOCK_DGRAM) return 0;
        if (!(*r = sys(SYS_socketpair, a, (b & ~15L) | SOCK_STREAM, 0, d, 0, 0))) at_fd(((int*)d)[0])->net->kind = at_fd(((int*)d)[1])->net->kind = SOCK_SEQPACKET;
        return 1;
    case SYS_listen: if (!(o = at_fd((int)a)) || !o->net) return 0; if (!is_unix(o)) { *r = port_listen((int)a, o, (int)b); return 1; } if (o->net->state != S_NEW || !o->path[1]) { *r = -EINVAL; return 1; } o->net->state = S_LISTEN; *r = 0; return 1;
    case SYS_setsockopt: if (!(o = at_fd((int)a)) || !is_news(o)) return 0; *r = 0; return 1;
    case SYS_sendto: case SYS_recvfrom: { if ((o = at_fd((int)a)) && is_news(o)) { *r = news_call(n, a, o, b, c); return 1; } if (!o || !is_message(o)) return 0; struct iovec v = {(void*)b, (size_t)c}; struct msghdr m = {.msg_iov = &v, .msg_iovlen = 1}; *r = n == SYS_sendto ? message_send(o, &m, (int)d) : message_receive(o, &m, (int)d); return 1; }
    case SYS_connect: case SYS_getpeername: case SYS_getsockname: case SYS_sendmsg: case SYS_recvmsg: case SYS_bind: case SYS_getsockopt:
        if (!(o = at_fd((int)a))) return 0;
        if (is_news(o)) { *r = news_call(n, a, o, b, c); return 1; }
        if ((n == SYS_sendmsg || n == SYS_recvmsg) && is_message(o)) { *r = n == SYS_sendmsg ? message_send(o, (void*)b, (int)c) : message_receive(o, (void*)b, (int)c); return 1; }
        if (n == SYS_getsockopt && b == SOL_SOCKET && c == SO_TYPE && o->net && o->net->kind == SOCK_SEQPACKET) { *(int*)d = SOCK_SEQPACKET; *(socklen_t*)e = 4; *r = 0; return 1; }
        if (n == SYS_sendmsg && o->net && o->net->state == S_PAIR) { *r = unix_send(o, (void*)b, (int)c); return 1; }
        if (n == SYS_recvmsg && o->net && o->net->state == S_PAIR) { *r = unix_receive(o, (void*)b, (int)c); return 1; }
        if (!is_unix(o) && o->net && b && (size_t)c >= 2 && (n == SYS_bind || n == SYS_connect) && ((struct sockaddr_in*)b)->sin_family == AF_INET) { *r = n == SYS_bind ? port_bind((int)a, o, (void*)b) : port_connect((int)a, o, (void*)b, (socklen_t)c); return 1; }
        if (!is_unix(o)) return 0;
        if (n == SYS_getsockopt) { if (b != SOL_SOCKET || c != SO_PEERCRED) return 0; int* v = (void*)d; if (*(socklen_t*)e < 12) { *r = -EINVAL; return 1; } v[0] = self_pid; v[1] = v[2] = 0; *(socklen_t*)e = 12; *r = 0; return 1; }
        *r = n == SYS_connect ? unix_connect(o, (void*)b, (socklen_t)c) : n == SYS_bind ? unix_bind(o, (void*)b, (socklen_t)c) : unix_name(o, (char*)b, (socklen_t*)c); return 1;
    case SYS_fadvise64: case SYS_prctl: case SYS_getpriority: case SYS_setpriority: case SYS_sched_getscheduler: case SYS_sched_setscheduler: case SYS_mlockall: case SYS_syncfs: case SYS_setregid: case SYS_setreuid: case SYS_capset: *r = 0; return 1;
    case SYS_sched_getparam: *(int*)b = 0; *r = 0; return 1;
    case SYS_sched_get_priority_max: case SYS_sched_get_priority_min: *r = a == 1 || a == 2 ? n == SYS_sched_get_priority_max ? 99 : 1 : 0; return 1;
    /* Watching files: allowed, but nothing is ever reported. */
    case SYS_inotify_init: case SYS_inotify_init1: *r = sys(SYS_eventfd2, 0, n == SYS_inotify_init1 ? a : 0, 0, 0, 0, 0); return 1;
    case SYS_inotify_add_watch: { static int watch; struct kstat k; if (!at_fd((int)a)) { *r = -EBADF; return 1; } *r = sys(SYS_newfstatat, AT_FDCWD, b, (long)&k, 0, 0, 0); if (!*r) *r = __sync_add_and_fetch(&watch, 1); return 1; }
    case SYS_semget: *r = sem_get((int)a, (int)b, (int)c); return 1;
    case SYS_semop: *r = sem_op((int)a, (void*)b, (size_t)c, 0); return 1;
    case SYS_semtimedop: *r = sem_op((int)a, (void*)b, (size_t)c, (void*)d); return 1;
    case SYS_semctl: *r = sem_control((int)a, (int)b, (int)c, d); return 1;
    case SYS_mknod: case SYS_mknodat: { const char* p = (char*)(n == SYS_mknod ? a : b); mode_t mode = (mode_t)(n == SYS_mknod ? b : c); *r = (mode & S_IFMT) == S_IFIFO ? fifo_make(p, mode) : -EPERM; return 1; }
    case SYS_symlinkat: *r = sys(SYS_symlink, a, c, 0, 0, 0, 0); return 1;
    case SYS_symlink: {                             /* the link stands for SDOS, too: "/x" is x in the tree */
        const char* to = (char*)a; if (to[0] != '/' || !strncmp(to, "/dev/", 5) || !strncmp(to, "/proc/", 6) || lx_native(to) || strlen(to) + lx_root_size >= 500) return 0;
        char p[512]; if (!strncmp(to, lx_root, lx_root_size) && to[lx_root_size] == '/') return 0;
        strcpy(p, lx_root); strcat(p, to); size_t l = strlen(p); while (l > lx_root_size && p[l - 1] == '/') p[--l] = 0;
        *r = sys(SYS_symlink, (long)p, b, 0, 0, 0, 0); return 1; }
    case SYS_inotify_rm_watch: *r = at_fd((int)a) ? 0 : -EBADF; return 1;
    }
    return 0;
}

/* ---- from the SYSCALL instruction and back ------------------------------------ */
struct Regs { unsigned long r15, r14, r13, r12, rbp, rbx, rax, rdi, rsi, rdx, r10, r8, r9, flags, rip, rsp; };
void lx_entry(void), lx_go(struct Regs*) __attribute__((noreturn));
__asm__(".text\n.globl lx_entry,lx_go\n"
"lx_entry: push %rbx; push %rbp; push %r12; push %r13; push %r14; push %r15; mov %rsp,%rdi; mov %rsp,%rbx\n"
" sub $512,%rsp; fxsave (%rsp); call lx_syscall; fxrstor (%rsp); mov %rbx,%rsp; jmp 1f\n"
"lx_go: mov %rdi,%rsp\n"
"1: pop %r15; pop %r14; pop %r13; pop %r12; pop %rbp; pop %rbx; pop %rax; pop %rdi; pop %rsi; pop %rdx; pop %r10; pop %r8; pop %r9; popfq; pop %rcx; pop %rsp; jmp *%rcx\n");
static int lx_child(void* p) {
    struct Regs r = *(struct Regs*)p; api->mem_free(p); (void)api->thread_set_syscall_handler(lx_entry); r.rax = 0; lx_go(&r);
}
static long lx_clone(struct Regs* r) {
    unsigned long flags = r->rdi;
    if (!(flags & 0x10000) && (flags & 0x800000) && r->rsi) return -EPERM;         /* a crash reporter that wants to look at us */
    if (!(flags & 0x10000)) {
        int shared = (flags & 0x4100) == 0x4100;    /* CLONE_VM | CLONE_VFORK */
        unsigned long start = now_ms(); long pid = do_fork(shared ? r->rsp : 0); if (!pid && r->rsi) r->rsp = r->rsi;
        if (pid > 0 && lx_trace) { char t[120], *q = put_text(t, shared ? "LINUX: vfork " : "LINUX: fork "); q = put_number(q, now_ms() - start); q = put_text(q, " ms\n"); *q = 0; api->print(t); }
        return pid;
    }
    struct Regs* copy = api->mem_alloc(sizeof(*copy)); if (!copy) return -EAGAIN;
    *copy = *r; copy->rsp = r->rsi; int* own = (void*)r->r10;
    int id = __clone(lx_child, (void*)r->rsi, (int)flags, copy, (flags & 0x100000) ? (int*)r->rdx : 0, (void*)r->r8, (flags & 0x200000) ? own : 0);
    if (id < 0) api->mem_free(copy); else if ((flags & 0x1000000) && own) *own = id;
    return id;
}
/* For -f and -w: the libraries that were loaded, and where each thread is. */
static struct { unsigned long at, size; char name[40]; } lx_libs[320]; static int lx_lib_count;
static struct Wait { void* who; long n, a, b, c; unsigned long since, ip, sp; } waits[256];
static void lib_add(const char* path, unsigned long at, unsigned long size) {
    int i = __sync_fetch_and_add(&lx_lib_count, 1); if (i >= 320) return; const char* base = strrchr(path, '/'); strncpy(lx_libs[i].name, base ? base + 1 : path, 39); lx_libs[i].size = size; lx_libs[i].at = at;
    if (size > 1UL << 20) { char s[160], *q = s; q = put_text(q, "LINUX: library "); q = put_text(q, lx_libs[i].name); q = put_text(q, " at "); q = put_hex(q, at); q = put_text(q, " size "); q = put_hex(q, size); q = put_text(q, "\n"); *q = 0; api->print(s); }
}
static int lib_place(char** q, unsigned long v) {
    for (int i = 0; i < 320 && i < lx_lib_count; i++) if (v >= lx_libs[i].at && v < lx_libs[i].at + lx_libs[i].size) { *q = put_text(*q, " "); *q = put_text(*q, lx_libs[i].name); *q = put_text(*q, "+"); *q = put_hex(*q, v - lx_libs[i].at); return 1; }
    return 0;
}
static struct Wait* wait_slot(void) {
    void* me = self(); unsigned h = (unsigned)((unsigned long)me >> 6) % 256; for (int i = 0; i < 256; i++) { struct Wait* w = &waits[(h + (unsigned)i) % 256]; if (w->who == me) return w; if (!w->who && __sync_bool_compare_and_swap(&w->who, 0, me)) return w; } return 0;
}
static void wait_report(void) {
    static unsigned long last; unsigned long now = now_ms(), was = last; if (!was) { (void)__sync_bool_compare_and_swap(&last, 0, now); return; } if (now - was < (lx_trace == 4 ? 15000 : 90000) || !__sync_bool_compare_and_swap(&last, was, now)) return;
    for (int i = 0; i < 256; i++) {
        struct Wait w = waits[i]; if (!w.who || w.since + 4000 > now) continue; char t[900], *q = put_text(t, "WAIT "); q = put_number(q, (unsigned long)self_pid); q = put_text(q, " "); q = put_hex(q, (unsigned long)w.who); q = put_text(q, " "); q = put_number(q, (now - w.since) / 1000);
        if (w.n < 0) q = put_text(q, " s without a call, last at"); else { q = put_text(q, " s in "); q = put_number(q, (unsigned long)w.n); q = put_text(q, "("); q = put_hex(q, (unsigned long)w.a); q = put_text(q, ","); q = put_hex(q, (unsigned long)w.b); q = put_text(q, ","); q = put_hex(q, (unsigned long)w.c); q = put_text(q, ")"); }
        if (w.n == SYS_read || w.n == SYS_pread64) { struct Open* f = at_fd((int)w.a); char* z = q; q = put_text(q, " fd:"); if (!f) q = put_text(q, "none"); else if (f->type == F_FILE) { const char* base = strrchr(f->path, '/'); q = put_text(q, base ? base + 1 : f->path); for (; z < q; z++) if (z[0] == ' ' && z[1] != 'f') *z = '_'; } else { q = put_text(q, "type"); q = put_number(q, (unsigned long)f->type); } }
        (void)lib_place(&q, w.ip); int k = 0;
        for (int j = 0; w.sp && j < 400 && k < 14; j++) { unsigned long v = ((unsigned long*)w.sp)[j]; char* before = q; if (v < 0x1000000 || v >> 36 || !lib_place(&q, v)) continue; const unsigned char* c = (void*)v; if (c[-5] == 0xe8 || c[-6] == 0xff || c[-2] == 0xff || c[-3] == 0xff) k++; else { q = before; *q = 0; } }
        put_text(q, "\n"); api->print(t);
    }
}
/* With -t: which functions ended a program that reports an error, or aborted it. Only what stands behind a call. */
static int after_call(unsigned long v) { const unsigned char* c = (void*)v; return c[-5] == 0xe8 || c[-6] == 0xff || c[-2] == 0xff || c[-3] == 0xff; }
static void exit_report(const struct Regs* r, const char* what, unsigned long code) {
    char t[900], *q = put_text(t, what); q = put_number(q, code); q = put_text(q, ") called from"); const unsigned long* s = (const unsigned long*)r->rsp;
    int n = 700; if ((char*)s < stack_top && (char*)s > stack_top - STACK_SIZE && stack_top - (char*)s < 5600) n = (int)((stack_top - (char*)s) / 8);
    (void)lib_place(&q, r->rip); for (int i = 0; i < n; i++) if (s[i] > 0x100000 && !(s[i] >> 40)) { char* z = q; if (!lib_place(&q, s[i])) continue; if (!after_call(s[i])) { q = z; *q = 0; } if (q > t + 800) { put_text(q, "\n"); api->print(t); q = put_text(t, "LINUX: and"); } }
    put_text(q, "\n"); api->print(t);
}
/* With -t, every 20 s: how much memory each of the programs has, and what is left. */
static void memory_report(void) {
    static unsigned calls; if (__sync_fetch_and_add(&calls, 1) & 1023) return;
    unsigned long now = now_ms(), was = W->memory_told; if (now - was < 20000 || !__sync_bool_compare_and_swap(&W->memory_told, was, now)) return;
    struct ProcessInfo* p = api->mem_alloc(sizeof(*p)); if (!p) return; struct SystemUsage u; memset(&u, 0, sizeof(u)); (void)api->system_usage(&u, sizeof(u));
    char t[900], *q = put_text(t, "MEMORY MB: free "); q = put_number(q, u.heap_free >> 20); q = put_text(q, " of "); q = put_number(q, u.heap_total >> 20);
    for (usize i = 0; q < t + 800 && api->proc_list(i, p) > 0; i++) { struct ProcessUsage g; memset(&g, 0, sizeof(g)); if (!api->proc_usage || api->proc_usage(p->pid, &g, sizeof(g)) || g.heap_owned_bytes < 8UL << 20) continue; const char* name = "?"; for (unsigned k = 0; k < sizeof(W->live) / sizeof(*W->live); k++) if (W->live[k].real == p->pid) name = W->live[k].name; q = put_text(q, ", "); q = put_text(q, name); q = put_text(q, " "); q = put_number(q, g.heap_owned_bytes >> 20); }
    put_text(q, "\n"); api->print(t); api->mem_free(p);
}
__attribute__((used)) void lx_syscall(struct Regs* r) {
    if (lx_trace) memory_report();
    long n = (long)r->rax; if (n == SYS_exit_group && lx_trace && (r->rdi & 255) && !S->fork) exit_report(r, "LINUX: exit(", r->rdi & 255); if (n == SYS_tgkill && lx_trace && (r->rdx == SIGABRT || r->rdx == SIGTRAP)) exit_report(r, "LINUX: signal(", r->rdx); struct Wait* w = lx_trace >= 3 && lx_tls ? wait_slot() : 0;
    if (w) { w->n = n; w->a = (long)r->rdi; w->b = (long)r->rsi; w->c = (long)r->rdx; w->ip = r->rip; w->sp = r->rsp; w->since = now_ms(); wait_report(); }
    if (n == SYS_vfork) { struct Regs v = *r; v.rdi = 0x4100 | SIGCHLD; v.rsi = 0; if (S->stop) park(); r->rax = (unsigned long)lx_clone(&v); }
    else if (n == SYS_clone) { if (S->stop) park(); r->rax = (unsigned long)lx_clone(r); }
    else r->rax = (unsigned long)__sdos_syscall(n, (long)r->rdi, (long)r->rsi, (long)r->rdx, (long)r->r10, (long)r->r8, (long)r->r9);
    if (w) { unsigned j = (unsigned)(w - waits), i = past_at[j]++ & 15; past[j][i].who = self(); past[j][i].n = n; past[j][i].a = (long)r->rdi; past[j][i].b = (long)r->rsi; past[j][i].c = (long)r->rdx; past[j][i].r = (long)r->rax; past[j][i].ip = r->rip; past[j][i].sp = r->rsp; }
    long rc = (long)r->rax; int failed = rc < 0 && rc > -4096, often = n == SYS_clock_gettime || (n == SYS_accept && rc == -ENOTSOCK);
    if (n == SYS_execve && failed && S->fork) live_drop();
    if (w) {
        w->n = -1; w->since = now_ms(); if (n == SYS_exit) w->who = 0;
    }
    if (lx_trace) {
        if (n == SYS_mmap && !r->rdi && (int)r->r8 >= 0 && !(r->r10 & MAP_ANONYMOUS) && r->rsi > 0x1000 && (long)r->rax > 0) { struct Open* f = at_fd((int)r->r8); if (f && f->type == F_FILE) lib_add(f->path, r->rax, r->rsi); }
    }
    if ((lx_trace == 2 && !often) || (lx_trace && rc == -ENOSYS) || (lx_trace == 4 && failed && (n == SYS_mmap || n == SYS_mremap || n == SYS_clone)) || (lx_trace == 3 && !often && ((failed && rc != -EAGAIN && rc != -ENOENT && rc != -ETIMEDOUT) || n == SYS_openat || n == SYS_open || (n == SYS_mmap && !r->rdi && (int)r->r8 >= 0 && !(r->r10 & MAP_ANONYMOUS)) || n == SYS_connect || n == SYS_clone || n == SYS_execve))) {
        char t[200], *q = put_text(t, "LX "); q = put_number(q, (unsigned long)n); q = put_text(q, "("); q = put_hex(q, r->rdi); q = put_text(q, ","); q = put_hex(q, r->rsi); q = put_text(q, ","); q = put_hex(q, r->rdx);
        q = put_text(q, ") = "); if ((long)r->rax < 0 && (long)r->rax > -4096) { q = put_text(q, "-"); q = put_number(q, -r->rax); } else q = put_hex(q, r->rax);
        if (n == SYS_openat && r->rsi) { q = put_text(q, " "); strncpy(q, (char*)r->rsi, 80); q[80] = 0; q += strlen(q); }
        if (n == SYS_open && r->rdi) { q = put_text(q, " "); strncpy(q, (char*)r->rdi, 80); q[80] = 0; q += strlen(q); }
        put_text(q, "\n"); api->print(t);
    }
}
/* Linux too keeps what programs write in memory for a while. All programs of a start ask for it. */
static void lazy_ask(int on) { static unsigned last; unsigned now = (unsigned)now_ms(); if (!api->fs_lazy_writes || (on && last && now - last < 1000)) return; last = now | 1; (void)api->fs_lazy_writes(on); }
/* LINUX -q: programs like Steam hide in the tray when their window is closed, and SDOS has no tray for them. So
   when the user has closed the last window and none came back for 5 s, the first program gets SIGTERM as at the
   end of a session on Linux. What still runs 30 s later is ended. A second click on the cross of a window that
   did not react to the first one does the same, with 10 s. */
static void quit_look(void) {
    static unsigned long looked; unsigned long now = now_ms(); if (now - looked < 500) return;
    looked = now;
    /* The first program crashed: nobody else would notice the end, and Linux too ends all when that one goes. */
    static unsigned long first_seen; if (self_pid != W->first && W->quit != 2 && now - first_seen > 2000) {
        first_seen = now; struct ProcessInfo* p = api->mem_alloc(sizeof(*p)); int there = !p; for (usize i = 0; !there && api->proc_list(i, p) > 0; i++) there = p->pid == W->first;
        api->mem_free(p); if (!there) { W->forced = 1; W->quit_at = now; W->quit = 2; }
    }
    if (W->quit == 2) { if (now - W->quit_at > (W->forced ? 10000 : 30000)) leave(SIGKILL); return; }
    if (self_pid != W->first || (!W->forced && (!W->closed || now - W->empty_at < 5000))) return;
    if (!W->forced) for (int i = 0; i < 64; i++) if (W->live[i].window && live_known(W->live[i].pid)) return;
    W->quit_at = now; W->quit = 2; if (lx_trace) api->print("LINUX: the last window was closed, ending the programs\n");
    (void)__sync_fetch_and_or(&pending, 1UL << (SIGTERM - 1));
}
/* All shared memory, W too, belongs to the first program and is freed with it: it must be the last one to go.
   Otherwise the others go on writing to memory that SDOS has given to somebody else. With LINUX -q what is
   still there after 10 s ends itself in quit_look(), and after 15 s it is ended from here. */
static void others_wait(void) {
    unsigned long from = now_ms(); if (W->quit && W->quit != 2) { W->forced = 1; W->quit_at = from; W->quit = 2; }
    for (int said = 0;;) {
        world_clean(); int more = 0, end = W->quit && now_ms() - from > 15000;
        for (int i = 0; i < 64; i++) if (W->owners[i].s && W->owners[i].s != S) { more++; if (end) (void)api->proc_kill((int)W->owners[i].real); }
        if (!more) return;
        if (!said && !W->quit && now_ms() - from > 2000) { said = 1; api->print("LINUX: programs started from here still run, waiting for them (Ctrl+C ends them)\n"); }
        (void)api->thread_wait(0, 0, 100);
    }
}
static void lx_service(void) { if (W->quit && !S->fork && !current()) quit_look(); if (!S->fork && !current()) handed_look(); if (!S->fork) lazy_ask(1); if (lx_trace == 4 && !S->fork) wait_report(); if (display_on && !S->fork && !current()) display_pump(); }

/* ---- loading ------------------------------------------------------------------- */
struct Image { char* bias; unsigned long entry, headers; int count; char loader[256]; };
static int read_part(const char* path, unsigned long at, char* to, size_t n) {
    while (n) { usize got = 0, part = n > FS_IO_MAX ? FS_IO_MAX : n; if (api->fs_read_area(path, at, to, part, &got) || !got) return -1; at += got; to += got; n -= got; }
    return 0;
}
static int* fixed_owner(void) { return (int*)FIXED_HIGH; }        /* magic, process */
/* In the AppOS mode SDOS only runs programs in certain folders. Linux programs are no way around that. */
static int may_run(const char* path) {
    static struct UserAppModeRequest r; memset(&r, 0, sizeof(r)); r.size = sizeof(r); if (strlen(path) >= sizeof(r.path)) return 0; strcpy(r.path, path);
    return !api->user_control || api->user_control(USER_APP_MODE, (const struct UserRequest*)&r, (struct UserInfo*)&r, sizeof(r)) || !r.on || r.allowed;
}
static int load(const char* path, struct Image* m) {
    static char head[4096]; usize got = 0; const Elf64_Ehdr* h = (void*)head; memset(head, 0, sizeof(head));
    if (api->fs_read_area(path, 0, head, sizeof(head), &got) || got < sizeof(*h) || memcmp(head, "\177ELF", 4)) { say("not a Linux program: ", path, ""); return -1; }
    if (head[4] != 2 || h->e_machine != EM_X86_64) { say(path, " is for another processor; only x86_64 programs run here", ""); return -1; }
    if (!may_run(path)) { say(path, " may not run: SDOS is in the AppOS mode", ""); return -1; }
    if ((h->e_type != ET_DYN && h->e_type != ET_EXEC) || h->e_phentsize != sizeof(Elf64_Phdr) || h->e_phoff + h->e_phnum * sizeof(Elf64_Phdr) > got) { say("damaged program: ", path, ""); return -1; }
    const Elf64_Phdr* p = (void*)(head + h->e_phoff); unsigned long low = ~0UL, high = 0; m->loader[0] = 0; m->headers = 0; m->count = h->e_phnum;
    for (int i = 0; i < h->e_phnum; i++) {
        if (p[i].p_type == PT_INTERP && p[i].p_filesz < sizeof(m->loader) && read_part(path, p[i].p_offset, m->loader, p[i].p_filesz)) return -1;
        if (p[i].p_type != PT_LOAD) continue;
        if (p[i].p_vaddr < low) low = p[i].p_vaddr;
        if (p[i].p_vaddr + p[i].p_memsz > high) high = p[i].p_vaddr + p[i].p_memsz;
    }
    if (low >= high) { say("damaged program: ", path, ""); return -1; }
    low &= ~4095UL;
    if (h->e_type == ET_EXEC) {
        int* own = fixed_owner();
        if (low < FIXED_LOW) {                                     /* a Unity game: steam/unity.c does the same at any address */
            char t[512]; const char* e = strrchr(path, '/'); size_t n = e ? (size_t)(e - path) : 0; usize size = 0;
            if (e && n + 20 < sizeof(t)) { memcpy(t, path, n); strcpy(t + n, "/UnityPlayer.so"); if (!api->fs_get_file_size(t, &size) && size) { strcpy(t, lx_root); strcat(t, "/usr/lib/sdos/unity-player"); if (!api->fs_get_file_size(t, &size) && size) return load(t, m); } }
        }
        if (low < FIXED_LOW || high > FIXED_HIGH) { say(path, " only runs at its own address, and SDOS needs the memory there", ""); return -1; }
        int alone = !api->mem_window || api->mem_window();         /* all programs share these addresses: only one at a time */
        if (alone && own[0] == 0x4c584658 && own[1] != api->proc_getpid() && running(own[1])) { say(path, " needs the memory of another running program", ""); return -1; }
        if (alone) { own[0] = 0x4c584658; own[1] = api->proc_getpid(); } m->bias = 0; lx_fixed = ((high + 4095) & ~4095UL) - FIXED_LOW; memset((void*)FIXED_LOW, 0, lx_fixed);
    } else { char* base = map(high - low, 1); if (!base) { say("not enough memory for ", path, ""); return -1; } m->bias = base - low; }
    for (int i = 0; i < h->e_phnum; i++) if (p[i].p_type == PT_LOAD) {
        if (read_part(path, p[i].p_offset, m->bias + p[i].p_vaddr, p[i].p_filesz)) { say("cannot read ", path, ""); return -1; }
        if (h->e_phoff >= p[i].p_offset && h->e_phoff < p[i].p_offset + p[i].p_filesz) m->headers = (unsigned long)m->bias + p[i].p_vaddr + h->e_phoff - p[i].p_offset;
    }
    if (lx_trace) lib_add(path, (unsigned long)m->bias + low, high - low);
    m->entry = (unsigned long)m->bias + h->e_entry; return 0;
}
static int split(char* text, char** v, int room) {
    int n = 0; char* w = text;
    while (n < room) {
        while (*text == ' ' || *text == '\t') text++;
        if (!*text) break;
        v[n++] = w; char quote = 0;
        for (; *text && (quote || (*text != ' ' && *text != '\t')); text++) {
            if (quote ? *text == quote : *text == '"' || *text == '\'') quote = quote ? 0 : *text;
            else *w++ = *text;
        }
        if (*text) text++;
        *w++ = 0;
    }
    return n;
}
/* The root folder: /LINUX, or LINUX on a mounted drive. */
static int set_root(const char* p) { size_t n = strlen(p); while (n > 1 && p[n - 1] == '/') n--; if (n < 2 || n >= 200 || p[0] != '/') return -1; memcpy(lx_root, p, n); lx_root[n] = 0; lx_root_size = n; return api->fs_is_dir(lx_root) ? 0 : -1; }
static void find_root(void) {
    if (api->fs_is_dir(lx_root)) return;
    for (usize i = 0; i < api->fs_get_mount_count(); i++) {
        struct FsMountInfo m; char t[256]; memset(&m, 0, sizeof(m)); if (api->fs_get_mount_info(i, &m) < 0 || strlen(m.mount_path) > 200) continue;
        strcpy(t, m.mount_path); if (t[strlen(t) - 1] == '/') t[strlen(t) - 1] = 0;
        strcat(t, "/LINUX"); if (api->fs_is_dir(t)) { strcpy(lx_root, t); lx_root_size = strlen(t); return; }
    }
}
static int find_program(const char* name, char* out) {
    static const char* const where[] = {"", "/usr/bin/", "/bin/", "/usr/local/bin/", "/usr/sbin/", "/sbin/", "/opt/"};
    for (unsigned i = strchr(name, '/') ? 0 : 1; i < sizeof(where) / sizeof(*where); i++) {
        char t[600]; strcpy(t, where[i]); if (strlen(name) > 400) return -1;
        strcat(t, name); if (!absolute(AT_FDCWD, t, out) && api->fs_is_file(out)) return 0;
        if (strchr(name, '/')) return -1;
    }
    return absolute(AT_FDCWD, name, out) || !api->fs_is_file(out) ? -1 : 0;
}
#include "memfolder.h"
static void lx_begin(void* p) { struct Regs r; memset(&r, 0, sizeof(r)); r.rip = *(unsigned long*)p; r.rsp = ((unsigned long*)p)[1]; r.flags = 0x202; lx_go(&r); }
void app_main(const struct KernelApi* given) {
    static char line[PROC_ARGS_MAX]; static char* words[128];
    static char* env[] = {"HOME=/root", "USER=root", "LOGNAME=root", "TMPDIR=/tmp", "PATH=/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin", "TERM=dumb", "SHELL=/bin/sh", "LANG=C",
                          "DISPLAY=:0", "WAYLAND_DISPLAY=wayland-0", "XDG_RUNTIME_DIR=/run/user/0", "XDG_SESSION_TYPE=x11", "GLIBC_TUNABLES=glibc.malloc.arena_max=1:glibc.pthread.rseq=0", 0, 0, 0, 0, 0, 0, 0, 0, 0};
    api = given;
    struct Shared* s = api->mem_alloc(sizeof(*s)); char* stack = api->mem_alloc(STACK_SIZE); char* helper = api->mem_alloc(65536);
    if (!s || !stack || !helper) { api->print("Not enough memory.\n"); return; }
    memset(s, 0, sizeof(*s)); S = s; s->helper_stack = helper; s->next_pid = 100000 + api->proc_getpid() * 64;
    s->tty.c_iflag = ICRNL; s->tty.c_oflag = OPOST | ONLCR; s->tty.c_cflag = CS8 | CREAD | B38400; s->tty.c_lflag = ICANON | ECHO | ECHOE | ISIG | IEXTEN;
    s->tty.c_cc[VMIN] = 1; s->tty.c_cc[VERASE] = 8; s->tty.c_cc[VEOF] = 4; s->tty.c_cc[VINTR] = 3;
    self_pid = api->proc_getpid(); parent_pid = 1; int argc; char* const* argv = words; char* const* envp = env; char path[512];
    struct ProcessInfo* pi = api->mem_alloc(sizeof(*pi)); strcpy(lx_own, "/SDOS/TERM/TOOLS/LINUX.BIN");
    for (usize i = 0; pi && api->proc_list(i, pi) > 0; i++) if (pi->pid == self_pid && pi->path[0]) { strncpy(lx_own, pi->path, sizeof(lx_own) - 1); break; }
    api->mem_free(pi); find_root();
    strncpy(line, api->get_command_line(), sizeof(line) - 1);
    if (!strncmp(line, "@sdx:", 5)) {
        uintptr_t x = 0; for (char* q = line + 5; *q; q++) x = x << 4 | (uintptr_t)(*q <= '9' ? *q - '0' : *q - 'a' + 10);
        struct Exec* given_exec = (void*)x; if (given_exec->magic != EXEC_MAGIC) return;
        s->exec = given_exec; W = given_exec->world; lx_trace = W->trace; lx_host = W->host; (void)set_root(W->root); mf_start(); self_pid = given_exec->pid; strcpy(path, given_exec->path); argv = given_exec->argv; envp = given_exec->envp; for (argc = 0; argv[argc]; argc++);
        for (int i = 0; i < EXEC_FDS; i++) if (given_exec->fd[i].from) fds[i].open = &given_exec->fd[i].open;
    } else {
        argc = split(line, words, 126); words[argc] = 0; char** first = words; const char* mem[4]; int mems = 0, vars = 0, quit = 0; while (env[vars]) vars++; const int own_vars = vars;
        lx_host = 1; while (argc && first[0][0] == '-') {
            if (!strcmp(first[0], "-r") && argc > 1) { if (set_root(first[1])) { say("not a folder: ", first[1], ""); return; } first++; argc--; } else if (!strcmp(first[0], "-m") && argc > 1 && first[1][0] == '/' && first[1][1] && strlen(first[1]) < 200 && mems < 4) { mem[mems++] = first[1]; first++; argc--; } else if (!strcmp(first[0], "-e") && argc > 1 && strchr(first[1], '=') && vars < own_vars + 8) {      /* a variable, in place of one of ours */
                size_t n = (size_t)(strchr(first[1], '=') - first[1]) + 1; int i = 0; while (i < vars && strncmp(env[i], first[1], n)) i++; env[i] = first[1]; if (i == vars) vars++; first++; argc--;
            } else if (!strcmp(first[0], "--no-host-volumes")) lx_host = 0; else if (!strcmp(first[0], "-q")) quit = 1; else if (!strcmp(first[0], "-t")) lx_trace = 1; else if (!strcmp(first[0], "-T")) lx_trace = 2; else if (!strcmp(first[0], "-f")) lx_trace = 3; else if (!strcmp(first[0], "-w")) lx_trace = 4; else { argc = 0; break; }
            first++; argc--;
        }
        if (!argc) {
            api->print("Runs programs made for Linux (x86_64).\n  LINUX PROGRAM [ARGUMENTS]     -t: show system calls that are missing, -T: all\n                                -w: threads that wait for more than 4 s\n                                -r FOLDER: use it in place of LINUX\n                                -m /FOLDER: keep its files in memory only, for caches\n                                -e NAME=VALUE: a variable for the program\n                                -q: end the programs when their last window is closed\n                                --no-host-volumes: without /mnt/host, the drives of SDOS\nPROGRAM is a path or a name in ");
            api->print(lx_root); api->print("/usr/bin. Libraries belong into the same tree\n("); api->print(lx_root); api->print("/lib64/ld-linux-x86-64.so.2 and so on). Windows: X11 and Wayland.\n"); return;
        }
        if (!(W = api->mem_alloc(sizeof(*W)))) { api->print("Not enough memory.\n"); return; }
        memset(W, 0, sizeof(*W)); if (!(W->volumes = api->mem_alloc(16 * sizeof(struct Volume)))) { api->print("Not enough memory.\n"); return; } W->host = lx_host; W->quit = quit; W->first = api->proc_getpid(); (void)lx_share(W); (void)lx_share(W->volumes); W->trace = lx_trace; strcpy(W->root, lx_root); for (int i = 0; i < mems; i++) { char* to = W->mem_at[i]; strcpy(to, lx_root); strcat(to, mem[i]); for (size_t n = strlen(to); n && to[n - 1] == '/';) to[--n] = 0; } mf_start(); argv = first; if (find_program(argv[0], path)) { say("not found: ", argv[0], ""); return; }
        struct Open* t = open_new(F_TTY, O_RDWR); if (!t) return;
        t->refs = 3; for (int i = 0; i < 3; i++) fds[i].open = t;
    }
    if (!api->thread_set_syscall_handler || api->thread_set_tls(0) || api->thread_set_fault_handler(__sdos_fault) || api->thread_set_syscall_handler(lx_entry)) { api->print("LINUX needs a newer SDOS kernel.\n"); return; }
    strcpy(self_path, path); lx_argv = argv; live_add(); world_join(); static const char* const folders[] = {"/tmp", "/root", "/run", "/run/shm", "/run/user", "/run/user/0", "/var", "/etc", "/usr", "/usr/bin", "/usr/share", "/usr/share/X11", "/usr/share/X11/xkb", "/mnt", "/mnt/host"};
    if (api->fs_is_dir(lx_root)) for (unsigned i = 0; i < sizeof(folders) / sizeof(*folders) - (lx_host ? 0 : 2); i++) { char t[300]; strcpy(t, lx_root); strcat(t, folders[i]); if (!api->fs_is_dir(t)) (void)api->fs_mkdir(t); }
    stack_top = (char*)(((uintptr_t)stack + STACK_SIZE) & ~15UL);
    struct Image program, loader; unsigned long start_at = 0; int bad = load(path, &program);
    if (!bad) {
        start_at = program.entry; memset(&loader, 0, sizeof(loader));
        if (program.loader[0]) {
            char p[512]; if (absolute(AT_FDCWD, program.loader, p) || !api->fs_is_file(p)) { say("this program needs the Linux file ", program.loader, " below the folder LINUX"); bad = 1; }
            else if (!(bad = load(p, &loader))) start_at = loader.entry;
        }
    }
    if (bad) { S->status = 126 << 8; if (s->exec) { s->exec->status = S->status; s->exec->done = 1; } }
    else {
        /* The stack a Linux kernel hands over: argc, argv, envp, auxv. */
        int nenv = 0; while (envp[nenv]) nenv++;
        static unsigned char seed[16]; usize got = 0; (void)api->fs_read_area("/dev/urandom", 0, seed, 16, &got); unsigned a, b, c, d; __asm__("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(1));
        long* top = (long*)stack_top - ((argc + nenv + 48) & ~1); long* q = top;
        *q++ = argc; for (int i = 0; i < argc; i++) *q++ = (long)argv[i];
        *q++ = 0; for (int i = 0; i < nenv; i++) *q++ = (long)envp[i];
        *q++ = 0;
        static char outside[600]; const long aux[] = {AT_PHDR, (long)program.headers, AT_PHENT, sizeof(Elf64_Phdr), AT_PHNUM, program.count, AT_PAGESZ, 4096, AT_BASE, (long)loader.bias, AT_FLAGS, 0, AT_ENTRY, (long)program.entry,
                            AT_UID, 0, AT_EUID, 0, AT_GID, 0, AT_EGID, 0, AT_SECURE, 0, AT_RANDOM, (long)seed, AT_EXECFN, (long)lx_outside(path, outside), AT_PLATFORM, (long)"x86_64", AT_HWCAP, (long)d, AT_CLKTCK, 100, AT_NULL, 0};
        memcpy(q, aux, sizeof(aux)); unsigned long go[2] = {start_at, (unsigned long)top};
        if (!__sdos_save(&s->leave)) lx_begin(go);
    }
    /* Only the last program has what is kept written out: others still ask for keeping it. */
    display_close();
    /* The desktop that was started for our windows clears the screen when it ends: the terminal writes after that. */
    if (self_pid == W->first && W->desk) for (unsigned long from = now_ms(), asked = 0; api->desktop_start(DESKTOP_STATUS) > 0 && now_ms() - from < 6000;) {
        /* A program that had to be ended did not ask for the text terminal, see win_text(). */
        if (!asked && now_ms() - from > 500 && api->desktop_start(DESKTOP_WINDOW_COUNT) <= 0) { asked = 1; if (!api->desktop_start(DESKTOP_CONNECT)) api->desktop_start(DESKTOP_REQUEST_TEXT); api->desktop_start(DESKTOP_DISCONNECT); }
        (void)api->thread_wait(0, 0, 50);
    }
    if (self_pid == W->first) others_wait();
    world_leave(); int more = 0; for (int i = 0; i < 64; i++) more |= W->owners[i].s != 0;
    if (!more) lazy_ask(0);
    if (fixed_owner()[0] == 0x4c584658 && fixed_owner()[1] == api->proc_getpid()) fixed_owner()[0] = 0;
    if (threads || S->saver) return;               /* they still stand on this memory; the system frees it */
    s = S; for (struct Region* r = s->regions.next; r;) { struct Region* next = r->next; api->mem_free(r); r = next; }
    (void)api->thread_set_syscall_handler(0); (void)api->thread_set_tls(0); (void)api->thread_set_fault_handler(0); api->mem_free(s->hot.data); api->mem_free(s->helper_stack); api->mem_free(stack); api->mem_free(s);
}

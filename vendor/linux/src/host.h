/* /mnt/host: the root folder of SDOS as Linux programs see it, unless LINUX --no-host-volumes started them.
   The volumes of SDOS lie in it where they are mounted (/mnt/host/mnt/NAME) and are volumes of their own:
   /proc/mounts lists them, stat() tells them apart and statfs() gives the space of each. "/" has that of the
   volume that the folder LINUX (or -r) is on. */
#include "storage_space.h"
#define HOST_AT "/mnt/host"
static int lx_host;
static int in_root(const char* p) { return !strncmp(p, lx_root, lx_root_size) && (!p[lx_root_size] || p[lx_root_size] == '/'); }
/* The path of SDOS for one below /mnt/host; 0: it is not there. */
static const char* host_path(const char* p) { size_t n = sizeof(HOST_AT) - 1; return lx_host && !strncmp(p, HOST_AT, n) && (!p[n] || p[n] == '/') ? p[n] ? p + n : "/" : 0; }
/* The other way round: what a program calls the file p of SDOS. */
static char* lx_outside(const char* p, char* to) {
    if (in_root(p)) strcpy(to, p[lx_root_size] ? p + lx_root_size : "/");
    else if (lx_host && p[0] == '/' && strncmp(p, "/dev/", 5) && strncmp(p, "/proc", 5) && strlen(p) < 480) { strcpy(to, HOST_AT); if (p[1]) strcat(to, p); }
    else strcpy(to, p);
    return to;
}
/* A folder outside the root that a relative name starts from: "/etc" of SDOS is not "/etc" of the program. */
static void lx_from(char* folder) { if (lx_host && !in_root(folder)) { char t[512]; if (strlen(folder) < sizeof(t)) { strcpy(t, folder); (void)lx_outside(t, folder); } } }

struct Volume { char at[32], name[40], kind[16]; unsigned id, number; int known; uint64_t total, free; unsigned long when; };
/* The volumes, looked up again after 2 s. With volumes_lock. */
static void volumes_look(void) {
    unsigned long now = api->uptime_ms(); if (W->volume_count && now - W->volumes_when < 2000) return;
    struct Volume old[16]; int had = W->volume_count, n = 0; memcpy(old, W->volumes, sizeof(old));
    for (usize i = 0; i < api->fs_get_mount_count() && n < 16; i++) {
        struct FsMountInfo m; memset(&m, 0, sizeof(m)); if (api->fs_get_mount_info(i, &m) < 0 || m.mount_path[0] != '/') continue;
        struct Volume* v = &W->volumes[n]; memset(v, 0, sizeof(*v)); strncpy(v->at, m.mount_path, 31); size_t k = strlen(v->at); while (k > 1 && v->at[k - 1] == '/') v->at[--k] = 0; v->id = m.volume_id;
        for (int j = 0; j < had; j++) if (old[j].id == v->id && !strcmp(old[j].at, v->at)) { *v = old[j]; break; }
        if (!v->number) v->number = W->volume_next++ % 250 + 2;      /* small: programs look at 8 bits of it */
        if (!v->kind[0]) {
            strcpy(v->kind, "vfat"); for (unsigned j = 0; j < 64; j++) { struct StorageRequest r; memset(&r, 0, sizeof(r)); r.size = sizeof(r); r.index = j; if (api->storage_control(STORAGE_VOLUMES, &r, sizeof(r))) break;
                size_t e = strlen(r.info.volume.mount_path); while (e > 1 && r.info.volume.mount_path[e - 1] == '/') r.info.volume.mount_path[--e] = 0; if (strcmp(r.info.volume.mount_path, v->at)) continue;
                if (strncasecmp(r.info.volume.filesystem, "FAT", 3)) { int q = 0; for (; q < 15 && r.info.volume.filesystem[q]; q++) { char c = r.info.volume.filesystem[q]; v->kind[q] = (char)(c >= 'A' && c <= 'Z' ? c + 32 : c == ' ' ? '_' : c); } if (q) v->kind[q] = 0; } break; }
        }
        n++;
    }
    W->volume_count = n; W->volumes_when = now;
}
/* The volume a path of SDOS is on; -1: none is known. */
static int volume_of(const char* p) {
    int best = -1; size_t most = 0; for (int i = 0; i < W->volume_count; i++) { const char* at = W->volumes[i].at; size_t n = strlen(at); if (n == 1) n = 0; if (!strncasecmp(p, at, n) && (!p[n] || p[n] == '/' || !n) && (best < 0 || n > most)) { best = i; most = n; } }
    return best;
}
static unsigned long lx_device(const char* p) { lock_on(&W->volumes_lock); volumes_look(); int i = p[0] == '/' ? volume_of(p) : -1; unsigned long id = i < 0 ? 1 : W->volumes[i].number; __sync_lock_release(&W->volumes_lock); return id; }
static int lx_apart(const char* a, const char* b) { return lx_device(a) != lx_device(b); }
/* Counting the free clusters takes many calls the first time, and again after some writes: then the last numbers do for now. */
static int lx_space(const char* p, uint64_t* total, uint64_t* free_, unsigned* id) {
    lock_on(&W->volumes_lock); volumes_look(); int i = volume_of(p); if (i < 0) { __sync_lock_release(&W->volumes_lock); return -1; }
    struct Volume v = W->volumes[i]; __sync_lock_release(&W->volumes_lock); unsigned long from = api->uptime_ms(); *id = v.number;
    if (!v.known || from - v.when > 1000) for (;;) {
        struct StorageSpaceRequest r; memset(&r, 0, sizeof(r)); r.size = sizeof(r); strcpy(r.mount_path, v.at); int rc = api->storage_control(STORAGE_VOLUME_SPACE, &r, sizeof(r));
        if (!rc) { v.total = r.total_bytes; v.free = r.free_bytes; v.known = 1; v.when = api->uptime_ms(); lock_on(&W->volumes_lock); for (int k = 0; k < W->volume_count; k++) if (W->volumes[k].id == v.id && !strcmp(W->volumes[k].at, v.at)) W->volumes[k] = v; __sync_lock_release(&W->volumes_lock); break; }
        if (rc != STORAGE_BUSY || api->uptime_ms() - from > (v.known ? 100UL : 15000UL)) break; api->yield();
    }
    *total = v.total; *free_ = v.free; return v.known ? 0 : -1;
}
static long lx_statfs(const char* p, void* out) {
    struct { long type, block, blocks, free, avail, files, left; int id[2]; long name, fragment, flags, spare[4]; }* s = out; if (!s) return -EFAULT; memset(s, 0, sizeof(*s));
    s->type = 0x4d44; s->block = s->fragment = 4096; s->name = 255; s->files = s->left = 1 << 20; uint64_t total = 0, left = 0; unsigned id = 0;
    if (!strncmp(p, "/dev/shm", 8)) { s->type = 0x01021994; s->blocks = 1 << 18; s->free = s->avail = 1 << 17; return 0; }      /* tmpfs */
    if (!lx_space(p, &total, &left, &id)) { s->blocks = (long)(total / 4096); s->free = s->avail = (long)(left / 4096); s->id[0] = (int)id; }
    return 0;
}
static char* mount_name(char* q, const char* p) { for (; *p; p++) if (*p == ' ') { memcpy(q, "\\040", 4); q += 4; } else *q++ = *p; *q = 0; return q; }
/* /proc/mounts; long_: /proc/self/mountinfo. */
static struct Open* list_mounts(int long_) {
    char* text = api->mem_alloc(4096); if (!text) return 0; char* q = text; lock_on(&W->volumes_lock); volumes_look(); int root = volume_of(lx_root);
    for (int i = -1; i < W->volume_count && q - text < 3700; i++) {
        if (i >= 0 && !lx_host) break; const struct Volume* v = i < 0 ? root < 0 ? 0 : &W->volumes[root] : &W->volumes[i]; char at[64]; if (i < 0) strcpy(at, "/"); else { strcpy(at, HOST_AT); if (v->at[1]) strcat(at, v->at); }
        unsigned long id = v ? v->number : 1;
        if (long_) { q = put_number(q, (unsigned long)(i + 21)); q = put_text(q, i < 0 ? " 1 0:" : " 20 0:"); q = put_number(q, id); q = put_text(q, " / "); q = mount_name(q, at); q = put_text(q, " rw,relatime - "); q = put_text(q, v ? v->kind : "vfat"); q = put_text(q, " /dev/sdos"); q = put_number(q, id); q = put_text(q, " rw\n"); }
        else { q = put_text(q, "/dev/sdos"); q = put_number(q, id); q = put_text(q, " "); q = mount_name(q, at); q = put_text(q, " "); q = put_text(q, v ? v->kind : "vfat"); q = put_text(q, " rw,relatime 0 0\n"); }
    }
    __sync_lock_release(&W->volumes_lock); struct Open* o = text_file(text, (size_t)(q - text)); api->mem_free(text); return o;
}
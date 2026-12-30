/* LINUX -m FOLDER: a folder that is kept in memory and gone when the program ends, like tmpfs.
   For caches: a browser creates, renames and deletes files all the time, and a USB stick may take
   a second for each step. linux.c includes this file.
   The functions of the kernel's table that work on files are replaced by ones that look here first,
   so nothing else has to know. All programs of one start share the files (struct World); the memory
   belongs to the first of them. What the drive has in such a folder is hidden, not changed. */
#define MF_MOST (256UL << 20)           /* all files together */
struct MNode { struct MNode* next; int type; unsigned hash; size_t size, room; struct FsTimestamp when; char* data; char path[]; };     /* type: F_FILE, F_DIR, MF_LINK */
#define MF_LINK 100
static const struct KernelApi* mf_real; static struct KernelApi mf_api;
static void mf_lock(void) { lock_on(&W->mem_lock); }
static void mf_unlock(void) { __sync_lock_release(&W->mem_lock); }
/* 1: the folder itself or something in it */
static int mf_mine(const char* p) {
    if (p) for (int i = 0; i < 4 && W->mem_at[i][0]; i++) { size_t n = strlen(W->mem_at[i]); if (!strncasecmp(p, W->mem_at[i], n) && (!p[n] || p[n] == '/')) return 1; }
    return 0;
}
static int mf_top(const char* p) { for (int i = 0; i < 4 && W->mem_at[i][0]; i++) if (!strcasecmp(p, W->mem_at[i])) return 1; return 0; }
static unsigned mf_hash(const char* p) { unsigned h = 5381; for (; *p; p++) h = h * 33 + (unsigned)(*p >= 'a' && *p <= 'z' ? *p - 32 : *p); return h; }
/* All below with mf_lock(). */
static struct MNode* mf_find(const char* p) { unsigned h = mf_hash(p); struct MNode* n = W->mem_files; while (n && (n->hash != h || strcasecmp(n->path, p))) n = n->next; return n; }
static int mf_folder(const char* p) { struct MNode* n; return mf_top(p) || ((n = mf_find(p)) && n->type == F_DIR); }
static int mf_child(const char* folder, const char* p) { size_t n = strlen(folder); return !strncasecmp(p, folder, n) && p[n] == '/' && !strchr(p + n + 1, '/'); }
static void mf_touch(struct MNode* n) {
    struct RtcDateTime t; if (mf_real->rtc_get_time(&t)) return;
    n->when = (struct FsTimestamp){(unsigned short)(2000 + t.year), t.month, t.day, t.hour, t.minute, t.second, 0};
}
static struct MNode* mf_new(const char* p, int type) {
    char up[512]; if (strlen(p) >= sizeof(up)) return 0; strcpy(up, p); char* slash = strrchr(up, '/'); if (!slash || !slash[1]) return 0; *slash = 0; if (!mf_folder(up)) return 0;
    struct MNode* n = lx_share(mf_real->mem_alloc(sizeof(*n) + strlen(p) + 1)); if (!n) return 0;
    memset(n, 0, sizeof(*n)); n->type = type; n->hash = mf_hash(p); strcpy(n->path, p); mf_touch(n);
    struct MNode** q = &W->mem_files; while (*q) q = &(*q)->next; *q = n; return n;       /* at the end: who reads a folder meanwhile loses nothing */
}
static void mf_remove(struct MNode* n) {
    for (struct MNode** q = &W->mem_files; *q; q = &(*q)->next) if (*q == n) { *q = n->next; break; }
    W->mem_used -= n->room; mf_real->mem_free(n->data); mf_real->mem_free(n);
}
/* Room for size bytes; what is there stays. */
static int mf_room(struct MNode* n, size_t size) {
    if (size <= n->room) return 0;
    size_t room = n->room ? n->room : 4096; while (room < size) room = room < (4UL << 20) ? room * 2 : room + (4UL << 20);
    if (W->mem_used - n->room + room > MF_MOST) return -1; char* d = lx_share(mf_real->mem_alloc(room)); if (!d) return -1;
    if (n->size) memcpy(d, n->data, n->size); mf_real->mem_free(n->data); W->mem_used += room - n->room; n->data = d; n->room = room; return 0;
}
static int mf_store(const char* p, const void* data, usize size, int append) {
    struct MNode* n = mf_find(p); if (mf_top(p) || (n && n->type != F_FILE)) return -1; int made = !n; if (!n && !(n = mf_new(p, F_FILE))) return -1;
    size_t at = append ? n->size : 0; if (mf_room(n, at + size)) { if (made) mf_remove(n); return -1; }
    if (size) memcpy(n->data + at, data, size); n->size = at + size; mf_touch(n); return 0;
}

/* ---- in place of the kernel's functions -------------------------------------------------------- */
static int mf_write_file(const char* p, const void* data, usize size) { if (!mf_mine(p)) return mf_real->fs_write_file(p, data, size); mf_lock(); int rc = mf_store(p, data, size, 0); mf_unlock(); return rc; }
static int mf_append_file(const char* p, const void* data, usize size) { if (!mf_mine(p)) return mf_real->fs_append_file(p, data, size); mf_lock(); int rc = mf_store(p, data, size, 1); mf_unlock(); return rc; }
static int mf_write_area(const char* p, usize at, const void* data, usize size) {
    if (!mf_mine(p)) return mf_real->fs_write_area(p, at, data, size);
    mf_lock(); struct MNode* n = mf_find(p); int ok = n && n->type == F_FILE && at <= n->size && size <= n->size - at; if (ok) { memcpy(n->data + at, data, size); mf_touch(n); } mf_unlock(); return ok ? 0 : -1;
}
static int mf_read_area(const char* p, usize at, void* data, usize size, usize* got) {
    if (!mf_mine(p)) return mf_real->fs_read_area(p, at, data, size, got);
    mf_lock(); struct MNode* n = mf_find(p); int ok = n && n->type == F_FILE && at <= n->size; if (got) *got = 0;
    if (ok) { if (size > n->size - at) size = n->size - at; memcpy(data, n->data + at, size); if (got) *got = size; } mf_unlock(); return ok ? 0 : -1;
}
static int mf_read_file(const char* p, void* data, usize most, usize* got) {
    if (!mf_mine(p)) return mf_real->fs_read_file(p, data, most, got);
    mf_lock(); struct MNode* n = mf_find(p); int ok = n && n->type == F_FILE && n->size <= most; if (ok) { memcpy(data, n->data, n->size); if (got) *got = n->size; } mf_unlock(); return ok ? 0 : -1;
}
static int mf_get_file_size(const char* p, usize* size) {
    if (!mf_mine(p)) return mf_real->fs_get_file_size(p, size);
    mf_lock(); struct MNode* n = mf_find(p); int ok = n && n->type == F_FILE; if (ok) *size = n->size; mf_unlock(); return ok ? 0 : -1;
}
static int mf_is(const char* p, int type) { mf_lock(); struct MNode* n = mf_find(p); int is = n && n->type == type; mf_unlock(); return is; }
static int mf_is_file(const char* p) { return mf_mine(p) ? mf_is(p, F_FILE) : mf_real->fs_is_file(p); }
static int mf_is_dir(const char* p) { return mf_mine(p) ? mf_top(p) || mf_is(p, F_DIR) : mf_real->fs_is_dir(p); }
static int mf_delete_file(const char* p) {
    if (!mf_mine(p)) return mf_real->fs_delete_file(p);
    mf_lock(); struct MNode* n = mf_find(p); int ok = n && n->type != F_DIR; if (ok) mf_remove(n); mf_unlock(); return ok ? 0 : -1;
}
static int mf_mkdir(const char* p) {
    if (!mf_mine(p)) return mf_real->fs_mkdir(p);
    mf_lock(); int ok = !mf_top(p) && !mf_find(p) && mf_new(p, F_DIR); mf_unlock(); return ok ? 0 : -1;
}
static int mf_rmdir(const char* p) {
    if (!mf_mine(p)) return mf_real->fs_rmdir(p);
    mf_lock(); struct MNode* n = mf_find(p); int ok = n && n->type == F_DIR; for (struct MNode* c = W->mem_files; c && ok; c = c->next) if (mf_child(p, c->path)) ok = 0;
    if (ok) mf_remove(n); mf_unlock(); return ok ? 0 : -1;
}
static int mf_list_dir(const char* p, usize index, struct FsDirEntry* e) {
    if (!mf_mine(p)) return mf_real->fs_list_dir(p, index, e);
    int found = 0; mf_lock();
    for (struct MNode* n = W->mem_files; n && !found; n = n->next) if (mf_child(p, n->path) && !index--) {
        strncpy(e->name, strrchr(n->path, '/') + 1, sizeof(e->name) - 1); e->name[sizeof(e->name) - 1] = 0; e->is_directory = n->type == F_DIR; e->size = (u32)n->size; found = 1; }
    mf_unlock(); return found;
}
/* Between memory and drive a file is copied. */
static int mf_carry(const char* from, const char* to) {
    usize size = 0, got = 0; if (!mf_is_file(from) || mf_get_file_size(from, &size)) return -1; char* d = mf_real->mem_alloc(size + 1); if (!d) return -1;
    int rc = mf_read_file(from, d, size + 1, &got) || got != size || mf_write_file(to, d, size) ? -1 : 0; mf_real->mem_free(d); if (rc) return rc; return mf_delete_file(from);
}
static int mf_rename(const char* from, const char* to) {
    int a = mf_mine(from), b = mf_mine(to); if (!a && !b) return mf_real->fs_rename(from, to); if (a != b) return mf_carry(from, to);
    char up[512]; size_t n = strlen(from), m = strlen(to); if (m >= sizeof(up)) return -1; strcpy(up, to); char* slash = strrchr(up, '/'); if (!slash || !slash[1]) return -1; *slash = 0;
    mf_lock(); struct MNode* old = mf_find(from); struct MNode* there = mf_find(to); int rc = -1;
    if (old && !mf_top(to) && mf_folder(up) && (!there || there == old) && !(old->type == F_DIR && !strncasecmp(to, from, n) && to[n] == '/')) {
        /* A folder takes along what is in it. First all new nodes, then the change: there is no half way. */
        struct MNode* made = 0; rc = 0;
        for (struct MNode* c = W->mem_files; c && !rc; c = c->next) if (!strncasecmp(c->path, from, n) && (!c->path[n] || c->path[n] == '/')) {
            size_t l = m + strlen(c->path + n); struct MNode* k = l < 512 ? lx_share(mf_real->mem_alloc(sizeof(*k) + l + 1)) : 0; if (!k) { rc = -1; break; }
            *k = *c; strcpy(k->path, to); strcpy(k->path + m, c->path + n); k->hash = mf_hash(k->path); k->next = made; made = k; }
        if (!rc) for (struct MNode** q = &W->mem_files; *q;) { struct MNode* c = *q; if (!strncasecmp(c->path, from, n) && (!c->path[n] || c->path[n] == '/')) { *q = c->next; mf_real->mem_free(c); } else q = &c->next; }
        while (made) { struct MNode* k = made; made = k->next; if (rc) mf_real->mem_free(k); else { k->next = W->mem_files; W->mem_files = k; } }
    }
    mf_unlock(); return rc;
}
static int mf_symlink(const char* target, const char* p) {
    if (!mf_mine(p)) return mf_real->fs_symlink(target, p);
    mf_lock(); struct MNode* n = mf_top(p) || mf_find(p) ? 0 : mf_new(p, MF_LINK); size_t l = strlen(target) + 1; int ok = n && !mf_room(n, l); if (ok) { memcpy(n->data, target, l); n->size = l; } else if (n) mf_remove(n); mf_unlock(); return ok ? 0 : -1;
}
/* A link can be read and deleted; the programs seen so far only use them as locks. */
static int mf_readlink(const char* p, char* to, usize most) {
    if (!mf_mine(p)) return mf_real->fs_readlink(p, to, most);
    mf_lock(); struct MNode* n = mf_find(p); int l = n && n->type == MF_LINK && n->size <= most ? (int)n->size - 1 : -1; if (l >= 0) memcpy(to, n->data, n->size); mf_unlock(); return l;
}
static int mf_storage_control(u32 op, void* request, usize size) {
    struct FsMetadataRequest* r = request; if (op != STORAGE_FS_METADATA_GET || !r || size < sizeof(*r) || !mf_mine(r->path)) return mf_real->storage_control(op, request, size);
    mf_lock(); struct MNode* n = mf_find(r->path); int top = mf_top(r->path), ok = top || (n && n->type != MF_LINK); memset(&r->info, 0, sizeof(r->info));
    if (ok) { r->info.is_directory = top || n->type == F_DIR; if (n) { r->info.byte_size = (u32)n->size; r->info.modified = n->when; r->info.valid = n->when.year ? FS_META_MODIFIED : 0; } } mf_unlock(); return ok ? 0 : -1;
}
/* As soon as W is known. The folder itself is made on the drive, so that it is seen from outside. */
static void mf_start(void) {
    if (!W->mem_at[0][0]) return; mf_real = api; mf_api = *api;
    for (int i = 0; i < 4 && W->mem_at[i][0]; i++) if (!mf_real->fs_is_dir(W->mem_at[i])) (void)mf_real->fs_mkdir(W->mem_at[i]);
    mf_api.fs_write_file = mf_write_file; mf_api.fs_append_file = mf_append_file; mf_api.fs_write_area = api->fs_write_area ? mf_write_area : 0; mf_api.fs_read_area = mf_read_area; mf_api.fs_read_file = mf_read_file;
    mf_api.fs_get_file_size = mf_get_file_size; mf_api.fs_is_file = mf_is_file; mf_api.fs_is_dir = mf_is_dir; mf_api.fs_delete_file = mf_delete_file; mf_api.fs_mkdir = mf_mkdir; mf_api.fs_rmdir = mf_rmdir;
    mf_api.fs_list_dir = mf_list_dir; mf_api.fs_rename = mf_rename; mf_api.fs_symlink = mf_symlink; mf_api.fs_readlink = mf_readlink; mf_api.storage_control = mf_storage_control; api = &mf_api;
}

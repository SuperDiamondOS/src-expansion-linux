/* /dev/dsp: sound the way of the Open Sound System (soundcard.h). Any number of programs of a
   start can have it open: a thread mixes what they wrote to 48000 Hz stereo and hands it to the
   audio driver of SDOS. ALSA programs come here through sound/pcm_sdos.c. Without a driver, or
   while it is switched off, the time passes all the same, so that nobody waits for ever. */
enum { SOUND_RATE = 48000, SOUND_ROOM = 262144, SOUND_AHEAD = 3840, SOUND_BLOCK = 480 };
enum { DSP_U8 = 8, DSP_S16 = 16, DSP_S32 = 0x1000, DSP_FLOAT = 0x4000 };
#define DSP_BUFFER 0x40085350UL                  /* our own: int[2], bytes that may wait and bytes that must be free for poll() */
struct Sound {
    int pid, rate, channels, format, bytes, held; volatile int lock; u32 limit, wake, part;      /* part: of a frame, in 1/65536 */
    volatile unsigned long put, got; struct Shared* by; char ring[SOUND_ROOM];
};
static struct Sound* sound_of(const struct Open* o) { struct Sound* s; memcpy(&s, o->path, sizeof(s)); return s; }
static void sound_lock(volatile int* l) { for (int n = 0; __sync_lock_test_and_set(l, 1); n++) if (n < 8) api->yield(); else (void)api->thread_wait(0, 0, 1); }
static size_t sound_free(const struct Sound* s) { size_t used = (size_t)(s->put - s->got); return used >= s->limit ? 0 : s->limit - used; }
static int sound_sample(const struct Sound* s, unsigned long at, int channel) {
    if (s->channels == 1) channel = 0;
    const char* p = s->ring + (at + (unsigned long)(channel * (s->bytes / s->channels))) % SOUND_ROOM;
    if (s->format == DSP_U8) return ((int)*(const u8*)p - 128) * 256;
    if (s->format == DSP_S16) { short v; memcpy(&v, p, 2); return v; }
    if (s->format == DSP_S32) { int v; memcpy(&v, p, 4); return v >> 16; }
    float v; memcpy(&v, p, 4); return v >= 1 ? 32767 : v <= -1 ? -32768 : v == v ? (int)(v * 32767) : 0;
}
static void sound_add(struct Sound* s, int* sum) {
    sound_lock(&s->lock); unsigned long frames = (s->put - s->got) / (unsigned long)s->bytes, at = s->part, step = ((unsigned long)s->rate << 16) / SOUND_RATE;
    if (!s->held) {
        for (int i = 0; i < SOUND_BLOCK && at >> 16 < frames; i++, at += step) {
            unsigned long one = s->got + (at >> 16) * (unsigned long)s->bytes, two = (at >> 16) + 1 < frames ? one + (unsigned long)s->bytes : one; int f = (int)(at & 65535) >> 1;
            for (int c = 0; c < 2; c++) { int a = sound_sample(s, one, c); sum[i * 2 + c] += a + (int)((long)(sound_sample(s, two, c) - a) * f >> 15); }
        }
        unsigned long gone = at >> 16; if (gone >= frames) { gone = frames; s->part = 0; } else s->part = (u32)(at & 65535);
        s->got += gone * (unsigned long)s->bytes;
    }
    __sync_lock_release(&s->lock);
}
/* Silence first: a program's buffer then empties as fast as it is heard, not all at once. */
static void sound_begin(int state, unsigned long now) {
    static const short none[SOUND_BLOCK * 2]; W->sound_state = state; W->sound_start = now; W->sound_sent = SOUND_AHEAD;
    if (state == 1) for (int i = 0; i < SOUND_AHEAD; i += SOUND_BLOCK) (void)api->audio_write(none, SOUND_BLOCK);
}
/* The mixer: keeps the driver SOUND_AHEAD frames ahead. Runs in one process at a time. */
static void sound_mix(void) {
    unsigned long now = api->uptime_ms(); int data = 0; sound_lock(&W->sound_lock);
    for (int i = 0; i < 32; i++) if (W->sounds[i] && !W->sounds[i]->held && W->sounds[i]->put != W->sounds[i]->got) data = 1;
    __sync_lock_release(&W->sound_lock); if (data) W->sound_last = now;
    if (!data && (!W->sound_state || now - W->sound_last > 2000)) { if (W->sound_state == 1) api->audio_stop(); W->sound_state = 0; W->sound_queued = 0; return; }      /* others can have the driver */
    if (!W->sound_state || (W->sound_state == 2 && now - W->sound_tried > 2000)) {
        int first = !W->sound_state, works = api->audio_open && !api->audio_open(SOUND_RATE, 2, 16); W->sound_tried = now;
        if (works || first) { sound_begin(works ? 1 : 2, now); if (lx_trace) api->print(works ? "LINUX: sound: the driver plays\n" : "LINUX: sound: no driver, only the time passes\n"); }
    }
    for (int blocks = 0; blocks < 12; blocks++) {
        unsigned long queued, played = (now - W->sound_start) * (SOUND_RATE / 1000);
        if (W->sound_state == 1) { if (api->audio_poll) api->audio_poll(); queued = api->audio_buffered_frames ? api->audio_buffered_frames() : W->sound_sent > played ? W->sound_sent - played : 0; }
        else { if (W->sound_sent < played) W->sound_sent = played; queued = W->sound_sent - played; }
        W->sound_queued = (u32)queued; if (queued >= SOUND_AHEAD) break;
        int sum[SOUND_BLOCK * 2]; short out[SOUND_BLOCK * 2]; memset(sum, 0, sizeof(sum)); sound_lock(&W->sound_lock);
        for (int i = 0; i < 32; i++) if (W->sounds[i]) sound_add(W->sounds[i], sum);
        __sync_lock_release(&W->sound_lock);
        for (int i = 0; i < SOUND_BLOCK * 2; i++) out[i] = (short)(sum[i] > 32767 ? 32767 : sum[i] < -32768 ? -32768 : sum[i]);
        W->sound_sent += SOUND_BLOCK;
        if (W->sound_state == 1 && api->audio_write(out, SOUND_BLOCK) < 0) { W->sound_tried = now; sound_begin(2, now); }      /* switched off */
    }
    stir();
}
static void sound_thread(void* none) {
    (void)none; int me = api->proc_getpid(); unsigned long looked = 0, used = api->uptime_ms();
    for (;;) {
        unsigned long now = api->uptime_ms(); int mine = 0, by = W->sound_by;
        for (int i = 0; i < 32; i++) { struct Sound* s = W->sounds[i]; if (s && s->pid == me) mine = 1; }
        if (mine) used = now;
        if (!by) (void)__sync_bool_compare_and_swap(&W->sound_by, 0, me);
        else if (by != me && now - looked > 300) { looked = now; if (!running(by)) (void)__sync_bool_compare_and_swap(&W->sound_by, by, 0); }
        if (W->sound_by == me) {
            sound_mix();
            /* Sounds of a program that crashed. */
            if (now - looked > 300) { looked = now; sound_lock(&W->sound_lock); for (int i = 0; i < 32; i++) { struct Sound* s = W->sounds[i]; if (s && s->pid != me && s->put == s->got && !running(s->pid)) { W->sounds[i] = 0; if (may_free(s->by)) api->mem_free(s); } } __sync_lock_release(&W->sound_lock); }
        }
        if (now - used > 5000) {      /* another one may still play: it takes over */
            sound_lock(&W->sound_lock); mine = 0; for (int i = 0; i < 32; i++) if (W->sounds[i] && W->sounds[i]->pid == me) mine = 1;
            if (!mine) for (int i = 0; i < 16; i++) if (W->mixers[i] == me) W->mixers[i] = 0;
            __sync_lock_release(&W->sound_lock);
            if (!mine) { if (W->sound_by == me) { if (W->sound_state == 1) api->audio_stop(); W->sound_state = 0; W->sound_by = 0; } return; }
            used = now;
        }
        (void)api->thread_wait(0, 0, 5);
    }
}
static long sound_open(int flags) {
    if (!api->thread_create || !api->thread_wait || !api->uptime_ms) return -ENODEV;
    if ((flags & O_ACCMODE) == O_RDONLY) return -ENODEV;      /* no recording */
    struct Open* o = open_new(F_SOUND, flags & (O_ACCMODE | O_NONBLOCK)); struct Sound* s = lx_share(api->mem_alloc(sizeof(*s))); if (!o || !s) { api->mem_free(o); api->mem_free(s); return -ENOMEM; }
    memset(s, 0, sizeof(*s)); s->pid = api->proc_getpid(); s->rate = 8000; s->channels = s->bytes = 1; s->format = DSP_U8; s->limit = 65536; s->wake = 1024; s->by = S; memcpy(o->path, &s, sizeof(s));
    int slot = 0, have = 0, room = -1; sound_lock(&W->sound_lock); while (slot < 32 && W->sounds[slot]) slot++;
    for (int i = 0; i < 16; i++) if (W->mixers[i] == s->pid) have = 1; else if (!W->mixers[i] || !running(W->mixers[i])) room = i;
    if (slot < 32 && (have || room >= 0)) { W->sounds[slot] = s; if (!have) W->mixers[room] = s->pid; } else slot = -1;
    __sync_lock_release(&W->sound_lock);
    if (slot >= 0 && !have && api->thread_create(sound_thread, 0, 65536) <= 0) { sound_lock(&W->sound_lock); W->mixers[room] = 0; W->sounds[slot] = 0; __sync_lock_release(&W->sound_lock); slot = -1; }
    if (slot < 0) { api->mem_free(s); o->type = F_NULL; open_drop(o); return -EBUSY; }
    return fd_new(o, 0, !!(flags & O_CLOEXEC));
}
/* What was written is still heard after close(). */
static void sound_drop(struct Open* o) {
    struct Sound* s = sound_of(o); s->held = 0; for (int i = 0; i < 400 && s->put != s->got && W->sound_by; i++) (void)api->thread_wait(0, 0, 5);
    sound_lock(&W->sound_lock); for (int i = 0; i < 32; i++) if (W->sounds[i] == s) W->sounds[i] = 0; __sync_lock_release(&W->sound_lock); if (may_free(s->by)) api->mem_free(s);
}
static int sound_ready(const struct Open* o, int write) { const struct Sound* s = sound_of(o); size_t n = sound_free(s); return write && n && (n >= (size_t)s->wake || n >= (size_t)s->limit); }
static long sound_write(struct Open* o, const char* p, size_t n) {
    struct Sound* s = sound_of(o); size_t done = 0; if (n % (size_t)s->bytes) n -= n % (size_t)s->bytes; if (!n) return -EINVAL;
    for (;;) {
        sound_lock(&s->lock); size_t part = sound_free(s); part -= part % (size_t)s->bytes; if (part > n - done) part = n - done;
        for (size_t k = 0; k < part;) { size_t at = (s->put + k) % SOUND_ROOM, m = SOUND_ROOM - at; if (m > part - k) m = part - k; memcpy(s->ring + at, p + done + k, m); k += m; }
        s->put += part; __sync_lock_release(&s->lock); if ((done += part) == n) return (long)n;
        if (o->flags & O_NONBLOCK) return done ? (long)done : -EAGAIN;
        if (s->held) s->held = 0;      /* full: nobody else would start it */
        long rc = await(o, 1, -1); if (rc) return done ? (long)done : rc;
    }
}
static long sound_ioctl(struct Open* o, unsigned long op, void* p) {
    struct Sound* s = sound_of(o); int v = 0, *q = p; static const unsigned long plain[] = {0x5000, 0x5001, 0x5008, 0x500e}; int has = 0; for (int i = 0; i < 4; i++) if (plain[i] == op) has = 1;
    if (!has) { if (!q) return -EFAULT; if (op >> 30 & 1) v = *q; }
    if (op == 0xc0045002 || op == 0xc0045003 || op == 0xc0045005 || op == 0xc0045006) {      /* SPEED, STEREO, SETFMT, CHANNELS */
        sound_lock(&s->lock);
        if (op == 0xc0045002) { if (v) s->rate = v < 4000 ? 4000 : v > 192000 ? 192000 : v; *q = s->rate; }
        else if (op == 0xc0045003) { s->channels = v ? 2 : 1; *q = v != 0; }
        else if (op == 0xc0045006) { if (v) s->channels = v == 1 ? 1 : 2; *q = s->channels; }
        else { if (v) s->format = v == DSP_U8 || v == DSP_S32 || v == DSP_FLOAT ? v : DSP_S16; *q = s->format; }
        s->bytes = s->channels * (s->format == DSP_U8 ? 1 : s->format == DSP_S16 ? 2 : 4); s->got = s->put = 0; s->part = 0; __sync_lock_release(&s->lock); return 0;
    }
    if (op == DSP_BUFFER) { if (v < s->bytes || v > SOUND_ROOM || q[1] < 1 || q[1] > v) return -EINVAL; s->limit = (u32)v; s->wake = (u32)q[1]; if (lx_trace) { char t[120], *w = put_text(t, "LINUX: sound: "); w = put_number(w, (unsigned long)s->rate); w = put_text(w, " Hz, channels "); w = put_number(w, (unsigned long)s->channels); w = put_text(w, ", buffer "); w = put_number(w, s->limit); put_text(w, "\n"); api->print(t); } return 0; }
    unsigned long back = s->put - s->got;
    switch (op) {
        case 0x5000: sound_lock(&s->lock); s->got = s->put; s->part = 0; __sync_lock_release(&s->lock); return 0;                            /* RESET */
        case 0x5001: s->held = 0; while (s->put != s->got && W->sound_by) { if (deliver()) return -EINTR; (void)api->thread_wait(0, 0, 5); } return 0;      /* SYNC */
        case 0x5008: s->held = 0; return 0;                                                                                                 /* POST */
        case 0x500e: o->flags |= O_NONBLOCK; return 0;                                                                                       /* NONBLOCK */
        case 0xc0045004: *q = (int)s->wake; return 0;                                                                                        /* GETBLKSIZE */
        case 0xc0045009: return 0;                                                                                                          /* SUBDIVIDE */
        case 0xc004500a: { unsigned size = (unsigned)v & 65535, n = (unsigned)v >> 16; if (size < 4) size = 4; if (size > 15) size = 15; if (n < 2) n = 2; if (n > (unsigned)SOUND_ROOM >> size) n = (unsigned)SOUND_ROOM >> size; s->wake = 1u << size; s->limit = n << size; return 0; }     /* SETFRAGMENT */
        case 0x8004500b: *q = DSP_U8 | DSP_S16 | DSP_S32 | DSP_FLOAT; return 0;                                                              /* GETFMTS */
        case 0x8010500c: q[1] = (int)(s->limit / s->wake); q[2] = (int)s->wake; q[3] = (int)sound_free(s); q[0] = q[3] / q[2]; return 0;      /* GETOSPACE */
        case 0x8004500f: *q = 0x100 | 0x400 | 0x1000; return 0;                                                                              /* GETCAPS: realtime pointer, trigger */
        case 0x80045010: *q = s->held ? 0 : 2; return 0;                                                                                     /* GETTRIGGER, SETTRIGGER */
        case 0x40045010: s->held = !(v & 2); return 0;
        case 0x800c5012: q[0] = (int)(s->got & 0x7fffffff); q[1] = (int)(s->got / s->wake); q[2] = (int)(s->got % s->limit); return 0;         /* GETOPTR */
        case 0x80045017: *q = (int)(back + (unsigned long)W->sound_queued * (unsigned long)s->rate / SOUND_RATE * (unsigned long)s->bytes); return 0;      /* GETODELAY */
        case 0x80044d76: *q = 0x030802; return 0;                                                                                            /* OSS_GETVERSION */
    }
    return -EINVAL;
}

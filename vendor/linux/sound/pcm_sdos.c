/* The ALSA library's way to the sound of SDOS: an "ioplug" of alsa-lib that writes to /dev/dsp of
   LINUX.BIN (src/sound.h). The declarations are those of alsa/pcm_ioplug.h, version 1.0.2. */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <unistd.h>
typedef unsigned long uframes; typedef long sframes; typedef struct snd_pcm snd_pcm_t; typedef struct snd_config snd_config_t;
typedef struct { void* addr; unsigned first, step; } area_t;
typedef struct ioplug ioplug_t;
typedef struct {
    int (*start)(ioplug_t*), (*stop)(ioplug_t*); sframes (*pointer)(ioplug_t*); sframes (*transfer)(ioplug_t*, const area_t*, uframes, uframes);
    int (*close)(ioplug_t*), (*hw_params)(ioplug_t*, void*), (*hw_free)(ioplug_t*), (*sw_params)(ioplug_t*, void*), (*prepare)(ioplug_t*), (*drain)(ioplug_t*), (*pause)(ioplug_t*, int), (*resume)(ioplug_t*);
    int (*poll_descriptors_count)(ioplug_t*), (*poll_descriptors)(ioplug_t*, struct pollfd*, unsigned), (*poll_revents)(ioplug_t*, struct pollfd*, unsigned, unsigned short*);
    void (*dump)(ioplug_t*, void*); int (*delay)(ioplug_t*, sframes*); void* (*query_chmaps)(ioplug_t*); void* (*get_chmap)(ioplug_t*); int (*set_chmap)(ioplug_t*, const void*);
} calls_t;
struct ioplug {
    unsigned version; const char* name; unsigned flags; int poll_fd; unsigned poll_events, mmap_rw; const calls_t* callback; void* private_data; snd_pcm_t* pcm;
    int stream, state; volatile uframes appl_ptr, hw_ptr; int nonblock, access, format; unsigned channels, rate; uframes period_size, buffer_size;
};
int snd_pcm_ioplug_create(ioplug_t*, const char*, int, int), snd_pcm_ioplug_delete(ioplug_t*), snd_pcm_ioplug_set_param_minmax(ioplug_t*, int, unsigned, unsigned), snd_pcm_ioplug_set_param_list(ioplug_t*, int, unsigned, const unsigned*);
struct sdos { ioplug_t io; int fd; };
enum { ACCESS, FORMAT, CHANNELS, RATE, PERIOD_BYTES, BUFFER_BYTES, PERIODS };
enum { RUNNING = 3, DRAINING = 5 };
enum { S16 = 2, U8 = 1, S32 = 10, FLOAT = 14 };
static int frame(const ioplug_t* io) { return (int)io->channels * (io->format == U8 ? 1 : io->format == S16 ? 2 : 4); }
static int call(ioplug_t* io, unsigned long op, void* p) { return ioctl(((struct sdos*)io->private_data)->fd, op, p) < 0 ? -errno : 0; }
static int start(ioplug_t* io) { int on = 2; return call(io, 0x40045010, &on); }
static int stop(ioplug_t* io) { int off = 0; (void)call(io, 0x40045010, &off); return call(io, 0x5000, 0); }
static sframes pointer(ioplug_t* io) {
    int at[3], space[4], rc = call(io, 0x800c5012, at); if (rc || (rc = call(io, 0x8010500c, space))) return rc;
    if ((io->state == RUNNING || io->state == DRAINING) && (uframes)space[3] >= io->buffer_size * (uframes)frame(io)) return -EPIPE;      /* everything was played */
    return at[2] / frame(io);
}
static sframes transfer(ioplug_t* io, const area_t* a, uframes offset, uframes size) {
    ssize_t n = write(((struct sdos*)io->private_data)->fd, (const char*)a->addr + (a->first + a->step * offset) / 8, size * (size_t)frame(io)); return n < 0 ? -errno : n / frame(io);
}
static int shut(ioplug_t* io) { struct sdos* s = io->private_data; close(s->fd); free(s); return 0; }
static int prepare(ioplug_t* io) {
    int rc = stop(io), format = io->format == U8 ? 8 : io->format == S16 ? 16 : io->format == S32 ? 0x1000 : 0x4000, channels = (int)io->channels, rate = (int)io->rate, room[2] = {(int)io->buffer_size * frame(io), (int)io->period_size * frame(io)};
    if (rc || (rc = call(io, 0xc0045005, &format)) || (rc = call(io, 0xc0045006, &channels)) || (rc = call(io, 0xc0045002, &rate))) return rc;
    return call(io, 0x40085350, room);
}
static int drain(ioplug_t* io) { return call(io, 0x5001, 0); }
static int hold(ioplug_t* io, int on) { int v = on ? 0 : 2; return call(io, 0x40045010, &v); }
static int delay(ioplug_t* io, sframes* d) { int v, rc = call(io, 0x80045017, &v); if (!rc) *d = v / frame(io); return rc; }
static int nothing(ioplug_t* io) { return 0; }
static const calls_t calls = {.start = start, .stop = stop, .pointer = pointer, .transfer = transfer, .close = shut, .prepare = prepare, .drain = drain, .pause = hold, .resume = nothing, .delay = delay};
__attribute__((visibility("default"))) const char __snd_pcm_sdos_open_dlsym_pcm_001 = 0;
__attribute__((visibility("default"))) int _snd_pcm_sdos_open(snd_pcm_t** out, const char* name, snd_config_t* root, snd_config_t* conf, int stream, int mode) {
    static const unsigned access[] = {3, 0}, formats[] = {S16, FLOAT, S32, U8}; int rc; if (stream) return -ENODEV;      /* recording */
    struct sdos* s = calloc(1, sizeof(*s)); if (!s) return -ENOMEM;
    if ((s->fd = open("/dev/dsp", O_WRONLY | O_NONBLOCK | O_CLOEXEC)) < 0) { rc = -errno; free(s); return rc; }
    s->io.version = 0x010002; s->io.name = "SDOS sound"; s->io.poll_fd = s->fd; s->io.poll_events = POLLOUT; s->io.callback = &calls; s->io.private_data = s;
    if ((rc = snd_pcm_ioplug_create(&s->io, name, stream, mode)) < 0) { close(s->fd); free(s); return rc; }
    if ((rc = snd_pcm_ioplug_set_param_list(&s->io, ACCESS, 2, access)) < 0 || (rc = snd_pcm_ioplug_set_param_list(&s->io, FORMAT, 4, formats)) < 0 || (rc = snd_pcm_ioplug_set_param_minmax(&s->io, CHANNELS, 1, 2)) < 0
        || (rc = snd_pcm_ioplug_set_param_minmax(&s->io, RATE, 8000, 96000)) < 0 || (rc = snd_pcm_ioplug_set_param_minmax(&s->io, PERIOD_BYTES, 256, 65536)) < 0 || (rc = snd_pcm_ioplug_set_param_minmax(&s->io, BUFFER_BYTES, 1024, 262144)) < 0
        || (rc = snd_pcm_ioplug_set_param_minmax(&s->io, PERIODS, 2, 1024)) < 0) { snd_pcm_ioplug_delete(&s->io); return rc; }
    *out = s->io.pcm; return 0;
}
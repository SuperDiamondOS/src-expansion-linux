/* The connections of the program to its display servers, and the SDOS window both
   draw in. The servers have no task of their own: display_pump() runs on the first
   thread of the program, whenever that waits and after its system calls. */
enum { D_X11 = 1, D_WAYLAND };
struct Client {
    int kind, dead; struct Open* o; char* in; size_t have, room;
    char out[65536]; size_t used; unsigned long held;      /* since when a request waits, see x11_early() */
};
static struct Client* clients[16];
static int display_on;

/* With -t. */
static void display_note(const char* what, unsigned long a, unsigned long b) {
    static int count; if (!lx_trace || ++count > 200) return;
    char t[160], *q = put_text(t, "LINUX: display: "); q = put_text(q, what); q = put_text(q, " "); q = put_hex(q, a); q = put_text(q, " "); q = put_number(q, b); put_text(q, "\n"); api->print(t);
}
static void reply_flush(struct Client* c) { if (c->used && !c->dead && pipe_write(c->o->net->out, c->out, c->used, 0) < 0) c->dead = 1; c->used = 0; }
static void reply(struct Client* c, const void* data, size_t n) {
    if (n > sizeof(c->out)) { reply_flush(c); if (!c->dead && pipe_write(c->o->net->out, data, n, 0) < 0) c->dead = 1; return; }
    if (c->used + n > sizeof(c->out)) reply_flush(c);
    memcpy(c->out + c->used, data, n); c->used += n;
}
#include "window.h"
#include "x11.h"
#include "wayland.h"

static int display_kind(const char* p) {
    size_t n = strlen(p);
    return !strcmp(p, "/tmp/.X11-unix/X0") ? D_X11 : n >= 10 && !strcmp(p + n - 10, "/wayland-0") ? D_WAYLAND : 0;
}
static int display_add(int kind, struct Open* o) {
    for (int i = 0; i < 16; i++) if (!clients[i]) {
        struct Client* c = api->mem_alloc(sizeof(*c)); if (!c) return 0;
        memset(c, 0, sizeof(*c)); c->kind = kind; c->o = o; clients[i] = c; display_on = 1; return 1;
    }
    return 0;
}
/* SDOS gives the keys to one process at a time. Of the programs of a start several may have a window
   (Steam: the one that starts it, hidden later, and its browser): the last that appeared or was clicked has them. */
static void keys_follow(unsigned long now) {
    static int was; static unsigned long looked; int me = api->proc_getpid(), seen = win.open && (X.shown || Y.shown); if (!api->keyboard_capture) return;
    if (!seen) { (void)__sync_bool_compare_and_swap(&W->front, me, 0); if (win.keys) (void)api->keyboard_capture(0); win.keys = was = win.clicked = 0; return; }
    int front = W->front; if (!was || win.clicked) W->front = me;
    else if (front != me && (!front || now - looked > 1000)) { looked = now; if (!front || !running(front)) (void)__sync_bool_compare_and_swap(&W->front, front, me); }
    was = 1; win.clicked = 0;
    if (W->front != me) { if (win.keys) (void)api->keyboard_capture(0); win.keys = 0; return; }
    int have = !api->keyboard_capture(1); if (have && !win.keys) { memset(X.keys, 0, sizeof(X.keys)); X.state &= ~0xfdu; display_note("has the keyboard, process", (unsigned long)me, 0); } win.keys = have;
}
static void display_pump(void) {
    static int busy; static unsigned long last; if (busy) return;
    busy = 1; int changed = 0;
    for (int i = 0; i < 16; i++) {
        struct Client* c = clients[i]; if (!c) continue;
        struct Pipe* p = c->o->pipe;
        while ((p->bytes || c->held) && !c->dead) {
            size_t n = p->bytes; if (n && c->have + n > c->room) { size_t room = c->room ? c->room : 65536; while (room < c->have + n) room *= 2; char* t = api->mem_realloc(c->in, room); if (!t) { c->dead = 1; break; } c->in = t; c->room = room; }
            long got = n ? pipe_read(p, c->in + c->have, n) : 0; if (got < 0 || (!got && !c->held)) break;
            c->have += (size_t)got; size_t done = c->kind == D_X11 ? x11_take(c, c->in, c->have) : wl_take(c, c->in, c->have);
            memmove(c->in, c->in + done, c->have - done); c->have -= done; if (got || done) changed = 1;
            if (c->held) break;
        }
        if (c->dead || (!p->bytes && !p->writers)) {
            if (c->dead || c->have) display_note(c->dead ? "connection broken off by us, kind/have" : "connection closed, kind/have", (unsigned long)c->kind, c->have);
            if (c->kind == D_X11) x11_gone(c); else wl_gone(c);
            clients[i] = 0; open_drop(c->o); api->mem_free(c->in); api->mem_free(c); int any = 0; for (int k = 0; k < 16; k++) any |= clients[k] != 0;
            if (!any) { display_on = 0; win_close(); }
        }
    }
    unsigned long now = now_ms();
    if (now - last >= 8 || changed) {
        if (now - last >= 8) { struct WinEvent e; last = now; keys_follow(now); for (int k = 0; k < 32 && win_event(&e); k++) { x11_event(&e); wl_event(&e); } }
        x11_show(); wl_frame(now);
    }
    for (int i = 0; i < 16; i++) if (clients[i]) reply_flush(clients[i]);
    busy = 0;
}
static void display_close(void) { win_close(); win_text(); }

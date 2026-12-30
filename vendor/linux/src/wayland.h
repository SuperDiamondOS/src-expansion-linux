/* A Wayland compositor for the program's own windows: wl_compositor, wl_subcompositor,
   wl_shm, wl_seat, wl_output and xdg_wm_base. A committed buffer is copied at once and
   given back; the SDOS window shows the newest xdg_toplevel with what lies on it. */
enum { W_FREE, W_DISPLAY, W_REGISTRY, W_CALLBACK, W_COMPOSITOR, W_SHM, W_POOL, W_BUFFER, W_SURFACE, W_REGION, W_SEAT, W_POINTER, W_KEYBOARD, W_TOUCH, W_OUTPUT, W_BASE, W_POSITIONER, W_XDG, W_TOPLEVEL, W_POPUP, W_SUBCOMP, W_SUB };
struct WBuf { struct Mem* m; int at, w, h, stride; u32 format; };
struct WSurf {
    struct WSurf* next; struct Client* c; u32 id, xdg, role_id; int role /* 0 or W_TOPLEVEL, W_POPUP, W_SUB */, x, y, w, h, gx, gy, gw, gh, asked, attached, sent; struct WSurf* parent;
    u32* px; u32 buffer, frames[8]; int frame_n, waiting_n; u32 waiting[8]; int scale; char title[64];
};
struct WPlace { int w, h, ax, ay, aw, ah, anchor, gravity, dx, dy; };
struct WObj { int type, version; union { struct WSurf* s; struct WBuf* b; struct Mem* m; struct WPlace* p; } u; };
struct WClient { struct WObj* o; u32 room, pointer, keyboard; int started; };
static struct { struct WClient client[16]; struct WSurf *all, *shown, *under; u32* px; int w, h, dirty, scale; u32 serial, mods; unsigned long last; int x, y; } Y;

static struct WClient* wc(struct Client* c) { for (int i = 0; i < 16; i++) if (clients[i] == c) return &Y.client[i]; return &Y.client[0]; }
static struct WObj* wobj(struct Client* c, u32 id) { static struct WObj none; struct WClient* w = wc(c); if (id && id < w->room) return &w->o[id]; memset(&none, 0, sizeof(none)); return &none; }
static struct WObj* wnew(struct Client* c, u32 id, int type, int version) {
    struct WClient* w = wc(c); if (!id || id > 100000) { c->dead = 1; return wobj(c, 0); }
    if (id >= w->room) { u32 room = w->room ? w->room : 256; while (room <= id) room *= 2; struct WObj* o = api->mem_realloc(w->o, room * sizeof(*o)); if (!o) { c->dead = 1; return wobj(c, 0); } memset(o + w->room, 0, (room - w->room) * sizeof(*o)); w->o = o; w->room = room; }
    w->o[id] = (struct WObj){.type = type, .version = version}; return &w->o[id];
}
static void wsend(struct Client* c, u32 id, int op, const void* data, size_t n) { u32 h[2] = {id, (u32)(n + 8) << 16 | (u32)op}; reply(c, h, 8); reply(c, data, n); }
static size_t wstring(u8* p, const char* s) { size_t n = strlen(s) + 1, all = (n + 3) & ~3UL; memset(p + 4 + all - 4, 0, 4); w32(p, 0, (u32)n); memcpy(p + 4, s, n); return 4 + all; }
static void wdelete(struct Client* c, u32 id) { struct WObj* o = wobj(c, id); o->type = W_FREE; wsend(c, 1, 1, &id, 4); }
static void wdone(struct Client* c, u32 id, u32 value) { wsend(c, id, 0, &value, 4); wdelete(c, id); }
static void wfail(struct Client* c, u32 id, u32 code, const char* text) { u8 b[200]; w32(b, 0, id); w32(b, 4, code); size_t n = 8 + wstring(b + 8, text); wsend(c, 1, 0, b, n); reply_flush(c); c->dead = 1; }

/* ---- the keyboard map: the US layout, as text for libxkbcommon --------------- */
static struct Open* wkeymap(u32* size) {
    static char t[32768]; static size_t n; char* q = t;
    if (!n) {
        q = put_text(q, "xkb_keymap {\nxkb_keycodes \"sdos\" {\nminimum = 8;\nmaximum = 255;\n");
        for (int i = 1; i < 128; i++) { u32 v[2]; key_symbols(i, v); if (!v[0]) continue; q = put_text(q, "<K"); q = put_number(q, (unsigned)i); q = put_text(q, "> = "); q = put_number(q, (unsigned)i + 8); q = put_text(q, ";\n"); }
        q = put_text(q, "};\nxkb_types \"sdos\" {\nvirtual_modifiers Alt,Super,NumLock;\n"
            "type \"ONE_LEVEL\" { modifiers = none; level_name[Level1] = \"Any\"; };\n"
            "type \"TWO_LEVEL\" { modifiers = Shift; map[Shift] = Level2; level_name[Level1] = \"Base\"; level_name[Level2] = \"Shift\"; };\n"
            "type \"ALPHABETIC\" { modifiers = Shift+Lock; map[Shift] = Level2; map[Lock] = Level2; level_name[Level1] = \"Base\"; level_name[Level2] = \"Caps\"; };\n};\n"
            "xkb_compatibility \"sdos\" {\nvirtual_modifiers Alt,Super,NumLock;\ninterpret Any+AnyOf(all) { action = SetMods(modifiers=modMapMods); };\ninterpret Caps_Lock+AnyOf(all) { action = LockMods(modifiers=Lock); };\n};\n"
            "xkb_symbols \"sdos\" {\nname[Group1] = \"English (US)\";\n");
        for (int i = 1; i < 128; i++) {
            u32 v[2]; key_symbols(i, v); if (!v[0]) continue; int letter = v[0] >= 'a' && v[0] <= 'z';
            q = put_text(q, "key <K"); q = put_number(q, (unsigned)i); q = put_text(q, v[0] == v[1] ? "> { type = \"ONE_LEVEL\", [ 0x" : letter ? "> { type = \"ALPHABETIC\", [ 0x" : "> { type = \"TWO_LEVEL\", [ 0x"); q = put_hex(q, v[0]);
            if (v[0] != v[1]) { q = put_text(q, ", 0x"); q = put_hex(q, v[1]); }
            q = put_text(q, " ] };\n");
        }
        q = put_text(q, "modifier_map Shift { <K42>, <K54> };\nmodifier_map Lock { <K58> };\nmodifier_map Control { <K29>, <K97> };\nmodifier_map Mod1 { <K56>, <K100> };\nmodifier_map Mod4 { <K125>, <K126> };\n};\n};\n");
        n = (size_t)(q - t) + 1;
    }
    struct Open* o = mem_open(); off_t at = 0; if (!o || mem_io(mem_of(o), t, n, &at, 1) < 0) return 0;
    *size = (u32)n; return o;
}

/* ---- surfaces ------------------------------------------------------------------- */
static void wconfigure(struct WSurf* s) { u32 serial = ++Y.serial; if (s->role == W_TOPLEVEL) { u32 v[4] = {0, 0, 4, 4 /* activated */}; wsend(s->c, s->role_id, 0, v, 16); } else { u32 v[4] = {(u32)s->x, (u32)s->y, (u32)s->w, (u32)s->h}; wsend(s->c, s->role_id, 0, v, 16); } wsend(s->c, s->xdg, 0, &serial, 4); }
static void wchoose(void) { Y.shown = 0; for (struct WSurf* s = Y.all; s; s = s->next) if (s->role == W_TOPLEVEL && s->px && !Y.shown) Y.shown = s; Y.dirty = 1; }
static void wfocus(struct WSurf* s) {      /* the keyboard goes to the shown window */
    static struct WSurf* had; static struct Client* of; if (had == s) return;
    for (int i = 0; i < 16; i++) if (clients[i] && clients[i]->kind == D_WAYLAND && clients[i] == of && had && Y.client[i].keyboard) { int still = 0; for (struct WSurf* t = Y.all; t; t = t->next) still |= t == had; if (still) { u32 v[2] = {++Y.serial, had->id}; wsend(of, Y.client[i].keyboard, 2, v, 8); } }
    had = 0; of = 0; if (!s || !wc(s->c)->keyboard) return;
    had = s; of = s->c; u32 v[3] = {++Y.serial, s->id, 0}, m[5] = {++Y.serial, Y.mods, 0, 0, 0}; wsend(of, wc(of)->keyboard, 1, v, 12); wsend(of, wc(of)->keyboard, 4, m, 20);
}
static void wsurf_free(struct WSurf* s) {
    for (struct WSurf** p = &Y.all; *p; p = &(*p)->next) if (*p == s) { *p = s->next; break; }
    for (struct WSurf* t = Y.all; t; t = t->next) if (t->parent == s) t->parent = 0;
    if (Y.under == s) Y.under = 0;
    if (Y.shown == s) Y.shown = 0;
    api->mem_free(s->px); api->mem_free(s); wchoose();
}
static void wcommit(struct WSurf* s) {
    if (s->attached) {
        s->attached = 0; struct WObj* o = wobj(s->c, s->buffer); struct WBuf* b = o->type == W_BUFFER ? o->u.b : 0; api->mem_free(s->px); s->px = 0;
        if (b && b->w > 0 && b->h > 0 && b->at >= 0 && b->stride >= b->w * 4 && (size_t)b->at + (size_t)b->stride * (size_t)b->h <= b->m->size && (s->px = api->mem_alloc((size_t)b->w * (size_t)b->h * 4))) {
            s->w = b->w; s->h = b->h; for (int y = 0; y < b->h; y++) { u32* to = s->px + (size_t)y * (size_t)b->w; memcpy(to, b->m->base + b->at + (size_t)y * (size_t)b->stride, (size_t)b->w * 4); if (b->format == 1) for (int x = 0; x < b->w; x++) to[x] |= 0xff000000u; }
        }
        if (b) wsend(s->c, s->buffer, 0, 0, 0);
        wchoose(); if (s->role == W_TOPLEVEL && s->title[0] && s == Y.shown) win_title(s->title, strlen(s->title));
    }
    if ((s->role == W_TOPLEVEL || s->role == W_POPUP) && !s->asked) { s->asked = 1; wconfigure(s); }
    for (int i = 0; i < s->frame_n && s->waiting_n < 8; i++) s->waiting[s->waiting_n++] = s->frames[i];
    s->frame_n = 0;
}
static void wplace_of(const struct WSurf* s, int* x, int* y) { *x = *y = 0; for (; s; s = s->parent) { if (s->role == W_POPUP && s->parent) { *x += s->parent->gx; *y += s->parent->gy; *x -= s->gx; *y -= s->gy; } if (s->role == W_TOPLEVEL) { *x -= s->gx; *y -= s->gy; } else { *x += s->x; *y += s->y; } if (s->role == W_TOPLEVEL) break; } }
static int won(const struct WSurf* s) { for (; s; s = s->parent) if (s == Y.shown) return 1; return 0; }
static void wblend(const struct WSurf* s) {
    int x0, y0; wplace_of(s, &x0, &y0);
    for (int y = y0 < 0 ? -y0 : 0; y < s->h && y0 + y < Y.h; y++) for (int x = x0 < 0 ? -x0 : 0; x < s->w && x0 + x < Y.w; x++) {
        u32 p = s->px[(size_t)y * (size_t)s->w + x], a = 255 - (p >> 24), *d = Y.px + (size_t)(y0 + y) * (size_t)Y.w + x0 + x;
        if (a) { u32 rb = (*d & 0xff00ff) * a / 255, g = ((*d >> 8) & 255) * a / 255; rb = (((*d & 255) * a / 255) | ((*d >> 16 & 255) * a / 255) << 16); p = (p & 0xffffff) + (rb | g << 8); }
        *d = p;
    }
}
static void wdraw(const struct WSurf* s) {     /* children in the order they were made: the list has the newest first */
    if (s->px) wblend(s);
    const struct WSurf* list[64]; int n = 0; for (const struct WSurf* t = Y.all; t && n < 64; t = t->next) if (t->parent == s && t->role != W_TOPLEVEL) list[n++] = t;
    while (n--) wdraw(list[n]);
}
static int Y_shown(void) { return Y.shown != 0; }
static void wl_frame(unsigned long now) {
    struct WSurf* s = Y.shown; if (!s) { if (Y.px && Y.dirty && !X.shown && win.open) { Y.dirty = 0; win_close(); } return; }
    if (Y.dirty) {
        int w = s->gw ? s->gw : s->w, h = s->gh ? s->gh : s->h, mw, mh; (void)win_max(&mw, &mh); if (w > mw) w = mw; if (h > mh) h = mh; Y.dirty = 0;
        if (w != Y.w || h != Y.h || !Y.px) { api->mem_free(Y.px); Y.px = api->mem_alloc((size_t)w * (size_t)h * 4); Y.w = w; Y.h = h; if (!Y.px) return; }
        for (size_t i = 0; i < (size_t)w * (size_t)h; i++) Y.px[i] = 0x202830;
        wdraw(s); if (win_open(w, h)) win_show(Y.px, w, 0, 0, w, h);
    } else if (win.open && !win.framed) win_show(Y.px, Y.w, 0, 0, Y.w, Y.h);
    wfocus(s);
    if (now - Y.last >= 16) { Y.last = now; for (struct WSurf* t = Y.all; t; t = t->next) { for (int i = 0; i < t->waiting_n; i++) wdone(t->c, t->waiting[i], (u32)now); t->waiting_n = 0; } }
}

/* ---- input ------------------------------------------------------------------------ */
static struct WSurf* wat(const struct WSurf* top, int x, int y) {
    struct WSurf* hit = 0; if (!top) return 0;
    for (struct WSurf* t = Y.all; t && !hit; t = t->next) if (t->parent == top && t->role != W_TOPLEVEL) hit = wat(t, x, y);
    int x0, y0; wplace_of(top, &x0, &y0); if (!hit && top->px && x >= x0 && y >= y0 && x < x0 + top->w && y < y0 + top->h) hit = (struct WSurf*)top;
    return hit;
}
static void wl_event(const struct WinEvent* e) {
    if (!Y.shown) return;
    u32 now = (u32)now_ms(); struct Client* c = Y.shown->c; struct WClient* w = wc(c);
    if (e->type == WE_POINTER) {
        static int last; struct WSurf* s = last ? Y.under : wat(Y.shown, e->x, e->y); u32 p = w->pointer; if (!p) return;
        if (s && !won(s)) s = 0;
        if (Y.under != s) { if (Y.under) { u32 v[2] = {++Y.serial, Y.under->id}; wsend(c, p, 1, v, 8); if (wobj(c, p)->version >= 5) wsend(c, p, 5, 0, 0); } }
        if (s) {
            int x0, y0; wplace_of(s, &x0, &y0); u32 x = (u32)((e->x - x0) * 256), y = (u32)((e->y - y0) * 256);
            if (Y.under != s) { u32 v[4] = {++Y.serial, s->id, x, y}; wsend(c, p, 0, v, 16); } else if (e->x != Y.x || e->y != Y.y) { u32 v[3] = {now, x, y}; wsend(c, p, 2, v, 12); }
            for (int i = 0; i < 3; i++) if ((e->buttons ^ last) >> i & 1) { u32 v[4] = {++Y.serial, now, 0x110u + (u32)i, (u32)(e->buttons >> i & 1)}; wsend(c, p, 3, v, 16); }
            if (wobj(c, p)->version >= 5) wsend(c, p, 5, 0, 0);
        }
        Y.under = s; Y.x = e->x; Y.y = e->y; last = e->buttons;
    } else if (e->type == WE_KEY) {
        int code = key_code(e->scan); if (!code || !w->keyboard || e->down == 2) return;
        u32 v[4] = {++Y.serial, now, (u32)code, (u32)(e->down != 0)}; wsend(c, w->keyboard, 3, v, 16);
        u32 bit = code == 42 || code == 54 ? 1 : code == 29 || code == 97 ? 4 : code == 56 || code == 100 ? 8 : code == 125 || code == 126 ? 64 : 0; static u32 locked;
        if (code == 58 && e->down) locked ^= 2; else if (!bit) return;
        Y.mods = e->down ? Y.mods | bit : Y.mods & ~bit; u32 m[5] = {++Y.serial, Y.mods, 0, locked, 0}; wsend(c, w->keyboard, 4, m, 20);
    } else if (e->type == WE_CLOSE) wsend(c, Y.shown->role_id, 1, 0, 0);
}

/* ---- requests ----------------------------------------------------------------------- */
static const struct { const char* name; int type, version; } wglobals[] = {{"wl_compositor", W_COMPOSITOR, 4}, {"wl_subcompositor", W_SUBCOMP, 1}, {"wl_shm", W_SHM, 1}, {"wl_seat", W_SEAT, 5}, {"wl_output", W_OUTPUT, 2}, {"xdg_wm_base", W_BASE, 1}};
static void wbound(struct Client* c, u32 id, int type, int version) {
    if (type == W_SHM) { u32 f = 0; wsend(c, id, 0, &f, 4); f = 1; wsend(c, id, 0, &f, 4); }
    else if (type == W_SEAT) { u32 v = 3; u8 b[32]; wsend(c, id, 0, &v, 4); if (version >= 2) wsend(c, id, 1, b, wstring(b, "seat0")); }
    else if (type == W_OUTPUT) {
        u8 b[100]; int w, h; (void)win_max(&w, &h); memset(b, 0, sizeof(b)); w32(b, 8, (u32)w * 254 / 960); w32(b, 12, (u32)h * 254 / 960); size_t n = 20; n += wstring(b + n, "SDOS"); n += wstring(b + n, "screen"); w32(b, n, 0); n += 4; wsend(c, id, 0, b, n);
        u32 m[4] = {3, (u32)w, (u32)h, 60000}, one = 1; wsend(c, id, 1, m, 16); if (version >= 2) { wsend(c, id, 3, &one, 4); wsend(c, id, 2, 0, 0); }
    }
}
static void wpopup_place(struct WSurf* s, const struct WPlace* p) {
    int a = p->anchor, g = p->gravity, x = p->ax, y = p->ay;     /* 1 top, 2 bottom, 3 left, 4 right, 5 top left, 6 bottom left, 7 top right, 8 bottom right */
    x += a == 4 || a == 7 || a == 8 ? p->aw : a == 3 || a == 5 || a == 6 ? 0 : p->aw / 2; y += a == 2 || a == 6 || a == 8 ? p->ah : a == 1 || a == 5 || a == 7 ? 0 : p->ah / 2;
    x -= g == 3 || g == 5 || g == 6 ? p->w : g == 4 || g == 7 || g == 8 ? 0 : p->w / 2; y -= g == 1 || g == 5 || g == 7 ? p->h : g == 2 || g == 6 || g == 8 ? 0 : p->h / 2;
    s->x = x + p->dx; s->y = y + p->dy; s->w = p->w; s->h = p->h;
}
static void wrequest(struct Client* c, u32 id, int op, const u8* q, size_t n) {
    struct WObj* o = wobj(c, id); struct WClient* w = wc(c); int type = o->type, version = o->version; u32 a = n >= 4 ? r32(q, 0) : 0, b = n >= 8 ? r32(q, 4) : 0; struct WSurf* s = o->u.s;
    switch (type) {
    case W_DISPLAY:
        if (op == 0) { (void)wnew(c, a, W_CALLBACK, 1); wdone(c, a, ++Y.serial); }
        else if (op == 1) { (void)wnew(c, a, W_REGISTRY, 1); for (u32 i = 0; i < sizeof(wglobals) / sizeof(*wglobals); i++) { u8 t[64]; w32(t, 0, i + 1); size_t k = 4 + wstring(t + 4, wglobals[i].name); w32(t, k, (u32)wglobals[i].version); wsend(c, a, 0, t, k + 4); } }
        return;
    case W_REGISTRY: { size_t at = 8 + ((b + 3) & ~3u); if (op || a < 1 || a > sizeof(wglobals) / sizeof(*wglobals) || at + 8 > n) { wfail(c, id, 0, "unknown global"); return; } int v = (int)r32(q, at); (void)wnew(c, r32(q, at + 4), wglobals[a - 1].type, v); wbound(c, r32(q, at + 4), wglobals[a - 1].type, v); return; }
    case W_COMPOSITOR:
        if (op == 1) { (void)wnew(c, a, W_REGION, 1); return; }
        if (op == 0 && (s = api->mem_alloc(sizeof(*s)))) { memset(s, 0, sizeof(*s)); s->c = c; s->id = a; s->next = Y.all; Y.all = s; o = wnew(c, a, W_SURFACE, version); o->u.s = s; }
        return;
    case W_SHM: { struct Open* f = passed(c->o->pipe); if (op || !f) return; struct Mem* m = f->type == F_MEM ? mem_of(f) : 0; if (m) (void)__sync_fetch_and_add(&m->refs, 1); open_drop(f); if (!m) { wfail(c, id, 1, "only memfd memory can be shared"); return; } o = wnew(c, a, W_POOL, 1); o->u.m = m; return; }
    case W_POOL:
        if (op == 0) { struct WBuf* t = api->mem_alloc(sizeof(*t)); if (!t || n < 24) return; struct Mem* m = o->u.m; (void)__sync_fetch_and_add(&m->refs, 1); *t = (struct WBuf){m, (int)b, (int)r32(q, 8), (int)r32(q, 12), (int)r32(q, 16), r32(q, 20)}; o = wnew(c, a, W_BUFFER, 1); o->u.b = t; }
        else if (op == 1) { mem_drop(o->u.m); wdelete(c, id); }
        return;
    case W_BUFFER: if (op == 0) { mem_drop(o->u.b->m); api->mem_free(o->u.b); wdelete(c, id); } return;
    case W_SURFACE:
        if (op == 0) { wsurf_free(s); wdelete(c, id); }
        else if (op == 1) { s->buffer = a; s->attached = 1; }
        else if (op == 3) { (void)wnew(c, a, W_CALLBACK, 1); if (s->frame_n < 8) s->frames[s->frame_n++] = a; else wdone(c, a, (u32)now_ms()); }
        else if (op == 6) wcommit(s);
        return;
    case W_REGION: if (op == 0) wdelete(c, id); return;
    case W_SEAT:
        if (op == 0) { (void)wnew(c, a, W_POINTER, version); w->pointer = a; Y.under = 0; }
        else if (op == 1) {
            (void)wnew(c, a, W_KEYBOARD, version); w->keyboard = a; u32 v[2] = {1, 0}; struct Open* map_file = wkeymap(&v[1]); if (map_file) { (void)pass(c->o->net->out, map_file); open_drop(map_file); wsend(c, a, 0, v, 8); }
            if (version >= 4) { u32 r[2] = {25, 500}; wsend(c, a, 5, r, 8); }
        } else if (op == 2) (void)wnew(c, a, W_TOUCH, version);
        else wdelete(c, id);
        return;
    case W_POINTER: if (op == 1) { if (w->pointer == id) w->pointer = 0; wdelete(c, id); } return;
    case W_KEYBOARD: if (op == 0) { if (w->keyboard == id) w->keyboard = 0; wdelete(c, id); } return;
    case W_TOUCH: case W_OUTPUT: if (op == 0) wdelete(c, id); return;
    case W_BASE:
        if (op == 0) wdelete(c, id);
        else if (op == 1) { struct WPlace* p = api->mem_alloc(sizeof(*p)); if (!p) return; memset(p, 0, sizeof(*p)); o = wnew(c, a, W_POSITIONER, 1); o->u.p = p; }
        else if (op == 2) { struct WObj* t = wobj(c, b); if (t->type != W_SURFACE) { wfail(c, id, 0, "no such surface"); return; } s = t->u.s; s->xdg = a; o = wnew(c, a, W_XDG, version); o->u.s = s; }
        return;
    case W_POSITIONER: { struct WPlace* p = o->u.p;
        if (op == 0) { api->mem_free(p); wdelete(c, id); } else if (op == 1) { p->w = (int)a; p->h = (int)b; } else if (op == 2 && n >= 16) { p->ax = (int)a; p->ay = (int)b; p->aw = (int)r32(q, 8); p->ah = (int)r32(q, 12); } else if (op == 3) p->anchor = (int)a; else if (op == 4) p->gravity = (int)a; else if (op == 6) { p->dx = (int)a; p->dy = (int)b; }
        return; }
    case W_XDG:
        if (op == 0) { wdelete(c, id); return; }
        for (struct WSurf* t = Y.all; ; t = t->next) { if (!t) return; if (t == s) break; }      /* the surface is gone */
        if (op == 1) { s->role = W_TOPLEVEL; s->role_id = a; o = wnew(c, a, W_TOPLEVEL, version); o->u.s = s; }
        else if (op == 2 && n >= 12) { struct WObj *p = wobj(c, b), *t = wobj(c, r32(q, 8)); s->role = W_POPUP; s->role_id = a; if (p->type == W_XDG) s->parent = p->u.s; if (t->type == W_POSITIONER) wpopup_place(s, t->u.p); o = wnew(c, a, W_POPUP, version); o->u.s = s; }
        else if (op == 3 && n >= 16) { s->gx = (int)a; s->gy = (int)b; s->gw = (int)r32(q, 8); s->gh = (int)r32(q, 12); }
        return;
    case W_TOPLEVEL: case W_POPUP: {
        struct WSurf* t = Y.all; while (t && t != s) t = t->next;
        if (op == 0) { if (t) { t->role = 0; t->parent = 0; t->asked = 0; wchoose(); } wdelete(c, id); return; }
        if (type == W_POPUP || !t) return;
        if (op == 2) { size_t k = a && a - 1 < sizeof(s->title) - 1 ? a - 1 : a ? sizeof(s->title) - 1 : 0; memcpy(s->title, q + 4, k); s->title[k] = 0; if (s == Y.shown) win_title(s->title, k); }
        else if (op == 5 && win.open) { win.dragging = 1; win.dx = win.last_x + SIDE; win.dy = win.last_y + TOP; }
        else if (op == 9 || op == 11) wconfigure(s);
        return; }
    case W_SUBCOMP: if (op == 0) wdelete(c, id); else if (n >= 12) { struct WObj *t = wobj(c, b), *p = wobj(c, r32(q, 8)); if (t->type != W_SURFACE || p->type != W_SURFACE) return; s = t->u.s; s->role = W_SUB; s->parent = p->u.s; o = wnew(c, a, W_SUB, 1); o->u.s = s; } return;
    case W_SUB: { struct WSurf* t = Y.all; while (t && t != s) t = t->next; if (op == 0) { if (t) { t->role = 0; t->parent = 0; Y.dirty = 1; } wdelete(c, id); } else if (op == 1 && t) { t->x = (int)a; t->y = (int)b; Y.dirty = 1; } return; }
    default: wfail(c, id, 0, "no such object");
    }
}
static size_t wl_take(struct Client* c, const char* data, size_t n) {
    const u8* p = (const u8*)data; size_t at = 0; struct WClient* w = wc(c); if (!w->started) { w->started = 1; (void)wnew(c, 1, W_DISPLAY, 1); }
    while (n - at >= 8 && !c->dead) { size_t size = r32(p + at, 4) >> 16; if (size < 8) { c->dead = 1; break; } if (n - at < size) break; wrequest(c, r32(p + at, 0), (int)(r32(p + at, 4) & 0xffff), p + at + 8, size - 8); at += size; }
    return at;
}
static void wl_gone(struct Client* c) {
    struct WClient* w = wc(c); for (struct WSurf* s = Y.all; s;) { struct WSurf* next = s->next; if (s->c == c) wsurf_free(s); s = next; }
    for (u32 i = 0; i < w->room; i++) { struct WObj* o = &w->o[i]; if (o->type == W_POOL) mem_drop(o->u.m); else if (o->type == W_BUFFER) { mem_drop(o->u.b->m); api->mem_free(o->u.b); } else if (o->type == W_POSITIONER) api->mem_free(o->u.p); }
    api->mem_free(w->o); memset(w, 0, sizeof(*w)); wfocus(0);
}

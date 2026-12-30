/* An X11 server: the core protocol (version 11), of the extensions X-Resource and RANDR. One screen in
   true colour, as large as the desktop. The SDOS window shows the part of it that the
   program's own windows cover; this server also does a window manager's work (title,
   focus, close button). Everything is drawn straight into the picture of the screen,
   only where a window can be seen; what gets uncovered is asked for with Expose. */
#include "fonts.h"
#include "x11names.h"
#include <math.h>
int abs(int);
enum { X_WINDOW = 1, X_PIXMAP, X_GC, X_FONT, X_OTHER };
enum { X_ROOT = 0x26, X_VISUAL = 0x21, X_COLORS = 0x20 };
struct Rect { int x0, y0, x1, y1; };
struct Region_ { int n; struct Rect r[128]; };
struct XRes { u32 id; int type; struct Client* c; struct XRes* next; };
struct XPix { struct XRes r; int w, h, depth, refs; u32* px; };
struct XGc { struct XRes r; int op, width, style, cap, join, fill, rule, tx, ty, inferiors, exposures, cx, cy, dash, arc, clip_n; u32 planes, fg, bg; struct XPix *tile, *stipple, *mask; const struct XFace* face; struct Rect* clip; };
struct XProp { struct XProp* next; u32 name, type; int format; size_t size; u8 data[]; };
struct XWin {
    struct XRes r; struct XWin *parent, *child, *above;      /* children from the lowest to the highest */
    int x, y, w, h, border, mapped, override, input_only, bg_kind; u32 bg, border_px, forbid; struct XPix* bg_pix;
    struct { struct Client* c; u32 mask; } want[4]; struct XProp* props;
};
struct XClient { u32 base, top; int ready; u16 seq; };           /* by index in clients[] */
static struct {
    struct XRes* table[256]; struct XWin root; u32* px; int w, h; struct Rect view, dirty; struct XWin *shown;
    struct XClient client[16]; char* atoms[2048]; int atom_count; struct { struct Client* c; u32 win, time; } owner[2048];
    int px_x, px_y; u32 state; u8 keys[32]; struct XWin *under, *focus;
    struct { struct Client* c; struct XWin* win; u32 mask; int owner, implicit; } grab, keyboard;
    struct { struct XWin* win; struct Client* c; u32 mask; int button, mods, owner; } passive[64]; int seen;
} X;

/* ---- areas ---------------------------------------------------------------- */
static struct Rect cut(struct Rect a, struct Rect b) { if (b.x0 > a.x0) a.x0 = b.x0; if (b.y0 > a.y0) a.y0 = b.y0; if (b.x1 < a.x1) a.x1 = b.x1; if (b.y1 < a.y1) a.y1 = b.y1; return a; }
static int empty(struct Rect r) { return r.x0 >= r.x1 || r.y0 >= r.y1; }
static void take_away(struct Region_* g, struct Rect b) {
    int n = g->n;
    for (int i = 0; i < n; i++) {
        struct Rect a = g->r[i], m = cut(a, b); if (empty(m)) continue;
        struct Rect part[4] = {{a.x0, a.y0, a.x1, m.y0}, {a.x0, m.y1, a.x1, a.y1}, {a.x0, m.y0, m.x0, m.y1}, {m.x1, m.y0, a.x1, m.y1}}; int first = 1;
        for (int k = 0; k < 4; k++) if (!empty(part[k])) { if (first) { g->r[i] = part[k]; first = 0; } else if (g->n < 128) g->r[g->n++] = part[k]; }
        if (first) { g->r[i--] = g->r[--n]; g->r[n] = g->r[--g->n]; }
    }
}
static void origin_of(const struct XWin* w, int* x, int* y) { *x = *y = 0; for (; w->parent; w = w->parent) { *x += w->x + w->border; *y += w->y + w->border; } }
static struct Rect inner(const struct XWin* w) { int x, y; origin_of(w, &x, &y); return (struct Rect){x, y, x + w->w, y + w->h}; }
static struct Rect outer(const struct XWin* w) { struct Rect r = inner(w); r.x0 -= w->border; r.y0 -= w->border; r.x1 += w->border; r.y1 += w->border; return r; }
static int viewable(const struct XWin* w) { for (; w; w = w->parent) if (!w->mapped) return 0; return 1; }
/* Where the window (frame: with its border) can be seen on the screen. */
static void visible(const struct XWin* w, int inferiors, int frame, struct Region_* g) {
    g->n = 0; if (!viewable(w) || w->input_only) return;
    struct Rect r = cut(frame ? outer(w) : inner(w), (struct Rect){0, 0, X.w, X.h});
    for (const struct XWin* p = w->parent; p; p = p->parent) r = cut(r, inner(p));
    if (empty(r)) return;
    g->n = 1; g->r[0] = r;
    for (const struct XWin* a = w; a->parent; a = a->parent) for (const struct XWin* s = a->above; s; s = s->above) if (s->mapped && !s->input_only) take_away(g, outer(s));
    if (!inferiors) for (const struct XWin* s = w->child; s; s = s->above) if (s->mapped && !s->input_only) take_away(g, outer(s));
}
static void touch(struct Rect r) { r = cut(r, (struct Rect){0, 0, X.w, X.h}); if (empty(r)) return; if (empty(X.dirty)) { X.dirty = r; return; } if (r.x0 < X.dirty.x0) X.dirty.x0 = r.x0; if (r.y0 < X.dirty.y0) X.dirty.y0 = r.y0; if (r.x1 > X.dirty.x1) X.dirty.x1 = r.x1; if (r.y1 > X.dirty.y1) X.dirty.y1 = r.y1; }

/* ---- resources --------------------------------------------------------------- */
static void* find(u32 id, int type) { if (id == X_ROOT) return type == X_WINDOW ? &X.root : 0; for (struct XRes* r = X.table[(id ^ id >> 8) & 255]; r; r = r->next) if (r->id == id && r->type == type) return r; return 0; }
static void* make(struct Client* c, u32 id, int type, size_t size) {
    struct XRes* r = api->mem_alloc(size); if (!r) return 0;
    memset(r, 0, size); r->id = id; r->type = type; r->c = c; struct XRes** t = &X.table[(id ^ id >> 8) & 255]; r->next = *t; *t = r; return r;
}
static void forget(struct XRes* r) { for (struct XRes** t = &X.table[(r->id ^ r->id >> 8) & 255]; *t; t = &(*t)->next) if (*t == r) { *t = r->next; break; } }
static void pix_drop(struct XPix* p) { if (p && !--p->refs) { api->mem_free(p->px); api->mem_free(p); } }
static struct XPix* pix_use(struct XPix* p) { if (p) p->refs++; return p; }
static void gc_free(struct XGc* g) { pix_drop(g->tile); pix_drop(g->stipple); pix_drop(g->mask); api->mem_free(g->clip); api->mem_free(g); }

/* ---- drawing ------------------------------------------------------------------- */
struct Canvas { u32* px; int stride, ox, oy, depth; struct Region_ g; };     /* pixel (x, y) is px[(y + oy) * stride + x + ox] */
static int canvas_of(u32 id, int inferiors, struct Canvas* v) {
    struct XWin* w = find(id, X_WINDOW); struct XPix* p = w ? 0 : find(id, X_PIXMAP); if (!w && !p) return 0;
    if (p) { v->px = p->px; v->stride = p->w; v->ox = v->oy = 0; v->depth = p->depth; v->g.n = 1; v->g.r[0] = (struct Rect){0, 0, p->w, p->h}; return 1; }
    v->px = X.px; v->stride = X.w; origin_of(w, &v->ox, &v->oy); v->depth = 24; visible(w, inferiors, 0, &v->g);
    for (int i = 0; i < v->g.n; i++) { v->g.r[i].x0 -= v->ox; v->g.r[i].x1 -= v->ox; v->g.r[i].y0 -= v->oy; v->g.r[i].y1 -= v->oy; }
    return 1;
}
/* The canvas of a drawing request: also limited by the clip rectangles of the GC. */
static int canvas(u32 id, struct XGc* g, struct Canvas* v) {
    if (!g || !canvas_of(id, g->inferiors, v)) return 0;
    if (g->clip_n >= 0) {
        static struct Region_ all; all.n = 0;
        for (int i = 0; i < v->g.n; i++) for (int k = 0; k < g->clip_n; k++) { struct Rect c = g->clip[k]; c.x0 += g->cx; c.x1 += g->cx; c.y0 += g->cy; c.y1 += g->cy; c = cut(c, v->g.r[i]); if (!empty(c) && all.n < 128) all.r[all.n++] = c; }
        v->g = all;
    }
    if (v->px == X.px) for (int i = 0; i < v->g.n; i++) { struct Rect r = v->g.r[i]; r.x0 += v->ox; r.x1 += v->ox; r.y0 += v->oy; r.y1 += v->oy; touch(r); }
    return 1;
}
static u32 mix(int op, u32 s, u32 d) {
    switch (op) { case 0: return 0; case 1: return s & d; case 2: return s & ~d; case 3: return s; case 4: return ~s & d; case 5: return d; case 6: return s ^ d; case 7: return s | d;
    case 8: return ~(s | d); case 9: return ~(s ^ d); case 10: return ~d; case 11: return s | ~d; case 12: return ~s; case 13: return ~s | d; case 14: return ~(s & d); default: return ~0U; }
}
static u32 depth_mask(int depth) { return depth >= 24 ? 0xffffffu | (depth == 32 ? 0xff000000u : 0) : (1u << depth) - 1; }
static int wrap(int a, int n) { a %= n; return a < 0 ? a + n : a; }
static void put(struct Canvas* v, struct XGc* g, int x, int y, u32 s) {
    if (g->mask) { int mx = x - g->cx, my = y - g->cy; if (mx < 0 || my < 0 || mx >= g->mask->w || my >= g->mask->h || !(g->mask->px[my * g->mask->w + mx] & 1)) return; }
    u32 *d = v->px + (size_t)(y + v->oy) * (size_t)v->stride + x + v->ox, m = depth_mask(v->depth) & g->planes; *d = (*d & ~m) | (mix(g->op, s, *d) & m);
}
/* n pixels of the fill style of the GC. */
static void span(struct Canvas* v, struct XGc* g, int x, int y, int n) {
    for (int i = 0; i < v->g.n; i++) {
        struct Rect r = v->g.r[i]; if (y < r.y0 || y >= r.y1) continue;
        int a = x > r.x0 ? x : r.x0, b = x + n < r.x1 ? x + n : r.x1; if (a >= b) continue;
        if (g->fill == 1 && g->tile) { u32* row = g->tile->px + wrap(y - g->ty, g->tile->h) * g->tile->w; for (; a < b; a++) put(v, g, a, y, row[wrap(a - g->tx, g->tile->w)]); }
        else if (g->fill >= 2 && g->stipple) { u32* row = g->stipple->px + wrap(y - g->ty, g->stipple->h) * g->stipple->w; for (; a < b; a++) { int on = (int)row[wrap(a - g->tx, g->stipple->w)] & 1; if (on || g->fill == 3) put(v, g, a, y, on ? g->fg : g->bg); } }
        else if (g->op == 3 && !g->mask && !(~g->planes & depth_mask(v->depth))) { u32* d = v->px + (size_t)(y + v->oy) * (size_t)v->stride + v->ox; for (; a < b; a++) d[a] = g->fg & depth_mask(v->depth); }
        else for (; a < b; a++) put(v, g, a, y, g->fg);
    }
}
static void box(struct Canvas* v, struct XGc* g, int x, int y, int w, int h) { for (int i = 0; i < h; i++) span(v, g, x, y + i, w); }
struct Point { int x, y; };
static void polygon(struct Canvas* v, struct XGc* g, const struct Point* p, int n, int winding) {
    if (n < 3) return;
    int top = p[0].y, end = p[0].y; for (int i = 1; i < n; i++) { if (p[i].y < top) top = p[i].y; if (p[i].y > end) end = p[i].y; }
    struct { int x, up; } *hit = api->mem_alloc((size_t)n * sizeof(*hit)); if (!hit) return;
    for (int y = top; y < end; y++) {
        int k = 0;
        for (int i = 0; i < n; i++) {
            struct Point a = p[i], b = p[(i + 1) % n]; int up = 1; if (a.y == b.y) continue;
            if (a.y > b.y) { struct Point t = a; a = b; b = t; up = -1; }
            if (y < a.y || y >= b.y) continue;
            long num = (long)(2 * (y - a.y) + 1) * (b.x - a.x), den = 2L * (b.y - a.y), q = num / den; if (num % den > 0) q++;      /* the first pixel centre at or behind the edge */
            int x = a.x + (int)q, j = k++; while (j && hit[j - 1].x > x) { hit[j] = hit[j - 1]; j--; } hit[j].x = x; hit[j].up = up;
        }
        for (int i = 0, in = 0; i + 1 < k; i++) { in = winding ? in + hit[i].up : !in; if (in && hit[i + 1].x > hit[i].x) span(v, g, hit[i].x, y, hit[i + 1].x - hit[i].x); }
    }
    api->mem_free(hit);
}
static void line(struct Canvas* v, struct XGc* g, struct Point a, struct Point b, int* dash) {
    if (g->width > 1) {
        double dx = b.x - a.x, dy = b.y - a.y, l = sqrt(dx * dx + dy * dy), h = g->width / 2.0; int w = g->width;
        if (l < 0.5 || dx == 0 || dy == 0) { int x0 = a.x < b.x ? a.x : b.x, y0 = a.y < b.y ? a.y : b.y, x1 = a.x + b.x - x0, y1 = a.y + b.y - y0, more = g->cap >= 2 || l < 0.5; if (dy != 0 || more) { x0 -= w / 2; x1 += w - w / 2; } if (dx != 0 || more) { y0 -= w / 2; y1 += w - w / 2; } box(v, g, x0, y0, x1 - x0, y1 - y0); return; }
        dx = dx / l * h; dy = dy / l * h; struct Point q[4] = {{(int)lround(a.x - dy), (int)lround(a.y + dx)}, {(int)lround(b.x - dy), (int)lround(b.y + dx)}, {(int)lround(b.x + dy), (int)lround(b.y - dx)}, {(int)lround(a.x + dy), (int)lround(a.y - dx)}};
        polygon(v, g, q, 4, 1); return;
    }
    int dx = abs(b.x - a.x), dy = -abs(b.y - a.y), sx = a.x < b.x ? 1 : -1, sy = a.y < b.y ? 1 : -1, e = dx + dy; if (!dy && !g->style) { span(v, g, a.x < b.x ? a.x : b.x, a.y, dx + 1); return; }
    for (;;) {
        int off = g->style && ((*dash)++ / (g->dash ? g->dash : 4)) & 1; if (!off) span(v, g, a.x, a.y, 1); else if (g->style == 2) { u32 fg = g->fg; g->fg = g->bg; span(v, g, a.x, a.y, 1); g->fg = fg; }
        if (a.x == b.x && a.y == b.y) return;
        int t = 2 * e; if (t >= dy) { e += dy; a.x += sx; } if (t <= dx) { e += dx; a.y += sy; }
    }
}
static void lines(struct Canvas* v, struct XGc* g, const struct Point* p, int n) {
    int dash = 0; if (n == 1) line(v, g, p[0], p[0], &dash);
    for (int i = 0; i + 1 < n; i++) { line(v, g, p[i], p[i + 1], &dash); if (g->width > 2 && i) box(v, g, p[i].x - g->width / 2, p[i].y - g->width / 2, g->width, g->width); }
}
static void arc(struct Canvas* v, struct XGc* g, int x, int y, int w, int h, int from, int by, int fill) {
    if (by >= 360 * 64 || by <= -360 * 64) { from = 0; by = 360 * 64; }
    double rx = w / 2.0, ry = h / 2.0, cx = x + rx, cy = y + ry; int n = (w + h) / 2 + 8; if (n > 720) n = 720;
    if (fill && by == 360 * 64) { for (int i = 0; i < h; i++) { double t = (i + 0.5 - ry) / (ry ? ry : 1), half = rx * sqrt(t * t < 1 ? 1 - t * t : 0); int a = (int)ceil(cx - half - 0.5), b = (int)ceil(cx + half - 0.5); span(v, g, a, y + i, b - a); } return; }
    static struct Point p[724]; for (int i = 0; i <= n; i++) { double t = (from + (double)by * i / n) / 64 * M_PI / 180; p[i] = (struct Point){(int)floor(cx + rx * cos(t) + 0.5), (int)floor(cy - ry * sin(t) + 0.5)}; }
    if (!fill) { lines(v, g, p, n + 1); return; }
    if (g->arc) p[++n] = (struct Point){(int)cx, (int)cy};
    polygon(v, g, p, n + 1, 1);
}
static void letters(struct Canvas* v, struct XGc* g, int x, int y, const u8* s, int n, int step) {      /* step 2: 16-bit characters */
    const struct XFace* f = g->face; int high = f->up + f->down;
    for (int i = 0; i < n; i++, x += f->w) { const u16* rows = f->rows + (step == 2 ? s[2 * i] ? '?' : s[2 * i + 1] : s[i]) * high; for (int r = 0; r < high; r++) for (u32 bits = rows[r], k = 0; bits & 0xffff; bits <<= 1, k++) if (bits & 0x8000) span(v, g, x + (int)k, y - f->up + r, 1); }
}
/* Copies pixels that are already in the form of the destination. */
static void image(struct Canvas* v, struct XGc* g, const u32* px, int stride, int x, int y, int w, int h) {
    for (int i = 0; i < v->g.n; i++) { struct Rect r = cut(v->g.r[i], (struct Rect){x, y, x + w, y + h}); for (int b = r.y0; b < r.y1; b++) for (int a = r.x0; a < r.x1; a++) put(v, g, a, b, px[(size_t)(b - y) * (size_t)stride + a - x]); }
}
static u32* grab_pixels(u32 id, int x, int y, int w, int h, int* depth) {
    static struct Canvas v; if (!canvas_of(id, 1, &v) || w <= 0 || h <= 0) return 0;
    u32* t = api->mem_alloc((size_t)w * (size_t)h * 4); if (!t) return 0;
    memset(t, 0, (size_t)w * (size_t)h * 4); *depth = v.depth; int high = v.px == X.px ? X.h : ((struct XPix*)find(id, X_PIXMAP))->h;
    for (int b = 0; b < h; b++) for (int a = 0; a < w; a++) { int sx = x + a + v.ox, sy = y + b + v.oy; if (sx >= 0 && sy >= 0 && sx < v.stride && sy < high) t[(size_t)b * (size_t)w + a] = v.px[(size_t)sy * (size_t)v.stride + sx]; }
    return t;
}

/* ---- messages to the program -------------------------------------------------------- */
#define R8(p, i) (((const u8*)(p))[i])
static u32 r16(const void* p, size_t i) { u16 v; memcpy(&v, (const u8*)p + i, 2); return v; }
static int s16(const void* p, size_t i) { return (short)r16(p, i); }
static u32 r32(const void* p, size_t i) { u32 v; memcpy(&v, (const u8*)p + i, 4); return v; }
static void w16(void* p, size_t i, u32 v) { u16 t = (u16)v; memcpy((u8*)p + i, &t, 2); }
static void w32(void* p, size_t i, u32 v) { memcpy((u8*)p + i, &v, 4); }
static struct XClient* xc(struct Client* c) { for (int i = 0; i < 16; i++) if (clients[i] == c) return &X.client[i]; return &X.client[0]; }
static void answer(struct Client* c, u8* b, u32 one, const void* more, size_t n) {      /* b: 32 bytes; n: bytes behind them */
    static const char zero[4]; b[0] = 1; b[1] = (u8)one; w16(b, 2, xc(c)->seq); w32(b, 4, (u32)((n + 3) / 4)); reply(c, b, 32); reply(c, more, n); reply(c, zero, -n & 3);
}
static void error(struct Client* c, int code, u32 what, int op) { display_note("X error, resource/request*1000+code", what, (unsigned long)op * 1000 + (unsigned long)code); u8 b[32] = {0, (u8)code}; w16(b, 2, xc(c)->seq); w32(b, 4, what); b[10] = (u8)op; reply(c, b, 32); }
static void event_to(struct Client* c, u8* b) { if (!c || c->dead) return; w16(b, 2, xc(c)->seq); reply(c, b, 32); }
static void x_send(struct XWin* w, u32 mask, u8* b) { for (int i = 0; i < 4; i++) if (w->want[i].c && (w->want[i].mask & mask)) event_to(w->want[i].c, b); }
static u32 wanted(const struct XWin* w, const struct Client* c) { u32 m = 0; for (int i = 0; i < 4; i++) if (w->want[i].c && (!c || w->want[i].c == c)) m |= w->want[i].mask; return m; }
enum { M_KEY_DOWN = 1, M_KEY_UP = 2, M_DOWN = 4, M_UP = 8, M_ENTER = 16, M_LEAVE = 32, M_MOVE = 64, M_EXPOSE = 1 << 15, M_VISIBLE = 1 << 16, M_STRUCTURE = 1 << 17, M_SUB = 1 << 19, M_REDIRECT = 1 << 20, M_FOCUS = 1 << 21, M_PROPERTY = 1 << 22 };
static void structure(struct XWin* w, u8* b) { w32(b, 4, w->r.id); x_send(w, M_STRUCTURE, b); if (w->parent) { w32(b, 4, w->parent->r.id); x_send(w->parent, M_SUB, b); } }
static void tell_configured(struct XWin* w) { u8 b[32] = {22}; w32(b, 8, w->r.id); w16(b, 16, (u32)w->x); w16(b, 18, (u32)w->y); w16(b, 20, (u32)w->w); w16(b, 22, (u32)w->h); w16(b, 24, (u32)w->border); b[26] = (u8)w->override; structure(w, b); }

/* ---- windows ---------------------------------------------------------------------- */
static void paint(struct XWin* w, struct Rect r) {      /* its background, r in window coordinates */
    static struct Canvas v; static struct XGc g; struct XWin* from = w; int dx = 0, dy = 0; if (w->input_only || !canvas_of(w->r.id, 0, &v)) return;
    while (from->bg_kind == 3 && from->parent) { dx -= from->x + from->border; dy -= from->y + from->border; from = from->parent; }
    if (!from->bg_kind) return;
    memset(&g, 0, sizeof(g)); g.op = 3; g.planes = ~0U; g.fg = from->bg; if (from->bg_kind == 2) { g.fill = 1; g.tile = from->bg_pix; g.tx = dx; g.ty = dy; }
    box(&v, &g, r.x0, r.y0, r.x1 - r.x0, r.y1 - r.y0);
}
static void expose(struct XWin* w) {      /* draws backgrounds and asks the program for the rest, with all windows inside */
    if (!viewable(w) || w->input_only) return;
    touch(outer(w));
    if (w->border && w->parent) {
        static struct Region_ g; visible(w, 1, 1, &g); take_away(&g, inner(w));
        for (int i = 0; i < g.n; i++) for (int y = g.r[i].y0; y < g.r[i].y1; y++) for (int x = g.r[i].x0; x < g.r[i].x1; x++) X.px[(size_t)y * (size_t)X.w + x] = w->border_px & 0xffffff;
    }
    paint(w, (struct Rect){0, 0, w->w, w->h}); u8 b[32] = {12}; w32(b, 4, w->r.id); w16(b, 12, (u32)w->w); w16(b, 14, (u32)w->h); x_send(w, M_EXPOSE, b);
    for (struct XWin* s = w->child; s; s = s->above) if (s->mapped) expose(s);
}
static void unlink_win(struct XWin* w) { for (struct XWin** p = &w->parent->child; *p; p = &(*p)->above) if (*p == w) { *p = w->above; break; } w->above = 0; }
static void link_top(struct XWin* w) { struct XWin** p = &w->parent->child; while (*p) p = &(*p)->above; *p = w; w->above = 0; }
static int inside(const struct XWin* w, const struct XWin* a) { for (; w; w = w->parent) if (w == a) return 1; return 0; }
static struct XProp* property(struct XWin* w, u32 name) { for (struct XProp* p = w->props; p; p = p->next) if (p->name == name) return p; return 0; }
static u32 atom(const char* s, size_t n, int only) {
    for (int i = 1; i <= X.atom_count; i++) if (strlen(X.atoms[i]) == n && !memcmp(X.atoms[i], s, n)) return (u32)i;
    char* t = only || X.atom_count >= 2046 ? 0 : api->mem_alloc(n + 1); if (!t) return 0;
    memcpy(t, s, n); t[n] = 0; X.atoms[++X.atom_count] = t; return (u32)X.atom_count;
}
static void focus_on(struct XWin* w) {
    if (X.focus == w) return;
    u8 b[32] = {10, 3}; if (X.focus) { w32(b, 4, X.focus->r.id); x_send(X.focus, M_FOCUS, b); }
    X.focus = w; b[0] = 9; if (w) { w32(b, 4, w->r.id); x_send(w, M_FOCUS, b); }
}
/* What the program says about its main window: the title (the newer property first, else the
   name of its class) and the best of its pictures, which is the smallest from 32x32 on. */
enum { WM_NAME = 39, WM_CLASS = 67 };
static void name_shown(void) {
    if (lx_trace) for (struct XProp* p = X.shown->props; p; p = p->next) if (p->name < 2048 && X.atoms[p->name] && (strstr(X.atoms[p->name], "NAME") || p->name == WM_CLASS)) { char t[200], *q = put_text(t, "LINUX: display: window's "); size_t n = strlen(X.atoms[p->name]); if (n < 60) q = put_text(q, X.atoms[p->name]); q = put_text(q, ": "); for (size_t i = 0; i < p->size && i < 80; i++) *q++ = p->data[i] ? (char)p->data[i] : '|'; put_text(q, "\n"); api->print(t); }
    struct XProp* t = property(X.shown, atom("_NET_WM_NAME", 12, 1)); if (!t || !t->size) t = property(X.shown, WM_NAME);
    if (t && t->size) { win_title((char*)t->data, t->size); return; }
    t = property(X.shown, WM_CLASS); size_t at = 0; if (t) { while (at < t->size && t->data[at]) at++; at++; }
    if (t && at < t->size) win_title((char*)t->data + at, t->size - at); else win_title("", 0);
}
static void picture_shown(void) {
    struct XProp* t = property(X.shown, atom("_NET_WM_ICON", 12, 1)); const u8* best = 0; u32 bw = 0, bh = 0;
    if (t && t->format == 32) for (size_t i = 0; i + 8 <= t->size;) {
        u32 w = r32(t->data, i), h = r32(t->data, i + 4); if (!w || !h || w > 4096 || h > 4096 || (size_t)w * h > (t->size - i - 8) / 4) break;
        if (!best || (bw < 32 ? w > bw : w >= 32 && w < bw)) { best = t->data + i + 8; bw = w; bh = h; }
        i += 8 + (size_t)w * h * 4;
    }
    win_picture(best, bw, bh);
}
/* The main window: the first one with a frame of its own. Its title is the window's. */
static void choose_shown(void) {
    struct XWin* was = X.shown; X.shown = 0; for (struct XWin* s = X.root.child; s; s = s->above) if (s->mapped && !s->override && !s->input_only && (!X.shown || s == was)) X.shown = s;
    if (!X.shown) for (struct XWin* s = X.root.child; s; s = s->above) if (s->mapped && !s->input_only && s->w >= X.w && s->h >= X.h) X.shown = s;      /* without a frame, but the whole screen: a game's */
    if (X.shown != was) { if (X.shown) { name_shown(); picture_shown(); } focus_on(X.shown); }
}
static void move_pointer(int x, int y, u32 changed);
static void map_win(struct XWin* w) {
    if (w->mapped) return;
    if (w->parent == &X.root && !w->override) {      /* the window manager's part: a place on the screen */
        if (X.shown && !w->x && !w->y) { w->x = X.shown->x + (X.shown->w - w->w) / 2; w->y = X.shown->y + (X.shown->h - w->h) / 2; }
        if (w->x + w->w > X.w) w->x = X.w - w->w;
        if (w->y + w->h > X.h) w->y = X.h - w->h;
        if (w->x < 0) w->x = 0;
        if (w->y < 0) w->y = 0;
        u32 state[2] = {1, 0}; struct XProp* p = api->mem_alloc(sizeof(*p) + 8); u32 name = atom("WM_STATE", 8, 0); if (p && !property(w, name)) { memset(p, 0, sizeof(*p)); p->name = p->type = name; p->format = 32; p->size = 8; memcpy(p->data, state, 8); p->next = w->props; w->props = p; } else api->mem_free(p);
        tell_configured(w);
    }
    w->mapped = 1; u8 b[32] = {19}; w32(b, 8, w->r.id); b[12] = (u8)w->override; structure(w, b);
    if (w->parent == &X.root) choose_shown();
    if (viewable(w)) { u8 v[32] = {15}; w32(v, 4, w->r.id); x_send(w, M_VISIBLE, v); expose(w); }
    move_pointer(X.px_x, X.px_y, 0);
}
static void unmap_win(struct XWin* w) {
    if (!w->mapped || w == &X.root) return;
    int seen = viewable(w); touch(outer(w)); w->mapped = 0; u8 b[32] = {18}; w32(b, 8, w->r.id); structure(w, b);
    if (X.grab.win && inside(X.grab.win, w)) X.grab.c = 0;
    if (X.focus && inside(X.focus, w)) X.focus = 0;
    if (w->parent == &X.root) choose_shown();
    if (seen) expose(w->parent);
    if (X.under && inside(X.under, w)) { X.under = 0; move_pointer(X.px_x, X.px_y, 0); }
}
static void destroy(struct XWin* w) {
    while (w->child) destroy(w->child);
    unmap_win(w); u8 b[32] = {17}; w32(b, 8, w->r.id); structure(w, b); unlink_win(w); forget(&w->r);
    for (int i = 0; i < 64; i++) if (X.passive[i].win == w) X.passive[i].win = 0;
    for (int i = 0; i <= X.atom_count; i++) if (X.owner[i].win == w->r.id) X.owner[i].win = 0;
    if (X.grab.win == w) memset(&X.grab, 0, sizeof(X.grab));
    if (X.keyboard.win == w) memset(&X.keyboard, 0, sizeof(X.keyboard));
    if (X.under == w) X.under = 0;
    if (X.focus == w) X.focus = 0;
    while (w->props) { struct XProp* p = w->props; w->props = p->next; api->mem_free(p); }
    pix_drop(w->bg_pix); api->mem_free(w);
}
static void configure(struct XWin* w, u32 mask, const u8* v) {
    struct XWin was = *w; int stack = -1; struct XWin* sibling = 0; size_t at = 0;
    for (int i = 0; i < 7; i++) if (mask >> i & 1) { int t = s16(v, at); u32 id = r32(v, at); at += 4; if (i == 0) w->x = t; else if (i == 1) w->y = t; else if (i == 2) w->w = t & 0xffff; else if (i == 3) w->h = t & 0xffff; else if (i == 4) w->border = t; else if (i == 5) sibling = find(id, X_WINDOW); else stack = (int)(id & 255); }
    if (w->w < 1) w->w = 1;
    if (w->h < 1) w->h = 1;
    if (stack >= 0 && w->parent) {
        if (sibling && sibling->parent != w->parent) sibling = 0;
        unlink_win(w); if (stack == 0 || stack == 2 || stack == 4) { if (sibling && !stack) { w->above = sibling->above; sibling->above = w; } else link_top(w); }
        else { struct XWin** p = &w->parent->child; if (sibling) while (*p != sibling) p = &(*p)->above; w->above = *p; *p = w; }
    }
    tell_configured(w); int same = was.x == w->x && was.y == w->y && was.w == w->w && was.h == w->h && was.border == w->border; if (!viewable(w) || (same && stack < 0)) return;
    touch(outer(&was)); if (w->parent == &X.root && was.w <= w->w && was.h <= w->h && was.x == w->x && was.y == w->y) expose(w); else expose(w->parent);
}

/* ---- pointer and keyboard -------------------------------------------------------------- */
static struct XWin* window_at(int x, int y) {
    struct XWin* w = &X.root;
    for (struct XWin* s = w->child, *hit; s; s = hit ? hit->child : 0) { hit = 0; for (; s; s = s->above) { struct Rect r = outer(s); if (s->mapped && x >= r.x0 && y >= r.y0 && x < r.x1 && y < r.y1) hit = s; } if (hit) w = hit; }
    return w;
}
static void input_event(struct XWin* w, struct Client* c, int type, int detail, const struct XWin* child, u32 state, u32 mask) {
    u8 b[32] = {(u8)type, (u8)detail}; int x, y; origin_of(w, &x, &y); while (child && child->parent != w) child = child->parent;
    w32(b, 4, (u32)now_ms()); w32(b, 8, X_ROOT); w32(b, 12, w->r.id); w32(b, 16, child ? child->r.id : 0); w16(b, 20, (u32)X.px_x); w16(b, 22, (u32)X.px_y); w16(b, 24, (u32)(X.px_x - x)); w16(b, 26, (u32)(X.px_y - y)); w16(b, 28, state); b[30] = 1;
    if (c) event_to(c, b); else x_send(w, mask, b);
}
/* From the window up to the first that wants it; the grab of the pointer goes first. */
static void deliver_input(struct XWin* from, const struct XWin* last, int type, int detail, u32 state, u32 mask, int key) {
    struct Client* only = 0; struct XWin* to = 0;
    for (struct XWin* w = from; w; w = w->parent) { if (wanted(w, 0) & mask) { to = w; break; } if (w == last || (w->forbid & mask)) break; }
    if (key ? X.keyboard.c != 0 : X.grab.c != 0) {
        struct Client* c = key ? X.keyboard.c : X.grab.c; struct XWin* g = key ? X.keyboard.win : X.grab.win;
        if (!(key ? X.keyboard.owner : X.grab.owner) || !to || !(wanted(to, c) & mask)) { if (!key && !(X.grab.mask & mask)) return; to = g; only = c; }
    }
    if (to) input_event(to, only, type, detail, from != to && inside(from, to) ? from : 0, state, mask);
}
static void crossing(struct XWin* w, int enter, int detail) {
    if (!(wanted(w, 0) & (enter ? M_ENTER : M_LEAVE))) return;
    u8 b[32] = {(u8)(enter ? 7 : 8), (u8)detail}; int x, y; origin_of(w, &x, &y); w32(b, 4, (u32)now_ms()); w32(b, 8, X_ROOT); w32(b, 12, w->r.id); w16(b, 20, (u32)X.px_x); w16(b, 22, (u32)X.px_y); w16(b, 24, (u32)(X.px_x - x)); w16(b, 26, (u32)(X.px_y - y)); w16(b, 28, X.state); b[31] = (u8)(2 | (X.focus && inside(w, X.focus)));
    x_send(w, enter ? M_ENTER : M_LEAVE, b);
}
static void enter_down(struct XWin* w, const struct XWin* top, int detail) { if (!w || w == top) return; enter_down(w->parent, top, detail); crossing(w, 1, detail); }
static void move_pointer(int x, int y, u32 changed) {
    X.px_x = x; X.px_y = y; struct XWin *to = window_at(x, y), *was = X.under;
    if (to != was) {
        X.under = to;
        if (!was) crossing(to, 1, 3);
        else if (inside(to, was)) { crossing(was, 0, 2); enter_down(to->parent, was, 1); crossing(to, 1, 0); }
        else if (inside(was, to)) { crossing(was, 0, 0); for (struct XWin* w = was->parent; w && w != to; w = w->parent) crossing(w, 0, 1); crossing(to, 1, 2); }
        else { struct XWin* top = was; while (!inside(to, top)) top = top->parent; crossing(was, 0, 3); for (struct XWin* w = was->parent; w && w != top; w = w->parent) crossing(w, 0, 4); enter_down(to->parent, top, 4); crossing(to, 1, 3); }
    }
    if (changed) { u32 m = M_MOVE; if (X.state & 0x1f00) m |= 1 << 13 | (X.state & 0x1f00); deliver_input(to, 0, 6, 0, X.state, m, 0); }
}
static void button(int number, int down) {
    struct XWin* w = X.under ? X.under : &X.root;
    if (down && !X.grab.c) {
        struct XWin* way[64]; int n = 0; for (struct XWin* s = w; s && n < 64; s = s->parent) way[n++] = s;
        while (n--) for (int i = 0; i < 64; i++) if (X.passive[i].win == way[n] && (!X.passive[i].button || X.passive[i].button == number) && (X.passive[i].mods == 0x8000 || (u32)X.passive[i].mods == (X.state & 0xff))) { X.grab.c = X.passive[i].c; X.grab.win = way[n]; X.grab.mask = X.passive[i].mask; X.grab.owner = X.passive[i].owner; X.grab.implicit = 1; n = 0; break; }
    }
    deliver_input(w, 0, down ? 4 : 5, number, X.state, down ? M_DOWN : M_UP, 0);
    if (down && !X.grab.c) for (struct XWin* s = w; s; s = s->parent) if (wanted(s, 0) & M_DOWN) { for (int i = 0; i < 4; i++) if (s->want[i].c && (s->want[i].mask & M_DOWN)) { X.grab.c = s->want[i].c; X.grab.win = s; X.grab.mask = s->want[i].mask; X.grab.owner = !!(s->want[i].mask & 1 << 24); X.grab.implicit = 1; break; } break; }
    if (down) X.state |= 128u << number; else X.state &= ~(128u << number);
    if (!down && X.grab.implicit && !(X.state & 0x1f00)) memset(&X.grab, 0, sizeof(X.grab));
}
static int x11_on(void) { return X.shown != 0; }
static int Y_shown(void);      /* wayland.h has a window */
static void x11_event(const struct WinEvent* e) {
    if (!x11_on()) return;
    if (e->type == WE_POINTER) {
        static int last; int x = e->x + X.view.x0, y = e->y + X.view.y0, b = e->buttons; if (x != X.px_x || y != X.px_y) move_pointer(x, y, 1);
        static const int order[3] = {1, 3, 2}; for (int i = 0; i < 3; i++) if ((b ^ last) >> i & 1) button(order[i], b >> i & 1);
        last = b;
    } else if (e->type == WE_KEY) {
        int code = key_code(e->scan) + 8; if (code == 8) return;
        static const u8 mods[][2] = {{50, 1}, {62, 1}, {37, 4}, {105, 4}, {64, 8}, {108, 8}, {133, 64}, {134, 64}}; u32 bit = 0; for (unsigned i = 0; i < 8; i++) if (mods[i][0] == code) bit = mods[i][1];
        struct XWin* f = X.focus ? X.focus : X.shown; struct XWin* to = X.under && inside(X.under, f) ? X.under : f;
        static u32 told; if (e->down) { u32 first = 0; for (struct XWin* s = to; s && !first; s = s == f ? 0 : s->parent) if (wanted(s, 0) & M_KEY_DOWN) first = s->r.id; if (first != told) display_note("keys, to window", first, f ? f->r.id : 0); told = first; }      /* not which one */
        deliver_input(to, f, e->down ? 2 : 3, code, X.state, e->down ? M_KEY_DOWN : M_KEY_UP, 1);
        if (e->down) X.keys[code >> 3] |= (u8)(1 << (code & 7)); else X.keys[code >> 3] &= (u8)~(1 << (code & 7));
        if (bit) X.state = e->down ? X.state | bit : X.state & ~bit;
        if (code == 66 && e->down == 1) X.state ^= 2;
    } else if (e->type == WE_CLOSE) {
        struct XProp* p = property(X.shown, atom("WM_PROTOCOLS", 12, 0)); u32 del = atom("WM_DELETE_WINDOW", 16, 0);
        for (size_t i = 0; p && i + 4 <= p->size; i += 4) if (r32(p->data, i) == del) { u8 b[32] = {33, 32}; w32(b, 4, X.shown->r.id); w32(b, 8, p->name); w32(b, 12, del); w32(b, 16, (u32)now_ms()); event_to(X.shown->r.c, b); return; }
        if (X.shown->r.c) X.shown->r.c->dead = 1;
    }
}
static void x11_show(void) {
    static unsigned long hidden; if (!X.px) return;
    if (!X.shown) {      /* the program hid or destroyed its last window: so do we, unless the next one comes at once */
        unsigned long now = now_ms(); if (!win.open || Y_shown()) { hidden = 0; return; }
        if (!hidden) hidden = now; else if (now - hidden >= 250) { hidden = 0; display_note("window closed, process", (unsigned long)api->proc_getpid(), 0); win_close(); }
        return;
    }
    hidden = 0;
    struct Rect v = {X.w, X.h, 0, 0};
    for (struct XWin* s = X.root.child; s; s = s->above) if (s->mapped && !s->input_only) { struct Rect r = cut(s->override ? outer(s) : inner(s), (struct Rect){0, 0, X.w, X.h}); if (empty(r)) continue; if (r.x0 < v.x0) v.x0 = r.x0; if (r.y0 < v.y0) v.y0 = r.y0; if (r.x1 > v.x1) v.x1 = r.x1; if (r.y1 > v.y1) v.y1 = r.y1; }
    if (empty(v)) return;
    if (!win.open || memcmp(&v, &X.view, sizeof(v))) { int dx = v.x0 - X.view.x0, dy = v.y0 - X.view.y0, was = win.open; X.view = v; if (!win_open(v.x1 - v.x0, v.y1 - v.y0)) return; if (was) { win.f.x += dx; win.f.y += dy; win_clamp(); } win.framed = 0; }
    struct Rect d = cut(X.dirty, v); if (empty(d) && win.framed) return;
    win_show(X.px + (size_t)v.y0 * (size_t)X.w + v.x0, X.w, d.x0 - v.x0, d.y0 - v.y0, d.x1 - d.x0, d.y1 - d.y0); memset(&X.dirty, 0, sizeof(X.dirty));
}

/* ---- requests ------------------------------------------------------------------------- */
static int x11_start(void) {
    if (X.px) return 1;
    (void)win_max(&X.w, &X.h); X.px = api->mem_alloc((size_t)X.w * (size_t)X.h * 4); if (!X.px) return 0;
    for (size_t i = 0; i < (size_t)X.w * (size_t)X.h; i++) X.px[i] = 0x405060;
    X.root.r.id = X_ROOT; X.root.r.type = X_WINDOW; X.root.w = X.w; X.root.h = X.h; X.root.mapped = 1; X.root.bg_kind = 1; X.root.bg = 0x405060;
    for (const char* p = atom_names; *p; p += strlen(p) + 1) (void)atom(p, strlen(p), 0);
    return 1;
}
static void hello(struct Client* c, int index) {
    static u8 b[8 + 32 + 8 + 4 * 8 + 40 + 4 * 8 + 24]; memset(b, 0, sizeof(b)); u8* p = b;
    p[0] = 1; w16(p, 2, 11); w16(p, 6, (sizeof(b) - 8) / 4); w32(p, 8, 1); w32(p, 12, X.client[index].base); w32(p, 16, 0x1fffff); w16(p, 24, 4); w16(p, 26, 65535); p[28] = 1; p[29] = 4; p[32] = 32; p[33] = 32; p[34] = 8; p[35] = 255;
    memcpy(p + 40, "SDOS", 4); p += 44; static const u8 formats[4][2] = {{1, 1}, {8, 8}, {24, 32}, {32, 32}}; for (int i = 0; i < 4; i++, p += 8) { p[0] = formats[i][0]; p[1] = formats[i][1]; p[2] = 32; }
    w32(p, 0, X_ROOT); w32(p, 4, X_COLORS); w32(p, 8, 0xffffff); w16(p, 20, (u32)X.w); w16(p, 22, (u32)X.h); w16(p, 24, (u32)X.w * 254 / 960); w16(p, 26, (u32)X.h * 254 / 960); w16(p, 28, 1); w16(p, 30, 1); w32(p, 32, X_VISUAL); p[38] = 24; p[39] = 4; p += 40;
    p[0] = 24; w16(p, 2, 1); p += 8; w32(p, 0, X_VISUAL); p[4] = 4; p[5] = 8; w16(p, 6, 256); w32(p, 8, 0xff0000); w32(p, 12, 0xff00); w32(p, 16, 0xff); p += 24;
    p[0] = 1; p += 8; p[0] = 8; p += 8; p[0] = 32; p += 8; size_t n = (size_t)(p - b); w16(b, 6, (u32)(n - 8) / 4); reply(c, b, n);
}
static void window_values(struct Client* c, struct XWin* w, u32 mask, const u8* v) {
    for (int i = 0; i < 15; i++) if (mask >> i & 1) {
        u32 t = r32(v, 0); v += 4;
        if (i == 0) { pix_drop(w->bg_pix); w->bg_pix = 0; w->bg_kind = t == 1 ? 3 : t ? 2 : 0; if (t > 1 && !(w->bg_pix = pix_use(find(t, X_PIXMAP)))) w->bg_kind = 0; }
        else if (i == 1) { pix_drop(w->bg_pix); w->bg_pix = 0; w->bg_kind = 1; w->bg = t & 0xffffff; }
        else if (i == 3) w->border_px = t;
        else if (i == 9) w->override = (int)t & 1;
        else if (i == 11) { int k = 0; while (k < 3 && w->want[k].c && w->want[k].c != c) k++; w->want[k].c = t ? c : 0; w->want[k].mask = t; }
        else if (i == 12) w->forbid = t;
    }
}
static void gc_values(struct XGc* g, u32 mask, const u8* v) {
    for (int i = 0; i < 23; i++) if (mask >> i & 1) {
        u32 t = r32(v, 0); v += 4;
        switch (i) {
        case 0: g->op = (int)t & 15; break; case 1: g->planes = t; break; case 2: g->fg = t; break; case 3: g->bg = t; break; case 4: g->width = (int)t & 0xffff; break; case 5: g->style = (int)t & 3; break; case 6: g->cap = (int)t & 3; break; case 7: g->join = (int)t & 3; break;
        case 8: g->fill = (int)t & 3; break; case 9: g->rule = (int)t & 1; break; case 10: { struct XPix* p = pix_use(find(t, X_PIXMAP)); pix_drop(g->tile); g->tile = p; break; } case 11: { struct XPix* p = pix_use(find(t, X_PIXMAP)); pix_drop(g->stipple); g->stipple = p; break; }
        case 12: g->tx = (short)t; break; case 13: g->ty = (short)t; break; case 14: { struct XRes* f = find(t, X_FONT); if (f) memcpy(&g->face, f + 1, sizeof(g->face)); break; } case 15: g->inferiors = (int)t & 1; break; case 16: g->exposures = (int)t & 1; break;
        case 17: g->cx = (short)t; break; case 18: g->cy = (short)t; break; case 19: { struct XPix* p = pix_use(find(t, X_PIXMAP)); pix_drop(g->mask); g->mask = p; g->clip_n = -1; break; } case 21: g->dash = (int)t & 255; break; case 22: g->arc = (int)t & 1; break;
        }
    }
}
static int glob(const char* p, size_t n, const char* s) {
    if (!n) return !*s;
    if (*p == '*') { for (;; s++) { if (glob(p + 1, n - 1, s)) return 1; if (!*s) return 0; } }
    return *s && (*p == '?' || (*p | 32) == (*s | 32)) && glob(p + 1, n - 1, s + 1);
}
static void face_name(const struct XFace* f, char* out) { char* q = put_text(out, "-misc-fixed-medium-r-normal--"); q = put_number(q, (unsigned)(f->up + f->down)); *q++ = '-'; q = put_number(q, (unsigned)(f->up + f->down) * 10 - 10); q = put_text(q, "-75-75-c-"); q = put_number(q, (unsigned)f->w * 10); put_text(q, "-iso8859-1"); }
enum { FACES = sizeof(faces) / sizeof(*faces) };
/* Any scalable name gets the face nearest in height; names without '-' must be known. */
static const struct XFace* face_for(const char* p, size_t n) {
    char name[100]; for (int i = 0; i < FACES; i++) { face_name(&faces[i], name); if (glob(p, n, name) || glob(p, n, faces[i].alias)) return &faces[i]; }
    if ((n == 5 && !memcmp(p, "fixed", 5)) || (n == 6 && !memcmp(p, "cursor", 6)) || (n == 7 && !memcmp(p, "nil2", 4))) return &faces[0];
    if (!n || *p != '-') return 0;
    int field = 0, size = 0; for (size_t i = 0; i < n; i++) { if (p[i] == '-') field++; else if (field == 7 && p[i] >= '0' && p[i] <= '9') size = size * 10 + p[i] - '0'; }
    const struct XFace* best = &faces[0]; if (size) for (int i = 1; i < FACES; i++) if (abs(faces[i].up + faces[i].down - size) < abs(best->up + best->down - size)) best = &faces[i];
    return best;
}
static void char_info(u8* p, const struct XFace* f) { w16(p, 0, 0); w16(p, 2, (u32)f->w); w16(p, 4, (u32)f->w); w16(p, 6, (u32)f->up); w16(p, 8, (u32)f->down); w16(p, 10, 0); }
static void font_reply(struct Client* c, const struct XFace* f) {
    static u8 b[60 + 256 * 12]; memset(b, 0, sizeof(b)); char_info(b + 8, f); char_info(b + 24, f); w16(b, 42, 255); w16(b, 44, ' '); b[51] = 1; w16(b, 52, (u32)f->up); w16(b, 54, (u32)f->down); w32(b, 56, 256);
    for (int i = 0; i < 256; i++) char_info(b + 60 + 12 * i, f);
    answer(c, b, 0, b + 32, sizeof(b) - 32);
}
static int color_named(const char* p, size_t n, u32* rgb) {
    char t[40]; size_t k = 0; for (size_t i = 0; i < n && k < 39; i++) if (p[i] != ' ') t[k++] = (char)(p[i] >= 'A' && p[i] <= 'Z' ? p[i] | 32 : p[i]);
    t[k] = 0; if ((!strncmp(t, "gray", 4) || !strncmp(t, "grey", 4)) && t[4] >= '0' && t[4] <= '9') { unsigned v = 0; for (char* q = t + 4; *q; q++) v = v * 10 + (unsigned)(*q - '0'); v = (v * 255 + 50) / 100 & 255; *rgb = v * 0x10101u; return 1; }
    for (unsigned i = 0; i < sizeof(color_names) / sizeof(*color_names); i++) if (!strcmp(color_names[i].name, t)) { *rgb = color_names[i].rgb; return 1; }
    return 0;
}
static void rgb48(u8* p, u32 rgb) { w16(p, 0, (rgb >> 16 & 255) * 257); w16(p, 2, (rgb >> 8 & 255) * 257); w16(p, 4, (rgb & 255) * 257); }
static void change_property(struct XWin* w, int mode, u32 name, u32 type, int format, const u8* data, size_t n) {
    struct XProp *old = property(w, name), *p; size_t keep_n = old && mode ? old->size : 0; p = api->mem_alloc(sizeof(*p) + keep_n + n); if (!p) return;
    p->name = name; p->type = type; p->format = format; p->size = keep_n + n; if (keep_n) memcpy(p->data + (mode == 1 ? n : 0), old->data, keep_n);
    memcpy(p->data + (mode == 2 ? keep_n : 0), data, n); for (struct XProp** q = &w->props; *q; q = &(*q)->next) if (*q == old) { *q = old->next; api->mem_free(old); break; }
    p->next = w->props; w->props = p; if (w == X.shown) { if (name == WM_NAME || name == WM_CLASS || name == atom("_NET_WM_NAME", 12, 1)) name_shown(); else if (name == atom("_NET_WM_ICON", 12, 1)) picture_shown(); }
    u8 b[32] = {28}; w32(b, 4, w->r.id); w32(b, 8, name); w32(b, 12, (u32)now_ms()); x_send(w, M_PROPERTY, b);
}
/* Pixels of an image in the protocol's form <-> one u32 each. */
static u32* unpack(const u8* s, size_t have, int format, int depth, int w, int h, int pad, u32 fg, u32 bg) {
    u32* t = api->mem_alloc((size_t)w * (size_t)h * 4 + 4); if (!t) return 0;
    memset(t, 0, (size_t)w * (size_t)h * 4);
    if (format == 2 && depth > 1) {
        size_t row = depth <= 8 ? ((size_t)w + 3) & ~3UL : (size_t)w * 4; if (row * (size_t)h > have) { api->mem_free(t); return 0; }
        for (int y = 0; y < h; y++) { if (depth > 8) memcpy(t + (size_t)y * (size_t)w, s + row * (size_t)y, row); else for (int x = 0; x < w; x++) t[(size_t)y * (size_t)w + x] = s[row * (size_t)y + x]; }
        return t;
    }
    size_t row = (size_t)((w + pad + 31) >> 5) * 4; int planes = format == 1 ? depth : 1; if (row * (size_t)h * (size_t)planes > have) { api->mem_free(t); return 0; }
    for (int k = 0; k < planes; k++) for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { u32 on = s[row * (size_t)(h * k + y) + (size_t)((x + pad) >> 3)] >> ((x + pad) & 7) & 1; if (format == 0) t[(size_t)y * (size_t)w + x] = on ? fg : bg; else t[(size_t)y * (size_t)w + x] |= on << (planes - 1 - k); }
    return t;
}
/* X-Resource 1.2: whose window is it? Steam asks without looking whether the extension is there, and
   then libxcb closes the connection by itself: the program ends without a word. */
#define X_RES 128
static void res_request(struct Client* c, const u8* q, size_t n) {
    u8 b[32] = {0};
    switch (q[1]) {
    case 0: w16(b, 8, 1); w16(b, 10, 2); answer(c, b, 0, 0, 0); return;            /* QueryVersion */
    case 1: {                                                                       /* QueryClients */
        u32 list[32], k = 0; for (u32 i = 0; i < 16; i++) if (clients[i] && X.client[i].ready) { list[2 * k] = X.client[i].base; list[2 * k++ + 1] = 0x1fffff; } w32(b, 8, k); answer(c, b, 0, list, k * 8); return; }
    case 2: case 3: answer(c, b, 0, 0, 0); return;                                  /* resources, bytes of pixmaps: not counted */
    case 4: {                                                                       /* QueryClientIds: all have the process of this server */
        u32 list[16 * 7], k = 0, ids = 0, count = n >= 8 ? r32(q, 4) : 0; if (count > (n - 8) / 8) { error(c, 16, 0, X_RES); return; }
        for (u32 i = 0; i < 16; i++) {
            u32 mask = 0; if (!clients[i] || !X.client[i].ready) continue;
            for (u32 s = 0; s < count; s++) { u32 who = r32(q, 8 + 8 * s), m = r32(q, 12 + 8 * s); if (!who || who >> 21 == i + 1) mask |= m ? m : 3; }
            if (mask & 1) { list[k++] = X.client[i].base; list[k++] = 1; list[k++] = 0; ids++; }
            if (mask & 2) { list[k++] = X.client[i].base; list[k++] = 2; list[k++] = 4; list[k++] = (u32)self_pid; ids++; }
        }
        w32(b, 8, ids); answer(c, b, 0, list, k * 4); return; }
    }
    error(c, 1, 0, X_RES);
}
/* RANDR 1.4: one screen of one size, at 60 Hz. SDL (and so Unity) knows of no screen without it. */
#define X_RANDR 129
enum { RR_CRTC = 0x3f1, RR_OUTPUT, RR_MODE };
static void randr_request(struct Client* c, const u8* q, size_t n) {
    static const char name[] = "Screen"; u8 b[32] = {0}, a[1600] = {0}; u32 w = (u32)X.root.w, h = (u32)X.root.h, now = 1, mw = w * 254 / 960, mh = h * 254 / 960, id = n >= 8 ? r32(q, 4) : 0; w32(b, 8, now);
    switch (q[1]) {
    case 0: w32(b, 8, 1); w32(b, 12, 4); answer(c, b, 0, 0, 0); return;                /* QueryVersion */
    case 4: case 7: case 13: case 14: case 24: case 26: case 30: return;             /* SelectInput and what sets something: nothing ever changes */
    case 2: b[1] = 0; w32(b, 12, now); w32(b, 16, X_ROOT); answer(c, b, 3, 0, 0); return;        /* SetScreenConfig: failed */
    case 5: w32(b, 8, X_ROOT); w32(b, 12, now); w32(b, 16, now); w16(b, 20, 1); w16(b, 24, 1); w16(b, 26, 60); w16(b, 28, 2); w16(a, 0, w); w16(a, 2, h); w16(a, 4, mw); w16(a, 6, mh); w16(a, 8, 1); w16(a, 10, 60); answer(c, b, 1, a, 12); return;       /* GetScreenInfo */
    case 6: w16(b, 8, w); w16(b, 10, h); w16(b, 12, w); w16(b, 14, h); answer(c, b, 0, 0, 0); return;     /* GetScreenSizeRange */
    case 8: case 25: {                                                               /* GetScreenResources, ...Current */
        w32(b, 12, now); w16(b, 16, 1); w16(b, 18, 1); w16(b, 20, 1); w16(b, 22, sizeof(name) - 1); w32(a, 0, RR_CRTC); w32(a, 4, RR_OUTPUT); u8* m = a + 8;
        w32(m, 0, RR_MODE); w16(m, 4, w); w16(m, 6, h); w32(m, 8, (w + 160) * (h + 30) * 60); w16(m, 12, w + 48); w16(m, 14, w + 80); w16(m, 16, w + 160); w16(m, 20, h + 3); w16(m, 22, h + 8); w16(m, 24, h + 30); w16(m, 26, sizeof(name) - 1); memcpy(m + 32, name, sizeof(name) - 1);
        answer(c, b, 0, a, 8 + 32 + sizeof(name) - 1); return; }
    case 9: if (id != RR_OUTPUT) { error(c, 147, id, X_RANDR); return; }              /* GetOutputInfo */
        w32(b, 12, RR_CRTC); w32(b, 16, mw); w32(b, 20, mh); w16(b, 26, 1); w16(b, 28, 1); w16(b, 30, 1); w16(a, 2, sizeof(name) - 1); w32(a, 4, RR_CRTC); w32(a, 8, RR_MODE); memcpy(a + 12, name, sizeof(name) - 1); answer(c, b, 0, a, 12 + sizeof(name) - 1); return;
    case 10: w32(b, 8, 0); answer(c, b, 0, 0, 0); return;                              /* ListOutputProperties: none */
    case 15: w32(b, 8, 0); answer(c, b, 0, 0, 0); return;                              /* GetOutputProperty: there is none */
    case 20: if (id != RR_CRTC) { error(c, 148, id, X_RANDR); return; }               /* GetCrtcInfo */
        w16(b, 16, w); w16(b, 18, h); w32(b, 20, RR_MODE); w16(b, 24, 1); w16(b, 26, 1); w16(b, 28, 1); w16(b, 30, 1); w32(a, 0, RR_OUTPUT); w32(a, 4, RR_OUTPUT); answer(c, b, 0, a, 8); return;
    case 21: answer(c, b, 0, 0, 0); return;                                            /* SetCrtcConfig: it is so already */
    case 22: w32(b, 8, 256); answer(c, b, 0, 0, 0); return;                            /* GetCrtcGammaSize */
    case 23: w32(b, 8, 256); for (u32 i = 0; i < 768; i++) w16(a, 2 * i, (i & 255) * 257); answer(c, b, 0, a, 1536); return;
    case 27: w32(b, 8, 65536); w32(b, 24, 65536); w32(a, 8, 65536); w32(a, 16, 65536); w32(a, 32, 65536); w32(a, 48, 65536); answer(c, b, 0, a, 64); return;      /* GetCrtcTransform */
    case 28: answer(c, b, 0, a, 4); return;                                            /* GetPanning */
    case 31: w32(b, 8, RR_OUTPUT); answer(c, b, 0, 0, 0); return;                      /* GetOutputPrimary */
    case 32: answer(c, b, 0, 0, 0); return;                                            /* GetProviders: none */
    case 42: w32(b, 12, 1); w32(b, 16, 1); w32(a, 0, atom("Screen", 6, 0)); a[4] = a[5] = 1; w16(a, 6, 1); w16(a, 12, w); w16(a, 14, h); w32(a, 16, mw); w32(a, 20, mh); w32(a, 24, RR_OUTPUT); answer(c, b, 0, a, 28); return;     /* GetMonitors */
    }
    error(c, 1, 0, X_RANDR);
}
static void request(struct Client* c, const u8* q, size_t n) {
    static struct Canvas v; u8 b[32]; int op = q[0]; u32 id = n >= 8 ? r32(q, 4) : 0; memset(b, 0, sizeof(b)); struct XWin* w = n >= 8 ? find(id, X_WINDOW) : 0;
#define WIN if (!w) { error(c, 3, id, op); return; }
    switch (op) {
    case 1: { /* CreateWindow */
        struct XWin* p = find(r32(q, 8), X_WINDOW); if (!p) { error(c, 3, r32(q, 8), op); return; }
        if (!(w = make(c, id, X_WINDOW, sizeof(*w)))) { error(c, 11, id, op); return; }
        if (id > xc(c)->top) xc(c)->top = id;
        w->parent = p; w->x = s16(q, 12); w->y = s16(q, 14); w->w = (int)r16(q, 16); w->h = (int)r16(q, 18); w->border = (int)r16(q, 20); w->input_only = r16(q, 22) == 2; link_top(w); window_values(c, w, r32(q, 28), q + 32);
        u8 e[32] = {16}; w32(e, 4, p->r.id); w32(e, 8, id); w16(e, 12, (u32)w->x); w16(e, 14, (u32)w->y); w16(e, 16, (u32)w->w); w16(e, 18, (u32)w->h); w16(e, 20, (u32)w->border); e[22] = (u8)w->override; x_send(p, M_SUB, e); return; }
    case 2: WIN window_values(c, w, r32(q, 8), q + 12); return;
    case 3: WIN { u8 a[12] = {0}; b[1] = 0; w32(b, 8, X_VISUAL); w16(b, 12, w->input_only ? 2 : 1); b[14] = 1; w32(b, 20, 0); b[25] = 1; b[26] = w->mapped ? viewable(w) ? 2 : 1 : 0; b[27] = (u8)w->override; w32(b, 28, X_COLORS); w32(a, 0, wanted(w, 0)); w32(a, 4, wanted(w, c)); w16(a, 8, w->forbid); answer(c, b, 0, a, 12); return; }
    case 4: WIN if (w != &X.root) destroy(w); return;
    case 5: WIN while (w->child) destroy(w->child); return;
    case 6: return;
    case 7: WIN {                                                                    /* ReparentWindow: a window that can be seen goes and comes back; programs wait for both */
        struct XWin *p = find(r32(q, 8), X_WINDOW), *was = w->parent; if (!p) { error(c, 3, r32(q, 8), op); return; } if (w == &X.root || inside(p, w)) { error(c, 8, id, op); return; }
        int seen = w->mapped; unmap_win(w); unlink_win(w); w->parent = p; w->x = s16(q, 12); w->y = s16(q, 14); link_top(w);
        u8 e[32] = {21}; w32(e, 8, id); w32(e, 12, p->r.id); w16(e, 16, (u32)w->x); w16(e, 18, (u32)w->y); e[20] = (u8)w->override; structure(w, e); if (was != p) { w32(e, 4, was->r.id); x_send(was, M_SUB, e); }
        if (seen) map_win(w);
        return; }
    case 8: WIN map_win(w); return;
    case 9: WIN for (struct XWin* s = w->child; s; s = s->above) map_win(s); return;
    case 10: WIN unmap_win(w); return;
    case 11: WIN for (struct XWin* s = w->child; s; s = s->above) unmap_win(s); return;
    case 12: WIN if (w != &X.root) configure(w, r16(q, 8), q + 12); return;
    case 14: { struct XPix* p = w ? 0 : find(id, X_PIXMAP); if (!w && !p) { error(c, 9, id, op); return; } w32(b, 8, X_ROOT); if (w) { w16(b, 12, (u32)w->x); w16(b, 14, (u32)w->y); w16(b, 16, (u32)w->w); w16(b, 18, (u32)w->h); w16(b, 20, (u32)w->border); } else { w16(b, 16, (u32)p->w); w16(b, 18, (u32)p->h); } answer(c, b, w ? 24 : (u32)p->depth, 0, 0); return; }
    case 15: WIN { static u32 list[1024]; u32 k = 0; for (struct XWin* s = w->child; s && k < 1024; s = s->above) list[k++] = s->r.id; w32(b, 8, X_ROOT); w32(b, 12, w->parent ? w->parent->r.id : 0); w16(b, 16, k); answer(c, b, 0, list, k * 4); return; }
    case 16: w32(b, 8, atom((char*)q + 8, r16(q, 4), q[1])); answer(c, b, 0, 0, 0); return;
    case 17: if (!id || (int)id > X.atom_count) { error(c, 5, id, op); return; } w16(b, 8, (u32)strlen(X.atoms[id])); answer(c, b, 0, X.atoms[id], strlen(X.atoms[id])); return;
    case 18: WIN { size_t size = (size_t)r32(q, 20) * (q[16] / 8); if (24 + size > n) { error(c, 16, 0, op); return; } change_property(w, q[1], r32(q, 8), r32(q, 12), q[16], q + 24, size); return; }
    case 19: WIN for (struct XProp** p = &w->props; *p; p = &(*p)->next) if ((*p)->name == r32(q, 8)) { struct XProp* t = *p; *p = t->next; api->mem_free(t); u8 e[32] = {28}; w32(e, 4, id); w32(e, 8, r32(q, 8)); w32(e, 12, (u32)now_ms()); e[16] = 1; x_send(w, M_PROPERTY, e); return; } return;
    case 20: WIN { struct XProp* p = property(w, r32(q, 8)); if (!p) { answer(c, b, 0, 0, 0); return; }
        u32 type = r32(q, 12); w32(b, 8, p->type); if (type && type != p->type) { w32(b, 12, (u32)p->size); answer(c, b, (u32)p->format, 0, 0); return; }
        size_t at = (size_t)r32(q, 16) * 4, want = (size_t)r32(q, 20) * 4; if (at > p->size) { error(c, 2, r32(q, 16), op); return; } size_t left = p->size - at, k = left < want ? left : want; w32(b, 12, (u32)(left - k)); w32(b, 16, p->format ? (u32)k / (u32)(p->format / 8) : 0); answer(c, b, (u32)p->format, p->data + at, k);
        if (q[1] && k == left) for (struct XProp** t = &w->props; *t; t = &(*t)->next) if (*t == p) { *t = p->next; u8 e[32] = {28}; w32(e, 4, id); w32(e, 8, p->name); w32(e, 12, (u32)now_ms()); e[16] = 1; api->mem_free(p); x_send(w, M_PROPERTY, e); break; }
        return; }
    case 21: WIN { static u32 list[256]; u32 k = 0; for (struct XProp* p = w->props; p && k < 256; p = p->next) list[k++] = p->name; w16(b, 8, k); answer(c, b, 0, list, k * 4); return; }
    case 22: { u32 a = r32(q, 8); if (a > (u32)X.atom_count) return; if (X.owner[a].win && X.owner[a].win != id && X.owner[a].c) { u8 e[32] = {29}; w32(e, 4, (u32)now_ms()); w32(e, 8, X.owner[a].win); w32(e, 12, a); event_to(X.owner[a].c, e); } X.owner[a].win = id; X.owner[a].c = c; X.owner[a].time = r32(q, 12); return; }
    case 23: w32(b, 8, id <= (u32)X.atom_count ? X.owner[id].win : 0); answer(c, b, 0, 0, 0); return;
    case 24: { u32 a = r32(q, 8); u8 e[32] = {31}; if (a <= (u32)X.atom_count && X.owner[a].win) { e[0] = 30; w32(e, 4, r32(q, 20)); w32(e, 8, X.owner[a].win); memcpy(e + 12, q + 4, 16); event_to(X.owner[a].c, e); } else { w32(e, 4, r32(q, 20)); memcpy(e + 8, q + 4, 12); event_to(c, e); } return; }
    case 25: { u8 e[32]; memcpy(e, q + 12, 32); e[0] |= 0x80; if (id == 0) w = X.under; else if (id == 1) w = X.focus; if (!w) return; u32 mask = r32(q, 8); if (!mask) { event_to(w->r.c, e); return; } for (; w; w = q[1] ? w->parent : 0) if (wanted(w, 0) & mask) { x_send(w, mask, e); return; } return; }
    case 26: WIN X.grab.c = c; X.grab.win = w; X.grab.mask = r16(q, 8); X.grab.owner = q[1]; X.grab.implicit = 0; answer(c, b, 0, 0, 0); return;
    case 27: X.grab.c = 0; return;
    case 28: WIN for (int i = 0; i < 64; i++) if (!X.passive[i].win) { X.passive[i].win = w; X.passive[i].c = c; X.passive[i].mask = r16(q, 8); X.passive[i].owner = q[1]; X.passive[i].button = q[20]; X.passive[i].mods = (int)r16(q, 22); return; } return;
    case 29: WIN for (int i = 0; i < 64; i++) if (X.passive[i].win == w && (!q[1] || X.passive[i].button == q[1])) X.passive[i].win = 0; return;
    case 30: if (X.grab.c == c) X.grab.mask = r16(q, 12); return;
    case 31: WIN X.keyboard.c = c; X.keyboard.win = w; X.keyboard.owner = q[1]; answer(c, b, 0, 0, 0); return;
    case 32: X.keyboard.c = 0; return;
    case 33: case 34: case 35: case 36: case 37: return;
    case 38: WIN { int x, y; origin_of(w, &x, &y); struct XWin* s = window_at(X.px_x, X.px_y); while (s && s->parent != w) s = s->parent; w32(b, 8, X_ROOT); w32(b, 12, s ? s->r.id : 0); w16(b, 16, (u32)X.px_x); w16(b, 18, (u32)X.px_y); w16(b, 20, (u32)(X.px_x - x)); w16(b, 22, (u32)(X.px_y - y)); w16(b, 24, X.state); answer(c, b, 1, 0, 0); return; }
    case 39: answer(c, b, 0, 0, 0); return;
    case 40: { struct XWin* d = find(r32(q, 8), X_WINDOW); WIN if (!d) { error(c, 3, r32(q, 8), op); return; } int x, y, x2, y2; origin_of(w, &x, &y); origin_of(d, &x2, &y2); x += s16(q, 12) - x2; y += s16(q, 14) - y2; struct XWin* hit = 0; for (struct XWin* s = d->child; s; s = s->above) if (s->mapped && x >= s->x && y >= s->y && x < s->x + s->w + 2 * s->border && y < s->y + s->h + 2 * s->border) hit = s; w32(b, 8, hit ? hit->r.id : 0); w16(b, 12, (u32)x); w16(b, 14, (u32)y); answer(c, b, 1, 0, 0); return; }
    case 41: return;
    case 42: focus_on(id > 1 ? w : X.shown); return;
    case 43: w32(b, 8, X.focus ? X.focus->r.id : 1); answer(c, b, 1, 0, 0); return;
    case 44: { memcpy(b + 8, X.keys, 24); answer(c, b, 0, X.keys + 24, 8); return; }
    case 45: { const struct XFace* f = face_for((char*)q + 12, r16(q, 8)); if (!f) { error(c, 15, id, op); return; } struct XRes* r = make(c, id, X_FONT, sizeof(*r) + sizeof(f)); if (r) memcpy(r + 1, &f, sizeof(f)); return; }
    case 46: { struct XRes* r = find(id, X_FONT); if (r) { forget(r); api->mem_free(r); } return; }
    case 47: case 48: {
        const struct XFace* f = 0; struct XRes* r = find(id, X_FONT); struct XGc* g = r ? 0 : find(id, X_GC); if (r) memcpy(&f, r + 1, sizeof(f)); else if (g) f = g->face;
        if (!f) { error(c, 7, id, op); return; }
        if (op == 47) { font_reply(c, f); return; }
        u32 k = (u32)(n - 8) / 2 - (q[1] ? 1 : 0); w16(b, 8, (u32)f->up); w16(b, 10, (u32)f->down); w16(b, 12, (u32)f->up); w16(b, 14, (u32)f->down); w32(b, 16, k * (u32)f->w); w32(b, 24, k * (u32)f->w); answer(c, b, 0, 0, 0); return; }
    case 49: case 50: {
        static u8 list[2048]; size_t at = 0; u32 count = 0; for (int i = 0; i < FACES; i++) { char name[100]; face_name(&faces[i], name); const char* s = glob((char*)q + 8, r16(q, 6), name) ? name : glob((char*)q + 8, r16(q, 6), faces[i].alias) ? faces[i].alias : !i && glob((char*)q + 8, r16(q, 6), "fixed") ? "fixed" : 0; if (!s || count >= r16(q, 4)) continue;
            size_t l = strlen(s); count++; if (op == 49) { list[at++] = (u8)l; memcpy(list + at, s, l); at += l; continue; }
            u8 m[60 + 100]; memset(m, 0, sizeof(m)); char_info(m + 8, &faces[i]); char_info(m + 24, &faces[i]); w16(m, 42, 255); w16(m, 44, ' '); m[51] = 1; w16(m, 52, (u32)faces[i].up); w16(m, 54, (u32)faces[i].down); w32(m, 56, 1); memcpy(m + 60, s, l); answer(c, m, (u32)l, m + 32, 28 + l); }
        if (op == 49) { w16(b, 8, count); answer(c, b, 0, list, at); } else { u8 m[60]; memset(m, 0, sizeof(m)); answer(c, m, 0, m + 32, 28); }
        return; }
    case 51: return;
    case 52: answer(c, b, 0, 0, 0); return;
    case 53: { int wide = (int)r16(q, 12), high = (int)r16(q, 14); struct XPix* p = make(c, id, X_PIXMAP, sizeof(*p)); if (!p) return; p->w = wide; p->h = high; p->depth = q[1]; p->refs = 1; p->px = api->mem_alloc((size_t)wide * (size_t)high * 4 + 4); if (!p->px) { forget(&p->r); api->mem_free(p); error(c, 11, id, op); return; } memset(p->px, 0, (size_t)wide * (size_t)high * 4); return; }
    case 54: { struct XPix* p = find(id, X_PIXMAP); if (!p) { error(c, 4, id, op); return; } forget(&p->r); pix_drop(p); return; }
    case 55: { struct XGc* g = make(c, id, X_GC, sizeof(*g)); if (!g) return; g->op = 3; g->planes = ~0U; g->bg = 1; g->exposures = 1; g->clip_n = -1; g->cap = 1; g->arc = 1; g->dash = 4; g->face = &faces[0]; gc_values(g, r32(q, 12), q + 16); return; }
    case 56: { struct XGc* g = find(id, X_GC); if (!g) { error(c, 13, id, op); return; } gc_values(g, r32(q, 8), q + 12); return; }
    case 57: { struct XGc *s = find(id, X_GC), *g = find(r32(q, 8), X_GC); if (!s || !g) { error(c, 13, id, op); return; } u32 m = r32(q, 12); struct XGc t = *g;
        if (m & 1) t.op = s->op; if (m & 2) t.planes = s->planes; if (m & 4) t.fg = s->fg; if (m & 8) t.bg = s->bg; if (m & 16) t.width = s->width; if (m & 32) t.style = s->style; if (m & 64) t.cap = s->cap; if (m & 128) t.join = s->join; if (m & 256) t.fill = s->fill; if (m & 512) t.rule = s->rule;
        if (m & 1024) { pix_drop(t.tile); t.tile = pix_use(s->tile); } if (m & 2048) { pix_drop(t.stipple); t.stipple = pix_use(s->stipple); } if (m & 1 << 12) t.tx = s->tx; if (m & 1 << 13) t.ty = s->ty; if (m & 1 << 14) t.face = s->face; if (m & 1 << 15) t.inferiors = s->inferiors; if (m & 1 << 16) t.exposures = s->exposures; if (m & 1 << 17) t.cx = s->cx; if (m & 1 << 18) t.cy = s->cy;
        if (m & 1 << 19) { pix_drop(t.mask); t.mask = pix_use(s->mask); api->mem_free(t.clip); t.clip = 0; t.clip_n = -1; if (s->clip_n >= 0 && (t.clip = api->mem_alloc((size_t)s->clip_n * sizeof(*t.clip) + 1))) { memcpy(t.clip, s->clip, (size_t)s->clip_n * sizeof(*t.clip)); t.clip_n = s->clip_n; } } if (m & 1 << 21) t.dash = s->dash; if (m & 1 << 22) t.arc = s->arc; *g = t; return; }
    case 58: { struct XGc* g = find(id, X_GC); if (g && n > 12) g->dash = q[12]; return; }
    case 59: { struct XGc* g = find(id, X_GC); if (!g) return; int k = (int)(n - 12) / 8; api->mem_free(g->clip); pix_drop(g->mask); g->mask = 0; g->cx = s16(q, 8); g->cy = s16(q, 10); g->clip = api->mem_alloc((size_t)k * sizeof(*g->clip) + 1); g->clip_n = g->clip ? k : -1; for (int i = 0; i < g->clip_n; i++) { const u8* p = q + 12 + 8 * i; g->clip[i] = (struct Rect){s16(p, 0), s16(p, 2), s16(p, 0) + (int)r16(p, 4), s16(p, 2) + (int)r16(p, 6)}; } return; }
    case 60: { struct XGc* g = find(id, X_GC); if (g) { forget(&g->r); gc_free(g); } return; }
    case 61: WIN { struct Rect r = {s16(q, 8), s16(q, 10), 0, 0}; r.x1 = r16(q, 12) ? r.x0 + (int)r16(q, 12) : w->w; r.y1 = r16(q, 14) ? r.y0 + (int)r16(q, 14) : w->h; paint(w, r); struct Rect a = inner(w); touch((struct Rect){a.x0 + r.x0, a.y0 + r.y0, a.x0 + r.x1, a.y0 + r.y1}); if (q[1]) { u8 e[32] = {12}; w32(e, 4, id); w16(e, 8, (u32)r.x0); w16(e, 10, (u32)r.y0); w16(e, 12, (u32)(r.x1 - r.x0)); w16(e, 14, (u32)(r.y1 - r.y0)); x_send(w, M_EXPOSE, e); } return; }
    case 62: case 63: { /* CopyArea, CopyPlane */
        struct XGc* g = find(r32(q, 12), X_GC); int depth, wide = (int)r16(q, 24), high = (int)r16(q, 26); u32* t = grab_pixels(id, s16(q, 16), s16(q, 18), wide, high, &depth); if (!g || (!t && wide && high)) { api->mem_free(t); error(c, g ? 9 : 13, id, op); return; }
        if (t && op == 63) { u32 plane = r32(q, 28); for (size_t i = 0; i < (size_t)wide * (size_t)high; i++) t[i] = t[i] & plane ? g->fg : g->bg; }
        if (t && canvas(r32(q, 8), g, &v)) image(&v, g, t, wide, s16(q, 20), s16(q, 22), wide, high);
        api->mem_free(t); if (g->exposures) { u8 e[32] = {14}; w32(e, 4, r32(q, 8)); e[10] = (u8)op; event_to(c, e); } return; }
    case 64: case 65: case 69: { /* PolyPoint, PolyLine, FillPoly */
        struct XGc* g = find(r32(q, 8), X_GC); size_t head = op == 69 ? 16 : 12; int k = (int)((n - head) / 4), rel = op == 69 ? q[13] : q[1]; if (!canvas(id, g, &v)) { error(c, 9, id, op); return; } struct Point* p = api->mem_alloc((size_t)k * sizeof(*p) + 1); if (!p) return;
        for (int i = 0; i < k; i++) { p[i].x = s16(q, head + 4 * (size_t)i); p[i].y = s16(q, head + 2 + 4 * (size_t)i); if (rel && i) { p[i].x += p[i - 1].x; p[i].y += p[i - 1].y; } }
        if (op == 64) for (int i = 0; i < k; i++) span(&v, g, p[i].x, p[i].y, 1); else if (op == 65) lines(&v, g, p, k); else polygon(&v, g, p, k, g->rule);
        api->mem_free(p); return; }
    case 66: case 67: case 70: case 68: case 71: { /* segments, rectangles, arcs */
        struct XGc* g = find(r32(q, 8), X_GC); if (!canvas(id, g, &v)) { error(c, 9, id, op); return; }
        for (size_t at = 12, step = op == 68 || op == 71 ? 12 : 8; at + step <= n; at += step) {
            int x = s16(q, at), y = s16(q, at + 2), e = s16(q, at + 4), f = s16(q, at + 6), dash = 0; if (op == 66) { line(&v, g, (struct Point){x, y}, (struct Point){e, f}, &dash); continue; }
            e &= 0xffff; f &= 0xffff; if (op == 70) box(&v, g, x, y, e, f); else if (op == 67) { struct Point p[5] = {{x, y}, {x + e, y}, {x + e, y + f}, {x, y + f}, {x, y}}; lines(&v, g, p, 5); } else arc(&v, g, x, y, e, f, s16(q, at + 8), s16(q, at + 10), op == 71);
        }
        return; }
    case 72: { /* PutImage */
        struct XGc* g = find(r32(q, 8), X_GC); int wide = (int)r16(q, 12), high = (int)r16(q, 14); if (!canvas(id, g, &v)) { error(c, 9, id, op); return; } u32* t = unpack(q + 24, n - 24, q[1], q[21], wide, high, q[20], g->fg, g->bg); if (!t) { error(c, 16, 0, op); return; }
        image(&v, g, t, wide, s16(q, 16), s16(q, 18), wide, high); api->mem_free(t); return; }
    case 73: { /* GetImage */
        int depth, wide = (int)r16(q, 12), high = (int)r16(q, 14); u32* t = grab_pixels(id, s16(q, 8), s16(q, 10), wide, high, &depth); if (!t) { error(c, 9, id, op); return; }
        size_t row = depth == 1 || q[1] == 1 ? (size_t)((wide + 31) >> 5) * 4 : depth <= 8 ? ((size_t)wide + 3) & ~3UL : (size_t)wide * 4; int planes = q[1] == 1 ? depth : 1; u8* out = api->mem_alloc(row * (size_t)high * (size_t)planes + 1); if (!out) { api->mem_free(t); return; } memset(out, 0, row * (size_t)high * (size_t)planes);
        for (int k = 0; k < planes; k++) for (int y = 0; y < high; y++) for (int x = 0; x < wide; x++) { u32 p = t[(size_t)y * (size_t)wide + x]; u8* o = out + row * (size_t)(high * k + y); if (depth == 1 || q[1] == 1) o[x >> 3] |= (u8)((p >> (planes - 1 - k) & 1) << (x & 7)); else if (depth <= 8) o[x] = (u8)p; else memcpy(o + 4 * x, &p, 4); }
        w32(b, 8, w ? X_VISUAL : 0); answer(c, b, (u32)depth, out, row * (size_t)high * (size_t)planes); api->mem_free(out); api->mem_free(t); return; }
    case 74: case 75: { /* PolyText */
        struct XGc* g = find(r32(q, 8), X_GC); int x = s16(q, 12), y = s16(q, 14), step = op - 73; if (!canvas(id, g, &v)) { error(c, 9, id, op); return; }
        for (size_t at = 16; at + 2 <= n && q[at];) { if (q[at] == 255) { u32 f = (u32)q[at + 1] << 24 | (u32)q[at + 2] << 16 | (u32)q[at + 3] << 8 | q[at + 4]; struct XRes* r = find(f, X_FONT); if (r) memcpy(&g->face, r + 1, sizeof(g->face)); at += 5; continue; } int k = q[at]; x += (signed char)q[at + 1]; if (at + 2 + (size_t)(k * step) > n) return; letters(&v, g, x, y, q + at + 2, k, step); x += k * g->face->w; at += 2 + (size_t)(k * step); }
        return; }
    case 76: case 77: { /* ImageText */
        struct XGc* g = find(r32(q, 8), X_GC); int k = q[1], x = s16(q, 12), y = s16(q, 14), step = op - 75; if (!canvas(id, g, &v)) { error(c, 9, id, op); return; } if (16 + (size_t)(k * step) > n) return;
        struct XGc t = *g; t.op = 3; t.fill = 0; t.fg = g->bg; box(&v, &t, x, y - g->face->up, k * g->face->w, g->face->up + g->face->down); t.fg = g->fg; letters(&v, &t, x, y, q + 16, k, step); return; }
    case 78: case 79: case 80: case 81: case 82: return;
    case 83: { u32 m = X_COLORS; w16(b, 8, 1); answer(c, b, 0, &m, 4); return; }
    case 84: { u32 rgb = (r16(q, 8) >> 8) << 16 | (r16(q, 10) >> 8) << 8 | r16(q, 12) >> 8; rgb48(b + 8, rgb); w32(b, 16, rgb); answer(c, b, 0, 0, 0); return; }
    case 85: case 92: { u32 rgb; if (!color_named((char*)q + 12, r16(q, 8), &rgb)) { error(c, 15, 0, op); return; } if (op == 85) { w32(b, 8, rgb); rgb48(b + 12, rgb); rgb48(b + 18, rgb); } else { rgb48(b + 8, rgb); rgb48(b + 14, rgb); } answer(c, b, 0, 0, 0); return; }
    case 86: case 87: error(c, 11, 0, op); return;
    case 88: case 89: case 90: return;
    case 91: { size_t k = (n - 8) / 4; u8* out = api->mem_alloc(k * 8 + 1); if (!out) return; memset(out, 0, k * 8); for (size_t i = 0; i < k; i++) rgb48(out + 8 * i, r32(q, 8 + 4 * i)); w16(b, 8, (u32)k); answer(c, b, 0, out, k * 8); api->mem_free(out); return; }
    case 93: case 94: case 95: case 96: return;
    case 97: w16(b, 8, r16(q, 8)); w16(b, 10, r16(q, 10)); if (!q[1]) { w16(b, 8, 16); w16(b, 10, 16); } answer(c, b, 0, 0, 0); return;
    case 98: if (n >= 18 && r16(q, 4) == 10 && !memcmp(q + 8, "X-Resource", 10)) { b[8] = 1; b[9] = X_RES; } else if (n >= 13 && r16(q, 4) == 5 && !memcmp(q + 8, "RANDR", 5)) { b[8] = 1; b[9] = X_RANDR; b[10] = 89; b[11] = 147; } answer(c, b, 0, 0, 0); return;
    case 99: answer(c, b, 2, "\012X-Resource\005RANDR", 17); return;
    case X_RES: res_request(c, q, n); return;
    case X_RANDR: randr_request(c, q, n); return;
    case 100: case 102: case 104: case 105: case 107: case 109: case 111: case 112: case 113: case 114: case 115: case 127: return;
    case 101: { static u32 list[256 * 2]; u32 k = q[5]; for (u32 i = 0; i < k; i++) key_symbols((int)(q[4] + i) - 8, list + 2 * i); answer(c, b, 2, list, k * 8); return; }
    case 103: { u8 a[20] = {0}; w32(b, 8, 0); b[12] = 50; b[13] = 50; w16(b, 14, 400); w16(b, 16, 100); memset(b + 20, 255, 12); memset(a, 255, 20); answer(c, b, 1, a, 20); return; }
    case 106: w16(b, 8, 2); w16(b, 10, 1); w16(b, 12, 4); answer(c, b, 0, 0, 0); return;
    case 108: answer(c, b, 0, 0, 0); return;
    case 110: answer(c, b, 1, 0, 0); return;
    case 116: case 118: answer(c, b, 0, 0, 0); return;
    case 117: { static const u8 order[5] = {1, 2, 3, 4, 5}; answer(c, b, 5, order, 5); return; }
    case 119: { static const u8 keys[16] = {50, 62, 66, 0, 37, 105, 64, 108, 77, 0, 0, 0, 133, 134, 0, 0}; answer(c, b, 2, keys, 16); return; }
    }
    error(c, 1, 0, op);
}
/* A question about a window that another connection has announced to its other threads but not
   made yet. This server runs on the first thread of the program, between two calls: the request
   that makes the window can still lie in that thread's own buffer, and a browser never draws in
   a window that it was told does not exist. So the answer waits, for 3 s at most. */
static int x11_early(struct Client* c, const u8* q, size_t n) {
    u32 id = n >= 8 ? r32(q, 4) : 0, owner = (id >> 21) - 1; int early = 0;
    if ((q[0] == 3 || q[0] == 14) && owner < 16 && clients[owner] && clients[owner] != c && X.client[owner].ready && id > X.client[owner].top && !find(id, X_WINDOW) && !find(id, X_PIXMAP)) early = 1;
    if (early && !c->held) { c->held = now_ms() + 1; return 1; }        /* never 0; may lie 1 ms ahead */
    if (early && (long)(now_ms() - c->held) < 3000) return 1;
    if (c->held) { display_note(early ? "no such window after ms" : "window made later, ms", id, now_ms() - c->held); c->held = 0; }
    return 0;
}
/* Takes the complete requests at p; returns how many bytes they were. */
static size_t x11_take(struct Client* c, const char* data, size_t n) {
    const u8* p = (const u8*)data; size_t at = 0; int index = 0; while (index < 15 && clients[index] != c) index++;
    struct XClient* x = &X.client[index];
    if (!x->ready) {
        if (n < 12) return 0;
        size_t size = 12 + ((r16(p, 6) + 3) & ~3u) + ((r16(p, 8) + 3) & ~3u); if (n < size) return 0;
        if (p[0] != 'l' || !x11_start()) { c->dead = 1; return n; }
        x->base = 0x200000u * (u32)(index + 1); x->ready = 1; x->seq = 0; hello(c, index); at = size;
    }
    while (n - at >= 4 && !c->dead) { size_t size = r16(p + at, 2) * 4; if (!size) { c->dead = 1; break; } if (n - at < size || x11_early(c, p + at, size)) break; x->seq++; request(c, p + at, size); at += size; }
    return at;
}
static void x11_gone(struct Client* c) {
    int index = 0; while (index < 15 && clients[index] != c) index++;
    memset(&X.client[index], 0, sizeof(X.client[index]));
    if (X.grab.c == c) X.grab.c = 0;
    if (X.keyboard.c == c) X.keyboard.c = 0;
    for (int i = 0; i < 64; i++) if (X.passive[i].c == c) X.passive[i].win = 0;
    for (int i = 0; i < 2048; i++) if (X.owner[i].c == c) X.owner[i].win = 0;
    for (int again = 1; again;) { again = 0; for (int i = 0; i < 256 && !again; i++) for (struct XRes* r = X.table[i]; r; r = r->next) { if (r->type != X_WINDOW) continue; struct XWin* w = (struct XWin*)r; for (int k = 0; k < 4; k++) if (w->want[k].c == c) w->want[k].c = 0; if (r->c == c) { destroy(w); again = 1; break; } } }
    for (int i = 0; i < 256; i++) for (struct XRes* r = X.table[i]; r;) { struct XRes* next = r->next; if (r->c == c) { forget(r); if (r->type == X_PIXMAP) pix_drop((struct XPix*)r); else if (r->type == X_GC) gc_free((struct XGc*)r); else api->mem_free(r); } r = next; }
}

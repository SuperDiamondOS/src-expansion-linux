/* libGL.so.1 for Linux programs on SDOS: OpenGL 1.x drawn by the CPU and shown with XPutImage.
   A Linux shared library (built with a Linux compiler), it needs only libc and libX11.
   Covers what 2D interfaces use: textures, blending, matrices, scissor, quads, triangles, lines. No depth buffer, no lighting. */
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
typedef unsigned int u32; typedef unsigned char u8; typedef unsigned long XID;
typedef struct { void* visual; unsigned long id; int screen, depth, cls; unsigned long r, g, b; int colormap, bits; } XVisualInfo;
typedef struct { int w, h, xoffset, format; char* data; } XImageHead;
extern XVisualInfo* XGetVisualInfo(void*, long, XVisualInfo*, int*);
extern XImageHead* XCreateImage(void*, void*, unsigned, int, int, char*, unsigned, unsigned, int, int);
extern int XPutImage(void*, XID, void*, void*, int, int, int, int, unsigned, unsigned);
extern int XGetGeometry(void*, XID, XID*, int*, int*, unsigned*, unsigned*, unsigned*, unsigned*);
extern void* XCreateGC(void*, XID, unsigned long, void*); extern int XFreeGC(void*, void*); extern int XFree(void*); extern int XFlush(void*);
#define API __attribute__((visibility("default")))

struct Tex { u32* px; int w, h, linear, clamp, used; };
struct Shared { struct Tex* t; int n, refs; };
struct Vert { float x, y, u, v, c[4]; };
struct Ctx {
    void* dpy; XID draw; void* gc; XID gc_for; void* visual; int w, h; u32* fb; struct Shared* s;
    float m[3][16], stack[3][32][16]; int top[3], mode;
    float color[4], uv[2], clear[4], line, env_color[4]; int vp[4], sc[4], blend, scissor, tex2d, bs, bd, bsa, bda, env, bound, alpha, alpha_fn; float alpha_ref; u32 mask;
    int align, row, skip_x, skip_y, palign, prow, prim, nv, cap; struct Vert* v; u32 err;
};
static __thread struct Ctx* C;
static struct Ctx none;                      /* calls without a context land here */
static struct Ctx* cur(void) { return C ? C : &none; }

/* ---- matrices ---- */
static void unit(float* m) { for (int i = 0; i < 16; i++) m[i] = i % 5 ? 0 : 1; }
static float* mat(void) { return cur()->m[cur()->mode]; }
static void times(const float* b) { float *a = mat(), r[16]; for (int c = 0; c < 4; c++) for (int i = 0; i < 4; i++) { r[c * 4 + i] = 0; for (int k = 0; k < 4; k++) r[c * 4 + i] += a[k * 4 + i] * b[c * 4 + k]; } memcpy(a, r, 64); }
API void glMatrixMode(u32 m) { cur()->mode = m == 0x1701 ? 1 : m == 0x1702 ? 2 : 0; }
API void glLoadIdentity(void) { unit(mat()); }
API void glLoadMatrixf(const float* m) { memcpy(mat(), m, 64); }
API void glMultMatrixf(const float* m) { times(m); }
API void glPushMatrix(void) { struct Ctx* c = cur(); if (c->top[c->mode] < 32) memcpy(c->stack[c->mode][c->top[c->mode]++], mat(), 64); else c->err = 0x503; }
API void glPopMatrix(void) { struct Ctx* c = cur(); if (c->top[c->mode]) memcpy(mat(), c->stack[c->mode][--c->top[c->mode]], 64); else c->err = 0x504; }
API void glTranslatef(float x, float y, float z) { float m[16]; unit(m); m[12] = x; m[13] = y; m[14] = z; times(m); }
API void glScalef(float x, float y, float z) { float m[16]; unit(m); m[0] = x; m[5] = y; m[10] = z; times(m); }
API void glTranslated(double x, double y, double z) { glTranslatef((float)x, (float)y, (float)z); }
API void glScaled(double x, double y, double z) { glScalef((float)x, (float)y, (float)z); }
API void glOrtho(double l, double r, double b, double t, double n, double f) {
    float m[16]; unit(m); if (l == r || b == t || n == f) { cur()->err = 0x501; return; }
    m[0] = (float)(2 / (r - l)); m[5] = (float)(2 / (t - b)); m[10] = (float)(-2 / (f - n)); m[12] = (float)(-(r + l) / (r - l)); m[13] = (float)(-(t + b) / (t - b)); m[14] = (float)(-(f + n) / (f - n)); times(m);
}

/* ---- pixels ---- */
static int down(float f) { int i = (int)f; return (float)i > f ? i - 1 : i; }
static u32 byte(float f) { return f <= 0 ? 0 : f >= 1 ? 255 : (u32)(f * 255 + 0.5f); }
static u32 mul(u32 a, u32 b) { u32 t = a * b + 128; return (t + (t >> 8)) >> 8; }
static u32 weight(int f, const u32* s, const u32* d, int i) {
    switch (f) { case 0: return 0; case 1: return 255; case 0x300: return s[i]; case 0x301: return 255 - s[i]; case 0x302: return s[3]; case 0x303: return 255 - s[3]; case 0x304: return d[3]; case 0x305: return 255 - d[3]; case 0x306: return d[i]; case 0x307: return 255 - d[i]; case 0x308: return i == 3 ? 255 : s[3] < 255 - d[3] ? s[3] : 255 - d[3]; }
    return 255;
}
/* s: red, green, blue, alpha 0..255; the frame is 0xAARRGGBB */
static void put(struct Ctx* c, u32* p, const u32* s) {
    if (c->alpha) { float a = (float)s[3] / 255, r = c->alpha_ref; int ok = 1; switch (c->alpha_fn) { case 0x200: ok = 0; break; case 0x201: ok = a < r; break; case 0x202: ok = a == r; break; case 0x203: ok = a <= r; break; case 0x204: ok = a > r; break; case 0x205: ok = a != r; break; case 0x206: ok = a >= r; break; } if (!ok) return; }
    u32 o;
    if (!c->blend || (c->bs == 1 && c->bd == 0) || (s[3] == 255 && c->bd == 0x303 && (c->bs == 0x302 || c->bs == 1))) o = s[3] << 24 | s[0] << 16 | s[1] << 8 | s[2];
    else {
        u32 q = *p, d[4] = {q >> 16 & 255, q >> 8 & 255, q & 255, q >> 24}, r[4];
        for (int i = 0; i < 4; i++) { u32 t = mul(s[i], weight(i == 3 ? c->bsa : c->bs, s, d, i)) + mul(d[i], weight(i == 3 ? c->bda : c->bd, s, d, i)); r[i] = t > 255 ? 255 : t; }
        o = r[3] << 24 | r[0] << 16 | r[1] << 8 | r[2];
    }
    *p = c->mask == ~0u ? o : (o & c->mask) | (*p & ~c->mask);
}
static int wrap(int i, int n, int clamp) { if (clamp) return i < 0 ? 0 : i >= n ? n - 1 : i; i %= n; return i < 0 ? i + n : i; }
static void texel(const struct Tex* t, float u, float v, u32* o) {
    u *= (float)t->w; v *= (float)t->h;
    if (!t->linear) { u32 p = t->px[wrap(down(v), t->h, t->clamp) * t->w + wrap(down(u), t->w, t->clamp)]; o[0] = p >> 16 & 255; o[1] = p >> 8 & 255; o[2] = p & 255; o[3] = p >> 24; return; }
    int x = down((u - 0.5f) * 256 + 0.5f), y = down((v - 0.5f) * 256 + 0.5f), fx = x & 255, fy = y & 255; x >>= 8; y >>= 8;
    int x0 = wrap(x, t->w, t->clamp), y0 = wrap(y, t->h, t->clamp); u32 a = t->px[y0 * t->w + x0];
    if (!fx && !fy) { o[0] = a >> 16 & 255; o[1] = a >> 8 & 255; o[2] = a & 255; o[3] = a >> 24; return; }
    int x1 = wrap(x + 1, t->w, t->clamp), y1 = wrap(y + 1, t->h, t->clamp); u32 b = t->px[y0 * t->w + x1], e = t->px[y1 * t->w + x0], f = t->px[y1 * t->w + x1];
    static const int sh[4] = {16, 8, 0, 24};
    for (int i = 0; i < 4; i++) { int k = sh[i]; int p = (int)(a >> k & 255) * (256 - fx) + (int)(b >> k & 255) * fx, q = (int)(e >> k & 255) * (256 - fx) + (int)(f >> k & 255) * fx; o[i] = (u32)(p * (256 - fy) + q * fy + 32768) >> 16; }
}
static struct Tex* bound(struct Ctx* c) { return c->s && c->bound > 0 && c->bound < c->s->n ? &c->s->t[c->bound] : 0; }
static void bounds(const struct Ctx* c, int* b) {
    b[0] = c->vp[0]; b[1] = c->vp[1]; b[2] = c->vp[0] + c->vp[2]; b[3] = c->vp[1] + c->vp[3];
    if (c->scissor) { if (c->sc[0] > b[0]) b[0] = c->sc[0]; if (c->sc[1] > b[1]) b[1] = c->sc[1]; if (c->sc[0] + c->sc[2] < b[2]) b[2] = c->sc[0] + c->sc[2]; if (c->sc[1] + c->sc[3] < b[3]) b[3] = c->sc[1] + c->sc[3]; }
    if (b[0] < 0) b[0] = 0; if (b[1] < 0) b[1] = 0; if (b[2] > c->w) b[2] = c->w; if (b[3] > c->h) b[3] = c->h;
}
static void shade(struct Ctx* c, struct Tex* t, u32* p, const float* a) {
    u32 s[4]; for (int i = 0; i < 4; i++) { int v = (int)(a[2 + i] * 255 + 0.5f); s[i] = v < 0 ? 0 : v > 255 ? 255 : (u32)v; }
    if (t) {
        u32 x[4]; texel(t, a[0], a[1], x);
        if (c->env == 0x1E01) memcpy(s, x, 16);
        else if (c->env == 0x2101) for (int i = 0; i < 3; i++) s[i] = mul(x[i], x[3]) + mul(s[i], 255 - x[3]);
        else if (c->env == 0x0BE2) { for (int i = 0; i < 3; i++) s[i] = mul(byte(c->env_color[i]), x[i]) + mul(s[i], 255 - x[i]); s[3] = mul(s[3], x[3]); }
        else if (c->env == 0x0104) { for (int i = 0; i < 3; i++) { s[i] += x[i]; if (s[i] > 255) s[i] = 255; } s[3] = mul(s[3], x[3]); }
        else for (int i = 0; i < 4; i++) s[i] = mul(s[i], x[i]);
    }
    put(c, p, s);
}
static float edge(const struct Vert* a, const struct Vert* b, float x, float y) { return (b->x - a->x) * (y - a->y) - (b->y - a->y) * (x - a->x); }
static void triangle(struct Ctx* c, const struct Vert* a, const struct Vert* b, const struct Vert* d) {
    float area = edge(a, b, d->x, d->y); if (area == 0 || area != area) return; if (area < 0) { const struct Vert* t = b; b = d; d = t; area = -area; }
    int box[4]; bounds(c, box); float lx = a->x, hx = a->x, ly = a->y, hy = a->y; const struct Vert* v[3] = {a, b, d};
    for (int i = 1; i < 3; i++) { if (v[i]->x < lx) lx = v[i]->x; if (v[i]->x > hx) hx = v[i]->x; if (v[i]->y < ly) ly = v[i]->y; if (v[i]->y > hy) hy = v[i]->y; }
    if (hx <= (float)box[0] || hy <= (float)box[1] || lx >= (float)box[2] || ly >= (float)box[3]) return;
    if (lx > (float)box[0]) box[0] = down(lx); if (ly > (float)box[1]) box[1] = down(ly); if (hx < (float)box[2]) box[2] = down(hx) + 1; if (hy < (float)box[3]) box[3] = down(hy) + 1;
    if (box[2] > c->w) box[2] = c->w; if (box[3] > c->h) box[3] = c->h;
    struct Tex* t = c->tex2d ? bound(c) : 0; if (t && !t->px) t = 0;
    /* a pixel on a shared edge belongs to exactly one of the two triangles */
    int own[3]; for (int i = 0; i < 3; i++) { float ex = v[(i + 1) % 3]->x - v[i]->x, ey = v[(i + 1) % 3]->y - v[i]->y; own[i] = ey < 0 || (ey == 0 && ex > 0); }
    const float *fa = &a->u, *fb = &b->u, *fd = &d->u; float inv = 1 / area;
    for (int y = box[1]; y < box[3]; y++) {
        u32* row = c->fb + (size_t)(c->h - 1 - y) * (size_t)c->w; float py = (float)y + 0.5f;
        for (int x = box[0]; x < box[2]; x++) {
            float px = (float)x + 0.5f, e0 = edge(a, b, px, py), e1 = edge(b, d, px, py), e2 = edge(d, a, px, py);
            if (e0 < 0 || e1 < 0 || e2 < 0 || (e0 == 0 && !own[0]) || (e1 == 0 && !own[1]) || (e2 == 0 && !own[2])) continue;
            float wa = e1 * inv, wb = e2 * inv, wd = e0 * inv, at[6]; for (int i = 0; i < 6; i++) at[i] = fa[i] * wa + fb[i] * wb + fd[i] * wd;
            shade(c, t, row + x, at);
        }
    }
}
/* An upright rectangle of one colour: most of what an interface draws. */
static int upright(struct Ctx* c, const struct Vert* v) {
    const struct Vert *a = v, *b = v + 1, *d = v + 2, *e = v + 3; if (memcmp(a->c, b->c, 16) || memcmp(a->c, d->c, 16) || memcmp(a->c, e->c, 16)) return 0;
    if (!(a->y == b->y && b->x == d->x && d->y == e->y && e->x == a->x)) { if (!(a->x == b->x && b->y == d->y && d->x == e->x && e->y == a->y)) return 0; const struct Vert* t = b; b = e; e = t; }
    if (a->x == b->x || a->y == e->y) return 1;
    if (a->u != e->u || b->u != d->u || a->v != b->v || e->v != d->v) return 0;
    int box[4]; bounds(c, box); float x0 = a->x < b->x ? a->x : b->x, x1 = a->x < b->x ? b->x : a->x, y0 = a->y < e->y ? a->y : e->y, y1 = a->y < e->y ? e->y : a->y;
    if (x1 <= (float)box[0] || y1 <= (float)box[1] || x0 >= (float)box[2] || y0 >= (float)box[3]) return 1;
    int l = down(x0 + 0.5f), r = x1 >= (float)box[2] ? box[2] : down(x1 + 0.5f), lo = down(y0 + 0.5f), hi = y1 >= (float)box[3] ? box[3] : down(y1 + 0.5f); if (l < box[0]) l = box[0]; if (lo < box[1]) lo = box[1]; if (r > box[2]) r = box[2]; if (hi > box[3]) hi = box[3];
    struct Tex* t = c->tex2d ? bound(c) : 0; if (t && !t->px) t = 0; float at[6]; memcpy(at + 2, a->c, 16); float du = (b->u - a->u) / (b->x - a->x), dv = (e->v - a->v) / (e->y - a->y);
    for (int y = lo; y < hi; y++) { u32* row = c->fb + (size_t)(c->h - 1 - y) * (size_t)c->w; at[1] = a->v + ((float)y + 0.5f - a->y) * dv; for (int x = l; x < r; x++) { at[0] = a->u + ((float)x + 0.5f - a->x) * du; shade(c, t, row + x, at); } }
    return 1;
}
static void quad(struct Ctx* c, const struct Vert* v) { if (upright(c, v)) return; triangle(c, v, v + 1, v + 2); triangle(c, v, v + 2, v + 3); }
static void line(struct Ctx* c, const struct Vert* a, const struct Vert* b) {
    float dx = b->x - a->x, dy = b->y - a->y, ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy, n = ax > ay ? ax : ay; int wide = c->line > 1 ? (int)(c->line + 0.5f) : 1, steps, box[4]; bounds(c, box); if (n > 16384 || n != n) return;
    steps = (int)(n + 0.5f); if (steps < 1) steps = 1; struct Tex* t = c->tex2d ? bound(c) : 0; if (t && !t->px) t = 0; const float *fa = &a->u, *fb = &b->u;
    for (int i = 0; i < steps; i++) {
        float k = ((float)i + 0.5f) / (float)steps, at[6]; for (int j = 0; j < 6; j++) at[j] = fa[j] + (fb[j] - fa[j]) * k; int x = down(a->x + dx * k), y = down(a->y + dy * k);
        for (int w = 0; w < wide; w++) { int px = ax > ay ? x : x + w - wide / 2, py = ax > ay ? y + w - wide / 2 : y; if (px >= box[0] && py >= box[1] && px < box[2] && py < box[3]) shade(c, t, c->fb + (size_t)(c->h - 1 - py) * (size_t)c->w + px, at); }
    }
}

/* ---- vertices ---- */
API void glBegin(u32 mode) { struct Ctx* c = cur(); c->prim = (int)mode; c->nv = 0; }
API void glVertex4f(float x, float y, float z, float w) {
    struct Ctx* c = cur(); if (c->nv == c->cap) { int n = c->cap ? c->cap * 2 : 256; struct Vert* v = realloc(c->v, (size_t)n * sizeof(*v)); if (!v) { c->err = 0x505; return; } c->v = v; c->cap = n; }
    const float *m = c->m[0], *p = c->m[1], *t = c->m[2]; float e[4], q[4]; for (int i = 0; i < 4; i++) e[i] = m[i] * x + m[4 + i] * y + m[8 + i] * z + m[12 + i] * w; for (int i = 0; i < 4; i++) q[i] = p[i] * e[0] + p[4 + i] * e[1] + p[8 + i] * e[2] + p[12 + i] * e[3];
    struct Vert* v = &c->v[c->nv++]; float k = q[3] ? 1 / q[3] : 1; v->x = (float)c->vp[0] + (q[0] * k + 1) * 0.5f * (float)c->vp[2]; v->y = (float)c->vp[1] + (q[1] * k + 1) * 0.5f * (float)c->vp[3];
    /* what a matrix makes of a whole number is meant to be one */
    float rx = (float)down(v->x * 16 + 0.5f) / 16, ry = (float)down(v->y * 16 + 0.5f) / 16; if (rx - v->x < 0.004f && v->x - rx < 0.004f) v->x = rx; if (ry - v->y < 0.004f && v->y - ry < 0.004f) v->y = ry;
    v->u = t[0] * c->uv[0] + t[4] * c->uv[1] + t[12]; v->v = t[1] * c->uv[0] + t[5] * c->uv[1] + t[13]; memcpy(v->c, c->color, 16);
}
API void glVertex2f(float x, float y) { glVertex4f(x, y, 0, 1); }
API void glVertex3f(float x, float y, float z) { glVertex4f(x, y, z, 1); }
API void glVertex2i(int x, int y) { glVertex4f((float)x, (float)y, 0, 1); }
API void glVertex2d(double x, double y) { glVertex4f((float)x, (float)y, 0, 1); }
API void glVertex2fv(const float* v) { glVertex4f(v[0], v[1], 0, 1); }
API void glVertex3fv(const float* v) { glVertex4f(v[0], v[1], v[2], 1); }
API void glColor4f(float r, float g, float b, float a) { float* c = cur()->color; c[0] = r; c[1] = g; c[2] = b; c[3] = a; }
API void glColor3f(float r, float g, float b) { glColor4f(r, g, b, 1); }
API void glColor4fv(const float* v) { glColor4f(v[0], v[1], v[2], v[3]); }
API void glColor3fv(const float* v) { glColor4f(v[0], v[1], v[2], 1); }
API void glColor4ub(u8 r, u8 g, u8 b, u8 a) { glColor4f((float)r / 255, (float)g / 255, (float)b / 255, (float)a / 255); }
API void glColor3ub(u8 r, u8 g, u8 b) { glColor4ub(r, g, b, 255); }
API void glColor4ubv(const u8* v) { glColor4ub(v[0], v[1], v[2], v[3]); }
API void glTexCoord2f(float u, float v) { cur()->uv[0] = u; cur()->uv[1] = v; }
API void glTexCoord2i(int u, int v) { glTexCoord2f((float)u, (float)v); }
API void glTexCoord2d(double u, double v) { glTexCoord2f((float)u, (float)v); }
API void glTexCoord2fv(const float* v) { glTexCoord2f(v[0], v[1]); }
API void glEnd(void) {
    struct Ctx* c = cur(); struct Vert* v = c->v; int n = c->nv; c->nv = 0; if (!c->fb) return;
    switch (c->prim) {
    case 0: for (int i = 0; i < n; i++) { struct Vert e = v[i]; e.x += 1; line(c, &v[i], &e); } break;
    case 1: for (int i = 0; i + 1 < n; i += 2) line(c, &v[i], &v[i + 1]); break;
    case 2: case 3: for (int i = 0; i + 1 < n; i++) line(c, &v[i], &v[i + 1]); if (c->prim == 2 && n > 2) line(c, &v[n - 1], &v[0]); break;
    case 4: for (int i = 0; i + 2 < n; i += 3) triangle(c, &v[i], &v[i + 1], &v[i + 2]); break;
    case 5: for (int i = 0; i + 2 < n; i++) triangle(c, &v[i], &v[i + 1], &v[i + 2]); break;
    case 6: case 9: for (int i = 1; i + 1 < n; i++) triangle(c, &v[0], &v[i], &v[i + 1]); break;
    case 7: for (int i = 0; i + 3 < n; i += 4) quad(c, &v[i]); break;
    case 8: for (int i = 0; i + 3 < n; i += 2) { struct Vert q[4] = {v[i], v[i + 1], v[i + 3], v[i + 2]}; quad(c, q); } break;
    }
}

/* ---- textures ---- */
API void glGenTextures(int n, u32* out) {
    struct Ctx* c = cur(); struct Shared* s = c->s; for (int i = 0; i < n; i++) out[i] = 0; if (!s) return;
    for (int i = 0, id = 1; i < n; i++) { while (id < s->n && s->t[id].used) id++; if (id >= s->n) { int k = s->n ? s->n * 2 : 256; struct Tex* t = realloc(s->t, (size_t)k * sizeof(*t)); if (!t) { c->err = 0x505; return; } memset(t + s->n, 0, (size_t)(k - s->n) * sizeof(*t)); if (!s->n) id = 1; s->t = t; s->n = k; } s->t[id] = (struct Tex){0, 0, 0, 1, 0, 1}; out[i] = (u32)id; }
}
API void glDeleteTextures(int n, const u32* id) { struct Ctx* c = cur(); struct Shared* s = c->s; if (s) for (int i = 0; i < n; i++) if (id[i] && id[i] < (u32)s->n) { free(s->t[id[i]].px); memset(&s->t[id[i]], 0, sizeof(struct Tex)); if (c->bound == (int)id[i]) c->bound = 0; } }
API u8 glIsTexture(u32 id) { struct Shared* s = cur()->s; return s && id && id < (u32)s->n && s->t[id].used; }
API void glBindTexture(u32 target, u32 id) {
    struct Ctx* c = cur(); if (target != 0xDE1) return; c->bound = (int)id; struct Shared* s = c->s; if (!s || !id) return;
    if (id >= (u32)s->n) { if (id > 1u << 20) { c->err = 0x505; c->bound = 0; return; } int k = s->n ? s->n : 256; while ((u32)k <= id) k *= 2; struct Tex* t = realloc(s->t, (size_t)k * sizeof(*t)); if (!t) { c->err = 0x505; c->bound = 0; return; } memset(t + s->n, 0, (size_t)(k - s->n) * sizeof(*t)); s->t = t; s->n = k; }
    if (!s->t[id].used) s->t[id] = (struct Tex){0, 0, 0, 1, 0, 1};
}
API void glTexParameteri(u32 target, u32 name, int v) { struct Tex* t = bound(cur()); if (!t || target != 0xDE1) return; if (name == 0x2800) t->linear = v == 0x2601; else if (name == 0x2802) t->clamp = v != 0x2901 && v != 0x8370; }
API void glTexParameterf(u32 target, u32 name, float v) { glTexParameteri(target, name, (int)v); }
API void glTexParameteriv(u32 target, u32 name, const int* v) { glTexParameteri(target, name, *v); }
API void glTexEnvi(u32 target, u32 name, int v) { if (target == 0x2300 && name == 0x2200) cur()->env = v; }
API void glTexEnvf(u32 target, u32 name, float v) { glTexEnvi(target, name, (int)v); }
API void glTexEnvfv(u32 target, u32 name, const float* v) { if (name == 0x2201) memcpy(cur()->env_color, v, 16); else glTexEnvi(target, name, (int)*v); }
API void glPixelStorei(u32 name, int v) { struct Ctx* c = cur(); switch (name) { case 0xCF5: c->align = v; break; case 0xCF2: c->row = v; break; case 0xCF4: c->skip_x = v; break; case 0xCF3: c->skip_y = v; break; case 0xD05: c->palign = v; break; case 0xD02: c->prow = v; break; } }
API void glPixelStoref(u32 name, float v) { glPixelStorei(name, (int)v); }
static int size_of(u32 format) { switch (format) { case 0x1907: case 0x80E0: return 3; case 0x1908: case 0x80E1: return 4; case 0x190A: return 2; case 0x1906: case 0x1909: case 0x1903: return 1; } return 0; }
static u32 load(const u8* p, u32 format, u32 type) {
    if (type == 0x8035) { u32 v; memcpy(&v, p, 4); return format == 0x1908 ? v << 24 | v >> 8 : (v & 255) << 24 | (v >> 8 & 255) << 16 | (v >> 16 & 255) << 8 | v >> 24; }
    switch (format) { case 0x1908: return (u32)p[3] << 24 | (u32)p[0] << 16 | (u32)p[1] << 8 | p[2]; case 0x80E1: return (u32)p[3] << 24 | (u32)p[2] << 16 | (u32)p[1] << 8 | p[0]; case 0x1907: return 0xff000000u | (u32)p[0] << 16 | (u32)p[1] << 8 | p[2]; case 0x80E0: return 0xff000000u | (u32)p[2] << 16 | (u32)p[1] << 8 | p[0]; case 0x1906: return (u32)p[0] << 24 | 0xffffff; case 0x1909: return 0xff000000u | p[0] * 0x10101u; case 0x190A: return (u32)p[1] << 24 | p[0] * 0x10101u; case 0x1903: return 0xff000000u | (u32)p[0] << 16; }
    return 0;
}
API void glTexSubImage2D(u32 target, int level, int x, int y, int w, int h, u32 format, u32 type, const void* data) {
    struct Ctx* c = cur(); struct Tex* t = bound(c); int k = size_of(format); if (target != 0xDE1 || level || !data) return;
    if (!t || !t->px || x < 0 || y < 0 || w < 0 || h < 0 || x > t->w - w || y > t->h - h) { c->err = 0x501; return; } if (!k || (type != 0x1401 && type != 0x8035 && type != 0x8367) || (type != 0x1401 && k != 4)) { c->err = 0x500; return; }
    size_t row = (size_t)(c->row ? c->row : w) * (size_t)k, al = (size_t)(c->align ? c->align : 4); row = (row + al - 1) / al * al; const u8* p = (const u8*)data + (size_t)c->skip_y * row + (size_t)(c->skip_x * k);
    for (int j = 0; j < h; j++) { u32* o = t->px + (size_t)(y + j) * (size_t)t->w + x; if (format == 0x80E1 && type != 0x8035) memcpy(o, p + row * (size_t)j, (size_t)w * 4); else for (int i = 0; i < w; i++) o[i] = load(p + row * (size_t)j + (size_t)(i * k), format, type); }
}
API void glTexImage2D(u32 target, int level, int inside, int w, int h, int border, u32 format, u32 type, const void* data) {
    struct Ctx* c = cur(); struct Tex* t = bound(c); (void)border; if (target != 0xDE1 || level || !t) return; if (w < 0 || h < 0 || w > 8192 || h > 8192) { c->err = 0x501; return; }
    free(t->px); t->px = 0; t->w = w; t->h = h; if (!w || !h) return; if (!(t->px = calloc((size_t)w * (size_t)h, 4))) { c->err = 0x505; return; }
    glTexSubImage2D(target, 0, 0, 0, w, h, format, type, data);
    if (inside == 3 || inside == 0x1907 || inside == 0x8051) for (size_t i = 0; i < (size_t)w * (size_t)h; i++) t->px[i] |= 0xff000000u;
}
API void glReadPixels(int x, int y, int w, int h, u32 format, u32 type, void* data) {
    struct Ctx* c = cur(); int k = size_of(format); if (!c->fb || k < 3 || (type != 0x1401 && type != 0x8367)) { c->err = 0x500; return; } size_t row = (size_t)(c->prow ? c->prow : w) * (size_t)k, al = (size_t)(c->palign ? c->palign : 4); row = (row + al - 1) / al * al;
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) { u32 p = x + i >= 0 && y + j >= 0 && x + i < c->w && y + j < c->h ? c->fb[(size_t)(c->h - 1 - y - j) * (size_t)c->w + (size_t)(x + i)] : 0; u8* o = (u8*)data + row * (size_t)j + (size_t)(i * k); int bgr = format >= 0x80E0; o[bgr ? 2 : 0] = (u8)(p >> 16); o[1] = (u8)(p >> 8); o[bgr ? 0 : 2] = (u8)p; if (k == 4) o[3] = (u8)(p >> 24); }
}

/* ---- state ---- */
static void toggle(u32 cap, int on) { struct Ctx* c = cur(); switch (cap) { case 0xBE2: c->blend = on; break; case 0xC11: c->scissor = on; break; case 0xDE1: c->tex2d = on; break; case 0xBC0: c->alpha = on; break; } }
API void glEnable(u32 cap) { toggle(cap, 1); }
API void glDisable(u32 cap) { toggle(cap, 0); }
API u8 glIsEnabled(u32 cap) { struct Ctx* c = cur(); return (u8)(cap == 0xBE2 ? c->blend : cap == 0xC11 ? c->scissor : cap == 0xDE1 ? c->tex2d : cap == 0xBC0 ? c->alpha : 0); }
API void glBlendFunc(u32 s, u32 d) { struct Ctx* c = cur(); c->bs = c->bsa = (int)s; c->bd = c->bda = (int)d; }
API void glBlendFuncSeparate(u32 s, u32 d, u32 sa, u32 da) { struct Ctx* c = cur(); c->bs = (int)s; c->bd = (int)d; c->bsa = (int)sa; c->bda = (int)da; }
API void glAlphaFunc(u32 f, float r) { cur()->alpha_fn = (int)f; cur()->alpha_ref = r; }
API void glColorMask(u8 r, u8 g, u8 b, u8 a) { cur()->mask = (a ? 0xff000000u : 0) | (r ? 0xff0000u : 0) | (g ? 0xff00u : 0) | (b ? 0xffu : 0); }
API void glScissor(int x, int y, int w, int h) { int* s = cur()->sc; s[0] = x; s[1] = y; s[2] = w; s[3] = h; }
API void glViewport(int x, int y, int w, int h) { int* s = cur()->vp; s[0] = x; s[1] = y; s[2] = w; s[3] = h; }
API void glLineWidth(float w) { cur()->line = w; }
API void glClearColor(float r, float g, float b, float a) { float* c = cur()->clear; c[0] = r; c[1] = g; c[2] = b; c[3] = a; }
API void glClear(u32 bits) {
    struct Ctx* c = cur(); if (!(bits & 0x4000) || !c->fb) return; int b[4] = {0, 0, c->w, c->h}; if (c->scissor) { int v[4]; memcpy(v, c->vp, 16); c->vp[0] = c->vp[1] = 0; c->vp[2] = c->w; c->vp[3] = c->h; bounds(c, b); memcpy(c->vp, v, 16); }
    u32 p = byte(c->clear[3]) << 24 | byte(c->clear[0]) << 16 | byte(c->clear[1]) << 8 | byte(c->clear[2]); for (int y = b[1]; y < b[3]; y++) { u32* row = c->fb + (size_t)(c->h - 1 - y) * (size_t)c->w; for (int x = b[0]; x < b[2]; x++) row[x] = (p & c->mask) | (row[x] & ~c->mask); }
}
API u32 glGetError(void) { struct Ctx* c = cur(); u32 e = c->err; c->err = 0; return e; }
API const u8* glGetString(u32 name) { switch (name) { case 0x1F00: return (const u8*)"SDOS"; case 0x1F01: return (const u8*)"SDOS software renderer"; case 0x1F02: return (const u8*)"1.4 SDOS"; case 0x1F03: return (const u8*)"GL_EXT_bgra GL_EXT_texture_object GL_EXT_blend_func_separate GL_SGIS_texture_edge_clamp GL_ARB_texture_non_power_of_two"; } return 0; }
API void glGetIntegerv(u32 name, int* v) {
    struct Ctx* c = cur(); switch (name) {
    case 0xBA2: memcpy(v, c->vp, 16); return; case 0xC10: memcpy(v, c->sc, 16); return; case 0xD33: *v = 8192; return; case 0xD3A: v[0] = v[1] = 8192; return; case 0x8069: *v = c->bound; return;
    case 0xBE1: *v = c->bs; return; case 0xBE0: *v = c->bd; return; case 0x84E2: *v = 1; return; case 0xBA0: *v = c->mode == 0 ? 0x1700 : c->mode == 1 ? 0x1701 : 0x1702; return; case 0xD52: case 0xD53: case 0xD54: case 0xD55: *v = 8; return; case 0xC32: *v = 1; return; case 0xCF5: *v = c->align; return; case 0xCF2: *v = c->row; return; case 0xC01: case 0xC02: *v = 0x405; return; case 0x2200: *v = c->env; return;
    } *v = 0;
}
API void glGetFloatv(u32 name, float* v) { struct Ctx* c = cur(); if (name >= 0xBA6 && name <= 0xBA8) { memcpy(v, c->m[name - 0xBA6], 64); return; } if (name == 0xB00) { memcpy(v, c->color, 16); return; } if (name == 0xC22) { memcpy(v, c->clear, 16); return; } if (name == 0xB21) { *v = c->line; return; } int t[4] = {0, 0, 0, 0}; glGetIntegerv(name, t); *v = (float)t[0]; }
API void glGetBooleanv(u32 name, u8* v) { int t[4] = {0, 0, 0, 0}; glGetIntegerv(name, t); *v = t[0] != 0; }
API int glRenderMode(u32 mode) { (void)mode; return 0; }
API void glShadeModel(u32 m) { (void)m; }
API void glHint(u32 a, u32 b) { (void)a; (void)b; }
API void glDepthMask(u8 a) { (void)a; }
API void glDepthFunc(u32 a) { (void)a; }
/* Steam's overlay is loaded into every program of a game and must find these. Vertex arrays are not drawn. */
API void glDepthRange(double a, double b) { (void)a; (void)b; }
API void glPixelZoom(float x, float y) { (void)x; (void)y; }
API void glDrawArrays(u32 mode, int first, int n) { (void)mode; (void)first; (void)n; }
API void glDrawElements(u32 mode, int n, u32 type, const void* at) { (void)mode; (void)n; (void)type; (void)at; }
API void glGetDoublev(u32 name, double* v) { int n = name >= 0xBA6 && name <= 0xBA8 ? 16 : name == 0xB00 || name == 0xC22 ? 4 : 0; float f[16] = {0}; if (n) { glGetFloatv(name, f); for (int i = 0; i < n; i++) v[i] = f[i]; } else { int t[16] = {0}; glGetIntegerv(name, t); n = name == 0xBA2 || name == 0xC10 ? 4 : 1; for (int i = 0; i < n; i++) v[i] = t[i]; } }
#define KEPT (offsetof(struct Ctx, align) - offsetof(struct Ctx, color))
#define KEPT_CLIENT (offsetof(struct Ctx, prim) - offsetof(struct Ctx, align))
static __thread char kept[16][KEPT], kept_client[16][KEPT_CLIENT]; static __thread int kept_n, kept_client_n;
API void glPushAttrib(u32 mask) { (void)mask; if (kept_n < 16) memcpy(kept[kept_n++], cur()->color, KEPT); else cur()->err = 0x503; }        /* always all of it */
API void glPopAttrib(void) { if (kept_n) memcpy(cur()->color, kept[--kept_n], KEPT); else cur()->err = 0x504; }
API void glPushClientAttrib(u32 mask) { (void)mask; if (kept_client_n < 16) memcpy(kept_client[kept_client_n++], &cur()->align, KEPT_CLIENT); else cur()->err = 0x503; }
API void glPopClientAttrib(void) { if (kept_client_n) memcpy(&cur()->align, kept_client[--kept_client_n], KEPT_CLIENT); else cur()->err = 0x504; }
API void glCullFace(u32 a) { (void)a; }
API void glDrawBuffer(u32 a) { (void)a; }
API void glReadBuffer(u32 a) { (void)a; }
API void glPolygonMode(u32 a, u32 b) { (void)a; (void)b; }
API void glEnableClientState(u32 a) { (void)a; }
API void glDisableClientState(u32 a) { (void)a; }

/* ---- the window ---- */
static void fit(struct Ctx* c) {
    XID root; int x, y; unsigned w = 0, h = 0, b, d; if (!c->draw || !XGetGeometry(c->dpy, c->draw, &root, &x, &y, &w, &h, &b, &d) || !w || !h || ((int)w == c->w && (int)h == c->h)) return;
    u32* p = calloc((size_t)w * h, 4); if (!p) return; for (unsigned j = 0; c->fb && j < h && j < (unsigned)c->h; j++) memcpy(p + (size_t)j * w, c->fb + (size_t)j * (size_t)c->w, (size_t)(w < (unsigned)c->w ? w : (unsigned)c->w) * 4);
    free(c->fb); c->fb = p; c->w = (int)w; c->h = (int)h;
}
static void show(struct Ctx* c) {
    if (!c->fb || !c->draw) return; if (c->gc_for != c->draw) { if (c->gc) XFreeGC(c->dpy, c->gc); c->gc = XCreateGC(c->dpy, c->draw, 0, 0); c->gc_for = c->draw; }
    XImageHead* i = XCreateImage(c->dpy, c->visual, 24, 2, 0, (char*)c->fb, (unsigned)c->w, (unsigned)c->h, 32, c->w * 4); if (!i) return;
    XPutImage(c->dpy, c->draw, c->gc, i, 0, 0, 0, 0, (unsigned)c->w, (unsigned)c->h); XFlush(c->dpy); i->data = 0; XFree(i);
}
API XVisualInfo* glXChooseVisual(void* dpy, int screen, int* want) {
    (void)want; int n = 0; XVisualInfo* v = XGetVisualInfo(dpy, 0, 0, &n); for (int i = 0; v && i < n; i++) if (v[i].screen == screen && v[i].depth >= 24 && v[i].cls >= 4) { if (i) v[0] = v[i]; return v; }
    if (v) XFree(v); return 0;
}
static int config_mark;                      /* the one configuration there is */
API void** glXChooseFBConfig(void* dpy, int screen, const int* want, int* n) { (void)dpy; (void)screen; (void)want; void** r = malloc(sizeof(void*)); if (r) *r = &config_mark; if (n) *n = r ? 1 : 0; return r; }
API void** glXGetFBConfigs(void* dpy, int screen, int* n) { return glXChooseFBConfig(dpy, screen, 0, n); }
API XVisualInfo* glXGetVisualFromFBConfig(void* dpy, void* config) { (void)config; return glXChooseVisual(dpy, 0, 0); }
static int attribute(int name) { switch (name) { case 1: return 1; case 2: return 32; case 4: case 5: return 1; case 8: case 9: case 10: case 11: return 8; case 12: return 24; case 13: return 8; case 0x8010: return 3; case 0x8011: return 1; case 0x8012: return 1; case 0x8013: return 1; case 0x22: return 0x8002; case 0x20: case 0x23: return 0x8000; } return 0; }
API int glXGetConfig(void* dpy, XVisualInfo* v, int name, int* out) { (void)dpy; (void)v; *out = attribute(name); return 0; }
API int glXGetFBConfigAttrib(void* dpy, void* config, int name, int* out) { (void)config; *out = attribute(name); if (name == 0x800B) { XVisualInfo* v = glXChooseVisual(dpy, 0, 0); if (v) { *out = (int)v->id; XFree(v); } } return 0; }
API struct Ctx* glXCreateContext(void* dpy, XVisualInfo* v, struct Ctx* share, int direct) {
    (void)direct; struct Ctx* c = calloc(1, sizeof(*c)); if (!c) return 0; if (share) c->s = share->s; else if (!(c->s = calloc(1, sizeof(*c->s)))) { free(c); return 0; } c->s->refs++;
    c->dpy = dpy; XVisualInfo* own = v ? 0 : glXChooseVisual(dpy, 0, 0); c->visual = v ? v->visual : own ? own->visual : 0; if (own) XFree(own);
    for (int i = 0; i < 3; i++) unit(c->m[i]); for (int i = 0; i < 4; i++) c->color[i] = 1; c->line = 1; c->bs = c->bsa = 1; c->env = 0x2100; c->mask = ~0u; c->align = c->palign = 4; c->alpha_fn = 0x207; return c;
}
API struct Ctx* glXCreateNewContext(void* dpy, void* config, int type, struct Ctx* share, int direct) { (void)config; (void)type; return glXCreateContext(dpy, 0, share, direct); }
API void glXDestroyContext(void* dpy, struct Ctx* c) {
    if (!c) return; if (C == c) C = 0; if (!--c->s->refs) { for (int i = 0; i < c->s->n; i++) free(c->s->t[i].px); free(c->s->t); free(c->s); }
    if (c->gc) XFreeGC(dpy, c->gc); free(c->fb); free(c->v); free(c);
}
API int glXMakeCurrent(void* dpy, XID draw, struct Ctx* c) {
    if (!c) { C = 0; return 1; } int first = !c->fb; c->dpy = dpy; c->draw = draw; C = c; fit(c); if (first && c->fb) { c->vp[2] = c->sc[2] = c->w; c->vp[3] = c->sc[3] = c->h; } return 1;
}
API int glXMakeContextCurrent(void* dpy, XID draw, XID read, struct Ctx* c) { (void)read; return glXMakeCurrent(dpy, draw, c); }
API void glXSwapBuffers(void* dpy, XID draw) { struct Ctx* c = C; (void)dpy; if (!c || c->draw != draw) return; show(c); fit(c); }
API void glFlush(void) { }
API void glFinish(void) { }
API struct Ctx* glXGetCurrentContext(void) { return C; }
API XID glXGetCurrentDrawable(void) { return C ? C->draw : 0; }
API XID glXGetCurrentReadDrawable(void) { return C ? C->draw : 0; }
API void* glXGetCurrentDisplay(void) { return C ? C->dpy : 0; }
API int glXIsDirect(void* dpy, struct Ctx* c) { (void)dpy; (void)c; return 1; }
API int glXQueryExtension(void* dpy, int* error, int* event) { (void)dpy; if (error) *error = 0; if (event) *event = 0; return 1; }
API int glXQueryVersion(void* dpy, int* major, int* minor) { (void)dpy; if (major) *major = 1; if (minor) *minor = 3; return 1; }
API const char* glXQueryExtensionsString(void* dpy, int screen) { (void)dpy; (void)screen; return "GLX_ARB_get_proc_address"; }
API const char* glXGetClientString(void* dpy, int name) { (void)dpy; return name == 1 ? "SDOS" : name == 2 ? "1.3" : "GLX_ARB_get_proc_address"; }
API const char* glXQueryServerString(void* dpy, int screen, int name) { (void)screen; return glXGetClientString(dpy, name); }
API XID glXCreateWindow(void* dpy, void* config, XID win, const int* a) { (void)dpy; (void)config; (void)a; return win; }
API void glXDestroyWindow(void* dpy, XID win) { (void)dpy; (void)win; }
API void glXQueryDrawable(void* dpy, XID draw, int name, unsigned* v) { XID root; int x, y; unsigned w = 0, h = 0, b, d; XGetGeometry(dpy, draw, &root, &x, &y, &w, &h, &b, &d); *v = name == 0x801D ? w : name == 0x801E ? h : 0; }
API int glXQueryContext(void* dpy, struct Ctx* c, int name, int* v) { (void)dpy; (void)c; *v = name == 0x8011 ? 0x8014 : name == 0x8013 ? 1 : 0; return 0; }
API void glXWaitGL(void) { }
API void glXWaitX(void) { }

API void* glXGetProcAddress(const u8* name);
API void* glXGetProcAddressARB(const u8* name) { return glXGetProcAddress(name); }
#define F(x) {#x, (void*)x}
API void* glXGetProcAddress(const u8* name) {
    static const struct { const char* name; void* f; } all[] = {
        F(glMatrixMode), F(glLoadIdentity), F(glLoadMatrixf), F(glMultMatrixf), F(glPushMatrix), F(glPopMatrix), F(glTranslatef), F(glScalef), F(glTranslated), F(glScaled), F(glOrtho), F(glBegin), F(glEnd), F(glVertex4f), F(glVertex2f), F(glVertex3f), F(glVertex2i), F(glVertex2d), F(glVertex2fv), F(glVertex3fv),
        F(glColor4f), F(glColor3f), F(glColor4fv), F(glColor3fv), F(glColor4ub), F(glColor3ub), F(glColor4ubv), F(glTexCoord2f), F(glTexCoord2i), F(glTexCoord2d), F(glTexCoord2fv), F(glGenTextures), F(glDeleteTextures), F(glIsTexture), F(glBindTexture), F(glTexParameteri), F(glTexParameterf), F(glTexParameteriv), F(glTexEnvi), F(glTexEnvf), F(glTexEnvfv),
        F(glPixelStorei), F(glPixelStoref), F(glTexSubImage2D), F(glTexImage2D), F(glReadPixels), F(glEnable), F(glDisable), F(glIsEnabled), F(glBlendFunc), F(glBlendFuncSeparate), F(glAlphaFunc), F(glColorMask), F(glScissor), F(glViewport), F(glLineWidth), F(glClearColor), F(glClear), F(glGetError), F(glGetString), F(glGetIntegerv), F(glGetFloatv), F(glGetBooleanv),
        F(glRenderMode), F(glShadeModel), F(glHint), F(glDepthMask), F(glDepthFunc), F(glDepthRange), F(glPixelZoom), F(glDrawArrays), F(glDrawElements), F(glGetDoublev), F(glPushAttrib), F(glPopAttrib), F(glPushClientAttrib), F(glPopClientAttrib), F(glCullFace), F(glDrawBuffer), F(glReadBuffer), F(glPolygonMode), F(glEnableClientState), F(glDisableClientState), F(glFlush), F(glFinish),
        F(glXChooseVisual), F(glXChooseFBConfig), F(glXGetFBConfigs), F(glXGetVisualFromFBConfig), F(glXGetConfig), F(glXGetFBConfigAttrib), F(glXCreateContext), F(glXCreateNewContext), F(glXDestroyContext), F(glXMakeCurrent), F(glXMakeContextCurrent), F(glXSwapBuffers), F(glXGetCurrentContext), F(glXGetCurrentDrawable), F(glXGetCurrentReadDrawable), F(glXGetCurrentDisplay), F(glXIsDirect), F(glXQueryExtension), F(glXQueryVersion),
        F(glXQueryExtensionsString), F(glXGetClientString), F(glXQueryServerString), F(glXCreateWindow), F(glXDestroyWindow), F(glXQueryDrawable), F(glXQueryContext), F(glXWaitGL), F(glXWaitX), F(glXGetProcAddress), F(glXGetProcAddressARB),
    };
    for (size_t i = 0; i < sizeof(all) / sizeof(*all); i++) if (!strcmp(all[i].name, (const char*)name)) return all[i].f;
    return 0;
}

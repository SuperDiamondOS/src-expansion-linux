/* libGL.so.1 for Linux programs on SDOS: GLX around the OpenGL of the lwjgl expansion (gl.c, glsl.c),
   which draws with the processor. A finished picture goes to the window with XPutImage. It is an
   ordinary Linux library, built with the glibc compiler of the host.

   There is one OpenGL state. Contexts of a program share it, as contexts that share their objects do;
   what is bound is not kept apart. A lock keeps two threads from having it at the same time only
   where they change contexts or show a picture. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sdgl.h"

#define API __attribute__((visibility("default")))
/* What is needed of Xlib, so that its headers are not. */
typedef struct Display_ Display; typedef unsigned long XID; typedef struct { void* ext; XID visualid; int class_; unsigned long r, g, b; int bits, entries; } Visual;
typedef struct { Visual* visual; XID visualid; int screen, depth, class_; unsigned long red_mask, green_mask, blue_mask; int colormap_size, bits_per_rgb; } XVisualInfo;
typedef struct XImage { int width, height, xoffset, format; char* data; int byte_order, unit, bit_order, pad, depth, bytes_per_line, bits_per_pixel; unsigned long r, g, b; char* obdata; struct { void* f[6]; } f; } XImage;
extern XVisualInfo* XGetVisualInfo(Display*, long, XVisualInfo*, int*); extern int XFree(void*); extern int XGetGeometry(Display*, XID, XID*, int*, int*, unsigned*, unsigned*, unsigned*, unsigned*);
extern XImage* XCreateImage(Display*, Visual*, unsigned, int, int, char*, unsigned, unsigned, int, int); extern int XPutImage(Display*, XID, void*, XImage*, int, int, int, int, unsigned, unsigned);
extern void* XCreateGC(Display*, XID, unsigned long, void*); extern int XFreeGC(Display*, void*); extern int XFlush(Display*); extern int XDefaultScreen(Display*); extern void* XSetErrorHandler(void*); extern int XSync(Display*, int);

enum { A_USE_GL = 1, A_BUFFER_SIZE, A_LEVEL, A_RGBA, A_DOUBLEBUFFER, A_STEREO, A_AUX, A_RED, A_GREEN, A_BLUE, A_ALPHA, A_DEPTH, A_STENCIL, A_ACCUM_RED,
       A_CONFIG_CAVEAT = 0x20, A_X_VISUAL_TYPE = 0x22, A_TRANSPARENT = 0x23, A_VISUAL_ID = 0x800B, A_SCREEN = 0x800C, A_DRAWABLE_TYPE = 0x8010, A_RENDER_TYPE, A_X_RENDERABLE, A_FBCONFIG_ID,
       A_MAX_W = 0x8016, A_MAX_H, A_MAX_PIXELS, A_WIDTH = 0x801D, A_HEIGHT, A_SAMPLE_BUFFERS = 100000, A_SAMPLES, A_SRGB = 0x20B2, A_NONE = 0x8000, A_TRUE_COLOR = 0x8002 };
/* Two kinds of pictures: with depth and stencil, and without. */
typedef struct { int id, depth, stencil; } Config;
static Config config[2] = {{0x101, 24, 8}, {0x102, 0, 0}};
typedef struct Context { int major, minor; Config* c; Display* d; XID draw, read; int current; } Context;
static struct { XID id; unsigned w, h; } off_screen[64];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER; static __thread Context* mine; static int width, height;

static int log_on(void) { static int on = -1; if (on < 0) on = getenv("SDOS_GL_LOG") != 0; return on; }
#define LOG(...) do { if (log_on()) { fprintf(stderr, "libGL: " __VA_ARGS__); fputc('\n', stderr); } } while (0)
static int quiet(Display* d, void* e) { (void)d; (void)e; return 0; }
static int size_of(Display* d, XID id, unsigned* w, unsigned* h) {
    for (int i = 0; i < 64; i++) if (id && off_screen[i].id == id) { *w = off_screen[i].w; *h = off_screen[i].h; return 1; }
    XID root; int x, y; unsigned border, depth; void* was = XSetErrorHandler((void*)quiet); int ok = XGetGeometry(d, id, &root, &x, &y, w, h, &border, &depth); XSetErrorHandler(was); return ok && *w && *h;
}
static int fit(Context* c) {      /* the picture as large as the window */
    unsigned w, h; if (!size_of(c->d, c->draw, &w, &h)) return 0;
    if ((int)w == width && (int)h == height) return 1;
    LOG("picture of %ux%u", w, h); if (sdgl_resize((int)w, (int)h)) return 0; width = (int)w; height = (int)h; return 1;
}

API int glXQueryExtension(Display* d, int* error, int* event) { (void)d; if (error) *error = 0; if (event) *event = 0; return 1; }
API int glXQueryVersion(Display* d, int* major, int* minor) { (void)d; if (major) *major = 1; if (minor) *minor = 4; return 1; }
static const char extensions[] = "GLX_ARB_get_proc_address GLX_ARB_create_context GLX_ARB_create_context_profile GLX_EXT_swap_control GLX_MESA_swap_control GLX_SGI_swap_control GLX_ARB_multisample";
static const char* text(int n) { return n == 1 ? "SDOS" : n == 2 ? "1.4" : n == 3 ? extensions : 0; }
API const char* glXQueryExtensionsString(Display* d, int s) { (void)d; (void)s; return extensions; }
API const char* glXQueryServerString(Display* d, int s, int n) { (void)d; (void)s; return text(n); }
API const char* glXGetClientString(Display* d, int n) { (void)d; return text(n); }

/* ---- kinds of pictures ------------------------------------------------------------------------ */
static XVisualInfo* visual(Display* d) { XVisualInfo want = {0}; int n = 0; want.screen = XDefaultScreen(d); want.depth = 24; XVisualInfo* v = XGetVisualInfo(d, 2 | 4 /* screen, depth */, &want, &n); if (v && !n) { XFree(v); v = 0; } return v; }
static int attribute(Display* d, const Config* c, int a, int* v) {
    switch (a) {
    case A_USE_GL: case A_RGBA: case A_DOUBLEBUFFER: case A_X_RENDERABLE: *v = 1; break; case A_BUFFER_SIZE: *v = 32; break; case A_RED: case A_GREEN: case A_BLUE: case A_ALPHA: *v = 8; break;
    case A_DEPTH: *v = c->depth; break; case A_STENCIL: *v = c->stencil; break; case A_CONFIG_CAVEAT: case A_TRANSPARENT: *v = A_NONE; break; case A_X_VISUAL_TYPE: *v = A_TRUE_COLOR; break;
    case A_VISUAL_ID: { XVisualInfo* i = visual(d); *v = i ? (int)i->visualid : 0; if (i) XFree(i); break; } case A_SCREEN: *v = XDefaultScreen(d); break;
    case A_DRAWABLE_TYPE: *v = 1 | 4; break; case A_RENDER_TYPE: *v = 1; break; case A_FBCONFIG_ID: *v = c->id; break; case A_MAX_W: case A_MAX_H: *v = 4096; break; case A_MAX_PIXELS: *v = 4096 * 4096; break;
    case A_SRGB: *v = 1; break; default: *v = 0; } return 0;
}
API int glXGetFBConfigAttrib(Display* d, Config* c, int a, int* v) { return c ? attribute(d, c, a, v) : 9; }
API Config** glXGetFBConfigs(Display* d, int s, int* n) { (void)d; (void)s; Config** l = malloc(2 * sizeof(*l)); if (l) { l[0] = &config[0]; l[1] = &config[1]; } *n = l ? 2 : 0; return l; }
API Config** glXChooseFBConfig(Display* d, int s, const int* want, int* n) {
    (void)s; Config** l = malloc(2 * sizeof(*l)); *n = 0; if (!l) return 0;
    for (int i = 0; i < 2; i++) { int fits = 1; for (const int* w = want; w && *w; w += 2) { int v; if (w[1] == -1) continue; switch (*w) {
        case A_BUFFER_SIZE: case A_RED: case A_GREEN: case A_BLUE: case A_ALPHA: case A_DEPTH: case A_STENCIL: case A_SAMPLE_BUFFERS: case A_SAMPLES: case A_AUX: case A_ACCUM_RED: case A_ACCUM_RED + 1: case A_ACCUM_RED + 2: case A_ACCUM_RED + 3: case A_MAX_W: case A_MAX_H: case A_MAX_PIXELS: attribute(d, &config[i], *w, &v); fits &= v >= w[1]; break;
        case A_DRAWABLE_TYPE: case A_RENDER_TYPE: attribute(d, &config[i], *w, &v); fits &= (v & w[1]) == w[1]; break;
        case A_DOUBLEBUFFER: case A_STEREO: case A_X_VISUAL_TYPE: case A_FBCONFIG_ID: attribute(d, &config[i], *w, &v); fits &= v == w[1]; break; default: break; } }
        if (fits) l[(*n)++] = &config[i]; }
    LOG("%d kinds of pictures fit", *n); if (!*n) { free(l); return 0; } return l;
}
API XVisualInfo* glXGetVisualFromFBConfig(Display* d, Config* c) { (void)c; return visual(d); }
API XVisualInfo* glXChooseVisual(Display* d, int s, int* want) { (void)s; for (int* w = want; w && *w; w++) { if (*w == A_USE_GL || *w == A_RGBA || *w == A_DOUBLEBUFFER) continue; if (*w == A_STEREO) return 0; w++; if ((w[-1] == A_SAMPLE_BUFFERS || w[-1] == A_SAMPLES) && *w > 0) return 0; } return visual(d); }
API int glXGetConfig(Display* d, XVisualInfo* v, int a, int* o) { (void)v; return attribute(d, &config[0], a, o); }

/* ---- contexts ----------------------------------------------------------------------------------- */
static Context* context(Display* d, Config* c, int major, int minor) { Context* x = calloc(1, sizeof(*x)); if (x) { x->d = d; x->c = c ? c : &config[0]; x->major = major; x->minor = minor; } LOG("context %d.%d", major, minor); return x; }
API Context* glXCreateContext(Display* d, XVisualInfo* v, Context* share, int direct) { (void)v; (void)share; (void)direct; return context(d, 0, 2, 1); }
API Context* glXCreateNewContext(Display* d, Config* c, int type, Context* share, int direct) { (void)type; (void)share; (void)direct; return context(d, c, 2, 1); }
API Context* glXCreateContextAttribsARB(Display* d, Config* c, Context* share, int direct, const int* a) {
    (void)share; (void)direct; int major = 1, minor = 0, profile = 1; for (; a && *a; a += 2) if (*a == 0x2091) major = a[1]; else if (*a == 0x2092) minor = a[1]; else if (*a == 0x9126) profile = a[1];
    if (major > 3 || (major == 3 && minor > 3) || (major >= 2 && profile & 4)) { LOG("no context %d.%d, profile %d", major, minor, profile); return 0; }
    /* Asked for less, it may be given more: 3.3 to who wants a core profile, the 2.1 with everything old otherwise. */
    return major == 3 && minor >= 2 && !(profile & 2) ? context(d, c, 3, 3) : major == 3 && minor >= 2 ? context(d, c, 3, 3) : context(d, c, 2, 1);
}
API void glXDestroyContext(Display* d, Context* c) { (void)d; if (c && mine == c) mine = 0; free(c); }
API int glXMakeContextCurrent(Display* d, XID draw, XID read, Context* c) { { extern int sdgl_costs_on, sdgl_half; const char* q = getenv("SDOS_GL_STATS"); if (q) sdgl_costs_on = atoi(q); sdgl_half = !getenv("SDOS_GL_FULL"); }
    pthread_mutex_lock(&lock); int ok = 1; if (mine) mine->current = 0; mine = c;
    if (c) { c->d = d; c->draw = draw; c->read = read; c->current = 1; sdgl_version(c->major, c->minor); if (draw) ok = fit(c); else if (!width) { ok = !sdgl_resize(16, 16); width = height = 16; } if (!ok) { mine = 0; c->current = 0; } }
    LOG("thread %lx: context %p, window %lx: %s", (unsigned long)pthread_self(), (void*)c, draw, ok ? "done" : "failed"); pthread_mutex_unlock(&lock); return ok;
}
API int glXMakeCurrent(Display* d, XID draw, Context* c) { return glXMakeContextCurrent(d, draw, draw, c); }
API Context* glXGetCurrentContext(void) { return mine; }
API XID glXGetCurrentDrawable(void) { return mine ? mine->draw : 0; }
API XID glXGetCurrentReadDrawable(void) { return mine ? mine->read : 0; }
API Display* glXGetCurrentDisplay(void) { return mine ? mine->d : 0; }
API int glXIsDirect(Display* d, Context* c) { (void)d; (void)c; return 1; }
API int glXQueryContext(Display* d, Context* c, int a, int* v) { *v = a == A_FBCONFIG_ID ? c->c->id : a == A_RENDER_TYPE ? 1 : a == A_SCREEN ? XDefaultScreen(d) : 0; return 0; }
API void glXCopyContext(Display* d, Context* a, Context* b, unsigned long mask) { (void)d; (void)a; (void)b; (void)mask; }

/* ---- what is drawn to ------------------------------------------------------------------------------- */
API XID glXCreateWindow(Display* d, Config* c, XID w, const int* a) { (void)d; (void)c; (void)a; return w; }
API void glXDestroyWindow(Display* d, XID w) { (void)d; (void)w; }
API XID glXCreatePixmap(Display* d, Config* c, XID p, const int* a) { (void)d; (void)c; (void)a; return p; }
API void glXDestroyPixmap(Display* d, XID p) { (void)d; (void)p; }
API XID glXCreateGLXPixmap(Display* d, XVisualInfo* v, XID p) { (void)d; (void)v; return p; }
API void glXDestroyGLXPixmap(Display* d, XID p) { (void)d; (void)p; }
API XID glXCreatePbuffer(Display* d, Config* c, const int* a) {
    (void)d; (void)c; unsigned w = 1, h = 1; for (; a && *a; a += 2) if (*a == 0x8041) w = (unsigned)a[1]; else if (*a == 0x8040) h = (unsigned)a[1];
    for (int i = 0; i < 64; i++) if (!off_screen[i].id) { off_screen[i].w = w ? w : 1; off_screen[i].h = h ? h : 1; return off_screen[i].id = 0x7f000000 + (XID)i; } return 0;
}
API void glXDestroyPbuffer(Display* d, XID p) { (void)d; for (int i = 0; i < 64; i++) if (p && off_screen[i].id == p) off_screen[i].id = 0; }
API void glXQueryDrawable(Display* d, XID p, int a, unsigned* v) { unsigned w = 0, h = 0; *v = 0; if (a == A_WIDTH || a == A_HEIGHT) { if (size_of(d, p, &w, &h)) *v = a == A_WIDTH ? w : h; } else if (a == A_FBCONFIG_ID) *v = 0x101; else if (a == 0x20F2) *v = 1; }
API void glXSelectEvent(Display* d, XID p, unsigned long m) { (void)d; (void)p; (void)m; }
API void glXGetSelectedEvent(Display* d, XID p, unsigned long* m) { (void)d; (void)p; *m = 0; }
API void glXWaitGL(void) {}
API void glXWaitX(void) {}
API void glXUseXFont(XID f, int a, int b, int c) { (void)f; (void)a; (void)b; (void)c; }
API void glXSwapIntervalEXT(Display* d, XID w, int n) { (void)d; (void)w; (void)n; }
API int glXSwapIntervalMESA(unsigned n) { (void)n; return 0; }
API int glXSwapIntervalSGI(int n) { (void)n; return 0; }
API int glXGetSwapIntervalMESA(void) { return 0; }
API void glXSwapBuffers(Display* d, XID to) {
    static uint32_t* out; static size_t room; static unsigned count; if (to >= 0x7f000000 && to < 0x7f000040) return;
    pthread_mutex_lock(&lock); int w, h; const uint32_t* px = sdgl_present(&w, &h); size_t n = (size_t)w * (size_t)h;
    if (n > room) { free(out); out = malloc(n * 4); room = out ? n : 0; }
    if (px && out) {
        typedef uint32_t v4 __attribute__((vector_size(16), aligned(4))); const v4 low = {255, 255, 255, 255}, mid = {0xff00, 0xff00, 0xff00, 0xff00};
        for (int y = 0; y < h; y++) { const uint32_t* a = px + (size_t)(h - 1 - y) * (size_t)w; uint32_t* o = out + (size_t)y * (size_t)w; int x = 0;      /* red and blue change places, the top comes first */
            for (; x + 4 <= w; x += 4) { v4 p = *(const v4*)(a + x); *(v4*)(o + x) = (p & low) << 16 | (p & mid) | (p >> 16 & low); }
            for (; x < w; x++) o[x] = (a[x] & 255) << 16 | (a[x] & 0xff00) | (a[x] >> 16 & 255); }
        XImage* i = XCreateImage(d, 0, 24, 2 /* ZPixmap */, 0, (char*)out, (unsigned)w, (unsigned)h, 32, w * 4); void* gc = XCreateGC(d, to, 0, 0);
        if (i && gc) { i->r = 0xff0000; i->g = 0xff00; i->b = 0xff; XPutImage(d, to, gc, i, 0, 0, 0, 0, (unsigned)w, (unsigned)h); }
        if (gc) XFreeGC(d, gc);
        if (i) { i->data = 0; XFree(i); }
        XSync(d, 0);      /* not a queue of pictures nobody has seen yet */
    }
    { extern int sdgl_costs_on; extern void sdgl_costs(int);  if (sdgl_costs_on && count % 50 == 49) sdgl_costs(50); }
    if (!(count++ % 100)) { unsigned m[4] = {0};
#ifdef SDGL_COLD
        void sdgl_memory(unsigned*); if (log_on()) sdgl_memory(m);
#endif
        LOG("picture %u, %dx%d; MiB: textures %u, compressed %u, both %u, buffers %u", count, w, h, m[0], m[1], m[2], m[3]); }
    if (mine && mine->draw == to) (void)fit(mine);
    pthread_mutex_unlock(&lock);
}

/* ---- functions by name -------------------------------------------------------------------------------- */
API void (*glXGetProcAddress(const unsigned char* name))(void) {
    static void* self; if (!self) { Dl_info i; if (dladdr((void*)glXGetProcAddress, &i)) self = dlopen(i.dli_fname, RTLD_LAZY | RTLD_NOLOAD); }
    void* p = self && !strncmp((const char*)name, "gl", 2) ? dlsym(self, (const char*)name) : 0; if (!p) LOG("no %s", (const char*)name); return (void (*)(void))p;
}
API void (*glXGetProcAddressARB(const unsigned char* name))(void) { return glXGetProcAddress(name); }

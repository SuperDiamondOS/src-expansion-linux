/* One SDOS window with a picture of 0x00RRGGBB pixels. After the window of lwjgl. */
#include "SDOS/GUI/CORE/GUI.BIN/gui_common.h"
#include "SDOS/LIBS/KERNEL.LIB/desktop_api.h"
#include "SDOS/GUI/CORE/GUI.BIN/display_settings.h"
enum { SIDE = 4, TOP = 17, BOTTOM = 5 };
enum { WE_POINTER = 1, WE_KEY, WE_CLOSE };
struct WinEvent { int type, x, y, buttons, down, scan; };
static struct {
    struct GuiCanvas c; struct GuiWindowFrame f; char title[64];
    int open, linked, w, h, framed, dragging, dx, dy, started, moved, last_x, last_y, last_b, queue_close, keys, clicked; u8 buttons; u32* exact;
} win;

/* For LINUX -q: is there a window, and was it the user who closed it (our cross, or a click where programs draw theirs)? */
static unsigned long win_left;
static void win_known(int on) {
    int others = 0; unsigned long now = now_ms(); w_lock();
    for (int i = 0; i < 64; i++) if (W->live[i].pid == self_pid && W->live[i].real == (unsigned)api->proc_getpid()) W->live[i].window = on; else if (W->live[i].pid && W->live[i].window) others = 1;
    if (on) W->closed = 0;
    if (!on && !others) { W->empty_at = now; if (win_left && now - win_left < 5000) W->closed = 1; }
    w_unlock();
}
static int win_link(void) {                /* to the desktop, which is started if there is none */
    int rc = 1; if (win.linked) return 1; if (!api->desktop_start) return 0;
    if (!win.started) { win.started = api->desktop_start(DESKTOP_STATUS) <= 0 ? 2 : 1; if (win.started == 2) W->desk = 1; }
    for (int tries = 0; tries < 10000 && rc > 0; tries++) { rc = api->desktop_start(DESKTOP_CONNECT); if (rc > 0) api->yield(); }
    if (rc) api->desktop_start(DESKTOP_DISCONNECT);
    return win.linked = !rc;
}
static int win_max(int* w, int* h) {      /* the largest picture: programs ask for the size of the screen before they open anything, so the desktop starts here */
    struct DeskRect size = {0}; *w = 640; *h = 480; if (!win.open) (void)win_link();
    if (win.open) { *w = win.c.view_w; *h = win.c.view_h; }
    else if (api->desktop_control && !api->desktop_control(DESK_SURFACE_SIZE, &size, sizeof(size))) { *w = size.w; *h = size.h; }
    else gui_load_resolution(api, w, h);
    int full = *w; *w -= 2 * SIDE; *h -= TOP + BOTTOM; return full;
}
/* The name and the icon for the taskbar. */
static struct DeskLabel win_label;
static void win_tell(void) { if (!win.open || !api->desktop_control) return; size_t n = strlen(win.title); if (n > sizeof(win_label.name) - 1) n = sizeof(win_label.name) - 1; memset(win_label.name, 0, sizeof(win_label.name)); memcpy(win_label.name, win.title, n); (void)api->desktop_control(DESK_LABEL, &win_label, sizeof(win_label)); }
/* The title in UTF-8 as letters that the fonts of SDOS have; without one the name of the program's file. */
static void win_title(const char* s, size_t n) {
    char t[sizeof(win.title)]; size_t k = 0;
    for (size_t i = 0; i < n && s[i] && k < sizeof(t) - 4;) {
        u32 c = (u8)s[i++]; if (c >= 0xc0) { int more = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : 1; c &= 0x3fu >> more; while (more-- && i < n && ((u8)s[i] & 0xc0) == 0x80) c = c << 6 | ((u8)s[i++] & 63); }
        if (c < 32) c = ' ';
        if (c < 127) t[k++] = (char)c;
        else if (c >= 0xc0 && c < 0x100) t[k++] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty"[c - 0xc0];
        else if (c >= 0x2010 && c <= 0x2015) t[k++] = '-'; else if (c == 0x2018 || c == 0x2019) t[k++] = '\''; else if (c == 0x201c || c == 0x201d) t[k++] = '"';
        else if (c == 0x2026) { memcpy(t + k, "...", 3); k += 3; } else if (c == 0xa0) t[k++] = ' '; else if (c != 0xa9 && c != 0xae && c != 0x2122 && c != 0x200b && c != 0xfeff) t[k++] = '?';
    }
    while (k && t[k - 1] == ' ') k--;
    t[k] = 0; if (!k) { const char* b = strrchr(self_path, '/'); b = b ? b + 1 : self_path; for (; b[k] && k < sizeof(t) - 1; k++) t[k] = b[k]; t[k] = 0; if (!k) strcpy(t, "Linux"); }
    if (strcmp(t, win.title)) { strcpy(win.title, t); win.framed = 0; win_tell(); }
}
/* A picture 0xAARRGGBB of any size, made 32x32; 0: none. */
static void win_picture(const u8* px, u32 w, u32 h) {
    enum { S = DESK_ICON_SIDE }; if (!px && !win_label.has_icon) return;
    win_label.has_icon = px != 0;
    for (u32 y = 0; px && y < S; y++) for (u32 x = 0; x < S; x++) {
        u32 x0 = x * w / S, x1 = (x + 1) * w / S, y0 = y * h / S, y1 = (y + 1) * h / S; if (x1 <= x0) x1 = x0 + 1; if (y1 <= y0) y1 = y0 + 1;
        unsigned long a = 0, c[3] = {0}, n = (unsigned long)(x1 - x0) * (y1 - y0);
        for (u32 j = y0; j < y1; j++) for (u32 i = x0; i < x1; i++) { u32 p; memcpy(&p, px + ((size_t)j * w + i) * 4, 4); u32 q = p >> 24; a += q; for (int k = 0; k < 3; k++) c[k] += (unsigned long)q * (p >> 8 * k & 255); }
        win_label.icon[y * S + x] = a ? (u32)(a / n) << 24 | (u32)(c[2] / a) << 16 | (u32)(c[1] / a) << 8 | (u32)(c[0] / a) : 0;
    }
    win_tell();
}
static void win_clamp(void) { gui_window_clamp_frame(&win.c, &win.f); if (win.f.x < 0) win.f.x = 0; if (win.f.y < 0) win.f.y = 0; }      /* the title stays on the screen */
static void win_size(int w, int h) {
    win.w = w; win.h = h; win.framed = 0; if (!win.open) return;
    win.f.w = w + 2 * SIDE < 96 ? 96 : w + 2 * SIDE; win.f.h = h + TOP + BOTTOM; win_clamp();
}
static int win_open(int w, int h) {
    if (win.open) { if (w != win.w || h != win.h) win_size(w, h); return 1; }
    if (!api->window_surface || !api->window_present || !api->desktop_start) return 0;
    if (!win_link()) return 0;
    int vw = 640, vh = 480; gui_load_resolution(api, &vw, &vh); struct DeskRect all = {0}; if (api->desktop_control && !api->desktop_control(DESK_SURFACE_SIZE, &all, sizeof(all))) (void)api->desktop_control(DESK_SURFACE_SIZE, &all, sizeof(all));      /* asked, then wanted: as large as the desktop */
    gui_canvas_init(&win.c, api, vw, vh);
    if (!win.c.managed) { gui_canvas_close(&win.c); api->desktop_start(DESKTOP_DISCONNECT); win.linked = 0; return 0; }
    if (!win.title[0]) win_title("", 0);
    gui_window_init_centered(&win.f, &win.c, 6, 12, 96, 60, win.title, 16, 24); win.open = 1; win_size(w, h);
    win.f.x = (win.c.view_w - win.f.w) / 2; win.f.y = (win.c.view_h - win.f.h) / 2; win_clamp();
    struct DeskSurface32 s; win.exact = win.c.screen_w == win.c.view_w && win.c.screen_h == win.c.view_h && api->desktop_control && !api->desktop_control(DESK_SURFACE32, &s, sizeof(s)) && s.width == win.c.screen_w && s.height == win.c.screen_h ? s.pixels : 0;
    win.buttons = 0; win.dragging = 0; win.last_x = win.last_y = -1; win.last_b = 0; win_tell(); win_known(1); return 1;
}
static void win_close(void) {
    if (!win.linked) return;
    win.linked = 0; if (!win.open) { api->desktop_start(DESKTOP_DISCONNECT); return; }
    win.open = 0; win_known(0); if (win.keys) api->keyboard_capture(0); win.keys = 0;
    gui_canvas_close(&win.c); int manager = api->desktop_start(DESKTOP_DISCONNECT);
    if (manager > 0) while (running(manager)) api->yield();
}
/* Back to the text terminal, if the desktop was started for this window only. */
static void win_text(void) {
    if (win.started != 2 || api->desktop_start(DESKTOP_STATUS) <= 0 || api->desktop_start(DESKTOP_WINDOW_COUNT) > win.open) return;
    if (!api->desktop_start(DESKTOP_CONNECT)) api->desktop_start(DESKTOP_REQUEST_TEXT);
    api->desktop_start(DESKTOP_DISCONNECT);
}
/* Shows a part of the picture; everything after the window changed or moved. */
static void win_show(const u32* px, int stride, int x, int y, int w, int h) {
    static const u8 level[6] = {0, 95, 135, 175, 215, 255}, bayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    static u8 shade[16][256]; struct GuiCanvas* c = &win.c; if (!win.open || !px) return;
    if (!shade[0][255]) for (int p = 0; p < 16; p++) for (int v = 0; v < 256; v++) { int i = 0; while (i < 4 && v >= level[i + 1]) i++; shade[p][v] = (u8)(i + ((v - level[i]) * 32 > (level[i + 1] - level[i]) * (2 * bayer[p] + 1))); }
    int x0 = win.f.x + SIDE, y0 = win.f.y + TOP, all = !win.framed || !win.exact;
    if (all) {
        if (win.exact) memset(win.exact, 0, (size_t)c->screen_w * (size_t)c->screen_h * 4);
        win.f.title = win.title; gui_clear(c, 17); gui_window_draw_frame(c, &win.f); win.framed = 1; x = y = 0; w = win.w; h = win.h;
    }
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (w > win.w - x) w = win.w - x;
    if (h > win.h - y) h = win.h - y;
    if (x + x0 < 0) { w += x + x0; x = -x0; }
    if (y + y0 < 0) { h += y + y0; y = -y0; }
    if (w > c->screen_w - x0 - x) w = c->screen_w - x0 - x;
    if (h > c->screen_h - y0 - y) h = c->screen_h - y0 - y;
    for (int k = 0; k < h && w > 0; k++) {
        const u32* in = px + (size_t)(y + k) * (size_t)stride + x; int sy = y0 + y + k;
        if (win.exact) { u32* out = win.exact + (size_t)sy * (size_t)c->screen_w + x0 + x; for (int i = 0; i < w; i++) out[i] = in[i] | 0xff000000u; }
        else { u8* out = c->fb + (size_t)sy * (size_t)c->screen_w + x0 + x; const u8 (*row)[256] = (const u8(*)[256])&shade[(sy & 3) * 4]; for (int i = 0; i < w; i++) { const u8* s = row[(x + i) & 3]; out[i] = (u8)(16 + s[in[i] >> 16 & 255] * 36 + s[in[i] >> 8 & 255] * 6 + s[in[i] & 255]); } }
    }
    if (all) gui_present(c);
    if (win.exact && w > 0 && h > 0) { struct DeskRect r = {x0 + x, y0 + y, w, h}; api->desktop_control(DESK_PRESENT32, &r, sizeof(r)); }
}
static int win_event(struct WinEvent* e) {
    struct KeyboardEvent k; struct GuiMouseInput m; memset(e, 0, sizeof(*e)); if (!win.open) return 0;
    if (api->keyboard_read_event && api->keyboard_read_event(&k) > 0) { e->type = WE_KEY; e->down = k.type == SD_KEY_DOWN ? 1 + (k.repeat != 0) : 0; e->scan = (int)k.scancode; return 1; }
    if (gui_mouse_sample(&win.c, api, win.buttons, &m)) return 0;
    if (m.left_pressed) {
        if (gui_window_hit_close_frame(m.view_x, m.view_y, &win.f)) {
            /* An earlier click did nothing. A window that stands still gets several at once: the third counts at any time, a double click does not. */
            unsigned long now = now_ms(); static int clicks; clicks = win_left && now - win_left < 60000 ? clicks + 1 : 1;
            if (W->quit == 1 && clicks > 1 && (clicks > 2 || now - win_left > 700)) W->forced = 1;
            win.buttons = m.buttons; win_left = now; e->type = WE_CLOSE; return 1;
        }
        if (gui_window_hit_title_frame(m.view_x, m.view_y, &win.f)) { win.dragging = 1; win.dx = m.view_x - win.f.x; win.dy = m.view_y - win.f.y; }
    }
    if (!(m.buttons & 1)) win.dragging = 0;
    if (win.dragging && (win.f.x != m.view_x - win.dx || win.f.y != m.view_y - win.dy)) { win.f.x = m.view_x - win.dx; win.f.y = m.view_y - win.dy; gui_window_clamp_frame(&win.c, &win.f); win.framed = 0; }
    win.buttons = m.buttons; int x = m.screen_x - win.f.x - SIDE, y = m.screen_y - win.f.y - TOP, b = m.buttons, inside = x >= 0 && y >= 0 && x < win.w && y < win.h;
    if (win.dragging || (!inside && !win.last_b)) return 0;
    if (x == win.last_x && y == win.last_y && b == win.last_b) return 0;
    if (b & ~win.last_b) { win.clicked = 1; if (y < 48 && x >= win.w - 48) win_left = now_ms(); }
    win.last_x = x; win.last_y = y; win.last_b = b; e->type = WE_POINTER; e->x = x; e->y = y; e->buttons = b; return 1;
}
/* USB scan code -> code of Linux' input system (X11: 8 more). */
static int key_code(int scan) {
    static const u8 t[] = {30,48,46,32,18,33,34,35,23,36,37,38,50,49,24,25,16,19,31,20,22,47,17,45,21,44, 2,3,4,5,6,7,8,9,10,11, 28,1,14,15,57,12,13,26,27,43,43,39,40,41,51,52,53,58,
                           59,60,61,62,63,64,65,66,67,68,87,88,99,70,119,110,102,104,111,107,109,106,105,108,103,69,98,55,74,78,96,79,80,81,75,76,77,71,72,73,82,83,86,127};
    static const u8 mods[] = {29,42,56,125,97,54,100,126};
    return scan >= 4 && scan < 4 + (int)sizeof(t) ? t[scan - 4] : scan >= 224 && scan < 232 ? mods[scan - 224] : 0;
}
/* Key symbols of the US layout, without and with shift, by input code. */
static void key_symbols(int code, u32 v[2]) {
    static const char *plain = "\0\0331234567890-=\b\tqwertyuiop[]\r\0asdfghjkl;'`\0\\zxcvbnm,./\0*\0 ", *shift = "\0\033!@#$%^&*()_+\b\tQWERTYUIOP{}\r\0ASDFGHJKL:\"~\0|ZXCVBNM<>?\0*\0 ";
    static const struct { u8 code; u16 sym; } more[] = {{29,0xffe3},{42,0xffe1},{54,0xffe2},{56,0xffe9},{97,0xffe4},{100,0xffea},{125,0xffeb},{126,0xffec},{58,0xffe5},{59,0xffbe},{60,0xffbf},{61,0xffc0},{62,0xffc1},{63,0xffc2},{64,0xffc3},{65,0xffc4},{66,0xffc5},{67,0xffc6},{68,0xffc7},{87,0xffc8},{88,0xffc9},
        {99,0xff61},{70,0xff14},{119,0xff13},{110,0xff63},{102,0xff50},{104,0xff55},{111,0xffff},{107,0xff57},{109,0xff56},{106,0xff53},{105,0xff51},{108,0xff54},{103,0xff52},{69,0xff7f},{98,0xffaf},{55,0xffaa},{74,0xffad},{78,0xffab},{96,0xff8d},
        {79,0xffb1},{80,0xffb2},{81,0xffb3},{75,0xffb4},{76,0xffb5},{77,0xffb6},{71,0xffb7},{72,0xffb8},{73,0xffb9},{82,0xffb0},{83,0xffae},{127,0xff67}};
    v[0] = v[1] = 0;
    for (unsigned i = 0; i < sizeof(more) / sizeof(*more); i++) if (more[i].code == code) { v[0] = v[1] = more[i].sym; return; }
    if (code < 1 || code > 57) return;
    u8 a = (u8)plain[code], b = (u8)shift[code]; v[0] = a && a < 32 ? 0xff00u + a : a; v[1] = b && b < 32 ? 0xff00u + b : b;
}

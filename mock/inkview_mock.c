/* Desktop stand-in for libinkview, for testing the frontend without a reader.
 *
 * It replays the script named by $MOCK_SCRIPT, one line per event:
 *   tap X Y | hold X Y | slow X Y | press X Y MS | slide X Y X2 Y2 | key CODE | shot FILE.pgm | sleep MS | exit
 * and logs screen updates to stderr. When the script ends, so does the app. */
#include <stdarg.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <inkview.h>

#define W 1072
#define H 1448

static unsigned char fb[W * H], panel[W * H]; /* framebuffer; what e-ink shows */
static icanvas canvas = { W, H, W, 8, 0, W - 1, 0, H - 1, fb };
static FT_Library ft;
static FT_Face face;
static struct { ifont f; int size; } fonts[16];
static int nfonts, cur_size = 20, cur_color, closing, started;
static iv_handler handler_fn;
static FILE *script;

void OpenScreen(void) { memset(fb, 255, sizeof fb); }
void SetPanelType(int t) { (void)t; }
int ScreenWidth(void) { return W; }
int ScreenHeight(void) { return H; }
icanvas *GetCanvas(void) { return &canvas; }
char *iv_get_default_font(FONT_TYPE t) { (void)t; return "mock"; }
ifont *OpenFont(const char *n, int size, int aa)
{
    (void)n; (void)aa;
    if (!ft) {
        const char *path = getenv("MOCK_FONT");
        if (FT_Init_FreeType(&ft) || !path || FT_New_Face(ft, path, 0, &face)) { fprintf(stderr, "mock: set MOCK_FONT\n"); exit(2); }
    }
    fonts[nfonts].size = size;
    return &fonts[nfonts++].f;
}
void CloseFont(ifont *f) { (void)f; }
void SetFont(const ifont *f, int color) { if (f) cur_size = ((const int *)((const char *)f + sizeof(ifont)))[0]; cur_color = color & 255; }
void DrawPixel(int x, int y, int c) { if (x >= 0 && y >= 0 && x < W && y < H) fb[y * W + x] = c & 255; }
void FillArea(int x, int y, int w, int h, int c) { for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) DrawPixel(i, j, c); }
void DrawRect(int x, int y, int w, int h, int c) { FillArea(x, y, w, 1, c); FillArea(x, y + h - 1, w, 1, c); FillArea(x, y, 1, h, c); FillArea(x + w - 1, y, 1, h, c); }
void ClearScreen(void) { memset(fb, 255, sizeof fb); }
static int width_of(const char *s, int n) { int w = 0; for (int i = 0; i < n; i++) if (!FT_Load_Char(face, (unsigned char)s[i], FT_LOAD_DEFAULT)) w += face->glyph->advance.x >> 6; return w; }
static void draw_run(int x, int y, const char *s, int n)
{
    for (int i = 0; i < n; i++) {
        if (FT_Load_Char(face, (unsigned char)s[i], FT_LOAD_RENDER)) continue;
        FT_GlyphSlot g = face->glyph;
        for (unsigned r = 0; r < g->bitmap.rows; r++) for (unsigned c = 0; c < g->bitmap.width; c++) {
            int a = g->bitmap.buffer[r * g->bitmap.pitch + c], px = x + g->bitmap_left + c, py = y + cur_size - g->bitmap_top + r;
            if (a && px >= 0 && py >= 0 && px < W && py < H) fb[py * W + px] = (fb[py * W + px] * (255 - a) + cur_color * a) / 255;
        }
        x += g->advance.x >> 6;
    }
}
char *DrawTextRect(int x, int y, int w, int h, const char *s, int flags)
{
    struct { const char *s; int n; } line[64]; int n = 0;
    FT_Set_Pixel_Sizes(face, 0, cur_size);
    while (*s && n < 64) { /* greedy wrap */
        int len = 0, brk = -1;
        while (s[len] && s[len] != '\n' && width_of(s, len + 1) <= w) { if (s[len] == ' ') brk = len; len++; }
        if (s[len] && s[len] != '\n' && brk > 0) len = brk;
        if (len == 0 && *s != '\n') len = 1;
        line[n].s = s; line[n++].n = len; s += len; if (*s == '\n' || *s == ' ') s++;
    }
    int lh = cur_size * 5 / 4, ty = (flags & VALIGN_MIDDLE) ? y + (h - n * lh) / 2 : y;
    for (int i = 0; i < n; i++) draw_run((flags & ALIGN_CENTER) ? x + (w - width_of(line[i].s, line[i].n)) / 2 : x, ty + i * lh, line[i].s, line[i].n);
    return NULL;
}
static void show(const char *kind, int x, int y, int w, int h)
{
    fprintf(stderr, "mock: %s %d,%d %dx%d\n", kind, x, y, w, h);
    if (x < 0 || y < 0 || x + w > W || y + h > H) { fprintf(stderr, "mock: UPDATE OFF SCREEN\n"); exit(3); }
    for (int j = y; j < y + h; j++) memcpy(panel + j * W + x, fb + j * W + x, w);
}
void FullUpdate(void) { show("full", 0, 0, W, H); }
void PartialUpdate(int x, int y, int w, int h) { show("partial", x, y, w, h); }
void DynamicUpdate(int x, int y, int w, int h) { show("dynamic", x, y, w, h); }
void DynamicUpdateBW(int x, int y, int w, int h) { show("dynamicbw", x, y, w, h); }
/* Only the key repeat timer runs, and only during "press". */
static iv_timerproc repeat_proc; static int repeat_ms;
void SetHardTimer(const char *n, iv_timerproc p, int ms) { if (!strcmp(n, "glkrepeat")) { repeat_proc = p; repeat_ms = ms; } }
void ClearTimerByName(const char *n) { if (!strcmp(n, "glkrepeat")) repeat_proc = NULL; }
char IsAnyEvents(void) { return 0; }
void CloseApp(void) { closing = 1; }
void PrepareForLoop(iv_handler h) { handler_fn = h; const char *p = getenv("MOCK_SCRIPT"); script = p ? fopen(p, "r") : NULL; }
void ProcessEventLoop(void)
{
    char buf[256], arg[200]; int a, b, c, d;
    if (started < 2) { handler_fn(started++ ? EVT_SHOW : EVT_INIT, 0, 0); return; }
    if (!script || !fgets(buf, sizeof buf, script)) { fprintf(stderr, "mock: end of script\n"); closing = 1; handler_fn(EVT_EXIT, 0, 0); return; }
    if (sscanf(buf, "tap %d %d", &a, &b) == 2) { handler_fn(EVT_POINTERDOWN, a, b); handler_fn(EVT_POINTERUP, a, b); }
    else if (sscanf(buf, "hold %d %d", &a, &b) == 2) { handler_fn(EVT_POINTERDOWN, a, b); handler_fn(EVT_POINTERLONG, a, b); handler_fn(EVT_POINTERUP, a, b); }
    else if (sscanf(buf, "slow %d %d", &a, &b) == 2) { handler_fn(EVT_POINTERDOWN, a, b); usleep(700000); handler_fn(EVT_POINTERUP, a, b); }
    else if (sscanf(buf, "press %d %d %d", &a, &b, &c) == 3) {
        handler_fn(EVT_POINTERDOWN, a, b);
        while (repeat_proc && c >= repeat_ms) { iv_timerproc p = repeat_proc; c -= repeat_ms; repeat_proc = NULL; p(); }
        handler_fn(EVT_POINTERUP, a, b);
    }
    else if (sscanf(buf, "slide %d %d %d %d", &a, &b, &c, &d) == 4) { handler_fn(EVT_POINTERDOWN, a, b); handler_fn(EVT_POINTERUP, c, d); }
    else if (sscanf(buf, "key %i", &a) == 1) { handler_fn(EVT_KEYPRESS, a, 0); handler_fn(EVT_KEYRELEASE, a, 0); }
    else if (sscanf(buf, "sleep %d", &a) == 1) usleep(a * 1000);
    else if (sscanf(buf, "shot %199s", arg) == 1) { FILE *f = fopen(arg, "wb"); fprintf(f, "P5 %d %d 255\n", W, H); fwrite(panel, 1, sizeof panel, f); fclose(f); }
    else if (!strncmp(buf, "exit", 4)) { closing = 1; handler_fn(EVT_EXIT, 0, 0); }
}
void InkViewMain(iv_handler h) { PrepareForLoop(h); while (!closing) ProcessEventLoop(); }

/* PocketBook hardware/SDK probe for the Gargoyle port.
 * Shows device details, echoes taps and buttons, and times refreshes.
 * Everything is also written to LOGFILE. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <sys/utsname.h>
#include <gnu/libc-version.h>
#include "inkview.h"

#define LOGFILE "/mnt/ext1/ifhello.log"
#define NBUTTONS 4

static const char *labels[NBUTTONS] = { "Partial", "Dynamic", "Full", "Exit" };
static ifont *font, *bold;
static FILE *logfp;
static int fs, bar_y, bar_h, status_y, count;

static void logmsg(const char *fmt, ...)
{
    if (!logfp)
        return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(logfp, fmt, ap);
    va_end(ap);
    fputc('\n', logfp);
    fflush(logfp);
}

static const char *safe(const char *s) { return s ? s : "(null)"; }

static long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

static int info_line(int y, const char *fmt, ...)
{
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    logmsg("%s", buf);
    DrawString(fs, y, buf);
    return y + fs * 3 / 2;
}

/* Draws into the status strip only; the caller picks the refresh. */
static void draw_status(const char *s)
{
    FillArea(0, status_y, ScreenWidth(), fs * 2, WHITE);
    SetFont(bold, BLACK);
    DrawString(fs, status_y + fs / 4, s);
}

static void status(const char *fmt, ...)
{
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    logmsg("%s", buf);
    draw_status(buf);
    PartialUpdate(0, status_y, ScreenWidth(), fs * 2);
}

static void draw_all(void)
{
    struct utsname u;
    const icanvas *c = GetCanvas();
    int w = ScreenWidth(), h = ScreenHeight(), y = fs * 2, i;

    ClearScreen();
    SetFont(bold, BLACK);
    DrawString(fs, y, "Gargoyle port: device test");
    y += fs * 5 / 2;
    SetFont(font, BLACK);
    y = info_line(y, "Model: %s", safe(GetDeviceModel()));
    y = info_line(y, "Hardware: %s", safe(GetHardwareType()));
    y = info_line(y, "Firmware: %s", safe(GetSoftwareVersion()));
    if (uname(&u) == 0)
        y = info_line(y, "Kernel: %s %s", u.release, u.machine);
    y = info_line(y, "glibc: %s", gnu_get_libc_version());
    y = info_line(y, "Screen: %d x %d, %d dpi", w, h, get_screen_dpi());
    if (c)
        y = info_line(y, "Canvas: %d x %d, stride %d, depth %d",
                      c->width, c->height, c->scanline, c->depth);
    y = info_line(y, "Tap anywhere, and press the page buttons.");

    status_y = y + fs;
    bar_h = fs * 3;
    bar_y = h - bar_h - fs;
    draw_status("Waiting for input");
    for (i = 0; i < NBUTTONS; i++) {
        int bx = w * i / NBUTTONS + fs / 4, bw = w / NBUTTONS - fs / 2;
        DrawRect(bx, bar_y, bw, bar_h, BLACK);
        SetFont(font, BLACK);
        DrawTextRect(bx, bar_y, bw, bar_h, labels[i],
                     ALIGN_CENTER | VALIGN_MIDDLE);
    }
    FullUpdate();
}

static void press(int i)
{
    char buf[64];
    long t;

    if (i == 3) {
        logmsg("exit");
        CloseApp();
        return;
    }
    snprintf(buf, sizeof buf, "%s refresh #%d", labels[i], ++count);
    draw_status(buf);
    t = now_ms();
    if (i == 0)
        PartialUpdate(0, status_y, ScreenWidth(), fs * 2);
    else if (i == 1)
        DynamicUpdate(0, status_y, ScreenWidth(), fs * 2);
    else
        FullUpdate();
    logmsg("%s: call returned after %ld ms", buf, now_ms() - t);
}

static int handler(int type, int par1, int par2)
{
    switch (type) {
    case EVT_INIT:
        logfp = fopen(LOGFILE, "w");
        logmsg("init");
        SetPanelType(PANEL_DISABLED);
        fs = ScreenWidth() / 30;
        font = OpenFont(DEFAULTFONT, fs, 1);
        bold = OpenFont(DEFAULTFONTB, fs, 1);
        return 0;
    case EVT_SHOW:
        draw_all();
        return 0;
    case EVT_POINTERUP:
        if (par2 >= bar_y && par2 < bar_y + bar_h) {
            int i = par1 * NBUTTONS / ScreenWidth();
            if (i >= 0 && i < NBUTTONS)
                press(i);
        } else {
            status("Tap at %d, %d", par1, par2);
        }
        return 1;
    case EVT_KEYPRESS:
        status("Button code 0x%02x", par1);
        return par1 == IV_KEY_PREV || par1 == IV_KEY_NEXT ||
               par1 == IV_KEY_PREV2 || par1 == IV_KEY_NEXT2;
    case EVT_EXIT:
        if (font) CloseFont(font);
        if (bold) CloseFont(bold);
        if (logfp) { fclose(logfp); logfp = NULL; }
        return 0;
    }
    return 0;
}

int main(void)
{
    InkViewMain(handler);
    return 0;
}

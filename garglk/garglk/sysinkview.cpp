// PocketBook (InkView) frontend for Gargoyle.
//
// This file is part of Gargoyle.
//
// Gargoyle is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.

// Gargoyle draws into gli_image_rgb, which covers the screen above the
// on-screen panel. The panel (keyboard, save slots, quit confirmation) is
// drawn here with InkView, since the system keyboard is modal and can't
// deliver single key presses.
//
// InkViewMain() is nothing more than PrepareForLoop() followed by repeated
// ProcessEventLoop() calls, each of which handles a pending event or waits
// for one. That lets gli_select() drive the loop itself.

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <functional>
#include <iostream>
#include <limits>
#include <optional>
#include <string>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <vector>

#include <sys/stat.h>
#include <unistd.h>

#include <inkview.h>

#include "format.h"

#include "glk.h"
#include "garglk.h"

namespace {

using Clock = std::chrono::steady_clock;

struct Button {
    int x, y, w, h;
    std::string label;
    std::function<void()> action;
    bool immediate; // runs a whole command, rather than adding to the input
    bool selected;  // the current tab
    bool repeat;    // keeps going while held
};

enum class Panel { Letters, Words, Compass, Symbols, Hidden, Quit, Slots };

constexpr int SLOTS = 8;

// After this many partial updates, do a full one to clear ghosting.
constexpr int FULL_UPDATE_INTERVAL = 40;

// How long a touch must last to select a word, if InkView doesn't say so first.
constexpr auto LONG_TAP = std::chrono::milliseconds(600);

const char *const TIMER_NAME = "glktimer";

// Holding a repeating key: the wait before it starts, between repeats, and a
// limit in case the end of the touch gets lost.
const char *const REPEAT_TIMER_NAME = "glkrepeat";
constexpr int REPEAT_DELAY = 500;
constexpr int REPEAT_INTERVAL = 150;
constexpr int REPEAT_MAX = 100;

ifont *key_font;
ifont *small_font;

std::vector<Button> buttons;
Panel panel = Panel::Letters;
Panel keyboard = Panel::Letters; // which keyboard to go back to
bool shifted = false;

// What the screen currently shows of gli_image_rgb, as 8-bit gray.
std::vector<unsigned char> shadow;
int shadow_w, shadow_h;

bool window_open = false;
bool refresh_needed = true;
bool full_update_needed = true;
bool quitting = false;
int partial_updates = 0;

glui32 timer_ms = 0;
Clock::time_point timer_deadline;

// Text selected in Gargoyle arrives through winclipstore().
bool capturing = false;
std::vector<glui32> captured;

// Gargoyle asks for "more" both when there's unread text, and when the player
// went back to an earlier page. This is set for the latter.
bool scrolled_back = false;

Clock::time_point touch_start;
bool touch_handled = false;

std::function<void()> repeat_action;
int repeats = 0;

// A common word was just added, so put a space before the next letter. It's not
// typed right away, as deleting it would look like nothing happened.
bool space_pending = false;

// A saved game to load at startup, from $GARGLK_RESTORE. Interpreters have no
// option for this, so it's done like a player would: skip to the first prompt,
// and enter "restore". Nothing is shown meanwhile.
std::string restore_path;
int restore_steps = 0;
bool restore_entered = false;

std::string slot_title;
std::vector<std::string> slot_paths;
bool slot_saving;
std::optional<std::string> slot_choice;
bool slot_done;

int key_height()
{
    return ScreenHeight() / 18;
}

int panel_height()
{
    return panel == Panel::Hidden ? key_height() * 2 / 3 : key_height() * 5;
}

int text_height()
{
    return ScreenHeight() - panel_height();
}

void draw_panel();

void set_panel(Panel next)
{
    int old_height = text_height();

    panel = next;
    if (next != Panel::Hidden && next != Panel::Quit && next != Panel::Slots) {
        keyboard = next;
    }

    if (window_open && text_height() != old_height) {
        shadow.clear();
        full_update_needed = true;
        refresh_needed = true;
        gli_windows_size_change(ScreenWidth(), text_height(), true);
    }

    draw_panel();
    if (!full_update_needed) {
        PartialUpdate(0, text_height(), ScreenWidth(), panel_height());
    }
}

void press(glui32 key)
{
    space_pending = false;
    gli_input_handle_key(key);
    refresh_needed = true;
}

// Is the game waiting for a single key ("press any key") with everything read?
bool wants_any_key()
{
    return gli_focuswin != nullptr &&
        (gli_focuswin->char_request || gli_focuswin->char_request_uni) &&
        !gli_focuswin->more_request &&
        (gli_focuswin->type != wintype_TextBuffer || gli_focuswin->winbuffer()->scrollpos == 0);
}

void page_up()
{
    if (gli_focuswin != nullptr && !gli_focuswin->more_request) {
        scrolled_back = true;
    }
    press(keycode_PageUp);
}

void page_down()
{
    press(wants_any_key() ? ' ' : keycode_PageDown);
}

// Is the game waiting for a command, with everything read?
bool wants_command()
{
    return gli_focuswin != nullptr &&
        (gli_focuswin->line_request || gli_focuswin->line_request_uni) &&
        (!gli_focuswin->more_request || scrolled_back);
}

// Go back to the prompt if an earlier page is showing, since keys would
// otherwise only scroll.
void return_to_prompt()
{
    if (gli_focuswin->type == wintype_TextBuffer && gli_focuswin->winbuffer()->scrollpos != 0) {
        press(keycode_End);
    }
    scrolled_back = false;
}

void type(const std::vector<glui32> &text)
{
    for (auto c : text) {
        press(c);
    }
}

// Replace whatever was typed with a command, and run it. This only makes sense
// at a prompt; otherwise each letter would answer a "press a key" request.
void command(const std::string &text)
{
    if (wants_command()) {
        return_to_prompt();
        press(keycode_Escape);
        type({text.begin(), text.end()});
        press(keycode_Return);
    }
}

// Add a word to the command being typed.
void add_word(const std::vector<glui32> &word)
{
    if (word.empty() || !wants_command()) {
        return;
    }

    return_to_prompt();
    if (gli_focuswin->type == wintype_TextBuffer) {
        const auto *dwin = gli_focuswin->winbuffer();
        if (dwin->incurs > dwin->infence && dwin->chars[dwin->incurs - 1] != ' ') {
            press(' ');
        }
    }
    type(word);
}

bool is_letter(glui32 c)
{
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
        // Everything past Latin-1's symbols, except general punctuation and
        // Glk's special keys.
        (c >= 0xc0 && c <= 0x10ffff && c != 0xd7 && c != 0xf7 && (c < 0x2000 || c > 0x206f));
}

// Selections run from space to space. Reduce that to a word as it'd be typed:
// without surrounding punctuation, in lower case, and with plain apostrophes.
std::vector<glui32> clean_word(const std::vector<glui32> &text)
{
    std::vector<glui32> best, word;

    auto finish = [&best, &word] {
        while (!word.empty() && !is_letter(word.back())) {
            word.pop_back();
        }
        if (word.size() > best.size()) {
            best = word;
        }
        word.clear();
    };

    for (auto c : text) {
        if (c == 0x2019) {
            c = '\'';
        }
        if ((c >= 'A' && c <= 'Z') || (c >= 0xc0 && c <= 0xde && c != 0xd7)) {
            c += 0x20;
        }

        if (is_letter(c)) {
            word.push_back(c);
        } else if (c == '\'' || c == '-') {
            // Part of a word, but not at its start.
            if (!word.empty()) {
                word.push_back(c);
            }
        } else {
            // Words joined by a dash or slash: keep the longest.
            finish();
        }
    }
    finish();

    return best;
}

// Selections only register in the middle half of a line, so move to the middle
// of the line that was touched.
int line_middle(int x, int y)
{
    for (window_t *win = gli_window_iterate_treeorder(nullptr); win != nullptr; win = gli_window_iterate_treeorder(win)) {
        int top = win->bbox.y0 + gli_tmarginy;
        if (win->type == wintype_TextBuffer && x >= win->bbox.x0 && x < win->bbox.x1 && y >= top && y < win->bbox.y1) {
            return top + (y - top) / gli_leading * gli_leading + gli_leading / 2;
        }
    }
    return y;
}

// A key on the keyboard, as opposed to one that turns pages.
void enter(glui32 key)
{
    if (wants_command()) {
        bool space = space_pending && is_letter(key);
        return_to_prompt();
        if (space) {
            press(' ');
        }
    }
    press(key);
}

std::vector<glui32> word_at(int x, int y)
{
    std::vector<glui32> word;

    y = line_middle(x, y);

    // A finger isn't precise: if this is a space, try to either side.
    for (int dx : {0, -gli_leading / 4, gli_leading / 4}) {
        captured.clear();
        capturing = true;
        gli_click_selection(x + dx, y, SelectionGranularity::Word);
        capturing = false;

        word = clean_word(captured);
        if (!word.empty()) {
            break;
        }
    }

    gli_clear_selection();
    gli_copyselect = false;
    refresh_needed = true;

    return word;
}

// Add a row of buttons. Widths are relative to each other.
struct Key {
    std::string label;
    double width;
    std::function<void()> action;
    bool immediate = false;
    bool selected = false;
    bool repeat = false;
};

void add_row(int row, const std::vector<Key> &keys)
{
    double total = 0;
    for (const auto &key : keys) {
        total += key.width;
    }

    int h = key_height();
    int y = text_height() + row * h;
    double x = 0;
    for (const auto &key : keys) {
        int x0 = x * ScreenWidth() / total;
        x += key.width;
        int x1 = x * ScreenWidth() / total;
        buttons.push_back({x0, y, x1 - x0, h, key.label, key.action, key.immediate, key.selected, key.repeat});
    }
}

Key letter(char c)
{
    std::string label(1, c);
    return {label, 1, [c] {
        enter(static_cast<unsigned char>(c));
        if (shifted) {
            shifted = false;
            set_panel(Panel::Letters);
        }
    }, false};
}

// A key that runs a command.
Key command_key(const std::string &label, const std::string &text)
{
    return {label, 1, [text] { command(text); }, true};
}

std::vector<Key> letters(const std::string &chars)
{
    std::vector<Key> keys;
    for (char c : chars) {
        keys.push_back(letter(shifted && c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c));
    }
    return keys;
}

// The row at the top of every keyboard, to switch between them.
void layout_tabs()
{
    auto tab = [](const char *label, Panel target) {
        return Key{label, 1, [target] { set_panel(target); }, false, panel == target};
    };

    add_row(0, {tab("abc", Panel::Letters), tab("words", Panel::Words), tab("compass", Panel::Compass),
                tab("123", Panel::Symbols), tab("hide", Panel::Hidden), tab("quit", Panel::Quit)});
}

const Key BACKSPACE = {"Del", 1.5, [] { enter(keycode_Delete); }, false, false, true};
const Key ENTER = {"Enter", 2, [] { enter(keycode_Return); }};

void layout_letters()
{
    add_row(1, letters("qwertyuiop"));

    auto row = letters("asdfghjkl");
    row.push_back(BACKSPACE);
    add_row(2, row);

    row = letters("zxcvbnm,.");
    row.insert(row.begin(), {shifted ? "SHIFT" : "Shift", 1.5, [] {
        shifted = !shifted;
        set_panel(Panel::Letters);
    }});
    add_row(3, row);

    add_row(4, {{"Up", 1.2, [] { press(keycode_Up); }}, {"Down", 1.2, [] { press(keycode_Down); }},
                {"space", 5, [] { enter(' '); }}, ENTER});
}

void layout_symbols()
{
    add_row(1, letters("1234567890"));

    auto row = letters("-/:;()&\"'");
    row.push_back(BACKSPACE);
    add_row(2, row);

    add_row(3, letters("?!#%*+=<>@,."));
    add_row(4, {{"Esc", 1.2, [] { press(keycode_Escape); }}, {"Tab", 1.2, [] { press(keycode_Tab); }},
                {"Left", 1.2, [] { press(keycode_Left); }}, {"Right", 1.2, [] { press(keycode_Right); }},
                {"space", 2.6, [] { enter(' '); }}, ENTER});
}

// Common words, to combine with words selected from the text.
void layout_words()
{
    auto row = [](const std::vector<std::string> &words) {
        std::vector<Key> keys;
        for (const auto &word : words) {
            keys.push_back({word, 1, [word] {
                add_word({word.begin(), word.end()});
                space_pending = true;
            }});
        }
        return keys;
    };

    add_row(1, row({"examine", "take", "drop", "open", "close", "read"}));
    add_row(2, row({"push", "pull", "turn", "unlock", "wear", "search"}));
    add_row(3, row({"put", "give", "show", "ask", "talk to", "all"}));

    auto last = row({"in", "on", "with", "to", "about"});
    last.push_back({"Del", 1, [] { enter(keycode_DeleteWordLeft); }, false, false, true});
    last.push_back({"Enter", 1.6, [] { enter(keycode_Return); }});
    add_row(4, last);
}

void layout_compass()
{
    add_row(1, {command_key("NW", "northwest"), command_key("N", "north"), command_key("NE", "northeast"),
                command_key("up", "up"), command_key("look", "look"), command_key("undo", "undo")});
    add_row(2, {command_key("W", "west"), {"", 1, [] {}}, command_key("E", "east"),
                command_key("down", "down"), command_key("inventory", "inventory"), command_key("save", "save")});
    add_row(3, {command_key("SW", "southwest"), command_key("S", "south"), command_key("SE", "southeast"),
                command_key("in", "in"), command_key("wait", "wait"), command_key("restore", "restore")});
    add_row(4, {command_key("yes", "yes"), command_key("no", "no"), command_key("again", "again"),
                command_key("out", "out"), {"Del", 1, [] { enter(keycode_DeleteWordLeft); }, false, false, true},
                {"Enter", 1, [] { enter(keycode_Return); }}});
}

std::string slot_label(int i)
{
    struct stat st;
    if (stat(slot_paths[i].c_str(), &st) != 0) {
        return Format("{}: empty", i + 1);
    }

    char date[32];
    std::strftime(date, sizeof date, "%d %b %H:%M", std::localtime(&st.st_mtime));
    return Format("{}: {}", i + 1, date);
}

void layout_slots()
{
    for (int row = 0; row < SLOTS / 2; row++) {
        std::vector<Key> keys;
        for (int i = row * 2; i < row * 2 + 2; i++) {
            keys.push_back({slot_label(i), 1, [i] {
                // An empty slot can't be loaded.
                if (slot_saving || access(slot_paths[i].c_str(), F_OK) == 0) {
                    slot_choice = slot_paths[i];
                    slot_done = true;
                }
            }});
        }
        add_row(row, keys);
    }
    add_row(SLOTS / 2, {{slot_title + " - tap here to cancel", 1, [] { slot_done = true; }}});
}

void draw_panel()
{
    buttons.clear();

    switch (panel) {
    case Panel::Letters:
        layout_tabs();
        layout_letters();
        break;
    case Panel::Words:
        layout_tabs();
        layout_words();
        break;
    case Panel::Compass:
        layout_tabs();
        layout_compass();
        break;
    case Panel::Symbols:
        layout_tabs();
        layout_symbols();
        break;
    case Panel::Hidden:
        buttons.push_back({0, text_height(), ScreenWidth(), panel_height(), "Show keyboard", [] { set_panel(keyboard); }, false, false, false});
        break;
    case Panel::Quit:
        add_row(1, {{"Quit the game? Unsaved progress will be lost.", 1, [] {}}});
        add_row(3, {{"Quit", 1, [] { quitting = true; }}, {"Keep playing", 1, [] { set_panel(keyboard); }}});
        break;
    case Panel::Slots:
        layout_slots();
        break;
    }

    FillArea(0, text_height(), ScreenWidth(), panel_height(), WHITE);
    FillArea(0, text_height(), ScreenWidth(), 2, BLACK);

    for (const auto &button : buttons) {
        if (button.label.empty()) {
            continue;
        }
        if (button.immediate || button.selected) {
            FillArea(button.x + 2, button.y + 4, button.w - 4, button.h - 6, button.selected ? BLACK : 0xdddddd);
        }
        DrawRect(button.x + 2, button.y + 4, button.w - 4, button.h - 6, LGRAY);

        // Single characters and compass points are easy to read at a large size.
        bool large = button.label.size() == 1 || (button.label.size() == 2 && button.label[1] < 'a');
        SetFont(large ? key_font : small_font, button.selected ? WHITE : BLACK);
        DrawTextRect(button.x + 2, button.y + 4, button.w - 4, button.h - 6, button.label.c_str(), ALIGN_CENTER | VALIGN_MIDDLE);
    }
}

void put_gray(const icanvas *canvas, int x, int y, unsigned char gray)
{
    unsigned char *row = canvas->addr + y * canvas->scanline;

    switch (canvas->depth) {
    case 8:
        row[x] = gray;
        break;
    case 24:
        std::memset(row + x * 3, gray, 3);
        break;
    case 32:
        std::memset(row + x * 4, gray, 3);
        row[x * 4 + 3] = 0xff;
        break;
    default:
        DrawPixel(x, y, gray * 0x010101);
        break;
    }
}

// Copy what changed in Gargoyle's image to the screen.
void blit()
{
    const int w = gli_image_rgb.width();
    const int h = std::min(gli_image_rgb.height(), text_height());
    const icanvas *canvas = GetCanvas();

    if (canvas == nullptr || canvas->addr == nullptr || w > canvas->width || h > canvas->height) {
        return;
    }

    if (shadow.empty() || shadow_w != w || shadow_h != h) {
        shadow.assign(static_cast<std::size_t>(w) * h, 0xff);
        shadow_w = w;
        shadow_h = h;
        full_update_needed = true;
        FillArea(0, 0, w, h, WHITE);
    }

    int x0 = w, y0 = h, x1 = -1, y1 = -1;

    for (int y = 0; y < h; y++) {
        const unsigned char *src = gli_image_rgb.data() + y * gli_image_rgb.stride();
        unsigned char *old = &shadow[static_cast<std::size_t>(y) * w];
        for (int x = 0; x < w; x++, src += 3) {
            unsigned char gray = (src[0] * 77 + src[1] * 151 + src[2] * 28) >> 8;
            if (gray != old[x]) {
                old[x] = gray;
                put_gray(canvas, x, y, gray);
                x0 = std::min(x0, x);
                x1 = std::max(x1, x);
                y0 = std::min(y0, y);
                y1 = y;
            }
        }
    }

    if (full_update_needed || partial_updates >= FULL_UPDATE_INTERVAL) {
        FullUpdate();
        full_update_needed = false;
        partial_updates = 0;
    } else if (x1 >= 0) {
        // Typing changes a single line: favor speed there, and quality
        // when there's something new to read.
        if (y1 - y0 < gli_leading * 2) {
            DynamicUpdate(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
        } else {
            PartialUpdate(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
            partial_updates++;
        }
    }
}

void refresh()
{
    if (!gli_drawselect || gli_force_redraw) {
        gli_windows_redraw();
    } else {
        gli_drawselect = false;
    }

    if (gli_focuswin == nullptr || !gli_focuswin->more_request) {
        scrolled_back = false;
    }

    refresh_needed = false;
    if (restore_path.empty()) {
        blit();
    }
}

void end_restore()
{
    restore_path.clear();
    refresh_needed = true;
}

// Take the next step of loading a game at startup. Returns whether it did
// something, in which case there might be a new Glk event.
bool restore_step()
{
    if (restore_path.empty()) {
        return false;
    }

    // Give up if the game doesn't understand, or isn't getting anywhere.
    if (gli_focuswin == nullptr || ++restore_steps > 50 || (restore_entered && wants_command())) {
        end_restore();
    } else if (wants_command()) {
        restore_entered = true;
        command("restore");
    } else {
        page_down();
    }

    return true;
}

bool wants_mouse()
{
    for (window_t *win = gli_window_iterate_treeorder(nullptr); win != nullptr; win = gli_window_iterate_treeorder(win)) {
        if (win->mouse_request) {
            return true;
        }
    }
    return false;
}

// Is this a place where touching means something for the story?
bool in_text(int y)
{
    return panel != Panel::Slots && panel != Panel::Quit && y < text_height();
}

void tap(int x, int y)
{
    for (const auto &button : buttons) {
        if (x >= button.x && x < button.x + button.w && y >= button.y && y < button.y + button.h) {
            // The action may rebuild the list of buttons.
            auto action = button.action;
            action();
            return;
        }
    }

    if (!in_text(y)) {
        return;
    }

    if (wants_mouse() || gli_get_hyperlink(x, y) != 0) {
        gli_input_handle_click(x, y, 1);
        gli_copyselect = false;
        refresh_needed = true;
    } else if (x < ScreenWidth() / 3) {
        page_up();
    } else {
        page_down();
    }
}

// Returns whether the touch was used, i.e. shouldn't count as a tap as well.
bool long_tap(int x, int y)
{
    if (!in_text(y) || !wants_command()) {
        return false;
    }

    add_word(word_at(x, y));
    return true;
}

void repeat_key()
{
    if (repeat_action && ++repeats <= REPEAT_MAX) {
        repeat_action();
        SetHardTimer(REPEAT_TIMER_NAME, repeat_key, REPEAT_INTERVAL);
    }
}

void stop_repeating()
{
    if (repeat_action) {
        repeat_action = nullptr;
        ClearTimerByName(REPEAT_TIMER_NAME);
    }
}

// Keys react to the start of a touch, so that it doesn't matter if the finger
// slides off. Other panels wait for the end: "Quit" returns to the game picker,
// which shouldn't see half of a touch.
bool touch_key(int x, int y)
{
    if (panel != Panel::Letters && panel != Panel::Words && panel != Panel::Compass && panel != Panel::Symbols) {
        return false;
    }

    for (const auto &button : buttons) {
        if (x >= button.x && x < button.x + button.w && y >= button.y && y < button.y + button.h) {
            // The action may rebuild the list of buttons.
            auto action = button.action;
            if (button.repeat) {
                repeat_action = action;
                repeats = 0;
                SetHardTimer(REPEAT_TIMER_NAME, repeat_key, REPEAT_DELAY);
            }
            action();
            return true;
        }
    }
    return false;
}

int handler(int type, int par1, int par2)
{
    switch (type) {
    case EVT_SHOW:
        draw_panel();
        shadow.clear();
        full_update_needed = true;
        refresh_needed = true;
        return 0;

    case EVT_POINTERDOWN:
        stop_repeating();
        touch_start = Clock::now();
        touch_handled = touch_key(par1, par2);
        return 1;

    case EVT_POINTERCANCEL:
        stop_repeating();
        touch_handled = true;
        return 0;

    case EVT_POINTERLONG:
        if (!touch_handled) {
            touch_handled = long_tap(par1, par2);
        }
        return 1;

    case EVT_POINTERUP:
        stop_repeating();
        if (!touch_handled && Clock::now() - touch_start >= LONG_TAP) {
            touch_handled = long_tap(par1, par2);
        }
        if (!touch_handled) {
            tap(par1, par2);
        }
        touch_handled = true;
        return 1;

    case EVT_KEYPRESS:
        switch (par1) {
        case IV_KEY_PREV:
        case IV_KEY_PREV2:
            if (panel != Panel::Slots) {
                page_up();
            }
            return 1;
        case IV_KEY_NEXT:
        case IV_KEY_NEXT2:
            if (panel != Panel::Slots) {
                page_down();
            }
            return 1;
        case IV_KEY_MENU:
        case IV_KEY_BACK:
            if (panel != Panel::Slots) {
                set_panel(panel == Panel::Quit ? keyboard : Panel::Quit);
            }
            return 1;
        default:
            return 0;
        }

    case EVT_EXIT:
        quitting = true;
        return 0;

    default:
        return 0;
    }
}

void process_events()
{
    ProcessEventLoop();
    if (quitting) {
        gli_exit(0);
    }
}

// This exists only to wake up ProcessEventLoop().
void timer_fired()
{
}

bool timed_out()
{
    return timer_ms != 0 && Clock::now() >= timer_deadline;
}

void arm_timer()
{
    timer_deadline = Clock::now() + std::chrono::milliseconds(timer_ms);
    SetHardTimer(TIMER_NAME, timer_fired, std::min<glui32>(timer_ms, std::numeric_limits<int>::max()));
}

std::string choose_slot(const std::string &title, FileFilter filter, bool saving)
{
    static const std::unordered_map<FileFilter, std::string> extensions = {
        {FileFilter::Save, "glksave"},
        {FileFilter::Text, "txt"},
        {FileFilter::Data, "glkdata"},
    };

    const char *env = std::getenv("GARGLK_SAVE_DIR");
    std::filesystem::path dir = env != nullptr ? env : garglk::windatadir() + "/saves";
    std::string game = "game";
    if (gli_workfile.has_value()) {
        game = std::filesystem::path(*gli_workfile).stem().string();
    }

    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) {
        garglk::winwarning("Saving", Format("Unable to create {}: {}", dir.string(), ec.message()));
        return "";
    }

    slot_paths.clear();
    for (int i = 1; i <= SLOTS; i++) {
        slot_paths.push_back((dir / Format("{}-{}.{}", game, i, extensions.at(filter))).string());
    }
    slot_title = title;
    slot_saving = saving;
    slot_choice.reset();
    slot_done = false;

    refresh();
    set_panel(Panel::Slots);
    while (!slot_done) {
        if (refresh_needed) {
            refresh();
        }
        process_events();
    }
    set_panel(keyboard);

    return slot_choice.value_or("");
}

void show_message(const std::string &title, const std::string &msg)
{
    int margin = ScreenWidth() / 12;
    int h = ScreenHeight() / 3;

    FillArea(margin, margin, ScreenWidth() - margin * 2, h, WHITE);
    DrawRect(margin, margin, ScreenWidth() - margin * 2, h, BLACK);
    SetFont(small_font, BLACK);
    DrawTextRect(margin * 3 / 2, margin * 3 / 2, ScreenWidth() - margin * 3, h - margin, (title + "\n\n" + msg).c_str(), ALIGN_LEFT | VALIGN_TOP);
    FullUpdate();
    sleep(5);

    shadow.clear();
    full_update_needed = true;
    refresh_needed = true;
}

std::string executable_dir()
{
    std::error_code ec;
    auto exe = std::filesystem::read_symlink("/proc/self/exe", ec);
    return ec ? "." : exe.parent_path().string();
}

}

void glk_request_timer_events(glui32 ms)
{
    timer_ms = ms;
    if (ms == 0) {
        ClearTimerByName(TIMER_NAME);
    } else {
        arm_timer();
    }
}

void gli_notification_waiting()
{
}

void garglk::winabort(const std::string &msg)
{
    std::cerr << "fatal: " << msg << std::endl;
    show_message("Error", msg);
    gli_exit(EXIT_FAILURE);
}

void garglk::winwarning(const std::string &title, const std::string &msg)
{
    std::cerr << "warning: " << msg << std::endl;
    show_message(title, msg);
}

void winexit()
{
    gli_exit(0);
}

std::string garglk::winopenfile(const char *prompt, FileFilter filter)
{
    if (filter == FileFilter::Save && !restore_path.empty()) {
        auto path = restore_path;
        end_restore();
        return path;
    }
    return choose_slot(Format("Open: {}", prompt), filter, false);
}

std::string garglk::winsavefile(const char *prompt, FileFilter filter)
{
    return choose_slot(Format("Save: {}", prompt), filter, true);
}

void winclipstore(const std::vector<glui32> &text)
{
    if (capturing) {
        captured = text;
    }
}

void gli_edit_config()
{
}

void wininit()
{
    OpenScreen();
    SetPanelType(PANEL_DISABLED);

    key_font = OpenFont(DEFAULTFONT, ScreenHeight() / 36, 1);
    small_font = OpenFont(DEFAULTFONT, ScreenHeight() / 50, 1);

    const char *restore = std::getenv("GARGLK_RESTORE");
    if (restore != nullptr) {
        restore_path = restore;
    }

    PrepareForLoop(handler);
}

void winopen()
{
    ClearScreen();
    draw_panel();
    gli_windows_size_change(ScreenWidth(), text_height(), false);
    window_open = true;
}

void wintitle()
{
}

void winrepaint(int, int, int, int)
{
    refresh_needed = true;
}

bool windark()
{
    return false;
}

std::optional<std::string> garglk::winfontpath(const std::string &filename)
{
    return Format("{}/{}", garglk::windatadir(), filename);
}

// Everything is installed in a single directory.
std::string garglk::windatadir()
{
    static const std::string dir = executable_dir();
    return dir;
}

std::vector<std::string> garglk::winthemedirs()
{
    return {garglk::windatadir() + "/themes"};
}

std::optional<std::string> garglk::winlegacythemedir()
{
    return std::nullopt;
}

std::optional<std::string> garglk::winappdir()
{
    return garglk::windatadir();
}

bool garglk::winisfullscreen()
{
    return true;
}

void gli_select(event_t *event, bool polled)
{
    gli_event_clearevent(event);

    // IsAnyEvents() doesn't wait, so this is safe even when polling.
    while (IsAnyEvents() != 0) {
        process_events();
    }

    gli_dispatch_event(event, polled);

    if (refresh_needed) {
        refresh();
    }

    if (!polled) {
        while (event->type == evtype_None && !timed_out()) {
            if (refresh_needed) {
                refresh();
            }

            if (!restore_step()) {
                process_events();
            }
            gli_dispatch_event(event, polled);
        }
    }

    if (event->type == evtype_None && timed_out()) {
        gli_event_store(evtype_Timer, nullptr, 0, 0);
        gli_dispatch_event(event, polled);
        arm_timer();
    }
}

void garglk::show_game_info(const garglk::GameInfo &, bool)
{
}

// PocketBook (InkView) game picker and launcher.
//
// This file is part of Gargoyle.
//
// Gargoyle is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.

// gargoyle --pick ROOT DIR OUT   choose a game, starting in DIR and staying within
//                                ROOT; write its path to OUT, and on the next line
//                                the saved game to continue from, if any
// gargoyle STORY                 replace this process with STORY's interpreter
//
// These are separate runs (see gargoyle.app) so that a process never has to
// give up the InkView screen to another one while it's still running.

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <set>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <sys/stat.h>
#include <unistd.h>

#include <inkview.h>

#include "format.h"

#include "glk.h"
#include "garglk.h"
#include "launcher.h"

namespace {

const std::set<std::string> game_extensions = {
    ".taf", ".dat", ".agx", ".d$$", ".acd", ".a3c", ".ulx", ".blb", ".blorb", ".glb", ".gblorb",
    ".hex", ".jacl", ".j2", ".l9", ".sna", ".mag", ".gam", ".t3", ".z1", ".z2", ".z3", ".z4",
    ".z5", ".z6", ".z7", ".z8", ".zlb", ".zblorb", ".saga", ".plus", ".tay",
};

// This many save slots are offered by sysinkview.cpp.
constexpr int SLOTS = 8;

struct Item {
    std::string label;
    bool bold;
    std::function<void()> action;
};

std::filesystem::path root, dir, out_path;
std::string title, message;
std::vector<Item> items;
std::size_t page = 0;
bool choosing_save = false;
ifont *title_font, *bold_font, *font;

std::string message_path()
{
    return garglk::windatadir() + "/launch-error.txt";
}

int row_height() { return ScreenHeight() / 14; }
int list_top() { return row_height() * 2; }
std::size_t rows() { return 10; }
std::size_t pages() { return std::max<std::size_t>(1, (items.size() + rows() - 1) / rows()); }

void draw();
void browse(const std::filesystem::path &path);

std::string display_name(const std::filesystem::path &path)
{
    auto name = path.string();
    std::replace(name.begin(), name.end(), '_', ' ');
    return name;
}

void start(const std::filesystem::path &game, const std::string &save)
{
    std::ofstream(out_path) << game.string() << '\n' << save << '\n';
    // Start here next time.
    std::ofstream(garglk::windatadir() + "/games-folder.txt") << dir.string() << '\n';
    CloseApp();
}

// The names match those made by choose_slot() in sysinkview.cpp.
std::vector<std::pair<std::time_t, std::string>> find_saves(const std::filesystem::path &game)
{
    const char *env = std::getenv("GARGLK_SAVE_DIR");
    std::string save_dir = env != nullptr ? env : garglk::windatadir() + "/saves";

    std::vector<std::pair<std::time_t, std::string>> saves;
    for (int i = 1; i <= SLOTS; i++) {
        auto path = Format("{}/{}-{}.glksave", save_dir, game.stem().string(), i);
        struct stat st;
        if (stat(path.c_str(), &st) == 0) {
            saves.emplace_back(st.st_mtime, path);
        }
    }
    std::sort(saves.rbegin(), saves.rend()); // newest first
    return saves;
}

void choose_save(const std::filesystem::path &game)
{
    auto saves = find_saves(game);
    if (saves.empty()) {
        start(game, "");
        return;
    }

    choosing_save = true;
    title = display_name(game.stem());
    page = 0;
    items.clear();
    for (const auto &[time, path] : saves) {
        char date[64];
        std::strftime(date, sizeof date, "%d %b %Y, %H:%M", std::localtime(&time));
        auto stem = std::filesystem::path(path).stem().string();
        items.push_back({Format("Continue from slot {}: {}", stem.substr(stem.rfind('-') + 1), date), false,
                [game, path = path] { start(game, path); }});
    }
    items.push_back({"Start from the beginning", false, [game] { start(game, ""); }});
    draw();
}

void browse(const std::filesystem::path &path)
{
    std::vector<std::filesystem::path> folders, games;
    std::error_code ec;

    for (std::filesystem::directory_iterator it(path, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code type_ec;
        auto name = it->path().filename().string();
        if (it->is_directory(type_ec)) {
            // These are PocketBook's own, and Windows'.
            if (name[0] != '.' && name != "system" && name != "applications" && name != "System Volume Information") {
                folders.push_back(it->path());
            }
        } else if (game_extensions.count(garglk::downcase(it->path().extension().string())) != 0) {
            games.push_back(it->path());
        }
    }

    auto by_name = [](const auto &a, const auto &b) {
        return garglk::downcase(a.filename().string()) < garglk::downcase(b.filename().string());
    };
    std::sort(folders.begin(), folders.end(), by_name);
    std::sort(games.begin(), games.end(), by_name);

    dir = path;
    choosing_save = false;
    title = path == root ? "Interactive fiction" : display_name(path.filename());
    page = 0;
    items.clear();
    if (path != root) {
        items.push_back({"..  (back to " + (path.parent_path() == root ? "main folder" : display_name(path.parent_path().filename())) + ")",
                true, [path] { browse(path.parent_path()); draw(); }});
    }
    for (const auto &folder : folders) {
        items.push_back({display_name(folder.filename()) + " /", true, [folder] { browse(folder); draw(); }});
    }
    for (const auto &game : games) {
        items.push_back({display_name(game.stem()), false, [game] { choose_save(game); }});
    }
    if (games.empty()) {
        items.push_back({"(no games here)", false, [] {}});
    }
}

void draw()
{
    const int w = ScreenWidth(), margin = w / 20, rh = row_height();

    ClearScreen();
    SetFont(title_font, BLACK);
    DrawTextRect(margin, 0, w - margin * 2, rh * 2, message.empty() ? title.c_str() : "Problem", ALIGN_LEFT | VALIGN_MIDDLE);
    FillArea(margin, list_top() - 2, w - margin * 2, 2, BLACK);

    if (!message.empty()) {
        SetFont(font, BLACK);
        DrawTextRect(margin, list_top() + rh, w - margin * 2, rh * 6, message.c_str(), ALIGN_LEFT | VALIGN_TOP);
    } else {
        for (std::size_t i = 0; i < rows() && page * rows() + i < items.size(); i++) {
            const auto &item = items[page * rows() + i];
            int y = list_top() + i * rh;
            SetFont(item.bold ? bold_font : font, BLACK);
            DrawTextRect(margin, y, w - margin * 2, rh, item.label.c_str(), ALIGN_LEFT | VALIGN_MIDDLE);
            FillArea(margin, y + rh - 1, w - margin * 2, 1, LGRAY);
        }
    }

    const int y = ScreenHeight() - rh * 3 / 2;
    std::vector<std::string> labels = {"", "OK", "", ""};
    if (message.empty()) {
        labels = {page > 0 ? "Previous" : "", pages() > 1 ? Format("{} / {}", page + 1, pages()) : "",
                  page + 1 < pages() ? "Next" : "", choosing_save ? "Back" : "Exit"};
    }
    SetFont(font, BLACK);
    for (std::size_t i = 0; i < labels.size(); i++) {
        DrawTextRect(w * i / labels.size(), y, w / labels.size(), rh, labels[i].c_str(), ALIGN_CENTER | VALIGN_MIDDLE);
    }
    FullUpdate();
}

void turn(int by)
{
    if (message.empty() && ((by < 0 && page > 0) || (by > 0 && page + 1 < pages()))) {
        page += by;
        draw();
    }
}

void back()
{
    if (choosing_save) {
        browse(dir);
        draw();
    } else {
        CloseApp();
    }
}

void tap(int x, int y)
{
    if (!message.empty()) {
        message.clear();
        draw();
    } else if (y >= ScreenHeight() - row_height() * 3 / 2) {
        switch (x * 4 / ScreenWidth()) {
        case 0: turn(-1); break;
        case 2: turn(1); break;
        case 3: back(); break;
        default: break;
        }
    } else if (y >= list_top()) {
        std::size_t row = (y - list_top()) / row_height();
        std::size_t i = page * rows() + row;
        if (row < rows() && i < items.size()) {
            // The action may rebuild the list.
            auto action = items[i].action;
            action();
        }
    }
}

int handler(int type, int par1, int par2)
{
    switch (type) {
    case EVT_INIT:
        SetPanelType(PANEL_DISABLED);
        title_font = OpenFont(DEFAULTFONTB, ScreenHeight() / 30, 1);
        bold_font = OpenFont(DEFAULTFONTB, ScreenHeight() / 40, 1);
        font = OpenFont(DEFAULTFONT, ScreenHeight() / 40, 1);
        return 0;
    case EVT_SHOW:
        draw();
        return 0;
    case EVT_POINTERUP:
        tap(par1, par2);
        return 1;
    case EVT_KEYPRESS:
        if (par1 == IV_KEY_PREV || par1 == IV_KEY_PREV2) {
            turn(-1);
            return 1;
        } else if (par1 == IV_KEY_NEXT || par1 == IV_KEY_NEXT2) {
            turn(1);
            return 1;
        } else if (par1 == IV_KEY_BACK) {
            back();
            return 1;
        }
        return 0;
    default:
        return 0;
    }
}

// Is path inside root, or root itself?
bool within_root(const std::filesystem::path &path)
{
    auto relative = path.lexically_relative(root);
    return !relative.empty() && *relative.begin() != "..";
}

}

// The launcher has no screen of its own, so leave this for the picker to show.
void garglk::winmsg(const std::string &msg)
{
    std::cerr << msg << std::endl;
    std::ofstream(message_path()) << msg;
}

bool garglk::winterp(const std::string &exe, const std::vector<std::string> &flags, const std::string &game)
{
    std::vector<std::string> args = {Format("{}/{}", garglk::windatadir(), exe)};
    args.insert(args.end(), flags.begin(), flags.end());
    args.push_back(game);

    std::vector<char *> argv;
    for (auto &arg : args) {
        argv.push_back(arg.data());
    }
    argv.push_back(nullptr);

    execv(argv[0], argv.data());
    garglk::winmsg(Format("The interpreter for this game ({}) is not installed.", exe));
    return false;
}

int main(int argc, char **argv)
{
    if (argc == 5 && std::string(argv[1]) == "--pick") {
        root = argv[2];
        std::filesystem::path start_dir = std::filesystem::path(argv[3]).lexically_normal();
        out_path = argv[4];

        std::ifstream f(message_path());
        message.assign(std::istreambuf_iterator<char>(f), {});
        std::error_code ec;
        std::filesystem::remove(message_path(), ec);

        browse(within_root(start_dir) && std::filesystem::is_directory(start_dir, ec) ? start_dir : root);
        InkViewMain(handler);
        return 0;
    }

    if (argc != 2) {
        std::cerr << "usage: gargoyle STORY | gargoyle --pick ROOT DIR OUT" << std::endl;
        return 1;
    }

    return garglk::rungame(argv[1]) ? 0 : 1;
}

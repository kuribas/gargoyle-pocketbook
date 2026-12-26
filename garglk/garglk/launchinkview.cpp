// PocketBook (InkView) game picker and launcher.
//
// This file is part of Gargoyle.
//
// Gargoyle is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.

// gargoyle --pick DIR OUT   show the games in DIR; write the chosen path to OUT
// gargoyle STORY            replace this process with STORY's interpreter
//
// These are separate runs (see gargoyle.app) so that a process never has to
// give up the InkView screen to another one while it's still running.

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <string>
#include <system_error>
#include <vector>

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

std::string games_dir, out_path, message;
std::vector<std::filesystem::path> games;
std::size_t page = 0;
ifont *title_font, *font;

std::string message_path()
{
    return garglk::windatadir() + "/launch-error.txt";
}

int row_height() { return ScreenHeight() / 14; }
int list_top() { return row_height() * 2; }
std::size_t rows() { return 10; }
std::size_t pages() { return std::max<std::size_t>(1, (games.size() + rows() - 1) / rows()); }

void find_games()
{
    std::error_code ec;
    std::filesystem::create_directories(games_dir, ec);
    for (std::filesystem::recursive_directory_iterator it(games_dir, std::filesystem::directory_options::skip_permission_denied, ec), end;
            !ec && it != end; it.increment(ec)) {
        std::error_code type_ec;
        if (it->is_regular_file(type_ec) && game_extensions.count(garglk::downcase(it->path().extension().string())) != 0) {
            games.push_back(it->path());
        }
    }
    std::sort(games.begin(), games.end(), [](const auto &a, const auto &b) {
        return garglk::downcase(a.filename().string()) < garglk::downcase(b.filename().string());
    });
}

void draw()
{
    const int w = ScreenWidth(), margin = w / 20, rh = row_height();

    ClearScreen();
    SetFont(title_font, BLACK);
    DrawTextRect(margin, 0, w - margin * 2, rh * 2, "Interactive Fiction", ALIGN_LEFT | VALIGN_MIDDLE);
    FillArea(margin, list_top() - 2, w - margin * 2, 2, BLACK);

    SetFont(font, BLACK);
    if (!message.empty() || games.empty()) {
        auto text = !message.empty() ? message : Format("No games found.\n\nCopy game files to {} over USB, then open Gargoyle again.", games_dir);
        DrawTextRect(margin, list_top() + rh, w - margin * 2, rh * 6, text.c_str(), ALIGN_LEFT | VALIGN_TOP);
    } else {
        for (std::size_t i = 0; i < rows() && page * rows() + i < games.size(); i++) {
            int y = list_top() + i * rh;
            auto name = games[page * rows() + i].stem().string();
            std::replace(name.begin(), name.end(), '_', ' ');
            DrawTextRect(margin, y, w - margin * 2, rh, name.c_str(), ALIGN_LEFT | VALIGN_MIDDLE);
            FillArea(margin, y + rh - 1, w - margin * 2, 1, LGRAY);
        }
    }

    const int y = ScreenHeight() - rh * 3 / 2;
    const std::vector<std::string> labels = {"Previous", message.empty() ? Format("{} / {}", page + 1, pages()) : "OK", "Next", "Exit"};
    for (std::size_t i = 0; i < labels.size(); i++) {
        DrawTextRect(w * i / labels.size(), y, w / labels.size(), rh, labels[i].c_str(), ALIGN_CENTER | VALIGN_MIDDLE);
    }
    FullUpdate();
}

void turn(int by)
{
    if ((by < 0 && page > 0) || (by > 0 && page + 1 < pages())) {
        page += by;
        draw();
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
        case 3: CloseApp(); break;
        default: break;
        }
    } else if (y >= list_top()) {
        std::size_t row = (y - list_top()) / row_height();
        std::size_t i = page * rows() + row;
        if (row < rows() && i < games.size()) {
            std::ofstream(out_path) << games[i].string();
            CloseApp();
        }
    }
}

int handler(int type, int par1, int par2)
{
    switch (type) {
    case EVT_INIT:
        SetPanelType(PANEL_DISABLED);
        title_font = OpenFont(DEFAULTFONTB, ScreenHeight() / 30, 1);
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
            CloseApp();
            return 1;
        }
        return 0;
    default:
        return 0;
    }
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
    if (argc == 4 && std::string(argv[1]) == "--pick") {
        games_dir = argv[2];
        out_path = argv[3];
        std::ifstream f(message_path());
        message.assign(std::istreambuf_iterator<char>(f), {});
        std::error_code ec;
        std::filesystem::remove(message_path(), ec);
        find_games();
        InkViewMain(handler);
        return 0;
    }

    if (argc != 2) {
        std::cerr << "usage: gargoyle STORY | gargoyle --pick DIR OUT" << std::endl;
        return 1;
    }

    return garglk::rungame(argv[1]) ? 0 : 1;
}

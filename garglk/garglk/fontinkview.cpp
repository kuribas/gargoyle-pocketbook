// Font lookup for PocketBook: fonts are found by file, not by family name.
//
// This file is part of Gargoyle.
//
// Gargoyle is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.

#include <string>

#include "glk.h"
#include "garglk.h"

// Returning false selects the bundled Gargoyle Serif and Gargoyle Mono. Other
// fonts can be set by path in garglk.ini, with "propr", "propi" and so on.
bool garglk::fontreplace(const std::string &, FontType)
{
    return false;
}

void fontload()
{
}

void fontunload()
{
}

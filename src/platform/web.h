/****************************************************************************

    AstroMenace
    Hardcore 3D space scroll-shooter with spaceship upgrade possibilities.
    Copyright (C) 2006-2025 Mikhail Kurinnoi, Viewizard


    AstroMenace is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    AstroMenace is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with AstroMenace. If not, see <https://www.gnu.org/licenses/>.


    Website: https://viewizard.com/
    Project: https://github.com/viewizard/astromenace
    E-mail: viewizard@viewizard.com

*****************************************************************************/

/*
Connection between the game and the page (see web/page.js), for the web build only.
*/

#ifndef PLATFORM_WEB_H
#define PLATFORM_WEB_H

#include "../core/base.h"

// NOTE switch to nested namespace definition (namespace A::B::C { ... }) (since C++17)
namespace viewizard {
namespace astromenace {

// Keep in sync with web/page.js.
enum class eWebLayout {
    MENU = 0,
    GAME = 1
};

// Tell the page what is on the screen now, so it could show proper touch controls.
void WebSetLayout(eWebLayout Layout);
// Tell the page, that game was closed by player.
void WebGameEnded();

// Restore configuration files from browser's storage. Should be called before configuration load.
void WebStorageLoad(const std::string &FileName);
// Copy configuration file to browser's storage.
void WebStorageSave(const std::string &FileName);

// Get (and reset) relative move, in the parts of screen size, from touch screen or locked mouse.
// Return false if nothing to move.
bool WebGetDrag(float &X, float &Y);

// Ask the page for text input (touch devices only, since we can't show keyboard).
void WebAskText(const std::string &CurrentText);
// Get (and reset) text provided by player, return false if we don't have new text.
bool WebGetText(std::string &Text);

} // astromenace namespace
} // viewizard namespace

#endif // PLATFORM_WEB_H

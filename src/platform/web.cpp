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

#ifdef __EMSCRIPTEN__

#include "../core/core.h"
#include "../config/config.h"
#include "platform.h"
#include "web.h"
#include "SDL2/SDL.h"
#include <emscripten.h>
#include <fstream>
#include <iterator>

// NOTE switch to nested namespace definition (namespace A::B::C { ... }) (since C++17)
namespace viewizard {
namespace astromenace {

namespace {

// Bits of touch buttons, keep in sync with web/touch.js.
enum eTouchButton : unsigned {
    TOUCH_UP = 1 << 0,
    TOUCH_DOWN = 1 << 1,
    TOUCH_LEFT = 1 << 2,
    TOUCH_RIGHT = 1 << 3,
    TOUCH_FIRE = 1 << 4,
    TOUCH_SECOND = 1 << 5,
    TOUCH_PAUSE = 1 << 6
};

unsigned TouchButtons{0};
// keys that were pressed by touch buttons, since player could change configuration
std::array<int, 7> TouchKeys{};
float DragX{0.0f};
float DragY{0.0f};
std::string NewText{};
bool NewTextReady{false};

int KeyForTouchButton(unsigned Button)
{
    switch (Button) {
    case TOUCH_UP:
        return GameConfig().KeyBoardUp;
    case TOUCH_DOWN:
        return GameConfig().KeyBoardDown;
    case TOUCH_LEFT:
        return GameConfig().KeyBoardLeft;
    case TOUCH_RIGHT:
        return GameConfig().KeyBoardRight;
    case TOUCH_FIRE:
        return GameConfig().KeyBoardPrimary;
    case TOUCH_SECOND:
        return GameConfig().KeyBoardSecondary;
    default:
        return SDLK_ESCAPE;
    }
}

} // unnamed namespace


/*
 * Tell the page what is on the screen now, so it could show proper touch controls.
 */
void WebSetLayout(eWebLayout Layout)
{
    static int CurrentLayout{-1};
    if (CurrentLayout == static_cast<int>(Layout)) {
        return;
    }
    CurrentLayout = static_cast<int>(Layout);
    DragX = 0.0f;
    DragY = 0.0f;
    EM_ASM({ Module["page"]["setLayout"]($0); }, CurrentLayout);
}

/*
 * Tell the page, that game was closed by player.
 */
void WebGameEnded()
{
    EM_ASM({ Module["page"]["gameEnded"](); });
}

/*
 * Restore configuration files from browser's storage. Should be called before configuration load.
 */
void WebStorageLoad(const std::string &FileName)
{
    char *Text = reinterpret_cast<char *>(EM_ASM_PTR({
        const text = Module["page"]["readStorage"](UTF8ToString($0));
        return text === null ? 0 : stringToNewUTF8(text);
    }, FileName.c_str()));
    if (!Text) {
        return;
    }

    std::ofstream File(GetConfigPath() + FileName);
    File << Text;
    free(Text);
}

/*
 * Copy configuration file to browser's storage.
 */
void WebStorageSave(const std::string &FileName)
{
    std::ifstream File(GetConfigPath() + FileName);
    if (File.fail()) {
        return;
    }
    // all our files are plain text files
    const std::string Text{std::istreambuf_iterator<char>(File), std::istreambuf_iterator<char>()};
    EM_ASM({
        Module["page"]["writeStorage"](UTF8ToString($0), UTF8ToString($1));
    }, FileName.c_str(), Text.c_str());
}

/*
 * Get (and reset) relative move, in the parts of screen size, from touch screen or locked mouse.
 */
bool WebGetDrag(float &X, float &Y)
{
    if (DragX == 0.0f && DragY == 0.0f) {
        return false;
    }
    X = DragX;
    Y = DragY;
    DragX = 0.0f;
    DragY = 0.0f;
    return true;
}

/*
 * Ask the page for text input (touch devices only, since we can't show keyboard).
 */
void WebAskText(const std::string &CurrentText)
{
    EM_ASM({ Module["page"]["askText"](UTF8ToString($0)); }, CurrentText.c_str());
}

/*
 * Get (and reset) text provided by player, return false if we don't have new text.
 */
bool WebGetText(std::string &Text)
{
    if (!NewTextReady) {
        return false;
    }
    NewTextReady = false;
    Text = NewText;
    return true;
}

/*
 * Functions, that are called by page.
 */
extern "C" {

EMSCRIPTEN_KEEPALIVE void Web_Touch(unsigned Buttons)
{
    for (unsigned i = 0; i < TouchKeys.size(); i++) {
        const unsigned Button = 1u << i;
        if ((Buttons & Button) == (TouchButtons & Button)) {
            continue;
        }
        if (Buttons & Button) {
            TouchKeys[i] = KeyForTouchButton(Button);
            vw_KeyStatusUpdate(TouchKeys[i], true);
        } else {
            vw_KeyStatusUpdate(TouchKeys[i], false);
        }
    }
    TouchButtons = Buttons;
}

EMSCRIPTEN_KEEPALIVE void Web_Drag(float X, float Y, int Mouse)
{
    if (!Mouse || GameConfig().MouseControl) {
        DragX += X;
        DragY += Y;
    }
}

EMSCRIPTEN_KEEPALIVE void Web_OpenGameMenu()
{
    vw_KeyStatusUpdate(SDLK_ESCAPE, true);
}

EMSCRIPTEN_KEEPALIVE void Web_SetText(const char *Text)
{
    NewText = Text;
    NewTextReady = true;
}

} // extern "C"

} // astromenace namespace
} // viewizard namespace

#endif // __EMSCRIPTEN__

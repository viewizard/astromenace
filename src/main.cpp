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

// TODO revised shutdown/release resources code (implement hooks with dependencies list on init?)

#include "core/core.h"
#include "config/config.h"
#include "build_config.h"
#include "ui/font.h"
#include "command.h"
#include "ui/cursor.h"
#include "ui/game_speed.h"
#include "assets/audio.h"
#include "gfx/shadow_map.h"
#include "platform/platform.h"
#include "object3d/object3d.h"
#include "utils/fs2vfs.h"
#include "assets/loading.h"
#include "game.h" // FIXME "game.h" should be replaced by individual headers
#include "SDL2/SDL.h"
#include <algorithm>
#include <chrono>
#include <string.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include "platform/web.h"
#endif // __EMSCRIPTEN__

// NOTE switch to nested namespace definition (namespace A::B::C { ... }) (since C++17)
namespace viewizard {
namespace astromenace {

namespace {

bool NeedQuitFromLoop{false};
bool NeedRecreateWindow{false};
bool NeedPause{false};
bool FirstStart{false};
bool NeedShowSystemCursor{false};
bool NeedBench{false};

#ifdef __EMSCRIPTEN__
// canvas size and device type, provided by page
sViewSize CanvasSize{1280, 720};
bool MobileDevice{false};
#endif // __EMSCRIPTEN__

} // unnamed namespace


/*
 * Quit from main loop.
 */
void QuitFromMainLoop()
{
    NeedQuitFromLoop = true;
}

/*
 * Recreate game's window.
 */
void RecreateGameWindow()
{
    NeedQuitFromLoop = true;
    NeedRecreateWindow = true;
}

/*
 * Initial setup on first start and video configuration check.
 */
static bool VideoConfig()
{
#ifdef __EMSCRIPTEN__
    // canvas size is under page control
    ChangeGameConfig().DisplayIndex = 0;
    ChangeGameConfig().Width = CanvasSize.Width;
    ChangeGameConfig().Height = CanvasSize.Height;
    ChangeGameConfig().Fullscreen = false;
    return true;
#endif // __EMSCRIPTEN__

    // prevent out of range index usage
    if (GameConfig().DisplayIndex) {
        int tmpDisplaysCount = SDL_GetNumVideoDisplays();
        if (tmpDisplaysCount >= 1) {
            if (GameConfig().DisplayIndex >= tmpDisplaysCount) {
                ChangeGameConfig().DisplayIndex = 0; // fallback to first display
            }
        } else {
            std::cerr << __func__ << "(): " << "SDL_GetNumVideoDisplays() failed: " << SDL_GetError() << "\n";
        }

        ChangeDisplayIndex(GameConfig().DisplayIndex);
    }

    // check both arrays (with corrected display index), we need at least one non empty array
    if (DetectFullscreenSize().empty() && DetectWindowSizeArray().empty()) {
        std::cerr << __func__ << "(): " << "display does not support any appropriate screen resolutions.\n";
        return false;
    }

    if (FirstStart) {
        if (!DetectFullscreenSize().empty()) {
            ChangeGameConfig().Width = DetectFullscreenSize().back().Width;
            ChangeGameConfig().Height = DetectFullscreenSize().back().Height;
            ChangeGameConfig().Fullscreen = true;
        } else { // we don't check DetectWindowSizeArray(), since we check it above
            ChangeGameConfig().Width = DetectWindowSizeArray().back().Width;
            ChangeGameConfig().Height = DetectWindowSizeArray().back().Height;
            ChangeGameConfig().Fullscreen = false;
        }
        return true;
    }

    // check config's mode, note, we need check only one array here, since we know,
    // if one is empty, second is not empty (we check this above)
    if (GameConfig().Fullscreen && DetectFullscreenSize().empty()) {
        ChangeGameConfig().Fullscreen = false;
    } else if (!GameConfig().Fullscreen && DetectWindowSizeArray().empty()) {
        ChangeGameConfig().Fullscreen = true;
    }

    // in case of Fullscreen we don't really care about saved Width and Height,
    // since we need current display size for sure
    if (GameConfig().Fullscreen) {
        ChangeGameConfig().Width = DetectFullscreenSize().back().Width;
        ChangeGameConfig().Height = DetectFullscreenSize().back().Height;
    } else if (std::find(DetectWindowSizeArray().cbegin(),
                         DetectWindowSizeArray().cend(),
                         sViewSize{GameConfig().Width, GameConfig().Height}) == DetectWindowSizeArray().cend()) {
        ChangeGameConfig().Width = DetectWindowSizeArray().back().Width;
        ChangeGameConfig().Height = DetectWindowSizeArray().back().Height;
    }

    return true;
}

/*
 * Check config settings and OpenGL capabilities.
 */
static bool CheckOpenGLCapabilities()
{
    // hardware must support multitextures (OpenGL 1.3)
    if (!vw_DevCaps().OpenGL_1_3_supported) {
        std::cerr << __func__ << "(): " << "The Multi Textures feature not supported by hardware\n";
#ifdef WIN32
        MessageBox(nullptr,
                   "OpenGL 1.3 required. Please, install the newest video drivers from your video card vendor.",
                   "AstroMenace",
                   MB_OK | MB_APPLMODAL | MB_ICONERROR);
#endif // WIN32
        return false;
    }

    bool UsePresets{FirstStart};
// use minimal (default) settings for ARM, since we can't detect real performance
#if defined(__arm__) || defined(__arm64__) || defined(__aarch64__)
    UsePresets = false;
#endif
#ifdef __EMSCRIPTEN__
    // we have shaders for sure (and don't have fixed-function lighting)
    ChangeGameConfig().UseGLSL120 = true;
    if (FirstStart && MobileDevice) {
        UsePresets = false;
        ChangeGameConfig().ShadowMap = 0;
        ChangeGameConfig().MSAA = 0;
        ChangeGameConfig().CSAA = 0;
        ChangeGameConfig().AnisotropyLevel = 1;
        ChangeGameConfig().MaxPointLights = 3;
        ChangeGameConfig().VisualEffectsQuality = 1; // inverted (0 - all effects, 2 - minimum effects)
    }
#endif // __EMSCRIPTEN__
    if (UsePresets) {
        if (vw_DevCaps().OpenGL_3_0_supported) {
            ChangeGameConfig().UseGLSL120 = true;
            ChangeGameConfig().ShadowMap = 1;
            ChangeGameConfig().MSAA = 2;
            ChangeGameConfig().CSAA = 2;
            ChangeGameConfig().AnisotropyLevel = vw_DevCaps().MaxAnisotropyLevel;
            ChangeGameConfig().MaxPointLights = 4;
            ChangeGameConfig().VisualEffectsQuality = 0; // inverted (0 - all effects, 2 - minimum effects)
        }
        if (vw_DevCaps().OpenGL_4_2_supported) {
            ChangeGameConfig().ShadowMap = 1;
            ChangeGameConfig().MSAA = 4;
            ChangeGameConfig().CSAA = 4;
            ChangeGameConfig().MaxPointLights = 6;
        }
    }

    // NOTE in future, use std::clamp (since C++17)
    if (GameConfig().AnisotropyLevel > vw_DevCaps().MaxAnisotropyLevel) {
        ChangeGameConfig().AnisotropyLevel = vw_DevCaps().MaxAnisotropyLevel;
    }
    if (GameConfig().AnisotropyLevel < 1) { // don't use "else-if" here, since MaxAnisotropyLevel could be 0 (not supported)
        ChangeGameConfig().AnisotropyLevel = 1;
    }

    // for shaders version 120, check OpenGL 2.0 and 2.1
    if (!vw_DevCaps().OpenGL_2_0_supported
        || !vw_DevCaps().OpenGL_2_1_supported) {
        ChangeGameConfig().UseGLSL120 = false;
    }

    // for shadowmap we need shaders (OpenGL 2.0 and 2.1) and fbo (OpenGL 3.0) support
    if (!vw_DevCaps().OpenGL_2_0_supported
        || !vw_DevCaps().OpenGL_2_1_supported
        || !vw_DevCaps().OpenGL_3_0_supported
        || vw_DevCaps().MaxTextureWidth < config::MAX_SHADOWMAP_SIZE) {
        ChangeGameConfig().ShadowMap = 0;
    }

    // check MSAA/CSAA mode from cofig
    bool FoundAAMode{false};
    for (auto &Sample : vw_DevCaps().MultisampleCoverageModes) {
        if (GameConfig().MSAA == Sample.ColorSamples && GameConfig().CSAA == Sample.CoverageSamples) {
            FoundAAMode = true;
            break;
        }
    }
    if (!FoundAAMode) {
        ChangeGameConfig().MSAA = 0;
        ChangeGameConfig().CSAA = 0;
    }

    SaveXMLConfigFile();
    return true;
}

/*
 * Log info about game's and lib's versions.
 */
static void LogGameAndLibsVersion()
{
    std::cout << "AstroMenace " << GAME_VERSION << "\n";
    std::cout << "VFS version " << GAME_VFS_BUILD << "\n\n";

    SDL_version compiled;
    SDL_version linked;
    SDL_VERSION(&compiled);
    // This function may be called safely at any time, even before SDL_Init().
    // https://wiki.libsdl.org/SDL_GetVersion
    SDL_GetVersion(&linked);
    std::cout << "Compiled against SDL version "
              << static_cast<int>(compiled.major) << "."
              << static_cast<int>(compiled.minor) << "."
              << static_cast<int>(compiled.patch)
              << "\n";
    std::cout << "Linking against SDL version "
              << static_cast<int>(linked.major) << "."
              << static_cast<int>(linked.minor) << "."
              << static_cast<int>(linked.patch)
              << "\n";
}

/*
 * Care about all system events.
 */
static void ProcessEvents()
{
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        switch (event.type) {
        case SDL_QUIT: // close window by ALT+F4 or click on window's 'close' button
            if (MenuStatus == eMenuStatus::GAME) {
                SetCurrentDialogBox(eDialogBox::QuitNoSave);
            } else {
                SetCurrentDialogBox(eDialogBox::QuitFromGame);
            }
            break;

        case SDL_MOUSEMOTION:
            vw_SetMousePos(event.motion.x, event.motion.y);
            // in case we have mouse movement, reset keyboard selected menu element
            CurrentKeyboardSelectMenuElement = 0;
            break;
        case SDL_MOUSEWHEEL:
            vw_ChangeWheelStatus(-event.wheel.y);
            break;
        case SDL_MOUSEBUTTONDOWN:
            vw_SetMouseButtonStatus(event.button.button, true);
            if (event.button.button == SDL_BUTTON_LEFT) {
                vw_SetMouseLeftClick(true);
            }
            if (event.button.button == SDL_BUTTON_RIGHT) {
                vw_SetMouseRightClick(true);
            }
            if (event.button.clicks == 2 && event.button.button == SDL_BUTTON_LEFT) { // double click
                vw_SetMouseLeftDoubleClick(true);
            }
#ifdef __EMSCRIPTEN__
            // both events for a quick tap could be already in the queue,
            // make sure, that we have at least one frame with pressed button
            return;
#endif // __EMSCRIPTEN__
            break;
        case SDL_MOUSEBUTTONUP:
            vw_SetMouseButtonStatus(event.button.button, false);
            if (event.button.button == SDL_BUTTON_LEFT) {
                vw_SetMouseLeftClick(false);
            }
            if (event.button.button == SDL_BUTTON_RIGHT) {
                vw_SetMouseRightClick(false);
            }
            if (event.button.clicks == 2 && event.button.button == SDL_BUTTON_LEFT) { // double click
                vw_SetMouseLeftDoubleClick(false);
            }
            break;

        case SDL_JOYBUTTONDOWN:
            // only events from opened joystick could be here, no checks are needed
            vw_SetMouseLeftClick(true);
            SetJoystickButton(event.jbutton.button, true);
            break;
        case SDL_JOYBUTTONUP:
            // only events from opened joystick could be here, no checks are needed
            vw_SetMouseLeftClick(false);
            SetJoystickButton(event.jbutton.button, false);
            break;
        case SDL_JOYDEVICEADDED:
        case SDL_JOYDEVICEREMOVED:
            JoystickInit(vw_GetTimeThread(0));
            break;

        case SDL_WINDOWEVENT:
            switch (event.window.event) {
            case SDL_WINDOWEVENT_FOCUS_LOST:
            case SDL_WINDOWEVENT_MINIMIZED:
                NeedPause = true;
                break;
            case SDL_WINDOWEVENT_FOCUS_GAINED:
            case SDL_WINDOWEVENT_RESTORED:
                NeedPause = false;
                break;
            }
            break;

        case SDL_KEYDOWN:
            vw_KeyStatusUpdate(event.key.keysym.sym, true);
            break;

        case SDL_KEYUP:
            vw_KeyStatusUpdate(event.key.keysym.sym, false);
            break;

        case SDL_TEXTINPUT:
            // convert utf8 to utf32, that we need for taping
            vw_SetCurrentUnicodeChar(event.text.text);
#ifndef NDEBUG
            std::cout << "TextInput, Unicode: " << event.text.text << "\n";
#endif // NDEBUG
            break;

        default:
            break;
        }
    }
}

/*
 * Benchmark, should be called before each frame.
 * Play the beginning of the second mission without player's actions. Since time step and random
 * numbers are fixed, we have the same frames each time.
 */
static void Bench()
{
    constexpr unsigned WarmUpFrames{60};
    constexpr unsigned Frames{450};
    constexpr uint32_t TimeStep{33};
    static unsigned Frame{0};
    static std::vector<float> FrameTimes{}; // ms
    static std::chrono::steady_clock::time_point LastTime{};

    if (!Frame) {
        vw_RandSeed(1);
        // don't touch player's profiles
        CurrentProfile = 0;
        CurrentMission = 1;
        ChangeGameConfig().Profile[CurrentProfile] = sPilotProfile{};
        ChangeGameConfig().Profile[CurrentProfile].EnemyWeaponPenalty = 3; // easy
        cCommand::GetInstance().Set(eCommand::SWITCH_FROM_MENU_TO_GAME);
        cCommand::GetInstance().Proceed();
    }

    auto CurrentTime = std::chrono::steady_clock::now();
    if (Frame > WarmUpFrames) {
        FrameTimes.emplace_back(std::chrono::duration<float, std::milli>(CurrentTime - LastTime).count());
    }
    LastTime = CurrentTime;
    Frame++;
    vw_FixedTimeStep(TimeStep);

    if (FrameTimes.size() < Frames) {
        return;
    }

    float Sum{0.0f};
    for (auto Time : FrameTimes) {
        Sum += Time;
    }
    std::sort(FrameTimes.begin(), FrameTimes.end());
    std::cout << "Benchmark: average " << Sum / Frames << " ms, 95th percentile "
              << FrameTimes[Frames * 95 / 100] << " ms, " << 1000.0f * Frames / Sum << " fps\n";
    NeedQuitFromLoop = true;
}

/*
 * One game's frame.
 */
static void Frame()
{
    if (NeedBench) {
        Bench();
    }
    JoystickEmulateMouseMovement(vw_GetTimeThread(0));
    Loop_Proc();
    AudioLoop();
}

/*
 * Turn off music and show game menu, so, player don't lose anything during pause.
 */
static void PrepareToPause()
{
    // turn off music
    if (vw_IsAnyMusicPlaying()) {
        vw_ReleaseAllMusic();
    }

    // pause, so, player don't lose anything
    if ((MenuStatus == eMenuStatus::GAME) && (GameContentTransp < 1.0f)) {
        NeedShowGameMenu = true;
        NeedHideGameMenu = false;
        GameContentTransp = 1.0f;
        cGameSpeed::GetInstance().SetThreadSpeed(0.0f);
        SetShowGameCursor(true);
    }
}

#ifndef __EMSCRIPTEN__
/*
 * Main loop.
 */
static void Loop()
{
    while (!NeedQuitFromLoop) {
        ProcessEvents();

        if (!NeedPause) {
            Frame();
        } else {
            PrepareToPause();
            vw_PauseTimeThreads();
            SDL_WaitEvent(nullptr);
            vw_ResumeTimeThreads();
        }
    }
}
#endif // __EMSCRIPTEN__

/*
 * Create game's window and OpenGL context.
 */
static bool OpenGameWindow()
{
    if (!vw_CreateWindow("AstroMenace", GameConfig().Width, GameConfig().Height,
                         GameConfig().Fullscreen, GameConfig().DisplayIndex)
        || !vw_CreateOpenGLContext(GameConfig().VSync)) {
        return false;
    }
    return true;
}

/*
 * Prepare all, that we need for assets loading.
 */
static void PrepareToLoadAssets()
{
    vw_InitOpenGLStuff(GameConfig().Width, GameConfig().Height, &ChangeGameConfig().MSAA, &ChangeGameConfig().CSAA);

    ConfigVirtualInternalResolution();

    GenerateFonts(); // should be called after vw_InitText() and InitFont()

    PlayMusicTheme(eMusicTheme::MENU, 4000, 4000);
}

/*
 * Start game from main menu. Should be called after assets loading.
 */
static void StartGame()
{
    // since during assets loading we may have an issue with shaders, check ShadowMap
    if (!GameConfig().UseGLSL120) {
        ChangeGameConfig().ShadowMap = 0;
    }
    // VisualEffectsQuality is inverted (0 - all effects, 2 - minimum effects)
    // should be called after assets loading (shaders loading and initialization)
    vw_InitParticleSystems(GameConfig().UseGLSL120, GameConfig().VisualEffectsQuality + 1.0f);
    if (GameConfig().UseGLSL120) {
        SetupObject3DShaders(); // should be called after assets loading
    }

    CursorInit(NeedShowSystemCursor); // should be called after vw_InitTimeThread(0) and assets loading
    InitMenu(eMenuStatus::MAIN_MENU);

    NeedQuitFromLoop = false;
    NeedRecreateWindow = false;
    NeedPause = false;
}

/*
 * Release all assets and save config.
 */
static void StopGame()
{
    CursorRelease();
    DestroyInfoObject();
    WorkshopDestroyData();

    ReleaseAllObject3D();
    vw_ReleaseAllModel3D();
    vw_ReleaseAllParticleSystems2D();
    vw_ReleaseAllParticleSystems();
    vw_ReleaseAllLights();

    vw_ReleaseAllFontChars();
    vw_ReleaseAllTextures();
    ShadowMap_Release();

    // gl stuff -> gl context -> window
    vw_ReleaseOpenGLStuff();
#ifndef __EMSCRIPTEN__ // canvas can't have more than one context, so, we use the same one all the time
    vw_DeleteOpenGLContext();
    vw_DestroyWindow();
#endif // __EMSCRIPTEN__

    // important, save config before game's window recreate
    SaveXMLConfigFile();

    if (NeedRecreateWindow) {
        // if we change options during game mission with game restart, care about dialogs reset
        InitDialogBoxes();
        vw_ResetMouseButtons();
        FirstStart = false;
    }
}

/*
 * Shutdown all subsystems.
 */
static void Shutdown()
{
    vw_DeleteOpenGLContext();
    vw_DestroyWindow();
    vw_ShutdownFont();
    vw_ReleaseText();
    vw_ShutdownAudio();
    vw_ShutdownVFS();
    JoystickClose();
    vw_ReleaseAllTimeThread();
    SDL_Quit();
}

#ifdef __EMSCRIPTEN__
bool Loading{true};
bool Paused{false};

/*
 * Browser will not call us any more until page is visible again, and could close page without notice.
 */
extern "C" EMSCRIPTEN_KEEPALIVE void Web_PageHidden()
{
    if (Loading) {
        return;
    }

    if (!Paused) {
        Paused = true;
        PrepareToPause();
        vw_PauseTimeThreads();
    }
    // mission results are stored in profile on mission complete only,
    // so, we are safe to save profiles during mission
    SaveXMLConfigFile();
}

/*
 * Main loop for web, called by browser for each frame.
 */
static void WebLoop()
{
    WebSetLayout((!Loading && MenuStatus == eMenuStatus::GAME && !isDialogBoxDrawing() && GameContentTransp < 0.5f)
                 ? eWebLayout::GAME : eWebLayout::MENU);

    if (Loading) {
        // leave some time for browser, in order to have smooth progress bar and music
        constexpr uint32_t LoadTicksBudget{12};
        if (LoadAllGameAssetsStep(LoadTicksBudget)) {
            StartGame();
            Loading = false;
        }
        AudioLoop();
        return;
    }

    ProcessEvents();

    if (NeedPause != Paused) {
        Paused = NeedPause;
        if (Paused) {
            PrepareToPause();
            vw_PauseTimeThreads();
        } else {
            vw_ResumeTimeThreads();
        }
    }
    if (!Paused) {
        Frame();
    }

    if (!NeedQuitFromLoop) {
        return;
    }

    if (Paused) {
        Paused = false;
        vw_ResumeTimeThreads();
    }
    StopGame();
    if (NeedRecreateWindow) {
        CheckOpenGLCapabilities();
        PrepareToLoadAssets();
        Loading = true;
        return;
    }

    emscripten_cancel_main_loop();
    Shutdown();
    WebGameEnded();
}
#endif // __EMSCRIPTEN__

} // astromenace namespace
} // viewizard namespace

/*
 * Main.
 */
int main(int argc, char *argv[])
{
    using namespace viewizard;
    using namespace viewizard::astromenace;

    bool NeedResetConfig{false};
    bool NeedPack{false};

    // don't use getopt_long() here, since it could be not available (MSVC)
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--help")) {
            std::cout << "AstroMenace launch options:\n\n"
                      << "--dir=/folder - folder with gamedata.vfs file;\n"
                      << "--rawdata=/folder - folder with raw data for gamedata.vfs;\n"
                      << "--pack - pack data to gamedata.vfs file;\n"
                      << "--mouse - launch the game without system cursor hiding;\n"
                      << "--bench - show frame time of the game, nothing will be saved;\n"
                      << "--reset-config - reset all settings except Pilot Profiles;\n"
                      << "--help - info about all game launch options.\n";
            return 0;
        }

        if (!strncmp(argv[i], "--dir", strlen("--dir"))) {
            SetDataPathByParameter(argv[i], "--dir=");
            continue;
        }

        if (!strncmp(argv[i], "--rawdata", strlen("--rawdata"))) {
            SetRawDataPathByParameter(argv[i], "--rawdata=");
            continue;
        }

        if (!strcmp(argv[i], "--pack")) {
            NeedPack = true;
            continue;
        }

        if (!strcmp(argv[i], "--mouse")) {
            NeedShowSystemCursor = true;
            continue;
        }

        if (!strcmp(argv[i], "--bench")) {
            NeedBench = true;
            continue;
        }

        if (!strcmp(argv[i], "--reset-config")) {
            NeedResetConfig = true;
            continue;
        }

#ifdef __EMSCRIPTEN__
        if (!strncmp(argv[i], "--canvas=", strlen("--canvas="))) {
            sViewSize tmpSize;
            if (sscanf(argv[i], "--canvas=%dx%d", &tmpSize.Width, &tmpSize.Height) == 2
                && tmpSize.Width > 0 && tmpSize.Height > 0) {
                CanvasSize = tmpSize;
            }
            continue;
        }

        if (!strcmp(argv[i], "--mobile")) {
            MobileDevice = true;
        }
#endif // __EMSCRIPTEN__
    }

    LogGameAndLibsVersion();

    // since VFS don't use libSDL, we are safe to call this one before SDL_Init()
    if (NeedPack) {
        return ConvertFS2VFS(GetRawDataPath(), GetDataPath() + "gamedata.vfs");
    }

    // subsystems, that should be initialized before any interactions
    // for predictable work on all platforms
    Uint32 SDL_Init_Flags = SDL_INIT_TIMER |
                            SDL_INIT_EVENTS |
                            SDL_INIT_JOYSTICK |
                            SDL_INIT_VIDEO;

    if (SDL_Init(SDL_Init_Flags) != 0) {
        std::cerr << __func__ << "(): " << "Couldn't init SDL: " << SDL_GetError() << "\n";
        return 1;
    }

    if (vw_OpenVFS(GetDataPath() + "gamedata.vfs", GAME_VFS_BUILD) != 0) {
        std::cerr << __func__ << "(): " << "gamedata.vfs file not found or corrupted.\n";
        SDL_Quit();
        return 1;
    }

    if (vw_InitText("lang/text.csv", ';', '\n') != 0) {
        std::cout << "lang/text.csv file not found or corrupted.\n";
        // if file not loaded - it's ok, we will work with English only
    }

    // should be called after vw_InitText(), since we need find language index numbers
    FirstStart = LoadXMLConfigFile(NeedResetConfig);
    if (NeedBench) {
        FirstStart = false;
        ChangeGameConfig().VSync = 0;
        DisableConfigSave();
    }

    if (!VideoConfig()) {
        vw_ReleaseText();
        vw_ShutdownVFS();
        SDL_Quit();
        return 1;
    }

    InitFont(GetFontMetadata(GameConfig().FontNumber).FontFileName); // should be called after LoadXMLConfigFile()

    vw_InitTimeThread(0);

    // should be called after vw_InitTimeThread(0)
    JoystickInit(vw_GetTimeThread(0));

    if (!vw_InitAudio()) {
        std::cerr << __func__ << "(): " << "Unable to open audio.\n\n";
    }

    if (FirstStart) {
        unsigned DetectedLanguage = FindPreferredLanguageByLocale(); // should be called after vw_InitText()
        if (DetectedLanguage) {
            ChangeGameConfig().MenuLanguage = DetectedLanguage;
            ChangeGameConfig().VoiceLanguage = DetectedLanguage;
        }
        SetCurrentDialogBox(eDialogBox::ChoseLanguage);
    }
    vw_SetTextLanguage(GameConfig().MenuLanguage);

    if (!OpenGameWindow() || !CheckOpenGLCapabilities()) {
        Shutdown();
        return 1;
    }
    PrepareToLoadAssets(); // should be called after vw_SetTextLanguage()

#ifdef __EMSCRIPTEN__
    // browser will call WebLoop() for each frame after main() return
    emscripten_set_main_loop(WebLoop, 0, false);
#else
    while (true) {
        LoadAllGameAssets(); // should be called after GenerateFonts(), since we use fonts for 'LOADING' text
        StartGame();
        Loop();
        StopGame();

        if (!NeedRecreateWindow) {
            break;
        }

        if (!OpenGameWindow() || !CheckOpenGLCapabilities()) {
            Shutdown();
            return 1;
        }
        PrepareToLoadAssets();
    }

    Shutdown();
#endif // __EMSCRIPTEN__

    return 0;
}

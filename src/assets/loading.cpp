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

#include "../core/core.h"
#include "../config/config.h"
#include "../ui/font.h"
#include "../main.h"
#include "audio.h"
#include "model3d.h"
#include "shader.h"
#include "texture.h"
#include "SDL2/SDL.h"

// NOTE switch to nested namespace definition (namespace A::B::C { ... }) (since C++17)
namespace viewizard {
namespace astromenace {

namespace {

enum class eLoadStage {
    Start,
    Shaders,
    LogoFadeIn,
    LogoFadeOut,
    Assets
};

struct sLoadStatus {
    eLoadStage Stage{eLoadStage::Start};
    // logo
    GLtexture ViewizardLogo{0};
    uint32_t FadeEndTick{0};
    // assets
    GLtexture ProgressBar{0};
    GLtexture ProgressBarBorder{0};
    GLtexture Background{0};
    std::vector<std::function<unsigned ()>> Tasks{};
    size_t NextTask{0};
    unsigned RealLoadedAssets{0};
    unsigned AllDrawLoading{0};
    uint32_t LastDrawTick{0};
    uint32_t LoadCycleTicks{0};
    bool IsLoadCycleTicksAdded{false};
};

sLoadStatus LoadStatus{};

constexpr uint32_t LogoFadeTicks{2000}; // 2 sec.

} // unnamed namespace


/*
 * Draw Viewizard logotype.
 */
static void DrawViewizardLogo(float Transp, float GreyColor)
{
    sRECT SrcRect{0, 0, 512, 512};
    sRECT DstRect{static_cast<int>((GameConfig().InternalWidth - 512) / 2),
                  static_cast<int>((GameConfig().InternalHeight - 512) / 2),
                  static_cast<int>((GameConfig().InternalWidth - 512) / 2) + 512,
                  static_cast<int>((GameConfig().InternalHeight - 512) / 2) + 512};

    vw_BeginRendering(RI_COLOR_BUFFER);
    vw_Start2DMode(-1, 1);

    vw_Draw2D(DstRect, SrcRect, LoadStatus.ViewizardLogo, true, Transp, 0.0f,
              sRGBCOLOR{GreyColor, GreyColor, GreyColor});

    vw_End2DMode();
    vw_EndRendering();
}

/*
 * Check, that player don't want to see logotype any more.
 */
static bool IsLogoSkipped()
{
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        switch (event.type) {
        case SDL_MOUSEBUTTONDOWN:
        case SDL_KEYDOWN:
        case SDL_JOYBUTTONDOWN:
            return true;
        default:
            break;
        }
    }
    return false;
}

/*
 * Draw assets load progress bar.
 */
static void DrawLoadProgress(unsigned int Current, unsigned int AllDrawLoading, uint32_t &LastDrawTick,
                             GLtexture Background, GLtexture ProgressBar, GLtexture ProgressBarBorder,
                             uint32_t &LoadCycleTicks, bool &IsLoadCycleTicksAdded)
{
    // Don't slow down assets loading due to waiting for GPU rendering in case VSync is enabled.
    // For example, in case VSync is enabled and monitor refresh rate is 30 Hz, TicksCorrection will be set to 33 after several cycles.
    static uint32_t TicksCorrection = 17; // we don't need high FPS here, ~60 FPS should be enough
    if (IsLoadCycleTicksAdded)
    {
        uint32_t tmpCorrection = (SDL_GetTicks() - LoadCycleTicks);
        if (tmpCorrection > TicksCorrection)
            TicksCorrection = tmpCorrection;
    }
    else
        IsLoadCycleTicksAdded = true;

    LoadCycleTicks = SDL_GetTicks();

    if (Current != AllDrawLoading // the last one (with 100%) must be rendered for sure
        && LastDrawTick + TicksCorrection >= LoadCycleTicks) {
        return;
    }

    vw_BeginRendering(RI_COLOR_BUFFER);
    vw_Start2DMode(-1, 1);

    int CenterdPositionY{96}; // "centered" position for background and progress bar, that located at bottom

    // background
    sRECT SrcRect{0, 0, 1024, 512};
    sRECT DstRect{0,
                  CenterdPositionY,
                  static_cast<int>(GameConfig().InternalWidth),
                  CenterdPositionY + 512};
    vw_Draw2D(DstRect, SrcRect, Background, false, 1.0f, 0.0f);

    // "LOADING" text
    vw_DrawTextUTF32(GameConfig().InternalWidth / 2 - vw_TextWidthUTF32(vw_GetTextUTF32("LOADING")) / 2,
                     GameConfig().InternalHeight - 16/*progress bar width*/ - 16/*font size*/ - CenterdPositionY,
                     0, 0, 1.0f, sRGBCOLOR{eRGBCOLOR::white}, 1.0f, vw_GetTextUTF32("LOADING"));

    // progress bar border
    SrcRect(0, 0, 256, 16);
    DstRect((GameConfig().InternalWidth - 256) / 2,
            GameConfig().InternalHeight - CenterdPositionY,
            (GameConfig().InternalWidth - 256) / 2 + 256,
            GameConfig().InternalHeight - CenterdPositionY + 16);
    vw_Draw2D(DstRect, SrcRect, ProgressBarBorder, true, 1.0f, 0.0f);

    // progress bar
    SrcRect(0, 0, static_cast<int>(256.0f * Current / AllDrawLoading), 16);
    DstRect((GameConfig().InternalWidth - 256) / 2,
            GameConfig().InternalHeight - CenterdPositionY,
            (GameConfig().InternalWidth - 256) / 2 + SrcRect.right/*static_cast<int>(256.0f * Current / AllDrawLoading)*/,
            GameConfig().InternalHeight - CenterdPositionY + 16);
    vw_Draw2D(DstRect, SrcRect, ProgressBar, true, 1.0f, 0.0f);

    vw_End2DMode();
    vw_EndRendering();

    // important, care about system events
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        switch (event.type) {
        case SDL_QUIT:
            QuitFromMainLoop();
            break;
        default:
            break;
        }
    }

    LastDrawTick = SDL_GetTicks();

#ifndef __EMSCRIPTEN__ // we can't sleep in browser
    // small delay for last call with 100%
    if (Current == AllDrawLoading) {
        SDL_Delay(100);
    }
#endif // __EMSCRIPTEN__
}

/*
 * Load logotype.
 */
static void LogoSetup()
{
    vw_SetTextureAlpha(0, 0, 0);
    vw_SetTextureProp(sTextureFilter{eTextureBasicFilter::BILINEAR}, 1,
                      sTextureWrap{eTextureWrapMode::CLAMP_TO_EDGE},
                      false, eAlphaCreateMode::EQUAL, false);
    LoadStatus.ViewizardLogo = vw_LoadTexture("loading/viewizardlogo.tga");

    vw_SetClearColor(1.0f, 1.0f, 1.0f, 1.0f);
    LoadStatus.FadeEndTick = SDL_GetTicks() + LogoFadeTicks;
}

/*
 * Load background with progress bar and prepare list of assets.
 */
static void AssetsSetup()
{
    vw_ReleaseTexture(LoadStatus.ViewizardLogo);
    vw_SetClearColor(0.0f, 0.0f, 0.0f, 1.0f);

    // background with progress bar
    vw_SetTextureAlpha(0, 0, 0);
    vw_SetTextureProp(sTextureFilter{eTextureBasicFilter::BILINEAR}, 1,
                      sTextureWrap{eTextureWrapMode::CLAMP_TO_EDGE},
                      true, eAlphaCreateMode::GREYSC, false);
    LoadStatus.ProgressBar = vw_LoadTexture("loading/loading_line.tga");
    LoadStatus.ProgressBarBorder = vw_LoadTexture("loading/loading_back.tga");
    vw_SetTextureProp(sTextureFilter{eTextureBasicFilter::BILINEAR}, 1,
                      sTextureWrap{eTextureWrapMode::CLAMP_TO_EDGE},
                      false, eAlphaCreateMode::GREYSC, false);
    LoadStatus.Background = vw_LoadTexture("loading/loading0" + std::to_string(1 + vw_uRandNum(3)) + ".tga");

    LoadStatus.LastDrawTick = SDL_GetTicks();
    LoadStatus.AllDrawLoading = GetAudioAssetsLoadValue() +
                                GetModel3DAssetsLoadValue() +
                                GetTextureAssetsLoadValue();

    AddAudioAssetLoadTasks(LoadStatus.Tasks);
    AddModel3DAssetLoadTasks(LoadStatus.Tasks);
    AddTextureAssetLoadTasks(LoadStatus.Tasks);
}

/*
 * Do the next step of assets loading, should be called until it return true (all assets loaded).
 * Each step draw one frame, and load assets until time budget (in ticks) is exhausted.
 */
bool LoadAllGameAssetsStep(uint32_t TicksBudget)
{
    const uint32_t CurrentTick = SDL_GetTicks();
    // time left till the end of logo's fade-in or fade-out, in the [0.0f, 1.0f] range
    const float FadeLeft = (LoadStatus.FadeEndTick > CurrentTick)
                           ? static_cast<float>(LoadStatus.FadeEndTick - CurrentTick) / static_cast<float>(LogoFadeTicks)
                           : 0.0f;

    switch (LoadStatus.Stage) {
    case eLoadStage::Start:
        // fill screen with white at start, since shaders load could take some time
        vw_SetClearColor(1.0f, 1.0f, 1.0f, 1.0f);
        vw_BeginRendering(RI_COLOR_BUFFER);
        vw_EndRendering();
        LoadStatus.Stage = eLoadStage::Shaders;
        return false;

    case eLoadStage::Shaders:
        // NOTE shaders should be load first (since OpenGL 3.1),
        // since in OpenGL 3.1+ Fixed Function Pipeline was removed
        if (GameConfig().UseGLSL120) {
            ChangeGameConfig().UseGLSL120 = ForEachShaderAssetLoad(AudioLoop);
        }
        LogoSetup();
        LoadStatus.Stage = eLoadStage::LogoFadeIn;
        return false;

    case eLoadStage::LogoFadeIn:
        DrawViewizardLogo(1.0f - FadeLeft, 1.0f);
        if (IsLogoSkipped()) {
            AssetsSetup();
            LoadStatus.Stage = eLoadStage::Assets;
        } else if (FadeLeft <= 0.0f) {
            LoadStatus.FadeEndTick = SDL_GetTicks() + LogoFadeTicks;
            LoadStatus.Stage = eLoadStage::LogoFadeOut;
        }
        return false;

    case eLoadStage::LogoFadeOut:
        vw_SetClearColor(FadeLeft, FadeLeft, FadeLeft, 1.0f);
        DrawViewizardLogo(1.0f, FadeLeft);
        if (IsLogoSkipped() || FadeLeft <= 0.0f) {
            AssetsSetup();
            LoadStatus.Stage = eLoadStage::Assets;
        }
        return false;

    case eLoadStage::Assets:
        break;
    }

    while (LoadStatus.NextTask < LoadStatus.Tasks.size()) {
        LoadStatus.RealLoadedAssets += LoadStatus.Tasks[LoadStatus.NextTask++]();
        if (SDL_GetTicks() - CurrentTick >= TicksBudget) {
            break;
        }
    }
    DrawLoadProgress(LoadStatus.RealLoadedAssets, LoadStatus.AllDrawLoading, LoadStatus.LastDrawTick,
                     LoadStatus.Background, LoadStatus.ProgressBar, LoadStatus.ProgressBarBorder,
                     LoadStatus.LoadCycleTicks, LoadStatus.IsLoadCycleTicksAdded);

    if (LoadStatus.NextTask < LoadStatus.Tasks.size()) {
        return false;
    }

    vw_ReleaseTexture(LoadStatus.ProgressBar);
    vw_ReleaseTexture(LoadStatus.ProgressBarBorder);
    vw_ReleaseTexture(LoadStatus.Background);
    LoadStatus = sLoadStatus{};
    return true;
}

/*
 * Load all game assets.
 */
void LoadAllGameAssets()
{
    // check progress bar after each asset, DrawLoadProgress() care about FPS
    while (!LoadAllGameAssetsStep(0)) {
        if (LoadStatus.Stage == eLoadStage::LogoFadeIn
            || LoadStatus.Stage == eLoadStage::LogoFadeOut) {
            SDL_Delay(10); // we don't need high FPS here, ~100 FPS should be enough
        }
        // important, update music buffers
        AudioLoop();
    }
}

} // astromenace namespace
} // viewizard namespace

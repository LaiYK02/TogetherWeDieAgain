// Shared loop of the level editor and the level select screen. See screen.h.
#include "screen.h"
#include "raygui.h"
#include "rlgl.h"
#include <algorithm>

bool runScreen(const std::function<bool(float dt)>& frame, const std::function<bool()>& mayClose) {
    constexpr int ScreenW = 1920, ScreenH = 1080;
    RenderTexture2D canvas = LoadRenderTexture(ScreenW, ScreenH);
    SetTextureFilter(canvas.texture, TEXTURE_FILTER_BILINEAR);
    const int oldTextSize = GuiGetStyle(DEFAULT, TEXT_SIZE), oldSpacing = GuiGetStyle(DEFAULT, TEXT_SPACING);
    GuiSetStyle(DEFAULT, TEXT_SIZE, 20);
    GuiSetStyle(DEFAULT, TEXT_SPACING, 2);
    SetExitKey(KEY_NULL);

    bool closed = false;
    for (bool done = false; !done;) {
        if (WindowShouldClose() && mayClose()) { closed = true; break; }
        // Map the mouse back onto the canvas, so buttons are clicked where they are drawn
        const float scale = std::min(GetScreenWidth()/float(ScreenW), GetScreenHeight()/float(ScreenH));
        const float offsetX = (GetScreenWidth() - ScreenW*scale)/2, offsetY = (GetScreenHeight() - ScreenH*scale)/2;
        SetMouseOffset(-int(offsetX), -int(offsetY));
        SetMouseScale(1/scale, 1/scale);

        BeginTextureMode(canvas);
            done = frame(std::min(GetFrameTime(), 1.f/30));
        EndTextureMode();
        BeginDrawing();
            ClearBackground(GetColor(0x1c2835ff));
            // The finished picture is opaque: copy it as is, or see-through effects turn grey
            rlDrawRenderBatchActive(); rlDisableColorBlend();
            DrawTexturePro(canvas.texture, {0, 0, float(ScreenW), -float(ScreenH)},
                           {offsetX, offsetY, ScreenW*scale, ScreenH*scale}, {0, 0}, 0, WHITE);
            rlDrawRenderBatchActive(); rlEnableColorBlend();
        EndDrawing();
    }

    SetExitKey(KEY_ESCAPE);
    SetMouseOffset(0, 0);
    SetMouseScale(1, 1);
    GuiSetStyle(DEFAULT, TEXT_SIZE, oldTextSize);
    GuiSetStyle(DEFAULT, TEXT_SPACING, oldSpacing);
    UnloadRenderTexture(canvas);
    return !closed;
}

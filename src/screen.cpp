// Shared loop of the level editor and the level select screen. See screen.h.
#include "screen.h"
#include "audio.h"
#include "raygui.h"
#include "rlgl.h"
#include <algorithm>

namespace {
// Full screen covers every other window, so no file could be dragged in from a folder
void switchWindowSize() {
    const int monitor = GetCurrentMonitor();
    ToggleBorderlessWindowed();
    if (IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE)) return;
    const Vector2 corner = GetMonitorPosition(monitor);
    const int full = GetMonitorWidth(monitor), width = full*2/3, height = width*9/16;
    SetWindowSize(width, height);           // At the right, with room for a folder at the left
    SetWindowPosition(int(corner.x) + full - width - 10, int(corner.y) + (GetMonitorHeight(monitor) - height)/2);
}
}

namespace {
struct ThemeColor { int property; unsigned color; };
const ThemeColor themeColors[] = {
    {BORDER_COLOR_NORMAL,   0x56657aff}, {BASE_COLOR_NORMAL,   0x34465aff}, {TEXT_COLOR_NORMAL,   0xe8eef2ff},
    {BORDER_COLOR_FOCUSED,  0xffdb9fff}, {BASE_COLOR_FOCUSED,  0x4a6079ff}, {TEXT_COLOR_FOCUSED,  0xffffffff},
    {BORDER_COLOR_PRESSED,  0xffcc55ff}, {BASE_COLOR_PRESSED,  0x8a6a3aff}, {TEXT_COLOR_PRESSED,  0xfff3d6ff},
    {BORDER_COLOR_DISABLED, 0x3a4654ff}, {BASE_COLOR_DISABLED, 0x26323eff}, {TEXT_COLOR_DISABLED, 0x6d7a88ff},
    {LINE_COLOR, 0x56657aff}, {BACKGROUND_COLOR, 0x141d27ff}};
}
GuiTheme::GuiTheme() {
    for (const ThemeColor& c : themeColors) { old.push_back(GuiGetStyle(DEFAULT, c.property)); GuiSetStyle(DEFAULT, c.property, int(c.color)); }
}
GuiTheme::~GuiTheme() {
    int i = 0;
    for (const ThemeColor& c : themeColors) GuiSetStyle(DEFAULT, c.property, old[i++]);
}

bool runScreen(const std::function<bool(float dt)>& frame, const std::function<bool()>& mayClose) {
    constexpr int ScreenW = 1920, ScreenH = 1080;
    RenderTexture2D canvas = LoadRenderTexture(ScreenW, ScreenH);
    SetTextureFilter(canvas.texture, TEXTURE_FILTER_BILINEAR);
    const int oldTextSize = GuiGetStyle(DEFAULT, TEXT_SIZE), oldSpacing = GuiGetStyle(DEFAULT, TEXT_SPACING);
    const GuiTheme theme;
    GuiSetStyle(DEFAULT, TEXT_SIZE, 20);
    GuiSetStyle(DEFAULT, TEXT_SPACING, 2);
    SetExitKey(KEY_NULL);

    bool closed = false;
    for (bool done = false; !done;) {
        if (WindowShouldClose() && mayClose()) { closed = true; break; }
        updateAudio();
        if (IsKeyPressed(KEY_F11)) switchWindowSize();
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

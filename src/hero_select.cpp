// Hero select screen, built with raygui. See hero_select.h.
// To add or change a hero card, edit cards[] below: nothing else in this file needs to change.

#include "hero_select.h"
#include "character.h"
#include "screen.h"
#include <algorithm>
#include <cstring>
#include <string>

#define RAYGUI_IMPLEMENTATION       // raygui's code is compiled here, once. Other files only #include "raygui.h"
#include "raygui.h"

namespace {
// The select screen is laid out on a fixed 1920x1080 canvas, then scaled to the window.
constexpr int ScreenW = 1920, ScreenH = 1080;
constexpr int CardCount = 4;

// One card per hero, in the order shown on screen (key 1 = first card)
struct HeroCard {
    const char* id;         // RegisterCharacter id of the hero
    const char* name;       // Shown on the card's button
    const char* role;       // One line under the button
    const char* idleSheet;  // Idle animation, inside resources/
    float cellW, cellH;     // Size of one frame in the sheet
    int columns, frames;    // Frames per row, and frames in total
    float fps;              // Idle animation speed
    float footX, footY;     // Where the feet are inside one frame
    float scale;            // How big the preview is drawn
};

const HeroCard cards[CardCount] = {
    {"enjin",            "ENJIN",            "Oni samurai | 5-hit sword combo",
     "enjin/enjin_idle.png",                       256, 256,  6,  6,  6, 128, 190, 2.3f},
    {"sorcerer_supreme", "SORCERER SUPREME", "Mage | golden spells and barriers",
     "sorcerer_supreme/sorcerer_supreme_idle.png", 256, 256, 16, 16,  8, 128, 192, 2.3f},
    {"elf_archer",       "ELF ARCHER",       "Ranger | arrows from long range",
     "elf_archer/idle.png",                        256, 256,  8,  8,  8, 128, 192, 2.3f},
    {"wargreymon",       "WARGREYMON",       "Tank | claws, shield and Gaia Force",
     "wargreymon/animations/idle.png",             384, 256,  6, 48, 24, 160, 224, 1.9f},
};

bool registered(const char* id) {
    for (const auto& entry : characters()) if (std::strcmp(id, entry.id) == 0) return true;
    return false;
}

// Card i, its preview window, its name button and its role line, on the 1920x1080 canvas
Rectangle cardRect(int i)    { return {100.f + i*440, 170, 400, 630}; }
Rectangle previewRect(int i) { Rectangle c = cardRect(i); return {c.x + 12, c.y + 12, c.width - 24, 455}; }
Rectangle nameRect(int i)    { Rectangle c = cardRect(i); return {c.x + 12, c.y + 482, c.width - 24, 64}; }
Rectangle roleRect(int i)    { Rectangle c = cardRect(i); return {c.x + 12, c.y + 558, c.width - 24, 50}; }

void drawPreview(const HeroCard& card, Texture2D sheet, Rectangle area, float time, bool selected) {
    DrawRectangleGradientV((int)area.x, (int)area.y, (int)area.width, (int)area.height,
                           GetColor(selected ? 0x847aa2ff : 0x4a4e66ff), GetColor(selected ? 0xffcaa1ff : 0x6a6a80ff));
    float floorY = area.y + area.height - 50;
    DrawRectangle((int)area.x, (int)floorY, (int)area.width, (int)(area.y + area.height - floorY), GetColor(0x503c46ff));
    DrawRectangle((int)area.x, (int)floorY, (int)area.width, 6, GetColor(0xc39976ff));
    if (sheet.id == 0) {    // Picture missing: say so instead of crashing
        DrawText("no picture", (int)area.x + 20, (int)area.y + 20, 30, RAYWHITE);
        return;
    }

    // Only the selected hero moves; the others hold their first frame and are darker
    int frame = selected ? int(time*card.fps) % card.frames : 0;
    Rectangle src = {(frame % card.columns)*card.cellW, (frame / card.columns)*card.cellH, card.cellW, card.cellH};
    Rectangle dst = {area.x + area.width/2 - card.footX*card.scale, floorY + 4 - card.footY*card.scale,
                     card.cellW*card.scale, card.cellH*card.scale};

    BeginScissorMode((int)area.x, (int)area.y, (int)area.width, (int)area.height);   // Keep big sprites inside the card
        DrawTexturePro(sheet, src, dst, {0, 0}, 0, selected ? WHITE : Color{120, 120, 140, 255});
    EndScissorMode();
}
// What to do with the hero: a big button with a line of text under it. True when clicked.
bool modeButton(int i, const char* label, const char* text, bool main) {
    const Rectangle area = {100.f + i*580, 840, 560, 90};
    const int base = GuiGetStyle(BUTTON, BASE_COLOR_NORMAL), border = GuiGetStyle(BUTTON, BORDER_COLOR_NORMAL);
    if (main) {
        GuiSetStyle(BUTTON, BASE_COLOR_NORMAL, 0x9a6a2eff);
        GuiSetStyle(BUTTON, BORDER_COLOR_NORMAL, int(0xffcc55ff));
    }
    const bool clicked = GuiButton(area, label);
    GuiSetStyle(BUTTON, BASE_COLOR_NORMAL, base);
    GuiSetStyle(BUTTON, BORDER_COLOR_NORMAL, border);
    DrawText(text, int(area.x + (area.width - MeasureText(text, 22))/2), 944, 22, GetColor(0xa5b9b4ff));
    return clicked;
}
const char* lastChoice = nullptr;
} // namespace

const char* lastHeroChoice() { return lastChoice; }
const char* const LevelEditorChoice = "level_editor";
const char* const MyLevelsChoice = "my_levels";

const char* selectHero(const char* preselected) {
    if (lastChoice) preselected = lastChoice;
    Texture2D sheets[CardCount];
    bool available[CardCount];
    int selected = -1;
    for (int i = 0; i < CardCount; i++) {
        sheets[i] = LoadTexture((std::string(GetApplicationDirectory()) + "resources/" + cards[i].idleSheet).c_str());
        available[i] = registered(cards[i].id);     // A hero whose .cpp is missing cannot be picked
        if (available[i] && (selected < 0 || (preselected && std::strcmp(preselected, cards[i].id) == 0))) selected = i;
    }
    if (selected < 0) {     // No hero is compiled in at all
        for (Texture2D& t : sheets) UnloadTexture(t);
        TraceLog(LOG_ERROR, "Hero select: none of the four heroes is registered");
        return nullptr;
    }

    RenderTexture2D canvas = LoadRenderTexture(ScreenW, ScreenH);
    SetTextureFilter(canvas.texture, TEXTURE_FILTER_BILINEAR);

    // Bigger raygui text for a 1080p screen; the old values are put back at the end
    const int oldTextSize = GuiGetStyle(DEFAULT, TEXT_SIZE), oldSpacing = GuiGetStyle(DEFAULT, TEXT_SPACING);
    const int oldLabelAlign = GuiGetStyle(LABEL, TEXT_ALIGNMENT);
    const GuiTheme theme;
    GuiSetStyle(DEFAULT, TEXT_SIZE, 30);
    GuiSetStyle(DEFAULT, TEXT_SPACING, 3);

    const char* chosen = nullptr;
    float time = 0;
    while (!chosen && !WindowShouldClose()) {
        time += GetFrameTime();

        // The canvas is scaled to fit the window. Map the mouse back onto the canvas so raygui sees
        // the click where the button is drawn.
        float scale = std::min(GetScreenWidth()/float(ScreenW), GetScreenHeight()/float(ScreenH));
        float offsetX = (GetScreenWidth() - ScreenW*scale)/2, offsetY = (GetScreenHeight() - ScreenH*scale)/2;
        SetMouseOffset(-(int)offsetX, -(int)offsetY);
        SetMouseScale(1/scale, 1/scale);

        // Keyboard: 1-4 pick a card, Left / Right (or A / D) move between cards, Enter plays levels,
        // P practices, E edits
        for (int i = 0; i < CardCount; i++) if (IsKeyPressed(KEY_ONE + i) && available[i]) selected = i;
        int step = (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D)) - (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_A));
        if (step != 0) {
            int next = selected;
            do next = (next + step + CardCount) % CardCount; while (!available[next]);
            selected = next;
        }
        bool myLevels = IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER), start = IsKeyPressed(KEY_P), editor = IsKeyPressed(KEY_E);

        BeginTextureMode(canvas);
            ClearBackground(GetColor(0x1c2835ff));
            const char* title = "CHOOSE YOUR HERO";
            DrawText(title, (ScreenW - MeasureText(title, 80))/2, 50, 80, GetColor(0xffdb9fff));

            for (int i = 0; i < CardCount; i++) {
                if (!available[i]) GuiDisable();
                bool isSelected = (i == selected);

                // Card frame: thick gold border around the selected hero
                Rectangle c = cardRect(i);
                DrawRectangleRec(c, GetColor(0x2c3a4aff));
                DrawRectangleLinesEx(c, isSelected ? 8.f : 3.f, isSelected ? GetColor(0xffcc55ff) : GetColor(0x56657aff));

                drawPreview(cards[i], sheets[i], previewRect(i), time, isSelected);
                if (available[i] && IsMouseButtonPressed(MOUSE_BUTTON_LEFT) &&
                    CheckCollisionPointRec(GetMousePosition(), previewRect(i))) selected = i;   // Clicking the picture also selects

                // Name button: a toggle that shows which hero is selected
                bool on = isSelected;
                GuiToggle(nameRect(i), TextFormat("%d. %s", i + 1, cards[i].name), &on);
                if (on && available[i]) selected = i;

                GuiSetStyle(DEFAULT, TEXT_SIZE, 18);
                GuiSetStyle(LABEL, TEXT_ALIGNMENT, TEXT_ALIGN_CENTER);
                GuiLabel(roleRect(i), available[i] ? cards[i].role : "not in this build");
                GuiSetStyle(LABEL, TEXT_ALIGNMENT, oldLabelAlign);
                GuiSetStyle(DEFAULT, TEXT_SIZE, 30);
                GuiEnable();
            }

            // #131# play, #64# target and #22# pencil are raygui icons
            if (modeButton(0, "#131# MY LEVELS", "Play levels with this hero", true)) myLevels = true;
            if (modeButton(1, "#64# PRACTICE", TextFormat("Training ground: try the skills of %s", cards[selected].name), false)) start = true;
            if (modeButton(2, "#22# LEVEL EDITOR", "Make levels, tiles, characters and enemies", false)) editor = true;
            const char* hint = "1-4 or Left / Right: hero   |   Enter: my levels   |   P: practice   |   E: editor   |   Esc: quit";
            DrawText(hint, (ScreenW - MeasureText(hint, 24))/2, 1012, 24, GetColor(0x7f93a0ff));
        EndTextureMode();

        if (myLevels) chosen = MyLevelsChoice;
        else if (editor) chosen = LevelEditorChoice;
        else if (start) chosen = cards[selected].id;
        if (chosen) lastChoice = cards[selected].id;

        BeginDrawing();
            ClearBackground(GetColor(0x1c2835ff));
            // Render textures are stored upside down: a negative source height flips it back
            DrawTexturePro(canvas.texture, {0, 0, float(ScreenW), -float(ScreenH)},
                           {offsetX, offsetY, ScreenW*scale, ScreenH*scale}, {0, 0}, 0, WHITE);
        EndDrawing();
    }

    // Give the game back a normal mouse and the default raygui style
    SetMouseOffset(0, 0);
    SetMouseScale(1, 1);
    GuiSetStyle(DEFAULT, TEXT_SIZE, oldTextSize);
    GuiSetStyle(DEFAULT, TEXT_SPACING, oldSpacing);
    UnloadRenderTexture(canvas);
    for (Texture2D& t : sheets) UnloadTexture(t);
    return chosen;
}

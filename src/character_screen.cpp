// Character screen. See character_screen.h.
#include "character_screen.h"
#include "hero_select.h"
#include "raygui.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace {
constexpr int ScreenW = 1920, ScreenH = 1080;
const Rectangle sheetArea{520, 190, SheetSize, SheetSize};
const Color gold = GetColor(0xffdb9fff);
const char* const rowLabels[RowCount] = {"1 IDLE", "2 RUN", "3 JUMP", "4 ACTION", "5 HURT", "6 DEATH"};

bool same(const CharacterStats& a, const CharacterStats& b) {
    for (const StatField& field : statFields) if (a.*field.value != b.*field.value) return false;
    return a.facesLeft == b.facesLeft && std::equal(a.frames, a.frames + RowCount, b.frames) && std::equal(a.fps, a.fps + RowCount, b.fps);
}
}

void propertySlider(Rectangle area, const char* label, float& value, float low, float high, float step) {
    DrawText(label, int(area.x), int(area.y + 5), 20, RAYWHITE);
    float next = value;
    GuiSlider({area.x + 180, area.y, area.width - 260, area.height}, nullptr, nullptr, &next, low, high);
    if (next != value) value = std::max(low, std::min(std::round(next/step)*step, high));
    DrawText(TextFormat(step < 1 ? "%.1f" : "%.0f", value), int(area.x + area.width - 66), int(area.y + 5), 20, gold);
}

// The last choice, also after the editor was closed and opened again
static std::string& lastHero() { static std::string id; return id; }
static std::string& lastImported() { static std::string id; return id; }

// A hero newly chosen on the select screen is also the one to test with
static void takeSelectedHero() {
    static std::string taken;
    const char* choice = lastHeroChoice();
    if (!choice || taken == choice) return;
    taken = choice;
    const std::vector<std::string> heroes = playableHeroes();
    if (std::find(heroes.begin(), heroes.end(), taken) != heroes.end()) lastHero() = taken;
}

CharacterScreen::CharacterScreen() {
    names = listCharacters();
    takeSelectedHero();
    if (!lastHero().empty()) openHero(lastHero());
    else if (std::find(names.begin(), names.end(), lastImported()) != names.end()) open(lastImported());
    else if (!names.empty()) open(names[0]);
}
void CharacterScreen::enter() {
    names = listCharacters();
    if (!hero && !chosen() && !names.empty()) open(names[0]);
    if (!hero && names.empty()) say("Drop a 768x768 .png on this window to import a character");
}
void CharacterScreen::open(const std::string& id) {
    hero.reset();
    heroId.clear();
    lastHero().clear();
    lastImported() = id;
    const std::string error = current.load(id);
    saved = current.stats;
    time = 0;
    say(error.empty() ? "Play test uses " + id + " (imported: attack only, no Q E R F skills)" : error, !error.empty());
}

void CharacterScreen::openHero(const std::string& id) {
    current.unload();
    current.id.clear();
    hero.reset(heroFactory(id.c_str())());
    heroId = lastHero() = id;
    say("Play test uses " + heroLabel(id));
}
void CharacterScreen::drawChosen(Vector2 p, int facing) const {
    if (hero) drawStanding(*hero, p, facing);
    else if (chosen()) current.draw(RowIdle, 0, {p.x, p.y + BodyFeet}, facing, WHITE);
    else drawDummy(p, facing, 0, false, WHITE);
}
void CharacterScreen::drawHero() const {
    const Rectangle area{520, 190, 1300, 560};
    DrawText(heroLabel(heroId).c_str(), int(area.x), 146, 30, gold);
    DrawRectangleGradientV(int(area.x), int(area.y), int(area.width), int(area.height), GetColor(0x847aa2ff), GetColor(0xffcaa1ff));
    const float floorY = area.y + area.height - 80;
    DrawRectangleRec({area.x, floorY, area.width, 80}, GetColor(0x503c46ff));
    BeginScissorMode(int(area.x), int(area.y), int(area.width), int(area.height));
        Camera2D camera{};
        camera.offset = {area.x + area.width/2, floorY};
        camera.zoom = 6;
        BeginMode2D(camera);
            drawStanding(*hero, {0, -BodyFeet}, 1);
        EndMode2D();
    EndScissorMode();
    DrawText("This hero is written in code, with all skills.\n\nThe properties cannot be changed here.\n\nPress F5 to play the level with this hero.", int(area.x), 790, 24, RAYWHITE);
}

void CharacterScreen::takeDroppedFiles() {
    if (!IsFileDropped()) return;
    FilePathList files = LoadDroppedFiles();
    std::string id, imported, error;
    for (unsigned i = 0; i < files.count; i++) {
        const std::string problem = importCharacter(files.paths[i], id);
        if (problem.empty()) imported = id; else error = problem;
    }
    UnloadDroppedFiles(files);
    if (!imported.empty()) { names = listCharacters(); open(imported); row = RowIdle; }
    if (!error.empty()) say(error, true);
    else if (!imported.empty()) say("Imported " + imported + ". Check the frame counts and the feet row.");
}

void CharacterScreen::drawSheet() {
    DrawText("SPRITE SHEET", int(sheetArea.x), 150, 22, gold);
    DrawText("6 x 6 frames, 128 px each", int(sheetArea.x) + 200, 152, 18, GetColor(0xa5b9b4ff));
    DrawRectangleRec(sheetArea, GetColor(0x56657aff));
    if (chosen()) DrawTexturePro(current.texture, {0, 0, SheetSize, SheetSize}, sheetArea, {0, 0}, 0, WHITE);
    for (int r = 0; r < RowCount; r++) {
        const Rectangle line{sheetArea.x, sheetArea.y + r*SheetCell, SheetSize, SheetCell};
        for (int c = 0; c < SheetCells; c++) {
            const Rectangle cell{line.x + c*SheetCell, line.y, SheetCell, SheetCell};
            if (chosen() && c >= current.stats.frames[r]) DrawRectangleRec(cell, Fade(BLACK, .45f));    // Not played
            DrawRectangleLinesEx(cell, 1, Fade(BLACK, .35f));
        }
        if (chosen()) DrawLineEx({line.x, line.y + current.stats.feetRow}, {line.x + line.width, line.y + current.stats.feetRow}, 1, Fade(RED, .6f));
        if (r == row) DrawRectangleLinesEx(line, 4, GetColor(0xffcc55ff));
        bool on = r == row;
        GuiToggle({sheetArea.x - 130, line.y + 42, 124, 44}, rowLabels[r], &on);
        const bool clicked = IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(GetMousePosition(), line);
        if (row != r && (on || clicked)) { row = r; time = 0; }
    }
}

void CharacterScreen::drawProperties() {
    const float x = 1330, w = 560;
    const Rectangle preview{x, 116, w, 270};
    CharacterStats& stats = current.stats;
    DrawRectangleGradientV(int(preview.x), int(preview.y), int(preview.width), int(preview.height), GetColor(0x847aa2ff), GetColor(0xffcaa1ff));
    const float floorY = preview.y + preview.height - 40;
    DrawRectangleRec({preview.x, floorY, preview.width, 40}, GetColor(0x503c46ff));
    // Same scale as the play test. The box is the body that touches tiles: 16 x 40 game pixels.
    BeginScissorMode(int(preview.x), int(preview.y), int(preview.width), int(preview.height));
        Camera2D camera{};
        camera.offset = {preview.x + preview.width/2, floorY};
        camera.zoom = 3;
        BeginMode2D(camera);
            const SheetRow shown = SheetRow(row);
            // One-shot animations pause on their last frame before they start again
            const float round = current.length(shown) + (row >= RowAction ? .6f : 0);
            current.draw(shown, current.onceFrame(shown, std::fmod(time, round)), {0, 0}, 1, WHITE);
            DrawRectangleLinesEx({-8, -40, 16, 40}, .5f, Fade(WHITE, .6f));
            if (row == RowAction) DrawRectangleLinesEx({0, -40, stats.attackRange, 40}, .5f, GetColor(0xf04a4aff));
        EndMode2D();
    EndScissorMode();

    float y = 400;
    DrawText(TextFormat("ANIMATION: %s", rowLabels[row]), int(x), int(y), 22, gold);
    y += 32;
    float frames = float(stats.frames[row]);
    propertySlider({x, y, w, 30}, "Frames", frames, row == RowIdle ? 1.f : 0.f, SheetCells, 1);
    stats.frames[row] = int(frames);
    y += 40;
    propertySlider({x, y, w, 30}, "Speed (fps)", stats.fps[row], 1, 30, 1);
    y += 52;
    DrawText("PLAYER PROPERTIES", int(x), int(y), 22, gold);
    y += 32;
    for (const StatField& field : statFields) { propertySlider({x, y, w, 30}, field.label, stats.*field.value, field.low, field.high, field.step); y += 40; }
    DrawText("Picture looks left", int(x), int(y + 5), 20, RAYWHITE);
    GuiCheckBox({x + 200, y + 2, 26, 26}, nullptr, &stats.facesLeft);

    // Saved by itself as soon as the mouse is released
    if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT) && !same(stats, saved)) {
        const std::string error = current.save();
        saved = stats;
        say(error.empty() ? "Saved " + current.id + ".txt" : error, !error.empty());
    }
}

CharacterScreen::Result CharacterScreen::frame(float dt) {
    time += dt;
    takeDroppedFiles();
    ClearBackground(GetColor(0x1c2835ff));
    DrawRectangle(0, 0, ScreenW, 76, GetColor(0x2c3a4aff));
    DrawRectangle(0, 76, 380, ScreenH - 76, GetColor(0x243140ff));
    Result result = Stay;
    if (GuiButton({20, 16, 170, 44}, "#118# Level") || IsKeyPressed(KEY_ESCAPE)) result = Back;
    if (GuiButton({1640, 16, 260, 44}, "#131# Play test (F5)")) result = Play;
    DrawText("CHARACTERS", 860, 24, 32, gold);

    DrawText("CHARACTERS", 20, 92, 22, gold);
    std::string list;                   // The heroes, then the imported ones
    int now = -1;
    const int heroCount = int(heroes.size()), count = heroCount + int(names.size());
    for (int i = 0; i < count; i++) {
        const bool isHero = i < heroCount;
        const std::string& id = isHero ? heroes[i] : names[i - heroCount];
        list += (i ? ";" : "") + (isHero ? heroLabel(id) : id + " (no skills)");
        if (id == (isHero ? heroId : current.id)) now = i;
    }
    int picked = now;
    if (count) GuiListView({20, 124, 340, 560}, list.c_str(), &scroll, &picked);
    if (picked != now && picked >= 0) {
        if (picked < heroCount) openHero(heroes[picked]);
        else open(names[picked - heroCount]);
    }
    if (chosen() && GuiButton({20, 700, 340, 44}, "#77# Reload picture")) open(current.id);
    DrawText("IMPORT", 20, 776, 22, gold);
    DrawText("Drop a .png on this window.\n(F11: smaller window)\n\n768 x 768, clear background.\nOne animation per row,\nframes start at the left.", 20, 808, 20, RAYWHITE);

    if (hero) drawHero(); else drawSheet();
    if (chosen()) drawProperties();
    DrawRectangle(0, ScreenH - 44, ScreenW, 44, GetColor(0x1c2835ff));
    DrawText(status.c_str(), 20, ScreenH - 32, 20, bad ? GetColor(0xff9a8aff) : RAYWHITE);
    return result;
}

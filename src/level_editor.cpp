// Level editor: paint tiles, place the player start, the goal and enemies, save, play test with F5. See level_editor.h.
// Levels are saved to levels/<id>.txt. To add a tile set, drop its .png on the window.
#include "level_editor.h"
#include "character_screen.h"
#include "level.h"
#include "play_test.h"
#include "raygui.h"
#include "screen.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace {
// Laid out on a fixed 1920x1080 canvas, then scaled to the window, like the hero select screen
constexpr int ScreenW = 1920, ScreenH = 1080;
constexpr float PanelW = 400, BarH = 76, StatusH = 44, PaletteCell = 45;
const Rectangle mapArea{PanelW, BarH, ScreenW - PanelW, ScreenH - BarH - StatusH};
const Rectangle palette{20, 136, PaletteCell*SetColumns, PaletteCell*SetColumns};
constexpr size_t MaxUndo = 100;
enum Tool { Paint, Erase, Start, Units, Goal, Settings };    // Settings has no tool button: "Level settings" opens it
struct UndoStep {
    Level level;
    std::shared_ptr<TileSet> properties;    // Set when this step only changed what tiles do
};

class Editor {
    Level level;
    TileSet set;
    std::vector<UndoStep> undo;
    TileSet oldProperties;              // Before the change that is being made (no picture)
    std::vector<std::string> levels;
    std::unique_ptr<LevelPlay> play;
    CharacterScreen characters;
    bool onCharacters = false;          // The character screen is open
    UnitArt art;
    Unit brush;                         // The selected unit, or the next one to place
    int selected = -1;                  // Index in level.units
    bool moving = false, moved = false; // Dragging the selected unit
    bool physicsChanged = false;        // Not in the tile set's file yet
    bool changing = false;              // A slider is being dragged: one undo step
    bool textEdit = false;
    char unitText[MaxUnitText + 1] = "";
    std::string fileId;                 // Level file this one was opened from or saved to
    std::string status, asked;          // asked: action waiting for a second click
    char idText[33] = "";
    bool idEdit = false, dirty = false, stroke = false, bad = false;
    int tile = 0, tool = Paint, scroll = 0, nextScroll = 0;
    int lastX = 0, lastY = 0;           // Last tile of the stroke
    float zoom = 1.2f;
    Vector2 view{};                     // Game position at the top left of the map area

    void say(const std::string& text, bool error = false) { status = text; bad = error; }
    // Unsaved changes: the first click only warns
    bool sure(const std::string& action) {
        if (!dirty || asked == action) { asked.clear(); return true; }
        asked = action;
        say("Unsaved changes! Do it again to throw them away, or save first.", true);
        return false;
    }
    void addUndo(UndoStep step) {
        undo.push_back(std::move(step));
        if (undo.size() > MaxUndo) undo.erase(undo.begin());
    }
    static void copyProperties(const TileSet& from, TileSet& to) {
        std::copy(from.kinds, from.kinds + SetTiles, to.kinds);
        std::copy(from.physics, from.physics + SetTiles, to.physics);
    }
    void remember() {
        addUndo({level, nullptr});
        dirty = true;
        asked.clear();
    }
    void changed() {                    // Another level is on screen
        std::snprintf(idText, sizeof(idText), "%s", level.id.c_str());
        idEdit = false; stroke = false; dirty = false;
        select(-1);
        undo.clear();
        zoom = std::max(1.f, std::min(mapArea.height/(level.height*TileSize), 2.f));    // Show the full height if it fits
        view = {0, level.height*TileSize - mapArea.height/zoom};
    }
    void open(const std::string& id) {
        Level next;
        std::string error = next.load(levelPath(id));
        if (!error.empty()) { say(error, true); return; }
        level = next; fileId = id;
        changed();
        error = set.load(level.tileset);
        say(error.empty() ? "Opened " + id : error, !error.empty());
    }
    void create() {
        const std::string tileset = level.tileset;
        level = Level{};
        level.tileset = tileset;
        for (int n = 1; FileExists(levelPath(level.id).c_str()); n++) level.id = "level_" + std::to_string(n + 1);
        // Some ground to stand on: the first solid tile, with the second one below it
        std::vector<int> solid;
        for (int i = 0; i < SetTiles; i++) if (set.kinds[i] == TileKind::Solid) solid.push_back(i);
        if (!solid.empty()) for (int x = 0; x < level.width; x++) {
            level.set(x, level.height - 2, solid.front());
            level.set(x, level.height - 1, solid[solid.size() > 1 ? 1 : 0]);
        }
        fileId.clear();
        changed();
        say("New level. Type a Level ID and save it.");
    }
    void save() {
        const std::string id = idText;
        if (!validId(id)) { say("Level ID: 1-32 letters, digits, _ or -", true); return; }
        if (id != fileId && FileExists(levelPath(id).c_str())) { say("\"" + id + "\" already exists. Choose another Level ID.", true); return; }
        const std::string folder = std::string(GetApplicationDirectory()) + "levels";
        if (!DirectoryExists(folder.c_str())) MakeDirectory(folder.c_str());
        level.id = id;
        const std::string error = level.save(levelPath(id));
        if (!error.empty()) { say(error, true); return; }
        fileId = id;
        dirty = false; idEdit = false;
        asked.clear();
        levels = listLevels();
        say("Saved levels/" + id + ".txt");
    }
    // ---------- the level's file ----------
    bool writeAs(const std::string& id) {       // What is on screen, in a new file that is then open
        level.id = id;
        const std::string error = level.save(levelPath(id));
        if (!error.empty()) { level.id = fileId; say(error, true); return false; }
        fileId = id;
        std::snprintf(idText, sizeof(idText), "%s", id.c_str());
        dirty = false; idEdit = false;
        asked.clear();
        levels = listLevels();
        return true;
    }
    void copyLevel() {
        if (fileId.empty()) { say("Save the level first", true); return; }
        const std::string old = fileId, base = old.substr(0, 24) + "_copy";
        std::string id = base;
        for (int n = 2; FileExists(levelPath(id).c_str()); n++) id = base + std::to_string(n);
        const bool unsaved = dirty;
        if (writeAs(id)) say("Copied to " + id + ", which is open now." + (unsaved ? " " + old + " stays as it was last saved." : ""));
    }
    void renameLevel() {
        const std::string id = idText, old = fileId;
        if (old.empty()) { say("Save the level first", true); return; }
        if (id == old) { say("Type the new Level ID at the top first, then press Rename", true); return; }
        if (!validId(id)) { say("Level ID: 1-32 letters, digits, _ or -", true); return; }
        if (FileExists(levelPath(id).c_str())) { say("\"" + id + "\" already exists. Choose another Level ID.", true); return; }
        if (!writeAs(id)) return;
        if (std::remove(levelPath(old).c_str()) != 0) { say("Saved as " + id + ", but could not remove " + old, true); return; }
        const int links = relinkLevels(old, id);
        levels = listLevels();
        say("Renamed " + old + " to " + id + (links ? ". Levels that lead here were changed too." : ""));
    }
    void removeLevel() {
        if (fileId.empty()) { say("This level has no file yet", true); return; }
        const std::string id = fileId;
        if (asked != "delete " + id) { asked = "delete " + id; say("Delete " + id + "? Press Delete again to do it.", true); return; }
        asked.clear();
        const std::string error = deleteLevel(id);
        if (!error.empty()) { say(error, true); return; }
        relinkLevels(id, "");
        levels = listLevels();
        dirty = false;
        if (levels.empty()) create(); else open(levels[0]);
        say("Deleted " + id + ". The file is kept in levels/deleted.");
    }
    void drawSettings() {
        const Color gold = GetColor(0xffdb9fff), quiet = GetColor(0xa5b9b4ff);
        if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) changing = false;
        DrawText("LEVEL SETTINGS", 20, 92, 22, gold);
        float gravity = float(level.gravity);
        propertySlider({20, 130, 390, 32}, "Gravity %", gravity, MinGravity, MaxGravity, 10);
        if (int(gravity) != level.gravity) {
            if (!changing) { remember(); changing = true; }
            level.gravity = int(gravity);
        }
        DrawText("For the player and all enemies.\nLess: jumps get higher.", 20, 172, 18, quiet);

        DrawText("NEXT LEVEL AFTER WINNING", 20, 236, 22, gold);
        std::vector<std::string> choices = {""};
        for (const std::string& id : levels) if (id != fileId) choices.push_back(id);
        if (std::find(choices.begin(), choices.end(), level.next) == choices.end()) choices.push_back(level.next);
        std::string names = "none";
        int now = 0;
        for (size_t i = 1; i < choices.size(); i++) {
            const bool missing = std::find(levels.begin(), levels.end(), choices[i]) == levels.end();
            names += ";" + choices[i] + (missing ? " (missing)" : "");
            if (choices[i] == level.next) now = int(i);
        }
        int picked = now;
        GuiListView({20, 268, 360, 220}, names.c_str(), &nextScroll, &picked);
        if (picked != now && picked >= 0) { remember(); level.next = choices[picked]; }

        DrawText("THIS LEVEL", 20, 512, 22, gold);
        if (GuiButton({20, 544, 114, 44}, "Copy")) copyLevel();
        if (GuiButton({143, 544, 114, 44}, "Rename")) renameLevel();
        if (GuiButton({266, 544, 114, 44}, "Delete")) removeLevel();
        DrawText("Rename: first type the new\nLevel ID at the top.", 20, 602, 18, quiet);
    }
    void startPlay() {
        const std::string problem = levelProblem(level, set);
        if (!problem.empty()) { onCharacters = false; say(problem, true); return; }
        idEdit = false; textEdit = false; stroke = false; moving = false;
        art.forgetLooks();              // A look may have been changed on the character screen
        const std::string& hero = characters.chosenHero();
        if (!hero.empty()) play.reset(new HeroPlay(level, set, hero, art, true));
        else play.reset(new PlayTest(level, set, characters.chosen(), art, true));
    }
    void stepBack() {
        if (undo.empty()) { say("Nothing to undo"); return; }
        const UndoStep step = undo.back(); undo.pop_back();
        if (step.properties) {
            copyProperties(*step.properties, set);
            if (set.saveProperties(tileSetPath(set.id, ".txt"))) say("Tile properties undone, tile set " + set.id + " saved");
            else say("Could not save the tile properties", true);
            return;
        }
        const std::string oldSet = level.tileset;
        level = step.level;
        select(-1);
        dirty = true;
        if (level.tileset != oldSet) set.load(level.tileset);
        say("Undone");
    }
    void nextTileSet(int step) {
        const std::vector<std::string> sets = listTileSets();   // Read again, so new pictures show up
        if (sets.empty()) { say("No pictures in resources/tilesets", true); return; }
        const int count = int(sets.size());
        int now = int(std::find(sets.begin(), sets.end(), level.tileset) - sets.begin());
        now = now == count ? 0 : (now + step + count)%count;
        if (sets[now] != level.tileset) { remember(); level.tileset = sets[now]; }
        const std::string error = set.load(level.tileset);
        say(error.empty() ? "Tile set: " + level.tileset : error, !error.empty());
    }
    void importDropped() {
        FilePathList files = LoadDroppedFiles();
        std::string id, imported, error;
        for (unsigned i = 0; i < files.count; i++) {
            const std::string problem = importTileSet(files.paths[i], id);
            if (problem.empty()) imported = id; else error = problem;
        }
        UnloadDroppedFiles(files);
        if (!imported.empty()) {
            remember();
            level.tileset = imported;
            const std::string problem = set.load(imported);
            if (error.empty()) error = problem;
            tile = 0;
            if (tool == Units) { tool = Paint; select(-1); }
        }
        if (!error.empty()) say(error, true);
        else if (!imported.empty()) say("Imported tile set " + imported + ". This level uses it now (Ctrl+Z: old one).");
    }
    void resize(int dw, int dh) {
        const int w = std::max(MinWidth, std::min(level.width + dw, MaxWidth)), h = std::max(MinHeight, std::min(level.height + dh, MaxHeight));
        if (w == level.width && h == level.height) { say("Size limit: 20-200 wide, 12-60 high"); return; }
        remember();
        view.y += (h - level.height)*TileSize;      // Rows are added at the top: keep the picture still
        level.resize(w, h);
        select(-1);
    }

    Vector2 toWorld(Vector2 mouse) const { return {view.x + (mouse.x - mapArea.x)/zoom, view.y + (mouse.y - mapArea.y)/zoom}; }
    void put(int x, int y, int value) {     // A line from the last tile: fast strokes have no gaps
        const int steps = std::max(1, std::max(std::abs(x - lastX), std::abs(y - lastY)));
        for (int i = 0; i <= steps; i++)
            level.set(int(std::round(lastX + (x - lastX)*float(i)/steps)), int(std::round(lastY + (y - lastY)*float(i)/steps)), value);
        lastX = x; lastY = y;
    }
    void editMap() {
        const Vector2 mouse = GetMousePosition();
        const bool over = CheckCollisionPointRec(mouse, mapArea);
        if (over) {
            const float wheel = GetMouseWheelMove();
            if (wheel != 0) {               // Zoom around the mouse
                const Vector2 before = toWorld(mouse);
                zoom = std::max(.4f, std::min(zoom*(wheel > 0 ? 1.15f : 1/1.15f), 4.f));
                const Vector2 after = toWorld(mouse);
                view.x += before.x - after.x; view.y += before.y - after.y;
            }
            if (IsMouseButtonDown(MOUSE_BUTTON_MIDDLE)) {
                const Vector2 delta = GetMouseDelta();
                view.x -= delta.x/zoom; view.y -= delta.y/zoom;
            }
        }
        if (!idEdit && !textEdit && !IsKeyDown(KEY_LEFT_CONTROL)) {
            const float pan = 900*GetFrameTime()/zoom;
            view.x += pan*((IsKeyDown(KEY_D) || IsKeyDown(KEY_RIGHT)) - (IsKeyDown(KEY_A) || IsKeyDown(KEY_LEFT)));
            view.y += pan*((IsKeyDown(KEY_S) || IsKeyDown(KEY_DOWN)) - (IsKeyDown(KEY_W) || IsKeyDown(KEY_UP)));
        }
        // Part of the level always stays in view
        const float w = mapArea.width/zoom, h = mapArea.height/zoom, edge = TileSize*2;
        view.x = std::max(edge - w, std::min(view.x, level.width*TileSize - edge));
        view.y = std::max(edge - h, std::min(view.y, level.height*TileSize - edge));

        const Vector2 at = toWorld(mouse);
        const int x = int(std::floor(at.x/TileSize)), y = int(std::floor(at.y/TileSize));
        const bool left = IsMouseButtonDown(MOUSE_BUTTON_LEFT), right = IsMouseButtonDown(MOUSE_BUTTON_RIGHT);
        const bool pressed = IsMouseButtonPressed(MOUSE_BUTTON_LEFT) || IsMouseButtonPressed(MOUSE_BUTTON_RIGHT);
        if (!left && !right) stroke = false;
        if (tool == Settings) { if (over && pressed) idEdit = false; return; }
        if (tool == Goal) {
            if (over && pressed) {
                idEdit = false;
                if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) removeGoal();
                else if (level.inside(x, y)) placeGoal(x, y);
            }
            return;
        }
        if (tool == Units) { editUnits(over && level.inside(x, y), x, y, at); return; }
        if (over && pressed && level.inside(x, y)) {
            idEdit = false;
            if (tool == Start && left) placeStart(x, y);
            else { remember(); stroke = true; lastX = x; lastY = y; }
        }
        if (stroke && over) put(x, y, right || tool == Erase ? NoTile : tile);
    }
    void placeGoal(int x, int y) {
        if (x == level.goalX && y == level.goalY) return;
        Level next = level;
        next.goalX = x; next.goalY = y;
        if (!bodyFits(next, set, standOn(x, y))) { say("No room for the goal here", true); return; }
        if (touchesGoal(next, next.startPosition())) { say("Too close to the player start", true); return; }
        remember();
        level = next;
        say("Goal placed");
    }
    void removeGoal() {
        if (!level.hasGoal()) return;
        remember();
        level.goalX = level.goalY = -1;
        say("Goal removed");
    }
    void placeStart(int x, int y) {
        Level next = level;
        next.startX = x; next.startY = y;
        if (x == level.startX && y == level.startY) next.startFacing = -level.startFacing;
        if (!bodyFits(next, set, next.startPosition())) { say("No room for the player here", true); return; }
        if (touchesGoal(next, next.startPosition())) { say("Too close to the goal", true); return; }
        remember();
        level = next;
        say("Player start placed. Click it again to turn around.");
    }

    void select(int index) {
        selected = index;
        if (index >= 0) brush = level.units[index];
        textEdit = false; moving = false;
        std::snprintf(unitText, sizeof(unitText), "%s", brush.text.c_str());
    }
    int unitAt(Vector2 at) const {          // The last one is drawn on top
        for (int i = int(level.units.size()) - 1; i >= 0; i--) {
            const Vector2 p = standOn(level.units[i].x, level.units[i].y);
            if (CheckCollisionPointRec(at, {p.x - TileSize/2.f, p.y - BodyHead, TileSize, BodyHead + BodyFeet})) return i;
        }
        return -1;
    }
    bool unitFits(int x, int y) const {     // Room to stand and nobody else there
        for (int i = 0; i < int(level.units.size()); i++) if (i != selected && level.units[i].x == x && level.units[i].y == y) return false;
        return bodyFits(level, set, standOn(x, y));
    }
    void removeUnit(int index) {
        remember();
        level.units.erase(level.units.begin() + index);
        select(-1);
        say("Removed");
    }
    void editUnits(bool over, int x, int y, Vector2 at) {
        if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) moving = false;
        if (!over) return;
        const int hit = unitAt(at);
        if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT) && hit >= 0) { removeUnit(hit); return; }
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
            idEdit = false;
            if (hit >= 0) { select(hit); moving = true; moved = false; return; }
            const int old = selected;
            selected = -1;
            if (int(level.units.size()) >= MaxUnits) { selected = old; say("100 enemies and NPCs is the limit", true); return; }
            if (!unitFits(x, y)) { selected = old; say("No room here", true); return; }
            remember();
            brush.x = x; brush.y = y;
            level.units.push_back(brush);
            select(int(level.units.size()) - 1);
            say(TextFormat("Placed %s", unitNames[int(brush.kind)]));
        } else if (moving && selected >= 0 && (x != brush.x || y != brush.y) && unitFits(x, y)) {
            // The first move starts when the mouse leaves the unit, so a click never moves it
            if (!moved && hit == selected) return;
            if (!moved) { remember(); moved = true; }
            brush.x = x; brush.y = y;
            level.units[selected] = brush;
        }
    }
    // Writes the changed properties to the selected unit
    void applyBrush() {
        if (selected < 0) return;
        if (!changing) remember();
        changing = IsMouseButtonDown(MOUSE_BUTTON_LEFT) || textEdit;
        level.units[selected] = brush;
    }
    void drawUnitPanel() {
        if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT) && !textEdit) changing = false;
        DrawText("ENEMY / NPC", 20, 92, 22, GetColor(0xffdb9fff));
        int kind = selected < 0 ? int(brush.kind) : -1;     // While a unit is selected no button is lit
        const int before = kind;
        GuiToggleGroup({20, 126, 118.7f, 44}, "Sword;Archer;NPC", &kind);
        if (kind != before && kind >= 0) {  // Chooses what to place next; the selected unit stays as it is
            select(-1);
            brush = Unit{};
            brush.kind = UnitKind(kind);
            if (brush.kind == UnitKind::Npc) brush.text = "Hello!";
            select(-1);
        }
        DrawText(TextFormat("%s %s", selected < 0 ? "Next:" : "Selected:", unitNames[int(brush.kind)]), 20, 190, 22, RAYWHITE);
        const bool npc = brush.kind == UnitKind::Npc;
        if (!npc) {
            float hp = float(brush.hp);
            propertySlider({20, 226, 390, 32}, "HP", hp, MinUnitHp, MaxUnitHp, 10);
            if (int(hp) != brush.hp) { brush.hp = int(hp); applyBrush(); }
        }
        DrawText("Facing", 20, 282, 20, RAYWHITE);
        if (GuiButton({140, 274, 240, 36}, brush.facing > 0 ? "Right #115#" : "#114# Left")) { brush.facing = -brush.facing; applyBrush(); }
        DrawText("Picture", 20, 330, 20, RAYWHITE);
        const int step = int(GuiButton({344, 322, 36, 36}, ">")) - int(GuiButton({140, 322, 36, 36}, "<"));
        if (step) {                         // The normal picture, then all imported characters
            std::vector<std::string> looks = listCharacters();
            looks.insert(looks.begin(), "");
            const int count = int(looks.size()), now = int(std::find(looks.begin(), looks.end(), brush.look) - looks.begin());
            brush.look = now == count ? "" : looks[(now + step + count)%count];
            applyBrush();
        }
        BeginScissorMode(180, 322, 160, 36);
            DrawText(brush.look.empty() ? "normal" : brush.look.c_str(), 186, 330, 20, GetColor(0xffdb9fff));
        EndScissorMode();
        if (npc) {
            DrawText("Says when you are near:", 20, 374, 20, RAYWHITE);
            DrawRectangleRec({20, 400, 360, 40}, RAYWHITE);
            if (GuiTextBox({20, 400, 360, 40}, unitText, int(sizeof(unitText)), textEdit)) textEdit = !textEdit;
            if (brush.text != unitText) { brush.text = unitText; applyBrush(); }
        }
        if (selected >= 0 && GuiButton({20, 456, 360, 40}, "#143# Remove")) removeUnit(selected);
        DrawText("Click: place or select | Drag: move\nRight click: remove", 20, 508, 18, GetColor(0xa5b9b4ff));
    }

    void drawMap() {
        BeginScissorMode(int(mapArea.x), int(mapArea.y), int(mapArea.width), int(mapArea.height));
        DrawRectangleRec(mapArea, GetColor(0x141d27ff));
        Camera2D camera{};
        camera.offset = {mapArea.x, mapArea.y};
        camera.target = view;
        camera.zoom = zoom;
        const float w = level.width*TileSize, h = level.height*TileSize, line = 1/zoom;
        BeginMode2D(camera);
            drawSky({0, 0, w, h});
            drawTiles(level, set, {view.x, view.y, mapArea.width/zoom, mapArea.height/zoom});
            for (int x = 0; x <= level.width; x++) DrawLineEx({float(x*TileSize), 0}, {float(x*TileSize), h}, line, Fade(BLACK, .22f));
            for (int y = 0; y <= level.height; y++) DrawLineEx({0, float(y*TileSize)}, {w, float(y*TileSize)}, line, Fade(BLACK, .22f));
            DrawRectangleLinesEx({0, 0, w, h}, 2*line, GetColor(0xffcc55ff));

            if (level.hasGoal()) drawGoal(standOn(level.goalX, level.goalY), float(GetTime()));
            for (int i = 0; i < int(level.units.size()); i++) {
                const Vector2 p = standOn(level.units[i].x, level.units[i].y);
                art.drawIdle(level.units[i], p, WHITE);
                if (tool == Units) DrawRectangleLinesEx({p.x - TileSize/2.f, p.y - BodyHead, TileSize, BodyHead + BodyFeet}, 2*line,
                                                        i == selected ? GetColor(0xffcc55ff) : Fade(WHITE, .5f));
            }
            const Vector2 start = level.startPosition();
            characters.drawChosen(start, level.startFacing);
            const float tip = start.x + level.startFacing*32.f, back = start.x + level.startFacing*14.f;
            DrawLineEx({back, start.y}, {tip, start.y}, 3, GetColor(0xd83a3aff));
            DrawLineEx({tip, start.y}, {tip - level.startFacing*7, start.y - 6}, 3, GetColor(0xd83a3aff));
            DrawLineEx({tip, start.y}, {tip - level.startFacing*7, start.y + 6}, 3, GetColor(0xd83a3aff));

            const Vector2 mouse = GetMousePosition(), at = toWorld(mouse);
            const int x = int(std::floor(at.x/TileSize)), y = int(std::floor(at.y/TileSize));
            if (CheckCollisionPointRec(mouse, mapArea) && level.inside(x, y)) {
                const Rectangle cell{float(x*TileSize), float(y*TileSize), TileSize, TileSize};
                if (tool == Paint && set.texture.id) DrawTexturePro(set.texture, set.source(tile), cell, {0, 0}, 0, Fade(WHITE, .6f));
                DrawRectangleLinesEx(cell, 2*line, tool == Erase ? RED : WHITE);
            }
        EndMode2D();
        EndScissorMode();
    }

    void drawPalette() {
        DrawRectangleRec(palette, GetColor(0x56657aff));
        if (set.texture.id) DrawTexturePro(set.texture, {0, 0, float(set.texture.width), float(set.texture.height)}, palette, {0, 0}, 0, WHITE);
        const Color marks[] = {Color{0, 0, 0, 0}, GetColor(0x4f8fffff), GetColor(0x5fd06aff), GetColor(0xf04a4aff)};
        for (int i = 0; i < SetTiles; i++) {
            const Rectangle cell{palette.x + (i%SetColumns)*PaletteCell, palette.y + (i/SetColumns)*PaletteCell, PaletteCell, PaletteCell};
            DrawRectangleLinesEx(cell, 1, Fade(BLACK, .3f));
            DrawRectangleRec({cell.x + 3, cell.y + 3, 8, 8}, marks[int(set.kinds[i])]);     // Its kind, same colours as the legend
            if (i == tile) DrawRectangleLinesEx(cell, 4, GetColor(0xffcc55ff));
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(GetMousePosition(), cell)) {
                tile = i;
                if (tool != Paint) tool = Paint;
            }
        }
        // What the selected tile does. Belongs to the tile set, so it is the same in every level.
        if (!physicsChanged) copyProperties(set, oldProperties);
        int kind = int(set.kinds[tile]);
        GuiToggleGroup({palette.x, 506, 88.5f, 38}, "Empty;Solid;One-way;Hazard", &kind);
        for (int i = 1; i < 4; i++) DrawRectangleRec({palette.x + i*90.5f + 2, 537, 84, 5}, marks[i]);
        if (kind != int(set.kinds[tile]) && kind >= 0) {
            set.kinds[tile] = TileKind(kind);
            physicsChanged = true;
        }
        const bool hazard = set.kinds[tile] == TileKind::Hazard;
        float y = 556;
        if (set.kinds[tile] == TileKind::Empty) DrawText("Only a picture: no collision", 20, 560, 18, GetColor(0xa5b9b4ff));
        else for (const PhysicsField& f : physicsFields) if (f.hazard == hazard) {
            float& value = set.physics[tile].*f.value;
            const float old = value;
            propertySlider({20, y, 390, 28}, f.label, value, f.low, f.high, f.step);
            if (value != old) physicsChanged = true;
            y += 34;
        }
        if (physicsChanged && !IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
            physicsChanged = false;
            addUndo({level, std::make_shared<TileSet>(oldProperties)});
            if (set.saveProperties(tileSetPath(set.id, ".txt"))) say(TextFormat("Tile %d saved to tile set %s", tile, set.id.c_str()));
            else say("Could not save the tile properties", true);
        }
    }

    // Returns true for "Back"
    bool drawPanels() {
        DrawRectangle(0, 0, ScreenW, int(BarH), GetColor(0x2c3a4aff));
        DrawRectangle(0, int(BarH), int(PanelW), ScreenH - int(BarH), GetColor(0x243140ff));
        DrawRectangle(0, ScreenH - int(StatusH), ScreenW, int(StatusH), GetColor(0x1c2835ff));

        bool back = GuiButton({20, 16, 110, 44}, "#118# Back") && sure("back");
        DrawText("Level ID", 160, 28, 22, RAYWHITE);
        const std::string oldId = idText;
        DrawRectangleRec({264, 16, 330, 44}, RAYWHITE);
        if (GuiTextBox({264, 16, 330, 44}, idText, int(sizeof(idText)), idEdit)) idEdit = !idEdit;
        if (oldId != idText) dirty = true;
        if (GuiButton({610, 16, 130, 44}, "#2# Save")) save();
        if (GuiButton({750, 16, 120, 44}, "#8# New") && sure("new")) create();
        if (GuiButton({880, 16, 130, 44}, "#56# Undo")) stepBack();
        if (GuiButton({1400, 16, 220, 44}, "#149# Characters")) { idEdit = false; textEdit = false; onCharacters = true; characters.enter(); }
        if (GuiButton({1640, 16, 260, 44}, "#131# Play test (F5)")) startPlay();

        if (GuiButton({1030, 16, 220, 44}, "#142# Level settings")) { select(-1); tool = tool == Settings ? Paint : Settings; }
        if (tool == Settings) drawSettings();
        else if (tool == Units) drawUnitPanel();
        else {
            DrawText("TILE SET", 20, 92, 22, GetColor(0xffdb9fff));
            if (GuiButton({140, 86, 36, 36}, "<")) nextTileSet(-1);
            DrawText(level.tileset.c_str(), 260 - MeasureText(level.tileset.c_str(), 20)/2, 94, 20, RAYWHITE);
            if (GuiButton({344, 86, 36, 36}, ">")) nextTileSet(1);
            drawPalette();
        }

        const int oldTool = tool;
        GuiToggleGroup({20, 700, 70.4f, 44}, "Paint;Erase;Start;Enemy;Goal", &tool);
        if (tool != oldTool) {
            select(-1);
            if (tool == Goal) say("Click to place the flag, right click to remove it. Touching it wins the level.");
        }
        DrawText(TextFormat("Width %d", level.width), 20, 764, 20, RAYWHITE);
        if (GuiButton({120, 756, 34, 34}, "-")) resize(-1, 0);
        if (GuiButton({158, 756, 34, 34}, "+")) resize(1, 0);
        DrawText(TextFormat("Height %d", level.height), 208, 764, 20, RAYWHITE);
        if (GuiButton({308, 756, 34, 34}, "-")) resize(0, -1);
        if (GuiButton({346, 756, 34, 34}, "+")) resize(0, 1);

        DrawText("OPEN LEVEL", 20, 806, 22, GetColor(0xffdb9fff));
        std::string names;
        int current = -1;
        for (size_t i = 0; i < levels.size(); i++) {
            names += (i ? ";" : "") + levels[i];
            if (levels[i] == fileId) current = int(i);
        }
        int picked = current;
        if (!levels.empty()) GuiListView({20, 836, 360, 188}, names.c_str(), &scroll, &picked);
        if (picked != current && picked >= 0 && sure("open " + levels[picked])) open(levels[picked]);

        const char* hint = "LMB use tool | RMB erase | Wheel zoom | WASD or middle drag to move | Ctrl+S save | Ctrl+Z undo | F11 window";
        DrawText(hint, ScreenW - 20 - MeasureText(hint, 20), ScreenH - 32, 20, GetColor(0xa5b9b4ff));
        DrawText(TextFormat("%s%s", dirty ? "* " : "", status.c_str()), 20, ScreenH - 32, 20, bad ? GetColor(0xff9a8aff) : RAYWHITE);
        return back;
    }
public:
    Editor() {
        levels = listLevels();
        set.load(level.tileset);
        if (levels.empty()) create(); else open(levels[0]);
    }
    ~Editor() { set.unload(); }

    bool mayClose() {
        if (sure("close")) return true;
        onCharacters = false;
        play.reset();       // Show the warning
        return false;
    }
    // One frame, drawn on the canvas. Returns true to leave the editor.
    bool frame(float dt) {
        if (IsKeyPressed(KEY_F5)) { if (play) play.reset(); else startPlay(); }
        else if (play && IsKeyPressed(KEY_ESCAPE)) play.reset();
        if (play) {
            play->update(dt);
            play->draw(ScreenW, ScreenH);
            return false;
        }
        if (onCharacters) {
            const CharacterScreen::Result result = characters.frame(dt);
            if (result == CharacterScreen::Back) { onCharacters = false; art.forgetLooks(); }
            if (result == CharacterScreen::Play) startPlay();
            return false;
        }
        if (IsFileDropped()) importDropped();
        if (IsKeyPressed(KEY_ESCAPE)) idEdit = textEdit = false;
        if (IsKeyDown(KEY_LEFT_CONTROL)) {
            if (IsKeyPressed(KEY_S)) save();
            if (IsKeyPressed(KEY_Z) && !stroke) stepBack();
        }
        editMap();
        ClearBackground(GetColor(0x1c2835ff));
        drawMap();
        return drawPanels();
    }
};
} // namespace

bool runLevelEditor() {
    Editor editor;
    return runScreen([&](float dt) { return editor.frame(dt); }, [&] { return editor.mayClose(); });
}

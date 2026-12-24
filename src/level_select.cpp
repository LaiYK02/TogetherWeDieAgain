// Level and character select for levels made in the editor. See level_select.h.
#include "level_select.h"
#include "audio.h"
#include "hero_play.h"
#include "hero_select.h"
#include "level.h"
#include "play_test.h"
#include "raygui.h"
#include "screen.h"
#include <algorithm>
#include <cmath>
#include <memory>

namespace {
constexpr int ScreenW = 1920;
const Rectangle mapArea{560, 190, 820, 520};
const Color gold = GetColor(0xffdb9fff), quiet = GetColor(0xa5b9b4ff);

std::string joined(const std::vector<std::string>& names) {
    std::string all;
    for (size_t i = 0; i < names.size(); i++) all += (i ? ";" : "") + names[i];
    return all;
}

class LevelSelect {
    std::vector<std::string> levels = listLevels(), heroes = playableHeroes(), imported = listCharacters();
    std::vector<std::string> characters;    // What the list shows: the heroes, then the imported ones
    int levelIndex = 0, characterIndex = 0, levelScroll = 0, characterScroll = 0;
    Level level;
    TileSet set;
    SpriteCharacter character;              // The chosen one is this or the hero
    std::unique_ptr<Character> hero;
    UnitArt art;
    Background background;
    std::unique_ptr<LevelPlay> play;
    std::string problem, note, characterNote;   // problem: the level cannot be played
    bool readable = false;              // The level file could be loaded
    float time = 0;

    void chooseLevel(int index) {
        levelIndex = index;
        time = 0;
        note.clear();
        problem = level.load(levelPath(levels[index]));
        readable = problem.empty();
        if (!readable) return;
        note = set.load(level.tileset);         // Playable without its picture
        const std::string& missing = background.load(level.background);
        if (note.empty()) note = missing;
        const std::vector<std::string> music = listMusic();
        if (note.empty() && !level.music.empty() && std::find(music.begin(), music.end(), level.music) == music.end())
            note = "Music \"" + level.music + "\" is missing";
        problem = levelProblem(level, set);
    }
    void chooseCharacter(int index) {
        characterIndex = index;
        characterNote.clear();
        character.unload();
        hero.reset();
        if (index < int(heroes.size())) hero.reset(heroFactory(heroes[index].c_str())());
        else characterNote = character.load(imported[index - heroes.size()]);
    }
    void start() {
        if (hero) play.reset(new HeroPlay(level, set, heroes[characterIndex], art, false));
        else play.reset(new PlayTest(level, set, character.texture.id ? &character : nullptr, art, false));
    }
    void playNext() {                   // After winning; the list again when there is no next level
        play.reset();
        const std::string next = level.next;
        if (next.empty()) return;
        const int index = int(std::find(levels.begin(), levels.end(), next) - levels.begin());
        if (index == int(levels.size())) { note = "The next level \"" + next + "\" does not exist"; return; }
        chooseLevel(index);
        if (problem.empty()) start();
    }
    // Standing still, position like a body
    void drawChosen(Vector2 p, int facing, int frame) {
        if (hero) drawStanding(*hero, p, facing);
        else if (character.texture.id) character.draw(RowIdle, frame, {p.x, p.y + BodyFeet}, facing, WHITE);
        else drawDummy(p, facing, 0, false, WHITE);
    }

    void drawMap() {
        DrawRectangleRec(mapArea, GetColor(0x141d27ff));
        if (!readable) return;
        const float w = level.width*TileSize, h = level.height*TileSize, zoom = std::min(mapArea.height/h, 1.2f);
        // Wide levels slide from the left end to the right end and back
        const float hidden = std::max(0.f, w - mapArea.width/zoom), phase = hidden > 0 ? std::fmod(time*120/hidden, 2.f) : 0;
        Camera2D camera{};
        camera.offset = {mapArea.x, mapArea.y + (mapArea.height - h*zoom)/2};
        camera.target = {hidden*(phase < 1 ? phase : 2 - phase), 0};
        camera.zoom = zoom;
        BeginScissorMode(int(mapArea.x), int(mapArea.y), int(mapArea.width), int(mapArea.height));
        BeginMode2D(camera);
            background.draw({0, 0, w, h}, .5f);
            drawTiles(level, set, {camera.target.x, 0, mapArea.width/zoom, h});
            if (level.hasGoal()) drawGoal(standOn(level.goalX, level.goalY), time);
            for (const Unit& unit : level.units) art.drawIdle(unit, standOn(unit.x, unit.y), WHITE);
            drawChosen(level.startPosition(), level.startFacing, 0);
        EndMode2D();
        EndScissorMode();
        const int enemies = int(std::count_if(level.units.begin(), level.units.end(), [](const Unit& u) { return u.kind != UnitKind::Npc; }));
        DrawText(TextFormat("%d x %d tiles   |   %d enemies   |   %d NPCs", level.width, level.height, enemies, int(level.units.size()) - enemies),
                 int(mapArea.x), int(mapArea.y + mapArea.height) + 16, 24, RAYWHITE);
        DrawText(level.hasGoal() ? "To win: reach the flag" : enemies ? "To win: defeat all enemies" : "No goal: just walk around",
                 int(mapArea.x), int(mapArea.y + mapArea.height) + 48, 24, gold);
        std::string more;
        if (level.gravity != 100) more = "Gravity " + std::to_string(level.gravity) + "%";
        if (!level.next.empty()) more += (more.empty() ? "Next: " : "   |   Next: ") + level.next;
        DrawText(more.c_str(), int(mapArea.x + mapArea.width) - MeasureText(more.c_str(), 24), int(mapArea.y + mapArea.height) + 48, 24, quiet);
    }
    void drawCharacter() {
        const Rectangle area{1440, 470, 380, 240};
        DrawRectangleGradientV(int(area.x), int(area.y), int(area.width), int(area.height), GetColor(0x847aa2ff), GetColor(0xffcaa1ff));
        const float floorY = area.y + area.height - 36;
        DrawRectangleRec({area.x, floorY, area.width, 36}, GetColor(0x503c46ff));
        BeginScissorMode(int(area.x), int(area.y), int(area.width), int(area.height));
            Camera2D camera{};
            camera.offset = {area.x + area.width/2, floorY};
            camera.zoom = 3;
            BeginMode2D(camera);
                drawChosen({0, -BodyFeet}, 1, character.texture.id ? character.loopFrame(RowIdle, time) : 0);
            EndMode2D();
        EndScissorMode();
        const CharacterStats& s = character.stats;
        if (hero) DrawText("Hero with all skills", int(area.x), int(area.y + area.height) + 16, 24, RAYWHITE);
        else if (character.texture.id) DrawText(TextFormat("HP %.0f  |  Attack %.0f  |  Speed %.0f", s.hp, s.attackDamage, s.runSpeed), int(area.x), int(area.y + area.height) + 16, 24, RAYWHITE);
    }
public:
    LevelSelect() {
        for (const std::string& id : heroes) characters.push_back(heroLabel(id));
        for (const std::string& id : imported) characters.push_back(id + " (no skills)");
        if (!levels.empty()) chooseLevel(0);
        // Starts with the hero of the select screen
        const auto last = lastHeroChoice() ? std::find(heroes.begin(), heroes.end(), lastHeroChoice()) : heroes.end();
        if (!characters.empty()) chooseCharacter(last == heroes.end() ? 0 : int(last - heroes.begin()));
    }
    ~LevelSelect() { set.unload(); character.unload(); }

    // Returns true for "back to the heroes"
    bool frame(float dt) {
        if (play) {
            if (IsKeyPressed(KEY_M)) toggleMute();
            if (IsKeyPressed(KEY_ESCAPE)) play.reset();
            else if (play->cleared() && IsKeyPressed(KEY_ENTER)) playNext();
            else {
                play->update(dt);
                play->draw(ScreenW, 1080);
                return false;
            }
            time = 0;       // Not also read as Esc or Enter by the screen below
            return false;
        }
        time += dt;
        ClearBackground(GetColor(0x1c2835ff));
        const bool back = GuiButton({100, 65, 340, 70}, "#118# HEROES") || IsKeyPressed(KEY_ESCAPE);
        DrawText("MY LEVELS", (ScreenW - MeasureText("MY LEVELS", 80))/2, 60, 80, gold);

        DrawText("LEVEL", 100, 156, 26, gold);
        if (levels.empty()) {
            DrawText("No levels yet.\n\nMake one in the LEVEL EDITOR\nand save it.", 100, 200, 24, RAYWHITE);
        } else {
            const int count = int(levels.size());
            int picked = levelIndex;
            GuiListView({100, 190, 400, 520}, joined(levels).c_str(), &levelScroll, &picked);
            const int step = int(IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) - int(IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W));
            if (step) picked = (levelIndex + step + count)%count;
            if (picked >= 0 && picked != levelIndex) chooseLevel(picked);
            drawMap();
        }

        DrawText("CHARACTER", 1440, 156, 26, gold);
        if (characters.empty()) DrawText("None imported yet: you play\nthe simple test character.\n\nLEVEL EDITOR > Characters\nto import one.", 1440, 200, 24, RAYWHITE);
        else {
            const int count = int(characters.size());
            int picked = characterIndex;
            GuiListView({1440, 190, 380, 260}, joined(characters).c_str(), &characterScroll, &picked);
            const int step = int(IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D)) - int(IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_A));
            if (step) picked = (characterIndex + step + count)%count;
            if (picked >= 0 && picked != characterIndex) chooseCharacter(picked);
        }
        drawCharacter();

        const std::string warning = !problem.empty() ? problem : !note.empty() ? note : characterNote;
        if (!warning.empty()) DrawText(warning.c_str(), (ScreenW - MeasureText(warning.c_str(), 24))/2, 800, 24, GetColor(0xff9a8aff));
        const bool ready = !levels.empty() && problem.empty();
        if (!ready) GuiDisable();
        GuiSetStyle(DEFAULT, TEXT_SIZE, 30);
        const bool go = GuiButton({(ScreenW - 560)/2.f, 875, 560, 85}, "#131# PLAY") || IsKeyPressed(KEY_ENTER);
        GuiSetStyle(DEFAULT, TEXT_SIZE, 20);
        GuiEnable();
        const char* hint = "Up / Down level  |  Left / Right character  |  Enter to play  |  Esc back to heroes";
        DrawText(hint, (ScreenW - MeasureText(hint, 26))/2, 1000, 26, quiet);
        if (go && ready) start();
        return back;
    }
};
} // namespace

bool runLevelSelect() {
    LevelSelect select;
    return runScreen([&](float dt) { return select.frame(dt); }, [] { return true; });
}

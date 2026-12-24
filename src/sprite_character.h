#pragma once
// A character made from one picture and a list of numbers, no code needed.
// resources/characters/<id>.png : 6x6 frames of 128 px (768x768), one animation per row
// resources/characters/<id>.txt : its properties, written by the character screen
#include "raylib.h"
#include <string>
#include <vector>

constexpr int SheetCells = 6, SheetCell = 128, SheetSize = SheetCells*SheetCell;
enum SheetRow { RowIdle, RowRun, RowJump, RowAction, RowHurt, RowDeath, RowCount };
extern const char* const rowNames[RowCount];

// Player Properties. Distances are game pixels (640x360 grid), speeds are pixels per second.
struct CharacterStats {
    float hp = 100, runSpeed = 110, jumpHeight = 1.5f, dashSpeed = 320;     // jumpHeight in tiles; same feel as the heroes
    float attackDamage = 20, attackRange = 40;  // Range is measured from the player's centre
    float size = 75, feetRow = 127;             // Percent of the picture; row inside a frame where the feet stand
    bool facesLeft = false;                     // The picture is drawn looking left
    int frames[RowCount] = {6, 6, 6, 6, 6, 6};  // 0 = the row is empty: idle is shown instead
    float fps[RowCount] = {8, 12, 12, 14, 14, 8};
};
// Every number property with its name in the file, its label and its limits
struct StatField { const char* key; const char* label; float CharacterStats::* value; float low, high, step; };
extern const std::vector<StatField> statFields;

struct SpriteCharacter {
    std::string id;
    Texture2D texture{};            // id 0 = nothing loaded
    CharacterStats stats;

    std::string load(const std::string& newId);     // Both return an error, empty when fine
    std::string save() const;
    void unload();
    float length(SheetRow row) const;               // Seconds one round of the animation takes
    int loopFrame(SheetRow row, float time) const;  // Starts again at the end
    int onceFrame(SheetRow row, float time) const;  // Stays on the last frame
    void place(SheetRow row, int frame, Vector2 feet, int facing, Rectangle& source, Rectangle& dest) const;
    void draw(SheetRow row, int frame, Vector2 feet, int facing, Color tint) const;
};

std::string characterPath(const std::string& id, const char* extension);
std::vector<std::string> listCharacters();
CharacterStats detectStats(const Image& sheet);     // Counts the frames of every row and finds the feet
std::string saveStats(const CharacterStats& stats, const std::string& path);
std::string loadStats(CharacterStats& stats, const std::string& path);  // Leaves stats alone on an error
// Copies a picture into resources/characters and writes its first properties. Never replaces a character.
std::string importCharacter(const std::string& picture, std::string& newId);

// Characters made from a 6x6 sprite sheet. See sprite_character.h.
#include "sprite_character.h"
#include "level.h"      // File helpers
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

const char* const rowNames[RowCount] = {"idle", "run", "jump", "action", "hurt", "death"};
const std::vector<StatField> statFields = {
    {"hp",            "HP",            &CharacterStats::hp,           1,  500, 1},
    {"run_speed",     "Run speed",     &CharacterStats::runSpeed,     20, 300, 5},
    {"jump_height",   "Jump (tiles)",  &CharacterStats::jumpHeight,   0,  5,   .1f},
    {"dash_speed",    "Dash speed",    &CharacterStats::dashSpeed,    0,  700, 10},
    {"attack_damage", "Attack damage", &CharacterStats::attackDamage, 0,  200, 1},
    {"attack_range",  "Attack range",  &CharacterStats::attackRange,  10, 200, 1},
    {"size",          "Size %",        &CharacterStats::size,         25, 200, 1},
    {"feet_row",      "Feet row",      &CharacterStats::feetRow,      1,  128, 1},
};

std::string characterPath(const std::string& id, const char* extension) {
    return std::string(GetApplicationDirectory()) + "resources/characters/" + id + extension;
}
std::vector<std::string> listCharacters() {
    return listFiles(std::string(GetApplicationDirectory()) + "resources/characters", ".png");
}

CharacterStats detectStats(const Image& sheet) {
    CharacterStats stats;
    Image copy = ImageCopy(sheet);
    ImageFormat(&copy, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    const Color* pixels = static_cast<const Color*>(copy.data);
    // Lowest visible row of a frame, or -1 when it is empty
    auto bottom = [&](int row, int column) {
        for (int y = SheetCell - 1; y >= 0; y--) for (int x = 0; x < SheetCell; x++)
            if (pixels[(row*SheetCell + y)*copy.width + column*SheetCell + x].a > 40) return y;
        return -1;
    };
    for (int row = 0; row < RowCount; row++) {
        stats.frames[row] = 0;
        for (int column = 0; column < SheetCells; column++) if (bottom(row, column) >= 0) stats.frames[row] = column + 1;
    }
    const int feet = bottom(RowIdle, 0);
    if (feet >= 0) stats.feetRow = float(feet + 1);
    UnloadImage(copy);
    return stats;
}

std::string saveStats(const CharacterStats& stats, const std::string& path) {
    std::ostringstream out;
    out << "character 1\n";
    for (const StatField& field : statFields) out << field.key << ' ' << stats.*field.value << '\n';
    out << "faces_left " << int(stats.facesLeft) << '\n';
    for (int row = 0; row < RowCount; row++) out << rowNames[row] << ' ' << stats.frames[row] << ' ' << stats.fps[row] << '\n';
    return writeTextFile(path, out.str()) ? "" : "Could not write " + path;
}

std::string loadStats(CharacterStats& stats, const std::string& path) {
    std::ifstream in(path);
    if (!in) return "Could not open " + path;
    const std::string name = GetFileName(path.c_str());
    std::string key;
    int version = 0;
    if (!(in >> key >> version) || key != "character" || version != 1) return name + ": not a character file";
    CharacterStats next;            // A property that is not in the file keeps its normal value
    while (in >> key) {
        bool good = false;
        for (const StatField& field : statFields) if (key == field.key) {
            float value = 0;
            good = bool(in >> value) && value >= field.low && value <= field.high;
            next.*field.value = value;
        }
        if (key == "faces_left") { int value = 0; good = bool(in >> value); next.facesLeft = value != 0; }
        for (int row = 0; row < RowCount; row++) if (key == rowNames[row])
            good = bool(in >> next.frames[row] >> next.fps[row]) && next.frames[row] >= 0 && next.frames[row] <= SheetCells
                && next.fps[row] >= 1 && next.fps[row] <= 30;
        if (!good) return name + ": bad line \"" + key + "\"";
    }
    stats = next;
    return "";
}

std::string importCharacter(const std::string& picture, std::string& newId) {
    if (!IsFileExtension(picture.c_str(), ".png")) return "Only .png pictures can be imported";
    Image sheet = LoadImage(picture.c_str());
    if (!sheet.data) return "Could not read the picture";
    if (sheet.width != SheetSize || sheet.height != SheetSize) {
        const std::string size = std::to_string(sheet.width) + "x" + std::to_string(sheet.height);
        UnloadImage(sheet);
        return "The picture is " + size + ". It must be 768x768: 6x6 frames of 128 px";
    }
    const CharacterStats stats = detectStats(sheet);
    UnloadImage(sheet);
    if (!stats.frames[RowIdle]) return "Row 1 (idle) is empty. Is the background transparent and row 1 filled?";

    std::string id;
    const std::string error = copyPicture(picture, std::string(GetApplicationDirectory()) + "resources/characters", id);
    if (!error.empty()) return error;
    newId = id;
    return saveStats(stats, characterPath(id, ".txt"));
}

std::string SpriteCharacter::load(const std::string& newId) {
    unload();
    id = newId;
    Image sheet = LoadImage(characterPath(id, ".png").c_str());
    if (!sheet.data) return "Character \"" + id + "\" has no picture";
    if (sheet.width != SheetSize || sheet.height != SheetSize) { UnloadImage(sheet); return "\"" + id + "\" must be 768x768: 6x6 frames of 128 px"; }
    texture = LoadTextureFromImage(sheet);
    SetTextureFilter(texture, TEXTURE_FILTER_POINT);
    stats = detectStats(sheet);
    UnloadImage(sheet);
    // Without a .txt (picture copied in by hand) the detected values are used
    return FileExists(characterPath(id, ".txt").c_str()) ? loadStats(stats, characterPath(id, ".txt")) : "";
}
std::string SpriteCharacter::save() const { return saveStats(stats, characterPath(id, ".txt")); }
void SpriteCharacter::unload() {
    if (texture.id) UnloadTexture(texture);
    texture = Texture2D{};
}
float SpriteCharacter::length(SheetRow row) const { return std::max(1, stats.frames[row])/stats.fps[row]; }
int SpriteCharacter::loopFrame(SheetRow row, float time) const { return int(time*stats.fps[row])%std::max(1, stats.frames[row]); }
int SpriteCharacter::onceFrame(SheetRow row, float time) const { return std::min(int(time*stats.fps[row]), std::max(1, stats.frames[row]) - 1); }

void SpriteCharacter::place(SheetRow row, int frame, Vector2 feet, int facing, Rectangle& source, Rectangle& dest) const {
    if (!stats.frames[row]) { row = RowIdle; frame = 0; }
    const float scale = stats.size/100, side = SheetCell*scale;
    const bool flip = (facing < 0) != stats.facesLeft;
    source = {float(frame*SheetCell), float(row*SheetCell), flip ? -float(SheetCell) : float(SheetCell), SheetCell};
    dest = {feet.x - side/2, feet.y - stats.feetRow*scale, side, side};
}
void SpriteCharacter::draw(SheetRow row, int frame, Vector2 feet, int facing, Color tint) const {
    if (!texture.id) return;
    Rectangle source, dest;
    place(row, frame, feet, facing, source, dest);
    DrawTexturePro(texture, source, dest, {0, 0}, 0, tint);
}

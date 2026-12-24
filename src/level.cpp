// Level files, tile sets and tile collision. See level.h.
#include "level.h"
#include "background.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace {
const char KindLetters[] = ".#-^";
const std::string kindNames[UnitKinds] = {"swordsman", "archer", "npc"};
constexpr float Skin = .001f;       // Touching a tile's edge is not being inside it

bool goodSetSize(const Image& p) { return p.width == p.height && (p.width == SetColumns*64 || p.width == SetColumns*128); }
int tileOf(float v) { return int(std::floor(v/TileSize)); }

// Calls test(kind) for every tile the body overlaps
template<class Test> bool anyTile(const Level& level, const TileSet& set, Vector2 p, Test test) {
    for (int y = tileOf(p.y - BodyHead + Skin); y <= tileOf(p.y + BodyFeet - Skin); y++)
        for (int x = tileOf(p.x - BodyHalfWidth + Skin); x <= tileOf(p.x + BodyHalfWidth - Skin); x++)
            if (test(kindAt(level, set, x, y))) return true;
    return false;
}
} // namespace

// Written next to the target first, so a failed save cannot damage the old file
bool writeTextFile(const std::string& path, const std::string& text) {
    const std::string temporary = path + ".tmp";
    {
        std::ofstream out(temporary, std::ios::trunc);
        out << text;
        out.close();
        if (!out) { std::remove(temporary.c_str()); return false; }
    }
    std::remove(path.c_str());      // rename() does not replace files on Windows
    return std::rename(temporary.c_str(), path.c_str()) == 0;
}

std::vector<std::string> listFiles(const std::string& folder, const char* extension) {
    std::vector<std::string> names;
    if (!DirectoryExists(folder.c_str())) return names;
    FilePathList files = LoadDirectoryFiles(folder.c_str());
    for (unsigned i = 0; i < files.count; i++) {
        std::string name = GetFileNameWithoutExt(files.paths[i]);
        if (IsFileExtension(files.paths[i], extension) && validId(name)) names.push_back(name);
    }
    UnloadDirectoryFiles(files);
    std::sort(names.begin(), names.end());
    return names;
}

bool validId(const std::string& id) {
    if (id.empty() || id.size() > 32) return false;
    return std::all_of(id.begin(), id.end(), [](unsigned char c) { return c < 128 && (std::isalnum(c) || c == '_' || c == '-'); });
}
std::string levelPath(const std::string& id) { return std::string(GetApplicationDirectory()) + "levels/" + id + ".txt"; }
std::string tileSetPath(const std::string& id, const char* extension) {
    return std::string(GetApplicationDirectory()) + "resources/tilesets/" + id + extension;
}
std::vector<std::string> listLevels() { return listFiles(std::string(GetApplicationDirectory()) + "levels", ".txt"); }
std::vector<std::string> listTileSets() { return listFiles(std::string(GetApplicationDirectory()) + "resources/tilesets", ".png"); }

const std::vector<PhysicsField> physicsFields = {
    {"friction", "Friction %",     &TilePhysics::friction, 0,    100, 5,   false},
    {"speed",    "Walk speed %",   &TilePhysics::speed,    20,   200, 5,   false},
    {"push",     "Push (px/s)",    &TilePhysics::push,     -200, 200, 10,  false},
    {"bounce",   "Bounce (tiles)", &TilePhysics::bounce,   0,    8,   .5f, false},
    {"damage",   "Damage",         &TilePhysics::damage,   1,    200, 1,   true},
};

TileSet::TileSet() { std::fill(kinds, kinds + SetTiles, TileKind::Solid); }

std::string TileSet::loadProperties(const std::string& path) {
    std::ifstream in(path);
    const std::string name = GetFileName(path.c_str());
    TileSet next;
    for (TileKind& kind : next.kinds) {
        char letter = 0;
        if (!(in >> letter)) return name + ": tile kinds are missing";
        const size_t found = std::string(KindLetters).find(letter);
        if (found == std::string::npos) return name + ": unknown tile kind \"" + letter + "\"";
        kind = TileKind(found);
    }
    std::string line, key;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        int tile = 0;
        if (!(words >> key)) continue;      // Empty line
        if (key != "tile" || !(words >> tile) || tile < 0 || tile >= SetTiles) return name + ": bad line \"" + key + "\"";
        while (words >> key) {
            const auto field = std::find_if(physicsFields.begin(), physicsFields.end(), [&](const PhysicsField& f) { return key == f.key; });
            float value = 0;
            if (field == physicsFields.end() || !(words >> value) || value < field->low || value > field->high)
                return name + ": bad " + key + " of tile " + std::to_string(tile);
            next.physics[tile].*field->value = value;
        }
    }
    std::copy(next.kinds, next.kinds + SetTiles, kinds);
    std::copy(next.physics, next.physics + SetTiles, physics);
    return "";
}

bool TileSet::saveProperties(const std::string& path) const {
    std::ostringstream out;
    for (int i = 0; i < SetTiles; i++) out << KindLetters[int(kinds[i])] << (i%SetColumns == SetColumns - 1 ? "\n" : "");
    const TilePhysics normal;
    for (int i = 0; i < SetTiles; i++) {
        std::ostringstream changed;
        for (const PhysicsField& f : physicsFields)
            if (physics[i].*f.value != normal.*f.value) changed << ' ' << f.key << ' ' << physics[i].*f.value;
        if (!changed.str().empty()) out << "tile " << i << changed.str() << '\n';
    }
    return writeTextFile(path, out.str());
}

void TileSet::detectKinds(const Image& picture) {
    Image copy = ImageCopy(picture);
    ImageFormat(&copy, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    const Color* pixels = static_cast<const Color*>(copy.data);
    const int cell = copy.width/SetColumns;
    std::fill(kinds, kinds + SetTiles, TileKind::Empty);
    std::fill(physics, physics + SetTiles, TilePhysics{});
    for (int y = 0; y < cell*SetColumns; y++) for (int x = 0; x < cell*SetColumns; x++)
        if (pixels[y*copy.width + x].a > 40) kinds[y/cell*SetColumns + x/cell] = TileKind::Solid;
    UnloadImage(copy);
}

std::string TileSet::load(const std::string& newId) {
    unload();
    *this = TileSet{};
    id = newId;
    Image picture = LoadImage(tileSetPath(id, ".png").c_str());
    if (!picture.data) {        // Collision still works without the picture
        loadProperties(tileSetPath(id, ".txt"));
        return "Tile set \"" + id + "\" has no picture";
    }
    if (!goodSetSize(picture)) {
        UnloadImage(picture);
        return "\"" + id + "\" must be 8x8 tiles of 64 or 128 px (512x512 or 1024x1024)";
    }
    texture = LoadTextureFromImage(picture);
    SetTextureFilter(texture, TEXTURE_FILTER_POINT);
    detectKinds(picture);       // Used when there is no .txt yet, or a broken one
    UnloadImage(picture);
    const std::string properties = tileSetPath(id, ".txt");
    return FileExists(properties.c_str()) ? loadProperties(properties) : "";
}

std::string copyFile(const std::string& file, const std::string& folder, std::string& newId) {
    std::string type = GetFileExtension(file.c_str());
    for (char& c : type) c = char(std::tolower((unsigned char)c));
    std::string base = GetFileNameWithoutExt(file.c_str());
    for (char& c : base) if (!validId(std::string(1, c))) c = '_';
    base = base.substr(0, 28);      // Room for a number
    if (base.empty()) base = "file";
    std::string id = base;
    auto taken = [&](const char* extension) { return FileExists((folder + "/" + id + extension).c_str()); };
    for (int n = 2; taken(".png") || taken(".txt") || taken(type.c_str()) || taken(".ogg") || taken(".mp3") || taken(".wav"); n++) id = base + "_" + std::to_string(n);

    if (!DirectoryExists(folder.c_str())) MakeDirectory(folder.c_str());
    int size = 0;
    unsigned char* data = LoadFileData(file.c_str(), &size);
    const bool copied = data && SaveFileData((folder + "/" + id + type).c_str(), data, size);
    UnloadFileData(data);
    if (!copied) return "Could not copy the file to " + folder;
    newId = id;
    return "";
}

std::string importTileSet(const std::string& picture, std::string& newId) {
    if (!IsFileExtension(picture.c_str(), ".png")) return "Only .png pictures can be imported";
    Image image = LoadImage(picture.c_str());
    if (!image.data) return "Could not read the picture";
    TileSet set;
    std::string error;
    if (!goodSetSize(image)) {
        error = "The picture is " + std::to_string(image.width) + "x" + std::to_string(image.height) + ". A tile set must be 512x512 or 1024x1024 (8x8 tiles)";
        if (image.width == 768 && image.height == 768) error = "This looks like a character. Open Characters and drop it there.";
    } else {
        set.detectKinds(image);
        if (std::count(set.kinds, set.kinds + SetTiles, TileKind::Empty) == SetTiles) error = "The picture is empty";
    }
    UnloadImage(image);
    if (error.empty()) error = copyFile(picture, std::string(GetApplicationDirectory()) + "resources/tilesets", newId);
    if (error.empty() && !set.saveProperties(tileSetPath(newId, ".txt"))) error = "Could not write the properties of " + newId;
    return error;
}

void TileSet::unload() {
    if (texture.id) UnloadTexture(texture);
    texture = Texture2D{};
}

Rectangle TileSet::source(int tile) const {
    const float cell = float(texture.width)/SetColumns;
    return {(tile%SetColumns)*cell, (tile/SetColumns)*cell, cell, cell};
}

void Level::resize(int newWidth, int newHeight) {
    newWidth = std::max(MinWidth, std::min(newWidth, MaxWidth));
    newHeight = std::max(MinHeight, std::min(newHeight, MaxHeight));
    const int down = newHeight - height;        // Everything keeps its distance to the bottom
    std::vector<int> next(newWidth*newHeight, NoTile);
    for (int y = 0; y < newHeight; y++)
        for (int x = 0; x < newWidth; x++) next[y*newWidth + x] = at(x, y - down);
    tiles.swap(next);
    width = newWidth; height = newHeight;
    startX = std::min(startX, width - 1);
    startY = std::max(0, startY + down);
    if (hasGoal()) goalY += down;
    if (!inside(goalX, goalY)) goalX = goalY = -1;
    for (Unit& unit : units) unit.y += down;
    units.erase(std::remove_if(units.begin(), units.end(), [this](const Unit& u) { return !inside(u.x, u.y); }), units.end());
}

const std::vector<UnitField> unitFields = {
    {"attack", "Attack damage",    &Unit::attack, 1,   200, 1,   {12, 8},       true},
    {"speed",  "Walk speed",       &Unit::speed,  0,   300, 5,   {40, 40},      false},
    {"sight",  "Sight (px)",       &Unit::sight,  0,   640, 5,   {155, 218},    true},
    {"pause",  "Attack pause (s)", &Unit::pause,  .1f, 5,   .1f, {.88f, 1.35f}, true},
};
float unitStat(const Unit& unit, float Unit::* value) {
    if (unit.*value >= 0) return unit.*value;
    for (const UnitField& f : unitFields) if (f.value == value) return f.normal[unit.kind == UnitKind::Archer];
    return 0;
}
Vector2 standOn(int x, int y) { return {(x + .5f)*TileSize, float((y + 1)*TileSize) - BodyFeet}; }
Vector2 Level::startPosition() const { return standOn(startX, startY); }
float Level::pull() const { return BodyGravity*gravity/100; }

int relinkLevels(const std::string& from, const std::string& to) {
    int changed = 0;
    for (const std::string& id : listLevels()) {
        Level level;
        if (!level.load(levelPath(id)).empty() || level.next != from) continue;
        level.next = to == id ? "" : to;
        if (level.save(levelPath(id)).empty()) changed++;
    }
    return changed;
}
std::string deleteLevel(const std::string& id) {
    const std::string folder = std::string(GetApplicationDirectory()) + "levels/deleted";
    if (!DirectoryExists(folder.c_str())) MakeDirectory(folder.c_str());
    std::string target = folder + "/" + id + ".txt";
    for (int n = 2; FileExists(target.c_str()); n++) target = folder + "/" + id + "_" + std::to_string(n) + ".txt";
    return std::rename(levelPath(id).c_str(), target.c_str()) == 0 ? "" : "Could not delete " + id;
}

std::string Level::save(const std::string& path) const {
    std::ostringstream out;
    out << "level 1\ntileset " << tileset << "\nsize " << width << ' ' << height
        << "\nstart " << startX << ' ' << startY << ' ' << startFacing << "\ntiles\n";
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            char cell[8];
            if (at(x, y) == NoTile) std::snprintf(cell, sizeof(cell), " .");
            else std::snprintf(cell, sizeof(cell), "%2d", at(x, y));
            out << (x ? " " : "") << cell;
        }
        out << '\n';
    }
    if (gravity != 100) out << "gravity " << gravity << '\n';
    if (!next.empty()) out << "next " << next << '\n';
    if (!background.empty()) out << "background " << background << '\n';
    if (!music.empty()) out << "music " << music << ' ' << musicVolume << '\n';
    if (hasGoal()) out << "goal " << goalX << ' ' << goalY << '\n';
    // unit <kind> <x> <y> <facing> <hp> <look, - for the normal picture> <text>
    // stats <property> <value> ... : changed properties of the unit above
    for (const Unit& u : units) {
        out << "unit " << kindNames[int(u.kind)] << ' ' << u.x << ' ' << u.y << ' ' << u.facing << ' ' << u.hp
            << ' ' << (u.look.empty() ? "-" : u.look) << (u.text.empty() ? "" : " ") << u.text << '\n';
        std::ostringstream changed;
        for (const UnitField& f : unitFields) if (u.*f.value >= 0) changed << ' ' << f.key << ' ' << u.*f.value;
        if (!changed.str().empty()) out << "stats" << changed.str() << '\n';
    }
    return writeTextFile(path, out.str()) ? "" : "Could not write " + path;
}

std::string Level::load(const std::string& path) {
    std::ifstream in(path);
    if (!in) return "Could not open " + path;
    Level next;
    next.id = GetFileNameWithoutExt(path.c_str());
    std::string word;
    int version = 0;
    if (!(in >> word >> version) || word != "level" || version != 1) return next.id + ": not a level file";
    if (!(in >> word >> next.tileset) || word != "tileset" || !validId(next.tileset)) return next.id + ": bad tileset line";
    if (!(in >> word >> next.width >> next.height) || word != "size" || next.width < MinWidth || next.width > MaxWidth
        || next.height < MinHeight || next.height > MaxHeight) return next.id + ": bad size line";
    if (!(in >> word >> next.startX >> next.startY >> next.startFacing) || word != "start"
        || !next.inside(next.startX, next.startY) || std::abs(next.startFacing) != 1) return next.id + ": bad start line";
    if (!(in >> word) || word != "tiles") return next.id + ": no tiles";
    next.tiles.assign(next.width*next.height, NoTile);
    for (int& tile : next.tiles) {
        if (!(in >> word)) return next.id + ": tiles are missing";
        if (word == ".") continue;
        if (word.size() > 2 || !std::all_of(word.begin(), word.end(), [](unsigned char c) { return std::isdigit(c); })
            || std::stoi(word) >= SetTiles) return next.id + ": bad tile \"" + word + "\"";
        tile = std::stoi(word);
    }
    while (in >> word) {            // All of these lines are optional
        if (word == "goal") {
            if (next.hasGoal() || !(in >> next.goalX >> next.goalY) || !next.inside(next.goalX, next.goalY)) return next.id + ": bad goal line";
            continue;
        }
        if (word == "gravity") {
            if (!(in >> next.gravity) || next.gravity < MinGravity || next.gravity > MaxGravity) return next.id + ": bad gravity line";
            continue;
        }
        if (word == "next") {
            if (!next.next.empty() || !(in >> next.next) || !validId(next.next)) return next.id + ": bad next line";
            continue;
        }
        if (word == "background") {
            if (!next.background.empty() || !(in >> next.background) || !validBackground(next.background)) return next.id + ": bad background line";
            continue;
        }
        if (word == "music") {
            if (!next.music.empty() || !(in >> next.music >> next.musicVolume) || !validId(next.music) || next.musicVolume < 0 || next.musicVolume > 100)
                return next.id + ": bad music line";
            continue;
        }
        if (word == "stats") {
            std::string line, key;
            std::getline(in, line);
            std::istringstream values(line);
            if (next.units.empty() || next.units.back().kind == UnitKind::Npc) return next.id + ": bad stats line";
            while (values >> key) {
                float value = 0;
                const auto f = std::find_if(unitFields.begin(), unitFields.end(), [&](const UnitField& field) { return key == field.key; });
                if (f == unitFields.end() || !(values >> value) || !(value >= f->low && value <= f->high)) return next.id + ": bad stats line";
                next.units.back().*f->value = value;
            }
            continue;
        }
        Unit u;
        std::string kind;
        if (word != "unit" || !(in >> kind >> u.x >> u.y >> u.facing >> u.hp >> u.look)) return next.id + ": bad unit line";
        const auto found = std::find(kindNames, kindNames + UnitKinds, kind);
        if (found == kindNames + UnitKinds || !next.inside(u.x, u.y) || std::abs(u.facing) != 1 || u.hp < MinUnitHp || u.hp > MaxUnitHp
            || (u.look != "-" && !validId(u.look)) || next.units.size() >= size_t(MaxUnits)) return next.id + ": bad unit \"" + kind + "\"";
        u.kind = UnitKind(found - kindNames);
        if (u.look == "-") u.look.clear();
        std::getline(in, u.text);
        while (!u.text.empty() && std::isspace((unsigned char)u.text.back())) u.text.pop_back();    // Also a Windows line end
        u.text.erase(0, u.text.find_first_not_of(' ') == std::string::npos ? u.text.size() : u.text.find_first_not_of(' '));
        u.text = u.text.substr(0, MaxUnitText);
        next.units.push_back(u);
    }
    *this = next;
    return "";
}

TileKind kindAt(const Level& level, const TileSet& set, int x, int y) {
    if (x < 0 || x >= level.width) return TileKind::Solid;
    const int tile = level.at(x, y);
    return tile == NoTile ? TileKind::Empty : set.kinds[tile];
}

void drawTiles(const Level& level, const TileSet& set, Rectangle view) {
    const int left = std::max(0, tileOf(view.x)), right = std::min(level.width - 1, tileOf(view.x + view.width));
    const int top = std::max(0, tileOf(view.y)), bottom = std::min(level.height - 1, tileOf(view.y + view.height));
    for (int y = top; y <= bottom; y++) for (int x = left; x <= right; x++) {
        const int tile = level.at(x, y);
        if (tile == NoTile) continue;
        const Rectangle place{float(x*TileSize), float(y*TileSize), TileSize, TileSize};
        if (set.texture.id) DrawTexturePro(set.texture, set.source(tile), place, {0, 0}, 0, WHITE);
        else DrawRectangleRec(place, (x + y)%2 ? MAGENTA : PURPLE);     // Picture missing: still visible
    }
}

bool bodyFits(const Level& level, const TileSet& set, Vector2 position) {
    return !anyTile(level, set, position, [](TileKind kind) { return kind == TileKind::Solid; });
}
std::string levelProblem(const Level& level, const TileSet& set) {
    if (!bodyFits(level, set, level.startPosition())) return "The player start is inside a solid tile. Move it first.";
    if (level.hasGoal() && !bodyFits(level, set, standOn(level.goalX, level.goalY))) return "The goal is inside a solid tile. Move it first.";
    if (touchesGoal(level, level.startPosition())) return "The goal is at the player start. Move one of them first.";
    for (const Unit& u : level.units) if (!bodyFits(level, set, standOn(u.x, u.y)))
        return "The " + kindNames[int(u.kind)] + " at tile " + std::to_string(u.x) + ", " + std::to_string(u.y) + " is inside a solid tile. Move it first.";
    return "";
}
bool touchesGoal(const Level& level, Vector2 p) {
    if (!level.hasGoal()) return false;
    const Vector2 goal = standOn(level.goalX, level.goalY);
    return std::abs(goal.x - p.x) < 2*BodyHalfWidth && std::abs(goal.y - p.y) < BodyHead + BodyFeet;
}
float hazardDamage(const Level& level, const TileSet& set, Vector2 p) {
    float worst = 0;
    for (int y = tileOf(p.y - BodyHead + Skin); y <= tileOf(p.y + BodyFeet - Skin); y++)
        for (int x = tileOf(p.x - BodyHalfWidth + Skin); x <= tileOf(p.x + BodyHalfWidth - Skin); x++)
            if (kindAt(level, set, x, y) == TileKind::Hazard && level.inside(x, y)) worst = std::max(worst, set.physics[level.at(x, y)].damage);
    return worst;
}

const TilePhysics& groundPhysics(const Level& level, const TileSet& set, const Body& body) {
    static const TilePhysics normal;
    if (!body.grounded) return normal;
    // The tile under the middle counts; at an edge the one that still holds the body
    const int row = tileOf(body.position.y + BodyFeet + 1);
    for (float side : {0.f, -BodyHalfWidth + Skin, BodyHalfWidth - Skin}) {
        const int x = tileOf(body.position.x + side);
        const TileKind kind = kindAt(level, set, x, row);
        if (level.inside(x, row) && (kind == TileKind::Solid || kind == TileKind::OneWay)) return set.physics[level.at(x, row)];
    }
    return normal;
}

float approachSpeed(float speed, float wanted, float friction, float dt) {
    if (friction >= 100) return wanted;
    const float grip = friction/100, change = (40 + 1200*grip*grip)*dt;     // Pixels per second, every second
    return speed < wanted ? std::min(speed + change, wanted) : std::max(speed - change, wanted);
}

bool bounceBody(const Level& level, const TileSet& set, Body& body) {
    const float height = groundPhysics(level, set, body).bounce*TileSize;
    if (height <= 0) return false;
    body.verticalSpeed = -std::sqrt(2*BodyGravity*height);
    body.grounded = false;
    return true;
}

void moveBody(const Level& level, const TileSet& set, Body& body, float dx, float dy, bool dropDown) {
    // Short steps, so nothing is fast enough to skip a tile
    const int steps = std::max(1, int(std::ceil(std::max(std::abs(dx), std::abs(dy))/8)));
    dx /= steps; dy /= steps;
    body.grounded = body.hitWall = false;
    Vector2& p = body.position;
    for (int i = 0; i < steps; i++) {
        if (dx != 0) {
            p.x += dx;
            if (!bodyFits(level, set, p)) {     // Back to the edge of the tile
                if (dx > 0) p.x = tileOf(p.x + BodyHalfWidth - Skin)*TileSize - BodyHalfWidth;
                else p.x = (tileOf(p.x - BodyHalfWidth + Skin) + 1)*TileSize + BodyHalfWidth;
                dx = 0;
                body.hitWall = true;
            }
        }
        if (dy == 0) continue;
        const float oldFeet = p.y + BodyFeet;
        p.y += dy;
        const int row = dy > 0 ? tileOf(p.y + BodyFeet - Skin) : tileOf(p.y - BodyHead + Skin);
        bool blocked = false;
        for (int x = tileOf(p.x - BodyHalfWidth + Skin); x <= tileOf(p.x + BodyHalfWidth - Skin); x++) {
            const TileKind kind = kindAt(level, set, x, row);
            // One-way platforms only hold feet that were above them
            if (kind == TileKind::Solid || (kind == TileKind::OneWay && dy > 0 && !dropDown
                && oldFeet <= row*TileSize + Skin)) blocked = true;
        }
        if (!blocked) continue;
        if (dy > 0) { p.y = row*TileSize - BodyFeet; body.grounded = true; }
        else p.y = (row + 1)*TileSize + BodyHead;
        body.verticalSpeed = 0;
        dy = 0;
    }
}

#pragma once
// Level data, tile sets and tile collision. No editor or game code in here.
#include "raylib.h"
#include <string>
#include <vector>

constexpr int TileSize = 32;                // Game pixels (640x360 grid): one screen is 20 x 11.25 tiles
constexpr int SetColumns = 8, SetTiles = SetColumns*SetColumns;     // A tile set picture is 8x8 tiles
constexpr int NoTile = -1;
constexpr int MinWidth = 20, MaxWidth = 200, MinHeight = 12, MaxHeight = 60;    // In tiles

// What a tile does. The order is the order of the buttons in the editor (Empty is called "Decor" there).
enum class TileKind { Empty, Solid, OneWay, Hazard };

// How a tile feels. Friction, speed, push and bounce count while standing on it (solid and one-way).
struct TilePhysics {
    float friction = 100;       // 100 = starts and stops at once like the pier, 0 = ice
    float speed = 100;          // Percent of the walking speed: less for mud
    float push = 0;             // Conveyor belt: pixels per second, below 0 is to the left
    float bounce = 0;           // Throws up everything that lands on it, this many tiles high
    float damage = 20;          // Hazard only
};
struct PhysicsField { const char* key; const char* label; float TilePhysics::* value; float low, high, step; bool hazard; };
extern const std::vector<PhysicsField> physicsFields;

// resources/tilesets/<id>.png : 8x8 tiles of 64 or 128 px (so 512x512 or 1024x1024)
// resources/tilesets/<id>.txt : 8 lines of 8 letters, the kind of every tile: . empty  # solid  - one-way  ^ hazard
//   then one line for every tile with changed physics:  tile <0-63> <property> <value> ...
struct TileSet {
    std::string id;
    Texture2D texture{};                    // id 0 when the picture is missing or has a wrong size
    TileKind kinds[SetTiles];
    TilePhysics physics[SetTiles];
    TileSet();                              // Everything solid
    std::string loadProperties(const std::string& path);    // Returns an error and changes nothing when broken
    bool saveProperties(const std::string& path) const;
    void detectKinds(const Image& picture); // Empty pictures become empty tiles, all others solid
    std::string load(const std::string& newId); // Returns an error for the player, empty when fine
    void unload();
    Rectangle source(int tile) const;
};

enum class UnitKind { Swordsman, Archer, Npc };
constexpr int UnitKinds = 3, MinUnitHp = 10, MaxUnitHp = 1000, MaxUnits = 100;
constexpr size_t MaxUnitText = 60;
struct Unit {
    UnitKind kind = UnitKind::Swordsman;
    int x = 0, y = 0, facing = -1;          // Tile whose bottom edge it stands on
    int hp = 100;                           // NPCs cannot be hurt
    float attack = -1, speed = -1, sight = -1, pause = -1;  // See unitFields; below 0 = normal for its kind
    std::string look;                       // Imported character that replaces the normal picture, or empty
    std::string text;                       // What an NPC says when the player is near
};
// Properties of enemies that can be changed one by one
struct UnitField { const char* key; const char* label; float Unit::* value; float low, high, step; float normal[2]; bool archer; };
extern const std::vector<UnitField> unitFields;         // normal: of a swordsman, of an archer. archer: archers have it too
float unitStat(const Unit& unit, float Unit::* value);
Vector2 standOn(int x, int y);              // Centre of a body that stands on the bottom edge of this tile

// levels/<id>.txt, a text file so git can merge it
struct Level {
    std::string id = "level_1", tileset = "harbour";
    int width = 40, height = 12;
    int startX = 3, startY = 9, startFacing = 1;    // Tile whose bottom edge the player stands on
    int goalX = -1, goalY = -1;             // Tile the flag stands in, -1 = no goal
    std::vector<int> tiles;                 // Row by row from the top left, 0-63 or NoTile
    std::vector<Unit> units;                // Enemies and NPCs
    int gravity = 100;                      // Percent. Jumps start equally fast, so less gravity makes them higher
    std::string next;                       // Level ID played after winning this one, or empty

    std::string background;                 // See background.h
    std::string music;                      // See audio.h, or empty
    int musicVolume = 60;                   // Percent

    float pull() const;                     // The gravity in pixels per second, every second
    Level() : tiles(width*height, NoTile) {}
    bool hasGoal() const { return goalX >= 0; }     // Without one the level is won by defeating all enemies
    bool inside(int x, int y) const { return x >= 0 && y >= 0 && x < width && y < height; }
    int at(int x, int y) const { return inside(x, y) ? tiles[y*width + x] : NoTile; }
    void set(int x, int y, int tile) { if (inside(x, y)) tiles[y*width + x] = tile; }
    void resize(int newWidth, int newHeight);   // Grows and shrinks at the right and at the top
    Vector2 startPosition() const;          // Player centre
    std::string save(const std::string& path) const;    // Both return an error, empty when fine
    std::string load(const std::string& path);          // Leaves the level alone on an error
};

constexpr int MinGravity = 20, MaxGravity = 200;
// Points every level whose next level is "from" to "to" (empty = no next level). Returns how many.
int relinkLevels(const std::string& from, const std::string& to);
// Moves the file to levels/deleted, so it can be brought back by hand. Returns an error, empty when fine.
std::string deleteLevel(const std::string& id);

// Copies a tile set picture into resources/tilesets. Never replaces another one. Returns an error, empty when fine.
std::string importTileSet(const std::string& picture, std::string& newId);
// Copies a file to <folder>/<id>.<its type>; the id is its file name, cleaned, with a number when it is taken
std::string copyFile(const std::string& file, const std::string& folder, std::string& newId);

bool validId(const std::string& id);        // Letters, digits, _ and - only: it becomes a file name
bool writeTextFile(const std::string& path, const std::string& text);    // Keeps the old file when it fails
std::vector<std::string> listFiles(const std::string& folder, const char* extension);   // Valid ids only, sorted
std::string levelPath(const std::string& id);
std::string tileSetPath(const std::string& id, const char* extension);
std::vector<std::string> listLevels();
std::vector<std::string> listTileSets();

TileKind kindAt(const Level& level, const TileSet& set, int x, int y);  // Left and right of the level are walls
void drawTiles(const Level& level, const TileSet& set, Rectangle view); // view in game pixels

// Same size as the heroes: the position is the player's centre, the feet are 22 below it
constexpr float BodyHalfWidth = 8, BodyHead = 18, BodyFeet = 22;
struct Body {
    Vector2 position{};
    float verticalSpeed = 0;
    bool grounded = false;
    bool hitWall = false;       // Stopped by a wall in the last move
};
std::string levelProblem(const Level& level, const TileSet& set);    // Why it cannot be played, empty when it can
bool bodyFits(const Level& level, const TileSet& set, Vector2 position);
bool touchesGoal(const Level& level, Vector2 position);
float hazardDamage(const Level& level, const TileSet& set, Vector2 position);   // Of the worst hazard touched, or 0
constexpr float BodyGravity = 510;          // Same as the heroes
const TilePhysics& groundPhysics(const Level& level, const TileSet& set, const Body& body);     // Normal ground in the air
float approachSpeed(float speed, float wanted, float friction, float dt);   // Speeding up and braking on a tile
bool bounceBody(const Level& level, const TileSet& set, Body& body);        // Call after moveBody(); true when thrown up
// Moves and stops at tiles. dropDown: fall through the one-way platform under the feet.
void moveBody(const Level& level, const TileSet& set, Body& body, float dx, float dy, bool dropDown);

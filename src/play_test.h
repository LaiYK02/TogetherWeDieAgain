#pragma once
// Plays a level: F5 in the editor (testing) and MY LEVELS on the hero select screen. With an imported
// character, or a simple stand-in when there is none. Coded heroes are played by hero_play.cpp.
#include "background.h"
#include "level.h"
#include "sprite_character.h"
#include "units.h"

// What every way to play a level has in common
class LevelPlay {
protected:
    const Level& level;
    const TileSet& set;
    UnitWorld units;
    Background background;
    bool testing;                       // Started from the editor
    bool hasEnemies, done = false;      // done: the goal was reached, or every enemy defeated
    float clock = 0;                    // Stops when done
    float time = 0;                     // For the waving flag
    int falls = 0;
    void restart() { falls = 0; clock = 0; done = false; }
    void checkWon(float dt, Vector2 player, bool alive);
    Rectangle viewAt(Vector2 player) const;     // Follows the player but never shows anything outside the level
    void drawBackground(int screenWidth, int screenHeight, Rectangle view) const;
    void drawWorld(Rectangle view, const TimeStop* stop = nullptr);     // Tiles, goal and units
    void drawStatus(int x) const;
    void drawClear(int screenWidth) const;
public:
    LevelPlay(const Level& level, const TileSet& set, UnitArt& art, bool testing);     // All must outlive this
    virtual ~LevelPlay();
    LevelPlay(const LevelPlay&) = delete;
    LevelPlay& operator=(const LevelPlay&) = delete;
    bool cleared() const { return done; }
    virtual void update(float dt) = 0;
    virtual void draw(int screenWidth, int screenHeight) = 0;   // Fills the current render target
};

class PlayTest final : public LevelPlay {
    const SpriteCharacter* character;   // nullptr = the stand-in
    CharacterStats stats;
    int swing = 0;                      // Goes up with every attack
    TilePhysics ground;                 // Of the tile stood on last: a jump keeps it
    float speed = 0;                    // Sideways, without dash and conveyor belts
    Body body;
    int facing = 1;
    float hp = 100;
    float dashTime = 0, safeTime = 0, walkTime = 0;     // safeTime: cannot be hurt again yet
    float idleTime = 0, actionTime = -1, hurtTime = -1, deadTime = -1;  // Age of the animation, -1 = not playing
    bool moving = false;
    float length(SheetRow row) const;
    bool striking() const;              // The attack can hit now
    void respawn();                     // Also brings the enemies back, unless the level is cleared
    void hurt(float damage);
public:
    PlayTest(const Level& level, const TileSet& set, const SpriteCharacter* character, UnitArt& art, bool testing);    // All must outlive the play test
    void update(float dt) override;
    void draw(int screenWidth, int screenHeight) override;
};

void drawGoal(Vector2 position, float time);     // A chequered flag, position like a body
// The stand-in character, also shown at the player start in the editor
void drawDummy(Vector2 position, int facing, float walk, bool airborne, Color tint);

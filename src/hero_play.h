#pragma once
// Plays a level with one of the coded heroes, all skills included. The hero must ask terrain()
// (terrain.h) where the ground is.
#include "hero_rules.h"
#include "play_test.h"
#include "terrain.h"

struct LevelHero { const char* id; float deathTime; };   // Seconds from dying to the next try
extern const std::vector<LevelHero> levelHeroes;        // The heroes that can
std::vector<std::string> playableHeroes();              // Those that are in this build
std::string heroLabel(const std::string& id);           // For the character lists; never the id of an imported character
void drawStanding(const Character& hero, Vector2 position, int facing);     // Position like a body

class HeroPlay final : public LevelPlay, Terrain, Defender {
    CharacterFactory factory;
    float deathTime;            // Until the death animation is over
    std::unique_ptr<Character> hero;
    HitEffects effects;
    Player player;
    Body body;                  // The player's, moved by the level's collision
    Vector2 before{};           // Where the player was before this frame's movement
    TilePhysics ground;         // Of the tile stood on last: a jump keeps it
    float speed = 0, hazardTime = 0;    // Walking speed on slippery tiles; until spikes hurt again
    void respawn(bool died);
    void move(float dt);
    void settle();              // After the hero acted: walls stop what the hero moved
    void step(float dt, float realTime);
    GuardResult intercept(const IncomingAttack& attack, const Enemy& source) override { return hero->intercept(player, attack, source); }
    void hit(int damage, GuardResult guard, Vector2 contact) override;

    bool onGround(const Player&) const override { return body.grounded; }
    float floorBelow(Vector2 from) const override;
    float reach(Vector2 from, float x) const override;
    float clearDistance(Vector2 from, int dir, float distance) const override;
    bool solid(Vector2 point) const override;
    float edgeDistance(Vector2 from, int dir) const override { return clearDistance(from, dir, 700); }
    bool hitsGround(Vector2 from, Vector2& to) const override;
    bool outside(Vector2 point) const override { return !CheckCollisionPointRec(point, view()) || solid(point); }
    float flightTop() const override { return BodyHead; }
    bool inView(size_t enemy) const override { return CheckCollisionPointRec(units.enemyPosition(enemy), view()); }
    Rectangle view() const override;
    float enemyY(size_t enemy) const override { return units.enemyPosition(enemy).y; }
    bool canHit(Vector2 from, size_t enemy, float height) const override { return units.reachable(from, enemy, height); }
    float previousX(float) const override { return before.x; }
    float previousY(float) const override { return before.y; }
    bool caughtOnEdge() const override { return body.grounded; }
    void cancelJump(Player& p) override { glide(p); body.grounded = true; }
    void glide(Player& p) override;
public:
    HeroPlay(const Level& level, const TileSet& set, const std::string& hero, UnitArt& art, bool testing);
    ~HeroPlay() override { if (levelTerrain() == this) levelTerrain() = nullptr; }
    void update(float dt) override;
    void draw(int screenWidth, int screenHeight) override;
};

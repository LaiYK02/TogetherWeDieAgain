#pragma once
// Enemies and NPCs of a level: their pictures and what they do in the play test.
#include "character.h"      // Enemy: how the coded heroes see the enemies
#include "level.h"
#include "sprite_character.h"
#include <map>
#include <memory>

extern const char* const unitNames[];       // By UnitKind, also the names in the level file

// Pictures of all units. Shared by the editor and the play test.
class UnitArt {
    Texture2D skeletons[2][2]{};            // [archer][attacking]
    Texture2D silhouettes[2][2]{};          // The same in white
    std::map<std::string, std::unique_ptr<SpriteCharacter>> looks;
    std::map<std::string, Texture2D> lookSilhouettes;
public:
    UnitArt();
    ~UnitArt();
    UnitArt(const UnitArt&) = delete;
    UnitArt& operator=(const UnitArt&) = delete;
    void forgetLooks();                     // Reads the imported characters again when they are next needed
    const SpriteCharacter* look(const std::string& id);     // nullptr: use the normal picture
    void drawNormal(UnitKind kind, Vector2 position, int facing, bool attacking, float walk, Color tint) const;
    void drawIdle(const Unit& unit, Vector2 position, Color tint);
    // Picture and white silhouette of an enemy, for the time stop
    struct Pictures { Texture2D body, mask; Rectangle source, dest; };
    Pictures pictures(const Unit& unit, SheetRow row, int frame, Vector2 position, int facing, bool attacking);
};

// A coded hero can block, return or dodge each attack by itself; without one update() adds up the damage
struct Defender {
    virtual ~Defender() = default;
    virtual GuardResult intercept(const IncomingAttack& attack, const Enemy& source) = 0;
    virtual void hit(int damage, GuardResult guard, Vector2 contact) = 0;
};

// Everything alive during a play test
class UnitWorld {
    struct Actor {
        Unit unit;
        Body body;
        float hp = 0, cooldown = .5f, push = 0, speed = 0, spikes = 0, walk = 0, idle = 0;
        float attackAge = -1, hurtAge = -1, deadAge = -1;   // -1 = not happening
        TilePhysics ground;             // Of the tile stood on last: a jump keeps it, like the player
        int facing = 1, lastSwing = 0;
        bool moving = false, talking = false;
        EnemyEffect effect;             // Put on it by a hero: slowed or bound, with damage over time
        float forcedTime = 0;           // A skill moves it
        int stored = 0;                 // Damage taken while time stands still
    };
    struct Arrow { Vector2 position, velocity; size_t source; float damage; };
    struct Number { Vector2 position; int value; float age; };
    const Level& level;
    const TileSet& set;
    UnitArt& art;
    std::vector<Actor> actors;
    const Actor* enemy(size_t index) const;     // Without the NPCs; nullptr = no such enemy
    std::vector<Arrow> arrows;
    std::vector<Number> numbers;
    static Enemy asEnemy(const Actor& a);
    float updateEnemy(Actor& a, size_t index, float dt, Vector2 player, bool playerAlive, bool dodging, Defender* defender);
    float advanceEffect(Actor& a, float dt, bool stopped = false);  // Returns the time that passes for this enemy
    void drawActor(const Actor& a, const TimeStop* stop, Vector2 view);
public:
    UnitWorld(const Level& level, const TileSet& set, UnitArt& art);
    void reset();
    // Returns the damage the player takes in this step. Arrows fly through a dodging player.
    float update(float dt, Vector2 player, bool playerAlive, bool dodging, Defender* defender = nullptr);
    // The player's attack. Every enemy is hit once per swing (a number that goes up).
    void strike(Vector2 player, int facing, float range, float damage, int swing);
    // For coded heroes: the enemies without the NPCs, always in the same order. The hero changes the
    // list like on the pier; heroActed() then does it to the real ones and returns who lost health.
    struct Hit { Vector2 position; int damage; };
    std::vector<Enemy> enemies() const;
    std::vector<Hit> heroActed(const std::vector<Enemy>& before, const std::vector<Enemy>& after, float playerX, int facing, float dt, bool timeStopped);
    void updateStopped(float dt);           // While time stands still only effects go on; their damage waits
    std::vector<Hit> releaseStored();       // Time goes on: all damage of the time stop at once
    Vector2 enemyPosition(size_t enemy) const;
    bool reachable(Vector2 from, size_t enemy, float height) const;     // Not too high or low, no wall between
    int enemiesLeft() const;
    void draw(const TimeStop* stop = nullptr, Vector2 view = {0, 0});   // view: top left corner
};

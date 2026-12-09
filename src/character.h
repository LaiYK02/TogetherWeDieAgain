#pragma once
#include "raylib.h"
#include <algorithm>
#include <vector>

// Logical pixels on the single training platform. The position is the orb centre.
struct Player {
    Vector2 position{70, 242};
    float verticalSpeed = 0, dashTime = 0, guardTime = 0, invulnerable = 0;
    int facing = 1, hp = 100;
    float mana = 100, stamina = 100;
    bool blocking = false;
    float parryTime = 0;    // A hit taken while this is above 0 becomes a perfect block
    float perfectTime = 0;  // Time left of a perfect block: this player is slowed and cannot be hurt
    int blockedHits = 0;    // Goes up by 1 for every normal block, so heroes can animate it
    float staggerTime = 0;  // Time left of the stagger after being hurt: cannot walk, jump or attack
    int hurtHits = 0;       // Goes up by 1 for every hit that hurts, so heroes can animate it
    bool attackPressed = false; // LMB pressed this frame, or during a stagger that has just ended
    bool attackQueued = false;  // LMB pressed during a stagger (main.cpp only)
    float deadTime = 0;     // Time since this player died
    float shadow = 1;       // How visible the shadow on the ground is, 0..1
    bool staggered() const { return staggerTime > 0; }
    bool dodging() const { return dashTime > 0; }   // Cannot be targeted or hit; arrows fly through
};

constexpr int EnemyMaxHp = 300;
struct Enemy {
    bool archer;
    float x, cooldown = 0, windup = 0;
    int hp = EnemyMaxHp, facing = -1, platform = 0;
    float deadTime = 0;     // Time since it was killed
};

// A hero can intercept a live attack before its ordinary body-hit check.
struct IncomingAttack {
    size_t source;
    bool projectile;
    Vector2 from, to, velocity;
    int damage;
    float windup; // Remaining melee windup; zero for released attacks.
};
enum class GuardResult { Standard, PassThrough, Intercepted };

// Add a .cpp beside main.cpp. Define a Character subclass and one file-local
// RegisterCharacter<YourClass> object. Select it with main.exe --hero <id>.
struct Character {

    virtual void update(Player&, std::vector<Enemy>&, float dt) = 0;
    virtual GuardResult intercept(Player&, const IncomingAttack&, const Enemy&) { return GuardResult::Standard; }
    virtual void updateDead(Player&, float) {}  // Runs instead of update() after the player dies: death animation
    virtual void draw(const Player&) const = 0;
    virtual ~Character() = default;
};
using CharacterFactory = Character* (*)();
struct CharacterEntry { const char* id; CharacterFactory create; };
inline std::vector<CharacterEntry>& characters() {
    static std::vector<CharacterEntry> registry;
    return registry;
}
template<class T> struct RegisterCharacter {
    explicit RegisterCharacter(const char* id) {
        characters().push_back({id, []() -> Character* { return new T(); }});
    }
};


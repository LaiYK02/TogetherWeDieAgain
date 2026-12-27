#pragma once
#include "raylib.h"
#include <algorithm>
#include <cmath>
#include <vector>

// Skill bar slots, drawn by main.cpp at the bottom of the screen. Shift (dash) has its own slot.
enum SkillSlot { SkillQ, SkillE, SkillR, Ultimate, SkillCount };   // Ultimate = F, the big middle slot
struct Cooldown {
    float total = 0, left = 0;  // Seconds
    float readyAge = -1;        // Time since it came off cooldown, for the ready flash (main.cpp)
    void start(float seconds) { total = left = seconds; readyAge = -1; }
    bool ready() const { return left <= 0; }
};

struct MovementSettings {
    float runSpeed = 110;
    float dashSpeed = 320;
    float dashCost = 22;
    float dashDuration = 0.14f;
    float heldDashDuration = 0; // Optional total duration when Shift stays held.
    bool dashHasCooldown = true;
    float jumpTimeScale = 1;
    float jumpBufferTime = 0;
    int idleDashFacing = 0;    // Optional facing override when no direction is held.
    bool directionalAirDash = false;
    float maxFallSpeed = 0; // Zero leaves gravity unrestricted.
};

// World clock and stateless drawing hooks survive training hero switches.
struct TimeStop {
    double remaining=0;
    void (*background)(float)=nullptr;
    void (*spirit)(float,Texture2D,Texture2D,Rectangle,Rectangle,int,float)=nullptr;
    float casterX=0; // Fixed at release, even if the player crosses a frozen enemy.
    void (*onSecond)(int)=nullptr;
    bool advance(double dt) {
        int prior=int(std::ceil(remaining-.000001));
        remaining-=dt;
        int now=int(std::ceil(remaining-.000001));
        if(onSecond && now<prior) onSecond(std::max(0,now));
        return remaining<=.000001;
    }
};

// Logical pixels on the single training platform. The position is the orb centre.
struct Player {
    TimeStop timeStop{};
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
    bool dashCanExtend = false; // The original Shift press is still held during a short dash.
    bool airDashUsed = false, airDashStarted = false;
    Vector2 airDashDir{};
    bool airDashing() const { return airDashDir.x != 0 || airDashDir.y != 0; }
    float jumpBuffer = 0;      // Time left to use a jump press on landing
    float deadTime = 0;     // Time since this player died
    float shadow = 1;       // How visible the shadow on the ground is, 0..1
    Cooldown dash;          // Shift: main.cpp starts it with its short dash and takes no new Shift
                            // press until it is over. A hero with a longer dash restarts it with that length.
    Cooldown skills[SkillCount];    // Start one with p.skills[SkillQ].start(seconds); main.cpp counts it down
    // Non-owning party roster. The arena must refresh it when players join or leave.
    // Empty in solo training. Each ally should appear once.
    std::vector<Player*> teammates;
    bool staggered() const { return staggerTime > 0; }
    bool dodging() const { return dashTime > 0; }   // Cannot be targeted or hit; arrows fly through
};

constexpr float GuardHoldTime = .16f;
constexpr int EnemyMaxHp = 300;
// World-time effects belong to the target, even if the caster switches heroes.
struct EnemyEffect {
    float remaining=0, speed=1, bonusDamage=0;
    void (*draw)(float x,float remaining)=nullptr;
    float carry=0; // Retain fractional bonus damage across successive hits.
    int ticksLeft=0, tickDamage=0;
    float tickInterval=0; // Final tick lands at expiry.
};
struct Enemy {
    bool archer;
    float x, cooldown = 0, windup = 0;
    int hp = EnemyMaxHp, facing = -1, platform = 0;
    float deadTime = 0;     // Time since it was killed
    bool boss=false;
    EnemyEffect effect{};
    float forcedMoveTime=0; // A displacement skill temporarily controls movement and interrupts windup.
    int storedDamage=0;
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
    virtual MovementSettings movementSettings() const { return {}; }
    virtual Image skillIcon(int /* -1 for dash, otherwise SkillSlot */) const { return {}; }
    virtual bool customCombatSounds() const { return false; }
    virtual GuardResult intercept(Player&, const IncomingAttack&, const Enemy&) { return GuardResult::Standard; }
    virtual int incomingDamage(int amount) const { return amount; }
    virtual bool useParryCamera() const { return true; }
    virtual bool showControlHints() const { return true; }
    // Only called on actual HP loss. Return the requested camera shake time in seconds.
    virtual float onHurt(Vector2 /*contact*/) { return 0; }
    virtual void drawScreenEffects() const {} // Screen space, behind the HUD.
    virtual void updateDead(Player&, float) {}  // Runs instead of update() after the player dies: death animation
    virtual void onRevive() {}  // New instance after resetting a defeated player.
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


#include "character.h"
#include <cmath>
#include <string>

// Enjin - oni samurai. Run with: main.exe --hero enjin
// main.cpp owns walking, jumping, guarding and stamina; this file adds the sprites,
// the 5-hit combo, the guard animations and Enjin's own dash on top of that.
namespace {
constexpr float FrameSize = 256;        // Every frame of every sheet is 256x256
constexpr float SpriteScale = 0.375f;   // Sheet pixels -> game pixels
constexpr float FootRow = 190;          // Row inside a frame where the feet stand
constexpr float GroundY = 242;          // Player centre when standing on the pier
constexpr float FootOffset = 22;        // Player centre -> pier surface
constexpr float LeftEdge = 17, RightEdge = 623;

constexpr int ComboCount = 5;
constexpr float AttackFps = 18;
constexpr float ComboWindow = 1.0f;     // Seconds to continue the combo before it restarts
constexpr int AttackDamage = 20;
constexpr float AttackLunge = 16;       // Each attack steps this far forward by itself
constexpr float LungeFrom = 0.05f, LungeTo = 0.45f, LungeStop = 14;   // When it steps; stops this close to an enemy
constexpr float ChaseDistance = 16, ChaseSpeed = 160;   // Follows an enemy it knocks away, so the next hit lands too
constexpr int ThrustAttack = 3;         // The 4th attack ends in a thrust that darts forward
constexpr float ThrustDistance = 26, ThrustFrom = 9.5f, ThrustTo = 11.5f;   // In frames
constexpr float InterruptCooldown = 0.88f;  // A melee enemy hit while winding up loses its swing and waits this long
constexpr float AttackReach = 54, ThrustReach = 64, AttackHeight = 27;

// When each attack hurts, in frames counted from 0. Every row hits each enemy once.
struct HitWindow { int attack, first, last; bool bothSides; float reach; };
constexpr HitWindow hitWindows[] = {
    {0,  2,  2, false, AttackReach}, {0,  4,  5, false, AttackReach}, {0,  8,  9, false, AttackReach},
    {1,  3,  4, false, AttackReach},
    {2,  3,  4, false, AttackReach}, {2,  8,  9, false, AttackReach},
    {3,  2,  2, false, AttackReach}, {3, 10, 11, false, ThrustReach},
    {4,  5,  8, true,  AttackReach}, {4, 11, 12, false, AttackReach},
};

// Last attack: steps back first, then leaps forward between these frames
constexpr float BackstepDistance = 28, BackstepTo = 3.5f;
constexpr float HopStart = 4, HopEnd = 11;
constexpr float HopHeight = 90*SpriteScale, HopDistance = 180*SpriteScale;
constexpr float HopFallSpeed = 900*SpriteScale;

constexpr int DashFrames = 17, DashStart = 5;     // Skips the crouch so the dash bursts out at once
constexpr float DashFps = 25;
constexpr float DashCost = 22;                    // Stamina main.cpp charges per Shift press
constexpr float DashHold = 0.05f;                 // Kept in Player::dashTime while dashing

constexpr float GuardFps = 18;
constexpr int RaiseFrames = 3, SwapFrames = 5, PerfectFrames = 6, LowerFrames = 2;

// Perfect block flash: white burst, gold rays, rainbow ring. Timed in our own dt, which the
// perfect block slows to a quarter, so it plays in slow motion
constexpr int ParryFrames = 8;
constexpr float ParryFrameTime = 0.016f;
constexpr float ParryReach = 18, ParryHeight = 10, ParrySize = 96;   // Where the blades meet; drawn size

constexpr int HurtFrames = 7;
constexpr float HurtFps = 18;

// Death: kneels on the sword (seconds per frame), turns to ash, and the wind leaves only the sword
const float deathTimes[] = {.06f, .06f, .10f, .14f, .16f, .08f, .12f, .14f, .40f, .20f, .14f, .14f, .50f};
constexpr int DeathFrames = sizeof(deathTimes)/sizeof(deathTimes[0]), AshFrames = 29, AshBlow = 8;   // The wind starts at frame AshBlow
constexpr float AshFps = 12;

constexpr float JumpSpeed = 222, LandTime = 0.12f;
enum JumpFrame { JumpTakeoff = 1, JumpRise, JumpApex, JumpFall, JumpLand };
enum class State { Idle, Walk, Air, Land, Attack, Dash, Hurt, Dead,
                   Guard,       // Sword raised, held on the last frame
                   GuardHit,    // Blocked a hit: swaps hands, then holds the new pose
                   Perfect,     // Perfect block: the sword bounces up
                   Lower };     // Puts the sword away

// Pixels travelled during each dash frame: slow in, burst, slow out
const float dashStep[DashFrames] = {0,0,0,0,-2,36,110,120,62,20,8,3,0,0,0,0,0};
float dashDistance(float frame) {
    float total = 0;
    for (int i = 0; i < DashFrames && frame > i; i++)
        total += dashStep[i]*std::min(frame - i, 1.0f);
    return total*SpriteScale;
}

// Part of a step between from and to that is finished at t (0..1), eased
float stepProgress(float t, float from, float to) {
    t = std::max(0.f, std::min((t - from)/(to - from), 1.f));
    return t*t*(3 - 2*t);
}

class Enjin final : public Character {
    Texture2D idle{}, walk{}, jump{}, dash{}, attack[ComboCount]{};
    Texture2D guard{}, guardSwap[2]{}, guardWalk[2]{}, swapWalk[2]{}, perfect{}, hurt{}, death{}, ash{}, parryFlash{};   // guardSwap[0]: left hand to right hand, [1]: back
    State state = State::Idle;
    float stateTime = 0, comboTime = ComboWindow, hop = 0;
    int comboStep = 0, nextCombo = 0, facing = 1;
    bool queued = false, dashKeepsCombo = false, hopping = false;
    int guardHand = 0, swapFrom = 0;    // 0 = left hand up, hilt to the left; 1 = right hand
    int seenHurts = -1;                 // Last Player::hurtHits; -1 = not read yet
    bool hurtKeepsCombo = false;        // Hit during an attack: the combo can go on after it
    int seenBlocks = -1;                // Last Player::blockedHits; -1 = not read yet
    float lastPerfect = 0, guardWalkTime = 0;
    float parryAge = -1;                // Time since the perfect block flash began; below 0 = none
    Vector2 parryAt{};
    int parryFacing = 1;
    bool guardMoving = false;           // Walking with the sword raised
    float lastX = 0, lastY = GroundY;
    int hitWindow = -1;                 // Row of hitWindows last in use
    float chase = 0;                    // Distance left to follow a knocked back enemy
    std::vector<bool> struck;           // Enemies already hit in that window

    static Texture2D load(const char* name) {
        std::string path = std::string(GetApplicationDirectory()) + "resources/enjin/enjin_" + name + ".png";
        Texture2D t = LoadTexture(path.c_str());
        if (t.id) { GenTextureMipmaps(&t); SetTextureFilter(t, TEXTURE_FILTER_TRILINEAR); }
        return t;
    }
    void enter(State s) { state = s; stateTime = 0; }
    int attackFrames() const { return std::max(1, attack[comboStep].width/int(FrameSize)); }
    static int heldDirection() { return int(IsKeyDown(KEY_D)) - int(IsKeyDown(KEY_A)); }

    void beginAttack() {
        comboStep = nextCombo;
        nextCombo = (nextCombo + 1)%ComboCount;
        comboTime = 0;
        queued = false;
        hitWindow = -1;
        chase = 0;
        int dir = heldDirection();
        if (dir) facing = dir;          // Can turn around between two attacks
        enter(State::Attack);
    }
    // Reacts to a hit taken or blocked since the last update
    void readHits(const Player& p) {
        if (seenBlocks < 0) { seenBlocks = p.blockedHits; seenHurts = p.hurtHits; }
        bool blocked = p.blockedHits != seenBlocks, perfectBlock = p.perfectTime > lastPerfect;
        seenBlocks = p.blockedHits;
        lastPerfect = p.perfectTime;
        bool injured = p.hurtHits != seenHurts;
        seenHurts = p.hurtHits;
        if (perfectBlock) {
            parryAge = 0;
            parryFacing = p.facing;
            parryAt = {p.position.x + p.facing*ParryReach, p.position.y - ParryHeight};
        }
        if (state == State::Dash) return;
        if (injured) {
            hurtKeepsCombo = state == State::Attack;
            queued = false;
            enter(State::Hurt);
        } else if (perfectBlock) {             // Interrupts everything, attacks too
            queued = false;
            guardHand = 0;
            enter(State::Perfect);
        } else if (blocked && state != State::Attack && state != State::Perfect) {
            swapFrom = guarding() ? guardHand : 0;
            guardHand = 1 - swapFrom;   // Every blocked hit changes hands
            enter(State::GuardHit);
        }
    }
    bool guarding() const { return state == State::Guard || state == State::GuardHit; }
    void raiseGuard() { guardHand = 0; enter(State::Guard); }
    bool enemyAhead(float x, const std::vector<Enemy>& enemies) const {
        for (const Enemy& e : enemies) {
            float forward = (e.x - x)*facing;
            if (e.hp > 0 && forward >= 0 && forward < LungeStop) return true;
        }
        return false;
    }
    void hitEnemies(const Player& p, std::vector<Enemy>& enemies) {
        if (std::abs(p.position.y - GroundY) > AttackHeight) return;
        int frame = int(stateTime*AttackFps), now = -1, row = 0;
        for (const HitWindow& w : hitWindows) {
            if (w.attack == comboStep && frame >= w.first && frame <= w.last) now = row;
            row++;
        }
        if (now < 0) return;
        if (now != hitWindow) struck.assign(enemies.size(), false);
        hitWindow = now;
        const HitWindow& w = hitWindows[now];
        for (size_t i = 0; i < enemies.size(); i++) {
            Enemy& e = enemies[i];
            float forward = (e.x - p.position.x)*facing;
            if (struck[i] || e.hp <= 0 || forward < (w.bothSides ? -w.reach : -8) || forward > w.reach) continue;
            struck[i] = true;
            e.hp = std::max(0, e.hp - AttackDamage);
            chase = ChaseDistance;
            if (!e.archer && e.windup > 0) {    // Hit before its blow landed: the swing is cancelled
                e.windup = 0;
                e.cooldown = InterruptCooldown;
            }
        }
    }

public:
    Enjin() {
        idle = load("idle"); walk = load("walking"); jump = load("jump"); dash = load("dash");
        guard = load("block"); perfect = load("perfect_block"); hurt = load("hurt");
        death = load("death"); ash = load("ash"); parryFlash = load("parry_flash");
        guardSwap[0] = load("block_a_to_b"); guardSwap[1] = load("block_b_to_a");
        guardWalk[0] = load("block_walk_a"); guardWalk[1] = load("block_walk_b");
        swapWalk[0] = load("block_a_to_b_walk"); swapWalk[1] = load("block_b_to_a_walk");
        for (int i = 0; i < ComboCount; i++) attack[i] = load(("attack" + std::to_string(i + 1)).c_str());
    }
    ~Enjin() override {
        for (const Texture2D& t : {idle, walk, jump, dash, guard, guardSwap[0], guardSwap[1], guardWalk[0], guardWalk[1], swapWalk[0], swapWalk[1], perfect, hurt, death, ash, parryFlash}) UnloadTexture(t);
        for (const Texture2D& t : attack) UnloadTexture(t);
    }
    Enjin(const Enjin&) = delete;
    Enjin& operator=(const Enjin&) = delete;

    void update(Player& p, std::vector<Enemy>& enemies, float dt) override {
        stateTime += dt;
        comboTime += dt;
        if (parryAge >= 0) parryAge += dt;
        int dir = heldDirection();
        bool click = p.attackPressed && !p.blocking;
        bool wantGuard = p.blocking || p.parryTime > 0;
        readHits(p);

        // main.cpp has just accepted a Shift press when dashTime is above our own hold value
        if (p.dashTime > DashHold) {
            if (state == State::Dash) p.stamina = std::min(100.f, p.stamina + DashCost);  // Already dashing: refund
            else {
                dashKeepsCombo = state == State::Attack || (state == State::Hurt && hurtKeepsCombo);
                queued = false;
                if (dir) facing = dir;
                lastX = p.position.x - 320*p.facing*dt;     // Undo the standard dash's first step
                enter(State::Dash);
                p.dash.start((DashFrames - DashStart)/DashFps);   // No new dash until this one is over
            }
        }

        // An attack or dash that started on the ground stays on the ground
        if ((state == State::Attack || state == State::Dash) && lastY >= GroundY) {
            p.position.y = GroundY;
            p.verticalSpeed = 0;
        }
        bool grounded = p.position.y >= GroundY;

        if (state == State::Hurt && hurtKeepsCombo) comboTime = 0;

        // The dash and the attacks replace the standard movement
        if (state == State::Dash) {
            float f = DashStart + stateTime*DashFps;
            float from = std::max(float(DashStart), f - dt*DashFps);
            p.position.x = lastX + facing*(dashDistance(f) - dashDistance(from));
            if (dashKeepsCombo) comboTime = 0;              // The combo window starts after the dash
        }
        float f = stateTime*AttackFps;
        hopping = state == State::Attack && comboStep == ComboCount - 1 && f >= HopStart && f < HopEnd;
        if (state == State::Attack) {       // No walking: each attack steps forward by itself
            p.position.x = lastX;
            float prev = f - dt*AttackFps, move = 0;
            if (comboStep == ComboCount - 1)    // Makes room for the leap
                p.position.x -= facing*BackstepDistance*(stepProgress(f, 0, BackstepTo) - stepProgress(prev, 0, BackstepTo));
            else {
                float length = float(attackFrames());
                move = AttackLunge*(stepProgress(f/length, LungeFrom, LungeTo) - stepProgress(prev/length, LungeFrom, LungeTo));
                if (comboStep == ThrustAttack)
                    move += ThrustDistance*(stepProgress(f, ThrustFrom, ThrustTo) - stepProgress(prev, ThrustFrom, ThrustTo));
                float follow = std::min(chase, ChaseSpeed*dt);
                chase -= follow;
                move += follow;
            }
            if (!enemyAhead(lastX, enemies)) p.position.x += facing*move;
        }
        if (hopping && !enemyAhead(lastX, enemies)) p.position.x = lastX + facing*HopDistance*AttackFps/(HopEnd - HopStart)*dt;
        p.position.x = std::max(LeftEdge, std::min(p.position.x, RightEdge));

        if (comboTime > ComboWindow && !queued && state != State::Attack) nextCombo = 0;

        switch (state) {
            case State::Attack:
            case State::Dash: {
                if (click) queued = true;
                float length = state == State::Attack ? attackFrames()/AttackFps : (DashFrames - DashStart)/DashFps;
                if (state == State::Attack) hitEnemies(p, enemies);
                if (stateTime >= length) {
                    if (state == State::Dash) p.dashTime = 0;
                    if (queued && grounded && !p.blocking) beginAttack();
                    else if (wantGuard) { queued = false; raiseGuard(); }
                    else { queued = false; enter(!grounded ? State::Air : dir ? State::Walk : State::Idle); }
                }
            } break;
            case State::Hurt:
                if (wantGuard) raiseGuard();
                else if (p.staggered()) break;
                else if (click && grounded) beginAttack();
                else if (dir || !grounded || stateTime*HurtFps >= HurtFrames)
                    enter(!grounded ? State::Air : dir ? State::Walk : State::Idle);
                break;
            case State::Guard:
            case State::GuardHit:
            case State::Perfect:
            case State::Lower: {
                float frames = stateTime*GuardFps;
                if (click && grounded) beginAttack();
                else if (state == State::Perfect) {
                    if (frames < PerfectFrames) break;
                    if (wantGuard) { raiseGuard(); stateTime = RaiseFrames/GuardFps; }  // Already raised
                    else enter(State::Lower);
                }
                else if (state == State::Lower) {
                    if (wantGuard) raiseGuard();
                    else if (dir || !grounded || frames >= LowerFrames)
                        enter(!grounded ? State::Air : dir ? State::Walk : State::Idle);
                }
                else if (!wantGuard && (state == State::Guard || frames >= SwapFrames)) enter(State::Lower);
            } break;
            case State::Air:
                if (wantGuard) raiseGuard();
                else if (grounded) enter(State::Land);
                break;
            default:
                if (!grounded) enter(State::Air);
                else if (click) beginAttack();
                else if (wantGuard) raiseGuard();
                else if (state != State::Land || stateTime >= LandTime) {
                    State next = dir ? State::Walk : State::Idle;
                    if (next != state) enter(next);
                }
        }

        guardMoving = guarding() && dir && grounded;
        guardWalkTime = guardMoving ? guardWalkTime + dt : 0;

        // Face the way the attack or dash goes; otherwise follow main.cpp
        if (state == State::Attack || state == State::Dash) p.facing = facing;
        else facing = p.facing;
        if (state == State::Dash) p.dashTime = DashHold;    // No stamina regeneration while dashing

        // Visual lift of the last attack; falls quickly if something interrupts it
        float t = (stateTime*AttackFps - HopStart)/(HopEnd - HopStart);
        if (state == State::Dash || state == State::Perfect || state == State::Hurt) hop = std::max(0.f, hop - HopFallSpeed*dt);
        else hop = hopping && state == State::Attack && t > 0 && t < 1 ? 4*HopHeight*t*(1 - t) : 0;

        lastX = p.position.x;
        lastY = p.position.y;
    }

    void updateDead(Player& p, float dt) override {
        if (state != State::Dead) { enter(State::Dead); guardMoving = false; }
        else stateTime += dt;
        // Killed in the air: stays thrown back until the feet touch the ground
        if (p.position.y < GroundY) stateTime = std::min(stateTime, deathTimes[0] + deathTimes[1]/2);
        hop = std::max(0.f, hop - HopFallSpeed*dt);
        // The shadow leaves with the ash
        float ashTime = stateTime;
        for (float t : deathTimes) ashTime -= t;
        p.shadow = 1 - stepProgress(ashTime*AshFps, AshBlow, AshFrames - 6);
    }

    void draw(const Player& p) const override {
        const Texture2D* sheet = &idle;
        int frame = 0;
        switch (state) {
            case State::Idle: frame = int(stateTime*6)%6; break;
            case State::Walk: sheet = &walk; frame = int(stateTime*10)%6; break;
            case State::Land: sheet = &jump; frame = JumpLand; break;
            case State::Air:
                sheet = &jump;
                frame = p.verticalSpeed < -JumpSpeed*0.6f ? JumpTakeoff
                      : p.verticalSpeed < -JumpSpeed*0.2f ? JumpRise
                      : p.verticalSpeed <  JumpSpeed*0.2f ? JumpApex : JumpFall;
                break;
            case State::Dash:
                sheet = &dash;
                frame = std::min(DashStart + int(stateTime*DashFps), DashFrames - 1);
                break;
            case State::Attack:
                sheet = &attack[comboStep];
                frame = std::min(int(stateTime*AttackFps), attackFrames() - 1);
                break;
            case State::Hurt:
                sheet = &hurt;
                frame = std::min(int(stateTime*HurtFps), HurtFrames - 1);
                break;
            case State::Dead: {
                float t = stateTime;
                while (frame < DeathFrames && t >= deathTimes[frame]) t -= deathTimes[frame++];
                if (frame < DeathFrames) sheet = &death;
                else { sheet = &ash; frame = std::min(int(t*AshFps), AshFrames - 1); }
            } break;
            case State::Guard:
                sheet = &guard;
                frame = std::min(int(stateTime*GuardFps), RaiseFrames - 1);
                break;
            case State::GuardHit:
                sheet = &guardSwap[swapFrom];
                frame = std::min(int(stateTime*GuardFps), SwapFrames - 1);
                break;
            case State::Perfect:
                sheet = &perfect;
                frame = std::min(int(stateTime*GuardFps), PerfectFrames - 1);
                break;
            case State::Lower:          // The raise played backwards
                sheet = &guard;
                frame = std::max(0, LowerFrames - 1 - int(stateTime*GuardFps));
                break;
        }
        // Walking moves the legs under the raised sword
        int step = int(guardWalkTime*10)%6, row = 0;
        if (guardMoving && state == State::GuardHit && frame < SwapFrames - 1) {
            sheet = &swapWalk[swapFrom];    // One column per swap frame, one row per step
            row = step;
        } else if (guardMoving && (state == State::GuardHit || frame == RaiseFrames - 1)) {
            sheet = &guardWalk[guardHand];
            frame = step;
        }
        // A negative source width flips the sprite horizontally
        float size = FrameSize*SpriteScale;
        Rectangle source{frame*FrameSize, row*FrameSize, FrameSize*p.facing, FrameSize};
        Rectangle dest{std::round((p.position.x - size/2)*3)/3,
                       std::round((p.position.y + FootOffset - FootRow*SpriteScale - hop)*3)/3, size, size};
        DrawTexturePro(*sheet, source, dest, {0, 0}, 0, WHITE);

        int flash = int(parryAge/ParryFrameTime);
        if (parryAge >= 0 && flash < ParryFrames)
            DrawTexturePro(parryFlash, {flash*FrameSize, 0, FrameSize*parryFacing, FrameSize},
                           {parryAt.x - ParrySize/2, parryAt.y - ParrySize/2, ParrySize, ParrySize}, {0, 0}, 0, WHITE);
    }
};
RegisterCharacter<Enjin> registration("enjin");
}

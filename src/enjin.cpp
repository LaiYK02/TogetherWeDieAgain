#include "terrain.h"
#include <cmath>
#include <string>

// Enjin - oni samurai. Run with: main.exe --hero enjin
// main.cpp owns walking, jumping, guarding and stamina; this file adds the sprites,
// the 5-hit combo, the guard animations and Enjin's own dash on top of that.
// Skill 1 (Q): a burst that hurts everyone close, then 20 s of a black-blue flaming sword
// with its own 5-hit combo.
namespace {
constexpr float FrameSize = 256;        // Every frame of every sheet is 256x256
constexpr float SpriteScale = 0.375f;   // Sheet pixels -> game pixels
constexpr float FootRow = 190;          // Row inside a frame where the feet stand
constexpr float FootOffset = 22;        // Player centre -> ground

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

// Skill 1 (Q): the burning sword. Its names still say "ult"; the F slot is free for a new ultimate
constexpr float UltTime = 20, UltCooldown = 45;     // Seconds of the burning sword; cooldown from the cast
// The cast, seconds per frame: a slow draw (0-4), holds the sword out while the swirl grows (5-8),
// flash and burst (9-14), back to the idle pose
const float ultStartTimes[] = {.15f, .15f, .12f, .12f, .12f, .15f, .15f, .15f, .15f,
                               .07f, .04f, .04f, .06f, .06f, .06f, .1f, .1f};
constexpr int UltStartFrames = sizeof(ultStartTimes)/sizeof(ultStartTimes[0]);
constexpr int UltBurstFrame = 12;                   // The spikes burst out: everyone close is hurt
// Black-blue ribbons that swirl around Enjin and spread out from the body during the cast (3D)
constexpr float SwirlStart = 0.66f, SwirlGrow = 0.6f, SwirlFade = 0.3f, SwirlDepth = 260;
struct Ribbon { float phase, spin, span, reach, flat, drop, roll, width; };   // Degrees, degrees per swirl, px
constexpr Ribbon swirl[] = {{0, 520, 220, 70, .30f, 18, 0, 8}, {120, 600, 200, 60, .28f, 10, 8, 7},
                            {240, 480, 230, 82, .35f, 22, -6, 9}, {60, 700, 180, 55, .9f, -10, 70, 6},
                            {200, 650, 170, 66, .85f, -14, -65, 6}};
constexpr float UltBurstRadius = 70;
constexpr int UltBurstDamage = 40;
// The flurry (5th hit): four huge cuts drawn with particles. Each cut is a circle in 3D, turned and
// tipped toward the camera; the half nearer to us is drawn over Enjin, bigger and brighter.
struct Cut { float start, from, to, roll, pitch; };    // Frame it starts; sweep angles, turn and tip (degrees)
constexpr Cut flurryCuts[] = {{2, 150, -60, -20, 55}, {5, 200, -20, 5, 75}, {8, -150, 60, 25, 50}, {11, 160, -70, -5, 65}};
constexpr float CutFrames = 2.5f, CutRadius = 95, CutAhead = 60, CutHeight = 6, CutDepth = 300;
constexpr float CutSquash = 0.7f;     // Flattens the cuts so they stay near the pier
constexpr float FlurryReach = 200;
// Every hit of the ultimate's combo also throws a sword wave that flies until it leaves the screen,
// hurting each enemy it passes once, and leaves a trail of black and blue particles
constexpr float WaveSpeed = 380, WaveHitWidth = 16;
constexpr float WaveRange = 160, WaveFade = 40;     // Flies this far ahead, fading out over the last WaveFade
// The wave is a crescent in 3D, tipped so one end comes toward the camera (bigger and brighter)
constexpr float WaveHitHeight = 40, IaiHitHeight = 30, ClawHitHeight = 30;   // How far above or below they still hit
constexpr float WaveRadius = 36, WaveBulge = 0.8f, WaveThickness = 11, WaveTip = 60, WaveDepth = 90;
constexpr float WaveOutside = 80;        // Gone this far outside the screen

// Ultimate (F): sword rain. Enjin raises the sword (cannot move or be hurt), ten swords of light
// circle him and fly up, a row of swords hangs from the top edge of the screen and rains down for
// 5 s, then a giant sword drops from the sky, cuts through the pier and falls out of the screen.
// Enjin can act again once the swords are up; the rain and the giant sword carry on by themselves.
constexpr float RainCooldown = 60, RainCastTime = 1.6f;
constexpr float RainStart = 1.7f, RainEnd = 6.7f, RainGravity = 900, RainSky = 24, RainOver = 8;
constexpr int RainSwords = 560, RainRow = 24, RainOrbit = 10, RainDamage = 10;
constexpr float RainHitWidth = 10;
constexpr float RainPulse = 0.5f;       // Rain damage is added up and dealt twice a second, so the hit stop
                                        // in main.cpp does not freeze the game for every sword
constexpr float ScreenW = 640, ScreenH = 360;
constexpr float GiantAhead = 200, GiantStart = 6.4f, GiantFall = 1.2f;
constexpr float GiantBlade = 1300, GiantGuard = 30, GiantGrip = 250, GiantHilt = GiantGuard + GiantGrip + 40;   // A blade about five times its width
constexpr float GiantHalfWidth = 130, GiantPoint = 130, GiantReach = 150, GiantFrom = -30;
constexpr float GiantDistance = ScreenH + GiantBlade + GiantHilt + 60;    // Until the pommel leaves the screen
constexpr int GiantDamage = 80;
constexpr float RainOverAt = GiantStart + GiantFall + 1.6f;               // Everything has faded by then

// Skill 2 (E): iaido dash. Hold E to crouch with a hand on the hilt; the longer it is held the
// farther the dash (a line on the pier shows how far). Release: dash through everyone in the way
// (cannot be hurt), and 0.3 s later the cuts left behind burst on each of them.
constexpr float IaiMin = 80, IaiMax = 260, IaiFull = 1, IaiHoldMax = 1.6f;   // Distance; seconds to a full charge
constexpr float IaiDashTime = 0.12f, IaiDelay = 0.3f, IaiSheathe = 0.15f, IaiCooldown = 6;
constexpr int IaiDamage = 35;
// Skill 3 (R): oni claw. Throws a chained claw that hooks up to three enemies on its way out,
// then drags them all to Enjin, where they stand stunned for a moment.
constexpr float ClawWind = 0.12f, ClawFly = 0.22f, ClawPull = 0.24f, ClawRange = 210, ClawStun = 0.5f;
constexpr float ClawCooldown = 8, ClawMissCooldown = 4;
constexpr int ClawMax = 3, ClawDamage = 20;
constexpr HitWindow ultHitWindows[] = {
    {0, 3, 5, true, 60},
    {1, 1, 3, true, AttackReach}, {1, 5, 7, true, AttackReach},
    {2, 1, 2, false, AttackReach}, {2, 5, 6, false, AttackReach},
    {3, 2, 4, false, 50},
    {4, 3, 4, false, FlurryReach}, {4, 6, 7, false, FlurryReach}, {4, 9, 10, false, FlurryReach}, {4, 12, 13, false, FlurryReach},
};

constexpr int HurtFrames = 7;
constexpr float HurtFps = 18;

// Death: kneels on the sword (seconds per frame), turns to ash, and the wind leaves only the sword
const float deathTimes[] = {.06f, .06f, .10f, .14f, .16f, .08f, .12f, .14f, .40f, .20f, .14f, .14f, .50f};
constexpr int DeathFrames = sizeof(deathTimes)/sizeof(deathTimes[0]), AshFrames = 29, AshBlow = 8;   // The wind starts at frame AshBlow
constexpr float AshFps = 12;

constexpr float JumpSpeed = 222, LandTime = 0.12f;
enum JumpFrame { JumpTakeoff = 1, JumpRise, JumpApex, JumpFall, JumpLand };
enum class State { Idle, Walk, Air, Land, Attack, Dash, Hurt, Dead,
                   UltStart,    // Casting skill 1: cannot be hurt
                   RainCast,    // Casting the ultimate (sword rain): cannot be hurt
                   IaiCharge, IaiDash, IaiAfter,    // Skill 2: holding E, the dash, waiting for the cuts
                   ClawThrow, ClawPull,             // Skill 3: the claw flies out, then drags them in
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

Texture2D load(const std::string& name) {
    std::string path = std::string(GetApplicationDirectory()) + "resources/enjin/enjin_" + name + ".png";
    Texture2D t = LoadTexture(path.c_str());
    if (t.id) { GenTextureMipmaps(&t); SetTextureFilter(t, TEXTURE_FILTER_TRILINEAR); }
    return t;
}
// Every sheet that shows the sword; the ultimate has its own set ("ult_" in front of the name)
struct Skin {
    Texture2D idle{}, walk{}, jump{}, dash{}, attack[ComboCount]{};
    Texture2D guard{}, guardSwap[2]{}, guardWalk[2]{}, swapWalk[2]{}, perfect{}, hurt{};   // guardSwap[0]: left hand to right hand, [1]: back
    void load(const std::string& pre) {
        idle = ::load(pre + "idle"); walk = ::load(pre + "walking"); jump = ::load(pre + "jump"); dash = ::load(pre + "dash");
        guard = ::load(pre + "block"); perfect = ::load(pre + "perfect_block"); hurt = ::load(pre + "hurt");
        guardSwap[0] = ::load(pre + "block_a_to_b"); guardSwap[1] = ::load(pre + "block_b_to_a");
        guardWalk[0] = ::load(pre + "block_walk_a"); guardWalk[1] = ::load(pre + "block_walk_b");
        swapWalk[0] = ::load(pre + "block_a_to_b_walk"); swapWalk[1] = ::load(pre + "block_b_to_a_walk");
        for (int i = 0; i < ComboCount; i++) attack[i] = ::load(pre + "attack" + std::to_string(i + 1));
    }
    void unload() {
        for (const Texture2D& t : {idle, walk, jump, dash, guard, guardSwap[0], guardSwap[1], guardWalk[0], guardWalk[1], swapWalk[0], swapWalk[1], perfect, hurt}) UnloadTexture(t);
        for (const Texture2D& t : attack) UnloadTexture(t);
    }
};

struct Wave { float x, y; int dir; float age; std::vector<bool> hit; float tip; };
struct RainDrop { float x, spawn, speed; bool landed; float landAt, floor; };
struct Hooked { size_t enemy; float from, at; };     // Enemy dragged by the claw; where it was; enemy x now
float noise(float a, float b, float c) { float h = std::sin(a*12.9898f + b*78.233f + c*37.719f)*43758.5453f; return h - std::floor(h); }
struct Mote { Vector2 pos, vel; float age, life; Color color; float size; float z = 0; };   // z > 0: in front of Enjin

class Enjin final : public Character {
    Skin plain, burning;
    Texture2D death{}, ash{}, parryFlash{}, ultStart{}, rainCast[2]{};   // rainCast[1]: with the burning sword
    bool raining = false, giantDone = false;
    float rainTime = 0, rainX = 0, pulseTime = 0;
    int rainDir = 1;
    Vector2 rainAt{};                   // Top left of the screen at the cast: in a level the rain stays there
    float rainGround = 0, giantFloor = 0;   // Ground under Enjin at the cast and where the giant sword lands
    std::vector<RainDrop> drops;
    std::vector<int> rainOwed;          // Rain damage waiting for the next pulse, per enemy
    Texture2D iai[2]{}, clawArt[2]{};   // [1]: with the burning sword
    float iaiCharge = 0, iaiFrom = 0, iaiTo = 0, iaiBurst = -1;     // iaiBurst: time since the cuts burst
    bool iaiDone = false;
    float iaiY = 0;                     // Height of the cut
    std::vector<Vector2> iaiMarks;      // Every enemy cut by the dash
    std::vector<size_t> iaiCut;
    std::vector<Hooked> hooks;
    float stunLeft = 0;                 // The dragged enemies are stunned this long
    int waveCount = 0;                  // Every other wave tips the other way
    std::vector<Wave> waves;
    std::vector<Mote> motes;            // The waves' particle trail
    float ultTime = 0;                  // Time left of the burning sword
    bool ultCombo = false;              // The attack in progress is from the ultimate's combo
    bool burstDone = false;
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
    float lastX = 0;
    bool lastGround = true;             // Stood on the ground at the end of the last update
    int hitWindow = -1;                 // Row of hitWindows last in use
    float chase = 0;                    // Distance left to follow a knocked back enemy
    std::vector<bool> struck;           // Enemies already hit in that window

    void enter(State s) { state = s; stateTime = 0; }
    const Skin& skin() const { return ultTime > 0 ? burning : plain; }
    const Texture2D& attackSheet() const { return (ultCombo ? burning : plain).attack[comboStep]; }
    int attackFrames() const { return std::max(1, attackSheet().width/int(FrameSize)); }
    int ultStartFrame() const {
        int frame = 0;
        for (float t = stateTime; frame < UltStartFrames - 1 && t >= ultStartTimes[frame]; frame++) t -= ultStartTimes[frame];
        return frame;
    }
    float ultStartLength() const { float sum = 0; for (float t : ultStartTimes) sum += t; return sum; }
    static int heldDirection() { return int(IsKeyDown(KEY_D)) - int(IsKeyDown(KEY_A)); }

    void beginAttack() {
        comboStep = nextCombo;
        nextCombo = (nextCombo + 1)%ComboCount;
        comboTime = 0;
        queued = false;
        hitWindow = -1;
        ultCombo = ultTime > 0;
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
    bool enemyAhead(Vector2 at, const std::vector<Enemy>& enemies) const {
        for (size_t i = 0; i < enemies.size(); i++) {
            const Enemy& e = enemies[i];
            float forward = (e.x - at.x)*facing;
            if (e.hp > 0 && terrain().canHit(at, i, AttackHeight) && forward >= 0 && forward < LungeStop) return true;
        }
        return false;
    }
    void hitEnemies(const Player& p, std::vector<Enemy>& enemies) {
        int frame = int(stateTime*AttackFps), now = -1, row = 0;
        const HitWindow* table = ultCombo ? ultHitWindows : hitWindows;
        int rows = ultCombo ? int(sizeof(ultHitWindows)/sizeof(HitWindow)) : int(sizeof(hitWindows)/sizeof(HitWindow));
        for (int i = 0; i < rows; i++) {
            const HitWindow& w = table[i];
            if (w.attack == comboStep && frame >= w.first && frame <= w.last) now = row;
            row++;
        }
        if (now < 0) return;
        if (now != hitWindow) {
            struck.assign(enemies.size(), false);
            if (ultCombo && comboStep != ComboCount - 1) waves.push_back({p.position.x + facing*18, p.position.y - 2, facing, 0, std::vector<bool>(enemies.size(), false), (waveCount++%2 ? WaveTip : -WaveTip)});
        }
        hitWindow = now;
        const HitWindow& w = table[now];
        for (size_t i = 0; i < enemies.size(); i++) {
            Enemy& e = enemies[i];
            float forward = (e.x - p.position.x)*facing;
            if (struck[i] || e.hp <= 0 || forward < (w.bothSides ? -w.reach : -8) || forward > w.reach) continue;
            if (!terrain().canHit(p.position, i, AttackHeight)) continue;
            struck[i] = true;
            if (!(ultCombo && comboStep == ComboCount - 1)) chase = ChaseDistance;
            strike(e, AttackDamage);
        }
    }
    static void strike(Enemy& e, int damage) {
        e.hp = std::max(0, e.hp - damage);
        if (!e.archer && e.windup > 0) {        // Hit before its blow landed: the swing is cancelled
            e.windup = 0;
            e.cooldown = InterruptCooldown;
        }
    }
    void updateWaves(std::vector<Enemy>& enemies, float dt) {
        static const Color trail[] = {{5, 6, 12, 255}, {29, 67, 196, 255}, {79, 143, 255, 255}, {191, 238, 255, 255}};
        for (Wave& w : waves) {
            w.x += w.dir*WaveSpeed*dt;
            w.age += dt;
            w.hit.resize(enemies.size(), false);
            for (size_t i = 0; i < enemies.size(); i++)
                if (!w.hit[i] && enemies[i].hp > 0 && std::abs(enemies[i].x - w.x) < WaveHitWidth && terrain().canHit({w.x, w.y}, i, WaveHitHeight)) {
                    w.hit[i] = true;
                    strike(enemies[i], AttackDamage);
                }
            for (int k = 0; dt > 0 && k < 4 && w.age*WaveSpeed < WaveRange - WaveFade/2; k++) {     // Particles shed from the back of the crescent
                float a = GetRandomValue(-110, 110)/100.f, speed = float(GetRandomValue(40, 130));
                motes.push_back({{w.x + w.dir*(std::cos(a)*26 - 10), w.y + std::sin(a)*36},
                                 {-w.dir*speed, float(GetRandomValue(-25, 25))}, 0, GetRandomValue(30, 60)/100.f,
                                 trail[GetRandomValue(0, 3)], GetRandomValue(0, 2) ? 1.f : 2.f});
            }
        }
        const Rectangle view = terrain().view();
        waves.erase(std::remove_if(waves.begin(), waves.end(), [view](const Wave& w) {
            return w.age*WaveSpeed >= WaveRange || w.x < view.x - WaveOutside || w.x > view.x + view.width + WaveOutside
                || terrain().solid({w.x, w.y});
        }), waves.end());
        for (Mote& m : motes) {
            m.age += dt;
            m.pos.x += m.vel.x*dt; m.pos.y += m.vel.y*dt;
            float drag = std::exp(-3*dt);
            m.vel.x *= drag; m.vel.y *= drag;
        }
        motes.erase(std::remove_if(motes.begin(), motes.end(), [](const Mote& m) { return m.age >= m.life; }), motes.end());
    }
    // Sheds the particles of every flurry cut that swept between the times from and to
    void flurryParticles(const Player& p, float from, float to) {
        for (const Cut& c : flurryCuts) {
            float t0 = std::max(0.f, std::min(1.f, (from*AttackFps - c.start)/CutFrames));
            float t1 = std::max(0.f, std::min(1.f, (to*AttackFps - c.start)/CutFrames));
            if (t1 <= t0) continue;
            float roll = c.roll*DEG2RAD, pitch = c.pitch*DEG2RAD, sweep = c.to > c.from ? 1.f : -1.f;
            for (float deg = c.from + (c.to - c.from)*t0; sweep*(c.from + (c.to - c.from)*t1 - deg) > 0; deg += sweep*2) {
                for (int k = 0; k < 6; k++) {
                    float r = CutRadius + GetRandomValue(-110, 40)/10.f, a = deg*DEG2RAD;
                    float x = r*std::cos(a), v = r*std::sin(a), up = v*std::cos(pitch), z = v*std::sin(pitch);
                    float xr = x*std::cos(roll) - up*std::sin(roll), yr = x*std::sin(roll) + up*std::cos(roll);
                    float s = 1/(1 - z/CutDepth);                    // Perspective: nearer is bigger
                    Vector2 at{p.position.x + facing*(CutAhead + xr*s), p.position.y - CutHeight - yr*s*CutSquash};
                    float band = (r - (CutRadius - 11))/15;            // 1 at the cutting edge, 0 inside
                    Color col = band > .75f ? Color{255, 255, 255, 255} : band > .55f ? Color{191, 238, 255, 255}
                              : band > .3f ? Color{79, 143, 255, 255} : band > .12f ? Color{29, 67, 196, 255} : Color{5, 6, 12, 255};
                    // Drifts along the swing and a little outward
                    float tx = -std::sin(a)*sweep, ty = std::cos(a)*sweep;
                    Vector2 vel{facing*(tx*40 + std::cos(a)*20) + GetRandomValue(-15, 15), -(ty*40 + std::sin(a)*20)*0.6f + GetRandomValue(-15, 15)};
                    motes.push_back({at, vel, 0, GetRandomValue(30, 55)/100.f, col, (1 + GetRandomValue(0, 15)/10.f)*s, z});
                }
            }
        }
    }
    // ---------- the ultimate: sword rain ----------
    float dropY(const RainDrop& d, float t) const { float f = t - d.spawn; return rainAt.y + RainSky + RainOver + f*f*RainGravity + f*d.speed; }
    float dropLands(const RainDrop& d) const {
        float h = std::max(1.f, d.floor - rainAt.y - RainSky - RainOver);
        return d.spawn + (-d.speed + std::sqrt(d.speed*d.speed + 4*RainGravity*h))/(2*RainGravity);
    }
    float giantX() const { return rainX + rainDir*GiantAhead; }
    float giantHit() const { return GiantStart + GiantFall*std::sqrt(std::max(0.f, giantFloor - rainAt.y - GiantFrom)/GiantDistance); }
    // The swords fall through everything above their floor and hurt whoever is in the way
    bool inRain(size_t enemy, float floor) const { float y = terrain().enemyY(enemy); return y >= rainAt.y && y < floor; }
    void beginRain(Player& p) {
        p.skills[Ultimate].start(RainCooldown);
        queued = false;
        enter(State::RainCast);
        raining = true; giantDone = false;
        rainTime = 0; pulseTime = 0;
        rainX = p.position.x; rainDir = facing;
        rainAt = {terrain().view().x, terrain().view().y};
        rainGround = terrain().floorBelow(p.position);
        giantFloor = terrain().floorBelow({giantX(), p.position.y});
        drops.clear();
        for (int k = 0; k < RainSwords; k++) {
            drops.push_back({rainAt.x + 8 + GetRandomValue(0, 1000)/1000.f*(ScreenW - 16),
                             RainStart + k*(RainEnd - RainStart - 0.3f)/RainSwords + GetRandomValue(-20, 20)/1000.f,
                             float(GetRandomValue(160, 240)), false, 0, 0});
            drops.back().floor = terrain().floorBelow({drops.back().x, p.position.y});
        }
    }
    void payRain(std::vector<Enemy>& enemies) {
        for (size_t i = 0; i < enemies.size() && i < rainOwed.size(); i++) {
            if (rainOwed[i] > 0 && enemies[i].hp > 0) strike(enemies[i], rainOwed[i]);
            rainOwed[i] = 0;
        }
    }
    void updateRain(std::vector<Enemy>& enemies, float dt) {
        if (!raining) return;
        rainTime += dt;
        rainOwed.resize(enemies.size(), 0);
        for (RainDrop& d : drops) {
            if (d.landed || rainTime < d.spawn || dropY(d, rainTime) < d.floor) continue;
            d.landed = true;
            d.landAt = dropLands(d);
            for (size_t i = 0; i < enemies.size(); i++)
                if (enemies[i].hp > 0 && std::abs(enemies[i].x - d.x) < RainHitWidth && inRain(i, d.floor)) rainOwed[i] += RainDamage;
        }
        pulseTime += dt;
        if (pulseTime >= RainPulse) { pulseTime = 0; payRain(enemies); }
        if (!giantDone && rainTime >= giantHit()) {
            giantDone = true;
            payRain(enemies);
            for (size_t i = 0; i < enemies.size(); i++)      // It falls on through the ground
                if (enemies[i].hp > 0 && std::abs(enemies[i].x - giantX()) <= GiantReach && inRain(i, rainAt.y + ScreenH)) strike(enemies[i], GiantDamage);
        }
        if (rainTime > RainOverAt) { payRain(enemies); raining = false; drops.clear(); }
    }
    // One row of a sword, centred on x
    static void span(float x, float y, float half, Color c, float alpha = 1) {
        if (half <= 0 || alpha <= 0) return;
        DrawRectangleV({std::round(x - half), std::round(y)}, {std::max(1.f, std::round(2*half)), 1}, Fade(c, alpha));
    }
    // A sword of light, upright: the tip at tipY, pointing down or up
    static void lightSword(float x, float tipY, bool down, float L, float wd, float alpha, bool far = false) {
        Color core = far ? Color{143, 182, 224, 255} : Color{244, 251, 255, 255}, edge = far ? Color{63, 111, 200, 255} : Color{143, 208, 255, 255};
        Color rim = far ? Color{22, 48, 126, 255} : Color{63, 134, 255, 255}, out{11, 16, 48, 255};
        float step = down ? -1.f : 1.f;     // Rows run from the tip toward the hilt
        for (int i = 0; i <= int(L); i++) {
            float w = wd*std::min(1.f, i/(wd*2.6f)), y = tipY + step*i;
            span(x, y, w + 1.4f, out, alpha); span(x, y, w + .6f, rim, alpha); span(x, y, w*.8f, edge, alpha); span(x, y, w*.45f, core, alpha);
        }
        for (int i = int(L) + 1; i <= int(L + wd*5); i++) {
            float y = tipY + step*i, u = i - L;
            if (u <= 1.6f) { span(x, y, wd*2.3f + 1, out, alpha); span(x, y, wd*2.3f, rim, alpha); }
            else if (u <= wd*4.2f) span(x, y, std::max(1.f, wd*.5f), out, alpha);
            else span(x, y, wd*.9f, rim, alpha);
        }
    }
    static void streak(float x, float y, float len, float alpha) {   // Glowing trail above a falling sword
        for (float k = 0; k < len; k += 2) {
            float f = k/len;
            Color c = f < .3f ? Color{191, 238, 255, 255} : f < .7f ? Color{79, 143, 255, 255} : Color{22, 48, 126, 255};
            DrawRectangleV({std::round(x), std::round(y - k)}, {1, 2}, Fade(c, alpha*(1 - f)*.9f));
        }
    }
    static void spark(float x, float y, float r, float alpha, int seed) {
        for (int i = 0; i < 10; i++) {
            float g = noise(float(i), float(seed), 1)*2*PI, d = r*(.4f + .6f*noise(float(i), float(seed), 2));
            DrawRectangleV({std::round(x + std::cos(g)*d), std::round(y - std::abs(std::sin(g))*d*.8f)}, {1, 1},
                           Fade(i%3 ? Color{191, 238, 255, 255} : Color{63, 134, 255, 255}, alpha));
        }
    }
    static void giantSword(float x, float tipY) {
        const Rectangle view = terrain().view();
        const Color dark{11, 13, 28, 255}, darker{21, 26, 51, 255}, black{5, 6, 12, 255}, white{234, 248, 255, 255};
        const Color blue{79, 143, 255, 255}, deep{29, 67, 196, 255}, groove{63, 134, 255, 255};
        for (int u = 0; u <= int(GiantBlade + GiantHilt); u++) {
            float y = tipY - u;
            if (y < view.y - 4 || y > view.y + view.height + 4) continue;
            if (u <= GiantBlade) {
                float w = GiantHalfWidth*std::min(1.f, u/GiantPoint);
                span(x, y, w + 12, blue, .12f); span(x, y, w + 6, blue, .15f);   // Glow
                span(x, y, w + 2, black);
                DrawRectangleV({std::round(x - w), y}, {std::round(w), 1}, dark);
                DrawRectangleV({std::round(x), y}, {std::round(w), 1}, darker);
                for (float side : {-1.f, 1.f}) {    // Glowing edges: white, blue, deep blue
                    float e = std::min(w, 14.f);
                    DrawRectangleV({std::round(side < 0 ? x - w : x + w - e), y}, {std::round(e), 1}, deep);
                    DrawRectangleV({std::round(side < 0 ? x - w : x + w - std::min(w, 10.f)), y}, {std::round(std::min(w, 10.f)), 1}, blue);
                    DrawRectangleV({std::round(side < 0 ? x - w : x + w - std::min(w, 4.f)), y}, {std::round(std::min(w, 4.f)), 1}, white);
                }
                if (w > 12) { span(x, y, 9, black); span(x, y, 5, groove); }   // Fuller down the middle
            } else if (u <= GiantBlade + GiantGuard) {
                span(x, y, GiantHalfWidth + 60, black);
                if (u < GiantBlade + GiantGuard - 3) span(x, y, GiantHalfWidth + 55, u < GiantBlade + 9 ? Color{143, 208, 255, 255} : deep);
            } else if (u <= GiantBlade + GiantGuard + GiantGrip) {
                bool band = (u/10)%2;
                DrawRectangleV({x - 40, y}, {40, 1}, band ? Color{10, 10, 18, 255} : Color{58, 63, 88, 255});
                DrawRectangleV({x, y}, {40, 1}, band ? Color{58, 63, 88, 255} : Color{10, 10, 18, 255});
            } else { span(x, y, 54, black); span(x, y, 48, groove); }
        }
        for (float side : {-1.f, 1.f})          // Black and blue flames licking up both edges
            for (int i = 0, n = int((GiantBlade - 24)/6.2f); i < n; i++) {
                float u = 24 + i*6.2f, w = GiantHalfWidth*std::min(1.f, u/GiantPoint), ht = (i%2 ? 10 : 18)*(1 - 0.5f*i/n);
                for (float k = 0; k < ht; k += .5f) {
                    float f = k/ht;
                    Color c = f < .3f ? black : f < .7f ? Color{46, 87, 214, 255} : Color{191, 230, 255, 255};
                    DrawRectangleV({std::round(x + side*(w + 1 + k*.8f)), std::round(tipY - u - k*.9f)}, {1, 1}, c);
                }
            }
    }
    // The swords circling Enjin that pass behind him
    void drawRainBehind() const { if (raining) drawOrbit(false); }

    // ---------- skills 2 (E, iaido dash) and 3 (R, oni claw) ----------
    bool inSkill() const { return state == State::IaiCharge || state == State::IaiDash || state == State::IaiAfter
                               || state == State::ClawThrow || state == State::ClawPull; }
    float handX(const Player& p) const { return p.position.x + facing*15; }
    float clawTip(const Player& p) const {
        float k = stepProgress(stateTime, ClawWind, ClawWind + ClawFly);
        return handX(p) + facing*std::min(k*ClawRange, terrain().clearDistance({handX(p), p.position.y - 10}, facing, ClawRange));
    }
    void skillStep(Player& p, std::vector<Enemy>& enemies) {
        p.position.x = lastX;               // Skills stand still unless they move Enjin themselves
        p.facing = facing;
        switch (state) {
            case State::IaiCharge: {
                iaiCharge = std::min(1.f, stateTime/IaiFull);
                if (!IsKeyDown(KEY_E) || stateTime >= IaiHoldMax) {
                    float dist = IaiMin + (IaiMax - IaiMin)*iaiCharge;
                    iaiFrom = p.position.x;
                    iaiTo = terrain().reach(p.position, iaiFrom + facing*dist);
                    iaiY = p.position.y;
                    iaiMarks.clear(); iaiCut.clear();
                    for (size_t i = 0; i < enemies.size(); i++) {
                        float along = (enemies[i].x - iaiFrom)*facing;
                        if (enemies[i].hp > 0 && along >= -4 && along <= std::abs(iaiTo - iaiFrom) + 8 && terrain().canHit(p.position, i, IaiHitHeight)) iaiCut.push_back(i);
                    }
                    iaiDone = false;
                    p.skills[SkillE].start(IaiCooldown);
                    enter(State::IaiDash);
                }
            } break;
            case State::IaiDash:
                p.invulnerable = std::max(p.invulnerable, 0.1f);
                terrain().glide(p);             // Straight across gaps
                p.position.x = iaiFrom + (iaiTo - iaiFrom)*stepProgress(stateTime, 0, IaiDashTime);
                if (stateTime >= IaiDashTime) enter(State::IaiAfter);
                break;
            case State::IaiAfter:
                if (!iaiDone && stateTime >= IaiDelay) {        // The cuts left behind burst
                    iaiDone = true;
                    iaiBurst = 0;
                    iaiMarks.clear();
                    for (size_t i : iaiCut) if (i < enemies.size() && enemies[i].hp > 0) { iaiMarks.push_back({enemies[i].x, terrain().enemyY(i) - 8}); strike(enemies[i], IaiDamage); }
                    if (ultTime > 0)                            // With the burning sword it also throws a wave
                        waves.push_back({p.position.x + facing*18, p.position.y - 2, facing, 0, std::vector<bool>(enemies.size(), false), (waveCount++%2 ? WaveTip : -WaveTip)});
                }
                if (stateTime >= IaiDelay + IaiSheathe) enter(State::Idle);
                break;
            case State::ClawThrow: {
                float tip = clawTip(p);
                for (size_t i = 0; i < enemies.size() && hooks.size() < size_t(ClawMax); i++) {
                    bool taken = false;
                    for (const Hooked& h : hooks) taken = taken || h.enemy == i;
                    float along = (enemies[i].x - handX(p))*facing, reach = (tip - handX(p))*facing;
                    if (taken || enemies[i].hp <= 0 || along < -6 || along > reach + 8 || !terrain().canHit(p.position, i, ClawHitHeight)) continue;
                    hooks.push_back({i, enemies[i].x, enemies[i].x});
                    strike(enemies[i], ClawDamage);
                }
                if (stateTime >= ClawWind + ClawFly) {
                    if (hooks.empty()) { p.skills[SkillR].start(ClawMissCooldown); enter(State::Idle); }   // Caught nothing
                    else enter(State::ClawPull);
                }
            } break;
            case State::ClawPull: {
                float k = stepProgress(stateTime, 0, ClawPull);
                for (size_t n = 0; n < hooks.size(); n++) {
                    Hooked& h = hooks[n];
                    if (h.enemy >= enemies.size()) continue;
                    Enemy& e = enemies[h.enemy];
                    float target = p.position.x + facing*(30 + 13*n);
                    e.x = h.from + (target - h.from)*k;
                    e.windup = 0;
                    e.cooldown = std::max(e.cooldown, ClawStun);
                    h.at = e.x;
                }
                if (stateTime >= ClawPull) { stunLeft = ClawStun; enter(State::Idle); }
            } break;
            default: break;
        }
    }
    void updateSkillEffects(std::vector<Enemy>& enemies, float dt) {
        if (iaiBurst >= 0) { iaiBurst += dt; if (iaiBurst > 0.4f) iaiBurst = -1; }
        if (stunLeft > 0) {
            stunLeft = std::max(0.f, stunLeft - dt);
            for (Hooked& h : hooks) if (h.enemy < enemies.size()) { enemies[h.enemy].windup = 0; h.at = enemies[h.enemy].x; }
            if (stunLeft <= 0) hooks.clear();
        }
    }
    static void slashLine(float x0, float y, float x1, float w, float alpha, int seed) {
        float len = std::abs(x1 - x0), dir = x1 > x0 ? 1.f : -1.f;
        for (float s = 0; s <= len; s += 1) {
            float f = s/std::max(len, 1.f), ww = w*std::sin(PI*std::min(1.f, f*1.05f)) + (noise(std::round(s/3), float(seed), 0) - .5f)*1.5f;
            if (ww <= 0) continue;
            float x = x0 + dir*s;
            DrawRectangleV({std::round(x), std::round(y - ww)}, {1, std::round(2*ww) + 1}, Fade(Color{5, 6, 12, 255}, alpha));
            DrawRectangleV({std::round(x), std::round(y - ww*.8f)}, {1, std::round(ww*1.6f) + 1}, Fade(Color{63, 134, 255, 255}, alpha));
            DrawRectangleV({std::round(x), std::round(y - ww*.55f)}, {1, std::round(ww*1.1f) + 1}, Fade(Color{143, 208, 255, 255}, alpha));
            DrawRectangleV({std::round(x), std::round(y - ww*.25f)}, {1, std::max(1.f, std::round(ww*.5f))}, Fade(WHITE, alpha));
        }
    }
    static void crossCut(float x, float y, float r, float alpha) {   // An X of light on a cut enemy
        for (float s = -r; s <= r; s += .5f)
            for (float side : {-1.f, 1.f}) {
                float w = 2.2f*(1 - std::abs(s)/r);
                for (float k = -w; k <= w; k += .7f) {
                    float q = std::abs(k)/std::max(w, .1f);
                    Color c = q < .3f ? WHITE : q < .65f ? Color{143, 208, 255, 255} : Color{63, 134, 255, 255};
                    DrawRectangleV({std::round(x + s + k*.7f), std::round(y + side*s - k*.7f)}, {1, 1}, Fade(c, alpha));
                }
            }
    }
    static void chainLinks(float x0, float x1, float y, float alpha) {
        float len = std::abs(x1 - x0), dir = x1 > x0 ? 1.f : -1.f;
        DrawRectangleV({std::min(x0, x1), y - 1}, {len, 2}, Fade(Color{46, 87, 214, 255}, .35f*alpha));    // Glow
        for (float s = 3; s < len; s += 8) {
            bool flat = int(s/8)%2;
            float cx = x0 + dir*s, ry = flat ? 1.6f : 3.6f;
            for (float g = 0; g < 2*PI; g += .12f)
                DrawRectangleV({std::round(cx + std::cos(g)*5), std::round(y + std::sin(g)*ry)}, {1, 1},
                               Fade(std::sin(g) < 0 ? Color{143, 208, 255, 255} : Color{11, 16, 48, 255}, alpha));
        }
    }
    static void clawHead(float x, float y, float dir, bool closed) {
        for (float yy = -5; yy <= 5; yy += .5f)              // Palm
            for (float xx = -6; xx <= 3; xx += .5f)
                if (xx*xx/34 + yy*yy/28 <= 1)
                    DrawRectangleV({std::round(x + dir*xx*.95f), std::round(y + yy*.95f)}, {1, 1},
                                   xx > 1.2f ? Color{63, 134, 255, 255} : yy < -3 ? Color{34, 48, 106, 255} : Color{11, 13, 28, 255});
        for (int i = 0; i < 4; i++) {                        // Four hooked talons
            float base = (i - 1.5f)*3.4f, spread = closed ? .25f : .9f, side = base < 0 ? -1.f : 1.f;
            for (float s = 0; s < 12; s += .3f) {
                float f = s/12, bend = closed ? -side*f*f*7.5f : side*f*f*2.2f*.6f;
                float xx = 3 + s*std::cos((i - 1.5f)*.35f*spread), yy = base*(1 + spread*f) + bend;
                Color c = f > .75f ? Color{234, 248, 255, 255} : Color{20, 26, 51, 255};
                DrawRectangleV({std::round(x + dir*xx*.95f), std::round(y + yy*.95f)}, {1, 1}, c);
            }
        }
    }
    void drawSkills(const Player& p) const {
        float chestY = p.position.y - 8;
        if (state == State::IaiCharge) {
            float c = iaiCharge, dist = std::abs(terrain().reach(p.position, p.position.x + facing*(IaiMin + (IaiMax - IaiMin)*c)) - p.position.x);
            const float ground = terrain().floorBelow(p.position);
            for (int i = 0; i < 14; i++) {                  // Energy drawn into the hilt, faster as it fills
                float g = noise(float(i), 1, 0)*2*PI, ph = std::fmod(stateTime*(1.2f + c*2) + noise(float(i), 2, 0), 1.f), r = 26*(1 - ph);
                DrawRectangleV({std::round(p.position.x + facing*12 + std::cos(g)*r), std::round(chestY - 4 + std::sin(g)*r*.7f)}, {1, 1},
                               Fade(i%3 ? Color{143, 208, 255, 255} : Color{5, 6, 12, 255}, ph));
            }
            for (float x = 10; x <= dist; x += 3)            // How far the dash will go, shown on the pier
                DrawRectangleV({std::round(p.position.x + facing*x), ground - 1}, {2, 2}, Fade(Color{234, 248, 255, 255}, .85f));
            DrawRectangleV({std::round(p.position.x + facing*dist), ground - 10}, {1, 10}, WHITE);
            DrawRectangleV({p.position.x - 12, p.position.y - 58}, {24, 2}, Color{11, 16, 48, 255});      // Charge gauge
            DrawRectangleV({p.position.x - 12, p.position.y - 58}, {std::round(24*c), 2}, Color{79, 143, 255, 255});
            if (c >= 1 && std::fmod(stateTime, .3f) < .15f) crossCut(p.position.x + facing*12, chestY - 6, 5, 1);
        }
        if (state == State::IaiDash || state == State::IaiAfter || iaiBurst >= 0) {
            float end = state == State::IaiDash ? p.position.x : iaiTo;
            float alpha = iaiBurst >= 0 ? 1 - iaiBurst/.4f : 1, w = iaiBurst >= 0 ? 2.6f + iaiBurst*20 : 1.6f;
            if (ultTime > 0) w *= 1.8f;
            slashLine(iaiFrom + facing*6, iaiY - 8, end, w, alpha, 3);
            if (iaiBurst >= 0 && iaiBurst < .3f)
                for (Vector2 m : iaiMarks) { crossCut(m.x, m.y, 16, 1 - iaiBurst/.3f); spark(m.x, m.y + 10, 6 + iaiBurst*80, 1 - iaiBurst/.3f, int(m.x)); }
        }
        if (state == State::ClawThrow && stateTime >= ClawWind) {
            float tip = clawTip(p), y = p.position.y - 10;
            chainLinks(handX(p), tip, y, 1);
            clawHead(tip, y, float(facing), false);
            for (const Hooked& h : hooks) crossCut(h.at, y, 4, .9f);
        } else if (state == State::ClawPull && !hooks.empty()) {
            float y = p.position.y - 10, far = hooks.back().at - facing*10;
            chainLinks(handX(p), far, y, 1);
            clawHead(far, y, float(facing), true);
        }
        if (stunLeft > 0)                                   // Stars over the stunned
            for (const Hooked& h : hooks)
                for (int i = 0; i < 3; i++) {
                    float g = stateTime*8 + i*2.1f + h.enemy;
                    DrawRectangleV({std::round(h.at + std::cos(g)*7), std::round(terrain().enemyY(h.enemy) + FootOffset - 52 + std::sin(g)*2)}, {2, 1}, Color{255, 224, 138, 255});
                }
    }
    // The blue afterimages left along the dash
    void drawIaiGhosts(const Player& p, const Texture2D& sheet, float top) const {
        if (state != State::IaiDash && !(state == State::IaiAfter && stateTime < .12f)) return;
        float fade = state == State::IaiDash ? 1 : 1 - stateTime/.12f, size = FrameSize*SpriteScale;
        for (int i = 1; i <= 4; i++) {
            float x = p.position.x - facing*i*std::abs(iaiTo - iaiFrom)*.18f;
            if ((x - iaiFrom)*facing < 0) continue;
            DrawTexturePro(sheet, {FrameSize, 0, FrameSize*p.facing, FrameSize}, {std::round((x - size/2)*3)/3, top, size, size}, {0, 0}, 0,
                           Fade(Color{63, 134, 255, 255}, (.55f - i*.11f)*fade));
        }
    }
    void drawOrbit(bool front) const {
        float t = rainTime;
        if (t < .3f || t >= 1.45f) return;
        for (int i = 0; i < RainOrbit; i++) {
            float born = .3f + i*.03f;
            if (t < born) continue;
            float ga = i*2*PI/RainOrbit + t*4.5f, rx = 26 + 30*stepProgress(t, .3f, .8f), z = std::sin(ga);
            if ((z > 0) != front) continue;
            float x = rainX + std::cos(ga)*rx, y = rainGround - 26 + z*14 - std::sin(ga*2 + i)*4, s = 1 + z*.25f;
            float a = std::min(1.f, (t - born)/.15f);
            if (t > 1) {                        // They fly up out of the screen
                float k = stepProgress(t, 1, 1.4f);
                float up = y - k*(y - rainAt.y + 60);
                x += (rainX - x)*k*.3f;
                streak(x, up + 20*s, 30*k + 4, a);
                y = up;
            }
            if (y > rainAt.y - 30) lightSword(x, y - 12*s, false, 20*s, 2.2f*s, a, z < 0);
        }
    }
    void drawRainFront() const {
        if (!raining) return;
        float t = rainTime;
        drawOrbit(true);
        if (t > 1.3f && t < RainEnd + .3f)      // The row hanging from the top edge, blades down
            for (int i = 0; i < RainRow; i++) {
                float x = rainAt.x + 12 + i*(ScreenW - 24)/(RainRow - 1) + (noise(float(i), 7, 0) - .5f)*6;
                float appear = 1.3f + std::abs(i - RainRow/2.f)/RainRow*.25f;
                if (t < appear) continue;
                float a = std::min(1.f, (t - appear)/.12f)*(t > RainEnd ? 1 - (t - RainEnd)/.3f : 1)*(.75f + .25f*std::sin(t*14 + i));
                lightSword(x, rainAt.y + RainSky + std::sin(t*6 + i)*1.5f, true, 22, 2.4f, a);
            }
        if (t > 1.3f && t < 1.5f) {
            float f = (t - 1.3f)/.2f;
            DrawRectangleV({rainAt.x, rainAt.y + 1}, {ScreenW, 1}, Fade(Color{234, 248, 255, 255}, .7f*(1 - f)));
            DrawRectangleV({rainAt.x, rainAt.y + 2}, {ScreenW, 1}, Fade(Color{63, 134, 255, 255}, .5f*(1 - f)));
        }
        for (size_t k = 0; k < drops.size(); k++) {
            const RainDrop& d = drops[k];
            if (t < d.spawn) continue;
            if (d.landed) { float since = t - d.landAt; if (since < .25f) spark(d.x, d.floor, 5 + since*40, 1 - since/.25f, int(k)); continue; }
            float y = dropY(d, t), f = t - d.spawn;
            streak(d.x, y - 24, 20 + f*70, .85f);
            lightSword(d.x, y, true, 20, 2.2f, 1);
        }
        if (t > GiantStart) {
            float gx = giantX(), k = std::min(1.f, (t - GiantStart)/GiantFall), hit = giantHit();
            k *= k;
            float tipY = rainAt.y + GiantFrom + k*GiantDistance;
            if (k < 1) {
                for (int i = 0; i < 14; i++) streak(gx + (i - 6.5f)*20, tipY - GiantBlade - GiantHilt - 30, 90 + i%3*40, .55f);
                if (t < hit) {                  // Its shadow grows on the pier
                    float sh = (t - GiantStart)/(hit - GiantStart);
                    DrawRectangleV({std::round(gx - 140*sh), giantFloor + 1}, {std::round(280*sh), 1}, Fade(Color{26, 20, 38, 255}, .4f*sh));
                }
                giantSword(gx, tipY);
            }
            if (t > hit) {
                float f = (t - hit)/.6f;
                if (f < 1) {
                    for (float g = 0; g < 2*PI; g += .008f) {    // Shock wave along the pier
                        float r = 140 + f*220;
                        DrawRectangleV({std::round(gx + std::cos(g)*r), std::round(giantFloor + 2 + std::sin(g)*r*.12f)}, {1, 1}, Fade(Color{191, 238, 255, 255}, 1 - f));
                        DrawRectangleV({std::round(gx + std::cos(g)*(r - 4)), std::round(giantFloor + 2 + std::sin(g)*(r - 4)*.12f)}, {1, 1}, Fade(Color{63, 134, 255, 255}, (1 - f)*.8f));
                    }
                    for (int i = 0; i < 40; i++) {           // Splinters and sparks thrown aside
                        float g = PI*noise(float(i), 11, 0), d = f*110*(.4f + noise(float(i), 12, 0)), side = i%2 ? 1.f : -1.f;
                        DrawRectangleV({std::round(gx + side*(130 + std::abs(std::cos(g))*d)), std::round(giantFloor - std::abs(std::sin(g))*d + f*f*80)}, {1, 1},
                                       Fade(i%3 ? Color{107, 90, 68, 255} : Color{63, 134, 255, 255}, 1 - f));
                    }
                    if (f < .1f) DrawRectangle(int(terrain().view().x) - 200, int(terrain().view().y) - 200, int(ScreenW) + 400, int(ScreenH) + 400, Fade(WHITE, .65f*(1 - f/.1f)));
                }
                if (f < 1.5f) {                  // The glowing cut it leaves in the pier
                    float fade = 1 - f/1.5f;
                    DrawRectangleV({gx - 130, giantFloor - 2}, {260, 2}, Fade(Color{191, 238, 255, 255}, .8f*fade));
                    DrawRectangleV({gx - 130, giantFloor}, {260, 4}, Fade(Color{5, 6, 12, 255}, .6f*fade));
                }
            }
        }
    }
    void beginUlt(Player& p) {
        p.skills[SkillQ].start(UltCooldown);
        queued = false;
        nextCombo = 0;
        burstDone = false;
        enter(State::UltStart);
    }

public:
    Enjin() {
        plain.load(""); burning.load("ult_");
        death = load("death"); ash = load("ash"); parryFlash = load("parry_flash");
        ultStart = load("ult_activate"); rainCast[0] = load("rain_cast"); rainCast[1] = load("ult_rain_cast");
        iai[0] = load("iai"); iai[1] = load("ult_iai"); clawArt[0] = load("claw"); clawArt[1] = load("ult_claw");
    }
    ~Enjin() override {
        plain.unload(); burning.unload();
        for (const Texture2D& t : {death, ash, parryFlash, ultStart, rainCast[0], rainCast[1], iai[0], iai[1], clawArt[0], clawArt[1]}) UnloadTexture(t);
    }
    Enjin(const Enjin&) = delete;
    Enjin& operator=(const Enjin&) = delete;

    void update(Player& p, std::vector<Enemy>& enemies, float dt) override {
        lastX = terrain().previousX(lastX);
        stateTime += dt;
        comboTime += dt;
        if (parryAge >= 0) parryAge += dt;
        int dir = heldDirection();
        bool click = p.attackPressed && !p.blocking;
        bool wantGuard = p.blocking || p.parryTime > 0;
        if (ultTime > 0) { ultTime = std::max(0.f, ultTime - dt); if (ultTime <= 0) nextCombo = 0; }
        updateWaves(enemies, dt);
        updateRain(enemies, dt);

        // Ultimate: F when it is ready; skill 1: Q. Not from a dash, a stagger or another cast
        bool casting = state == State::UltStart || state == State::RainCast || inSkill();
        bool free = !casting && state != State::Dash && !p.staggered();
        if (IsKeyPressed(KEY_F) && p.skills[Ultimate].ready() && free) beginRain(p);
        else if (IsKeyPressed(KEY_Q) && p.skills[SkillQ].ready() && free) beginUlt(p);
        else if (IsKeyPressed(KEY_E) && p.skills[SkillE].ready() && free && terrain().onGround(p)) { queued = false; enter(State::IaiCharge); }
        else if (IsKeyPressed(KEY_R) && p.skills[SkillR].ready() && free) { queued = false; hooks.clear(); p.skills[SkillR].start(ClawCooldown); enter(State::ClawThrow); }
        updateSkillEffects(enemies, dt);
        if (state == State::RainCast) {
            p.invulnerable = std::max(p.invulnerable, 0.1f);    // Cannot be hurt while raising the sword
            p.position.x = lastX;
            p.facing = facing;
            if (stateTime >= RainCastTime) enter(terrain().onGround(p) ? State::Idle : State::Air);
            lastX = p.position.x;
            lastGround = terrain().onGround(p);
            return;
        }
        if (state == State::UltStart) {
            p.invulnerable = std::max(p.invulnerable, 0.1f);    // Cannot be hurt while casting
            p.position.x = lastX;
            p.facing = facing;
            if (!burstDone && ultStartFrame() >= UltBurstFrame) {
                burstDone = true;
                for (size_t i = 0; i < enemies.size(); i++)
                    if (enemies[i].hp > 0 && std::abs(enemies[i].x - p.position.x) <= UltBurstRadius
                        && terrain().canHit(p.position, i, UltBurstRadius)) strike(enemies[i], UltBurstDamage);
            }
            if (stateTime >= ultStartLength()) {
                ultTime = UltTime;
                enter(terrain().onGround(p) ? State::Idle : State::Air);
            }
            lastX = p.position.x;
            lastGround = terrain().onGround(p);
            return;
        }
        readHits(p);
        if (inSkill()) {
            skillStep(p, enemies);
            lastX = p.position.x;
            lastGround = terrain().onGround(p);
            return;
        }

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

        // An attack or dash that started on the ground does not jump
        if ((state == State::Attack || state == State::Dash) && lastGround && p.verticalSpeed < 0) terrain().cancelJump(p);
        bool grounded = terrain().onGround(p);

        if (state == State::Hurt && hurtKeepsCombo) comboTime = 0;

        // The dash and the attacks replace the standard movement
        if (state == State::Dash) {
            float f = DashStart + stateTime*DashFps;
            float from = std::max(float(DashStart), f - dt*DashFps);
            p.position.x = lastX + facing*(dashDistance(f) - dashDistance(from));
            if (dashKeepsCombo) comboTime = 0;              // The combo window starts after the dash
        }
        float f = stateTime*AttackFps;
        hopping = state == State::Attack && !ultCombo && comboStep == ComboCount - 1 && f >= HopStart && f < HopEnd;
        if (state == State::Attack) {       // No walking: each attack steps forward by itself
            p.position.x = lastX;
            float prev = f - dt*AttackFps, move = 0;
            if (ultCombo && comboStep == ComboCount - 1) move = 0;     // The flurry stands its ground
            else if (comboStep == ComboCount - 1)    // Makes room for the leap
                p.position.x -= facing*BackstepDistance*(stepProgress(f, 0, BackstepTo) - stepProgress(prev, 0, BackstepTo));
            else {
                float length = float(attackFrames());
                move = AttackLunge*(stepProgress(f/length, LungeFrom, LungeTo) - stepProgress(prev/length, LungeFrom, LungeTo));
                if (comboStep == ThrustAttack && !ultCombo)
                    move += ThrustDistance*(stepProgress(f, ThrustFrom, ThrustTo) - stepProgress(prev, ThrustFrom, ThrustTo));
                float follow = std::min(chase, ChaseSpeed*dt);
                chase -= follow;
                move += follow;
            }
            if (!enemyAhead({lastX, p.position.y}, enemies)) p.position.x += facing*move;
        }
        if (hopping && !enemyAhead({lastX, p.position.y}, enemies)) p.position.x = lastX + facing*HopDistance*AttackFps/(HopEnd - HopStart)*dt;
        p.position.x = terrain().reach({lastX, p.position.y}, p.position.x);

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

        if (state == State::Attack && ultCombo && comboStep == ComboCount - 1) flurryParticles(p, stateTime - dt, stateTime);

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
        lastGround = terrain().onGround(p);
    }

    void updateDead(Player& p, float dt) override {
        if (state != State::Dead) { enter(State::Dead); guardMoving = false; ultTime = 0; raining = false; drops.clear(); hooks.clear(); iaiBurst = -1; }
        else stateTime += dt;
        // Killed in the air: stays thrown back until the feet touch the ground
        if (!terrain().onGround(p)) stateTime = std::min(stateTime, deathTimes[0] + deathTimes[1]/2);
        hop = std::max(0.f, hop - HopFallSpeed*dt);
        // The shadow leaves with the ash
        float ashTime = stateTime;
        for (float t : deathTimes) ashTime -= t;
        p.shadow = 1 - stepProgress(ashTime*AshFps, AshBlow, AshFrames - 6);
    }

    void drawWave(const Wave& w) const {
        float alpha = std::max(0.f, std::min(1.f, (WaveRange - w.age*WaveSpeed)/WaveFade));
        float tip = w.tip*DEG2RAD;
        int flicker = int(w.age*20);
        for (float deg = -80; deg <= 80; deg += 1.5f) {
            float a = deg*DEG2RAD, c = std::cos(a);
            float ahead = WaveRadius*c*WaveBulge, v = WaveRadius*std::sin(a);
            float y = v*std::cos(tip), z = v*std::sin(tip), s = 1/(1 - z/WaveDepth);
            float roll = tip/3, x = ahead*s;     // Leans the crescent a little, the way it is tipped
            float xr = x*std::cos(roll) - y*s*std::sin(roll), yr = x*std::sin(roll) + y*s*std::cos(roll);
            float width = WaveThickness*std::pow(c, 0.6f)*s;
            for (float k = 0; k < width; k += 1) {
                float q = k/width;          // 0 at the leading edge, 1 at the back
                if (q > .75f && noise(deg, k, float(flicker)) < .45f) continue;   // Ragged black back edge
                Color col = q < .15f ? WHITE : q < .35f ? Color{191, 238, 255, 255} : q < .6f ? Color{79, 143, 255, 255}
                          : q < .8f ? Color{29, 67, 196, 255} : Color{5, 6, 12, 255};
                if (z < 0) col = ColorLerp(col, BLACK, -z/WaveRadius*0.5f);     // The far end is darker
                DrawRectangleV({std::round(w.x + w.dir*(xr - k)), std::round(w.y - yr)}, {std::max(1.f, s), std::max(1.f, s)}, Fade(col, alpha));
            }
        }
    }
    void drawSwirl(const Player& p, bool front) const {
        if (state != State::UltStart) return;
        float t = (stateTime - SwirlStart)/SwirlGrow;
        if (t <= 0 || t >= 1 + SwirlFade/SwirlGrow) return;
        float grow = stepProgress(t, 0, 1), alpha = t > 1 ? 1 - (t - 1)*SwirlGrow/SwirlFade : 1;
        for (const Ribbon& r : swirl) {
            float radius = 6 + r.reach*grow, roll = r.roll*DEG2RAD, start = r.phase + t*r.spin;
            for (float deg = 0; deg < r.span; deg += 1.5f) {
                float a = (start + deg)*DEG2RAD, f = deg/r.span;
                float x = radius*std::cos(a), z = radius*std::sin(a), y = z*r.flat - r.drop;
                if ((z > 0) != front) continue;                 // The near half goes over Enjin
                float xr = x*std::cos(roll) - y*std::sin(roll), yr = x*std::sin(roll) + y*std::cos(roll);
                float s = 1/(1 - z/SwirlDepth), w = r.width*std::sin(PI*f)*s;
                for (float k = 0; k < w; k += 1) {
                    float q = k/w;
                    Color col = q < .12f ? Color{191, 238, 255, 255} : q < .3f ? Color{79, 143, 255, 255}
                              : q < .6f ? Color{29, 67, 196, 255} : q < .8f ? Color{22, 48, 126, 255} : Color{5, 6, 12, 255};
                    if (!front) col = ColorLerp(col, BLACK, 0.35f);
                    DrawRectangleV({std::round(p.position.x + xr), std::round(p.position.y - yr + k)}, {std::max(1.f, s), std::max(1.f, s)}, Fade(col, alpha));
                }
            }
        }
    }
    void drawMotes(bool front) const {
        for (const Mote& m : motes) {
            if ((m.z >= 0) != front) continue;
            Color c = front ? m.color : ColorLerp(m.color, BLACK, 0.45f);    // Farther: darker
            DrawRectangleV({std::round(m.pos.x), std::round(m.pos.y)}, {m.size, m.size}, Fade(c, (front ? 1 : 0.8f)*(1 - m.age/m.life)));
        }
    }
    void draw(const Player& p) const override {
        const Skin& s = skin();
        const Texture2D* sheet = &s.idle;
        int frame = 0;
        switch (state) {
            case State::Idle: frame = int(stateTime*6)%6; break;
            case State::Walk: sheet = &s.walk; frame = int(stateTime*10)%6; break;
            case State::Land: sheet = &s.jump; frame = JumpLand; break;
            case State::UltStart: sheet = &ultStart; frame = ultStartFrame(); break;
            case State::IaiCharge: sheet = &iai[ultTime > 0]; frame = 0; break;
            case State::IaiDash: sheet = &iai[ultTime > 0]; frame = 1; break;
            case State::IaiAfter: sheet = &iai[ultTime > 0]; frame = stateTime < IaiDelay ? 2 : 3; break;
            case State::ClawThrow: sheet = &clawArt[ultTime > 0]; frame = stateTime < ClawWind ? 0 : 1; break;
            case State::ClawPull: sheet = &clawArt[ultTime > 0]; frame = stateTime < ClawPull*.8f ? 2 : 3; break;
            case State::RainCast:       // Raises the sword, holds it up while the swords circle, then points ahead
                sheet = &rainCast[ultTime > 0];
                frame = stateTime < .15f ? 0 : stateTime < .3f ? 1 : stateTime < 1.45f ? 2 : 3;
                break;
            case State::Air:
                sheet = &s.jump;
                frame = p.verticalSpeed < -JumpSpeed*0.6f ? JumpTakeoff
                      : p.verticalSpeed < -JumpSpeed*0.2f ? JumpRise
                      : p.verticalSpeed <  JumpSpeed*0.2f ? JumpApex : JumpFall;
                break;
            case State::Dash:
                sheet = &s.dash;
                frame = std::min(DashStart + int(stateTime*DashFps), DashFrames - 1);
                break;
            case State::Attack:
                sheet = &attackSheet();
                frame = std::min(int(stateTime*AttackFps), attackFrames() - 1);
                break;
            case State::Hurt:
                sheet = &s.hurt;
                frame = std::min(int(stateTime*HurtFps), HurtFrames - 1);
                break;
            case State::Dead: {
                float t = stateTime;
                while (frame < DeathFrames && t >= deathTimes[frame]) t -= deathTimes[frame++];
                if (frame < DeathFrames) sheet = &death;
                else { sheet = &ash; frame = std::min(int(t*AshFps), AshFrames - 1); }
            } break;
            case State::Guard:
                sheet = &s.guard;
                frame = std::min(int(stateTime*GuardFps), RaiseFrames - 1);
                break;
            case State::GuardHit:
                sheet = &s.guardSwap[swapFrom];
                frame = std::min(int(stateTime*GuardFps), SwapFrames - 1);
                break;
            case State::Perfect:
                sheet = &s.perfect;
                frame = std::min(int(stateTime*GuardFps), PerfectFrames - 1);
                break;
            case State::Lower:          // The raise played backwards
                sheet = &s.guard;
                frame = std::max(0, LowerFrames - 1 - int(stateTime*GuardFps));
                break;
        }
        // Walking moves the legs under the raised sword
        int step = int(guardWalkTime*10)%6, row = 0;
        if (guardMoving && state == State::GuardHit && frame < SwapFrames - 1) {
            sheet = &s.swapWalk[swapFrom];    // One column per swap frame, one row per step
            row = step;
        } else if (guardMoving && (state == State::GuardHit || frame == RaiseFrames - 1)) {
            sheet = &s.guardWalk[guardHand];
            frame = step;
        }
        // A negative source width flips the sprite horizontally
        float size = FrameSize*SpriteScale;
        Rectangle source{frame*FrameSize, row*FrameSize, FrameSize*p.facing, FrameSize};
        Rectangle dest{std::round((p.position.x - size/2)*3)/3,
                       std::round((p.position.y + FootOffset - FootRow*SpriteScale - hop)*3)/3, size, size};
        drawMotes(false);       // The far side of the flurry's cuts goes behind Enjin
        drawSwirl(p, false);
        drawRainBehind();
        drawIaiGhosts(p, iai[ultTime > 0], dest.y);
        DrawTexturePro(*sheet, source, dest, {0, 0}, 0, WHITE);
        drawSkills(p);
        drawSwirl(p, true);
        drawRainFront();

        for (const Wave& w : waves) drawWave(w);
        drawMotes(true);

        int flash = int(parryAge/ParryFrameTime);
        if (parryAge >= 0 && flash < ParryFrames)
            DrawTexturePro(parryFlash, {flash*FrameSize, 0, FrameSize*parryFacing, FrameSize},
                           {parryAt.x - ParrySize/2, parryAt.y - ParrySize/2, ParrySize, ParrySize}, {0, 0}, 0, WHITE);
    }
};
RegisterCharacter<Enjin> registration("enjin");
}

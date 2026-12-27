#include "character.h"
#include "terrain.h"
#include <cmath>
#include <initializer_list>
#include <string>

namespace {
constexpr int FrameCount = 8;
constexpr float BodyFrame = 256, SpriteScale = 0.375f, FootRow = 192;
constexpr float FootOffset = 22;
constexpr float EnemyHalfWidth = 9, EnemyHeight = 36;
constexpr float MovementTimeScale = 1.2f;
constexpr float ComboWindow = 0.4f, LandTime = 0.10f;
// A normal jump rises about 48 units. A long, slow F glide is still a soft landing.
constexpr float HighDrop = 64, FreeFallSpeed = 180, HeavyImpactSpeed = 260;
constexpr float FreeFallLoop = .56f, HeavyLandTime = .48f;
constexpr float HeavyLandCuts[] = {.04f, .09f, .15f, .23f, .31f, .38f, .44f};
constexpr float ArrowSpeed = 360, ArrowRadius = 2, AirShotAngle = 15, GroundShotGravity = 18;
constexpr float RetreatDuration = 0.20f/MovementTimeScale, RetreatSpeed = 60/RetreatDuration;
constexpr float RetreatLift = 96*MovementTimeScale, RetreatCooldown = 6;
constexpr int RetreatDamage = 48;
constexpr float RetreatArrowSpeed = 480, RetreatRange = 640, RetreatArrowRadius = 5;
constexpr float RetreatBurstTime = .30f, RetreatTrailTime = .22f;
constexpr float DashDuration = .12f/MovementTimeScale, HeldDashDuration = .24f/MovementTimeScale;
constexpr float DashFrameTime = DashDuration/6;
constexpr float TimeEpsilon = .00001f;
constexpr float GuardRaise = .12f, GuardRelease = .11f, GuardHit = .38f;
constexpr float GuardWalkStep = 6*SpriteScale; // Ground distance covered by one cell.
// The planted boot moves roughly 32 source pixels back per run cell.
constexpr float RunStep = 32*SpriteScale;
constexpr Vector2 RunBelt[] = {
    {124,133}, {122,128}, {121,138}, {121,136},
    {122,133}, {121,128}, {121,138}, {121,135}
};
constexpr int RunShots[][FrameCount] = {
    {0,1,2,3,4,6,7,7}, {0,2,3,1,5,6,4,7}
};
constexpr int DashShots[][FrameCount] = {
    {0,1,2,3,4,4,7,7}, {0,2,3,1,5,6,4,7}
};
constexpr float HurtDuration = .22f; // Same clock as the shared stagger.
constexpr float HurtCuts[] = {.02f, .05f, .08f, .12f, .15f, .18f, .20f};
constexpr float DeathCuts[] = {.06f, .16f, .25f, .39f, .55f, .66f, .75f};

int reactionFrame(float age, const float (&cuts)[FrameCount-1]) {
    int frame = 0;
    while (frame < FrameCount-1 && age+TimeEpsilon >= cuts[frame]) ++frame;
    return frame;
}

// Advance poses and movement at double speed, but keep cooldowns and pulses on
// the game clock. The same rate applies to the cast before the buff starts.
constexpr float WindTempo = 2.f;
constexpr float SkyRelease = .72f, SkyRecovery = 1.04f;
constexpr float WindEndDuration = .36f;
constexpr float WindGlideSpeed = 65.f;
constexpr float WindDuration = 30, WindRun = 1.4f, WindAttack = 1.5f;
constexpr float WindDamage = 1.5f, WindSpeed = 1.6f*WindTempo;
constexpr int WindHeal = 3, WindTickDamage = 6; // Once per second
constexpr float WindStamina = 50; // Extra per second, including while guarding or dashing.
// World seconds at the boosted jump speed. The ring outlives the push-off.
constexpr float WindJumpTime = .24f, WindRingTime = .36f;

// R: animation time follows WindTempo, but the vortex and cooldown use game seconds.
constexpr float StormFire = .50f, StormRecovery = .84f, StormCooldown = 18;
constexpr float StormRadius = 68, StormPull = 220, StormGrowth = 1.4f;
constexpr float StormPullRange = 2.f; // Multiple of the damaging radius, including F's growth.
constexpr int StormSeconds = 4, StormTicks = 8;
constexpr float StormInterval = float(StormSeconds)/StormTicks;
constexpr int StormImpact = 60, StormTick = 20, StormBurst = 80;
constexpr int BladeDamage = 18;
constexpr float BurstTime = .32f;

constexpr int RainTicksPerShot = 8, RainDamage = 10;
constexpr float RainCooldown = 10, RainRecovery = .78f, RainInterval = 1.f/RainTicksPerShot;
constexpr float RainRadius = 76, RainGrowth = 1.4f, RainSlow = .70f;
constexpr float RainFade = .12f;
constexpr float RainCuts[] = {.08f,.20f,.28f,.39f,.47f,.58f,.69f};

// F and E can tick together. Queue their combined damage for the enemy step
// so periodic hits never trigger knockback or global hit stop. If a direct hit
// pauses that step, keep the queued damage until the world advances again.
void pulse(Enemy& enemy, int damage, float dt, float speed = 1) {
    EnemyEffect& effect = enemy.effect;
    if (effect.remaining > 0 && (effect.draw || effect.bonusDamage || effect.tickInterval || effect.speed == 0)) {
        // Do not replace another hero's binding after a character switch.
        enemy.hp = std::max(0,enemy.hp-damage);
        return;
    }
    effect.remaining = std::max(dt,TimeEpsilon);
    effect.speed = std::min(effect.speed,speed);
    effect.tickDamage += damage;
    effect.ticksLeft = effect.tickDamage ? 1 : 0;
}

int stormFrame(float age) {
    constexpr float cuts[] = {.08f, .18f, .30f, StormFire, .59f, .69f, .77f};
    int frame = 0;
    while (frame < FrameCount-1 && age >= cuts[frame]) ++frame;
    return frame;
}

int skyFrame(float age) {
    constexpr float cuts[] = {.09f, .21f, .39f, SkyRelease, .82f, .91f, .98f};
    int frame = 0;
    while (frame < FrameCount-1 && age >= cuts[frame]) ++frame;
    return frame;
}

int closestEnemy(const std::vector<Enemy>& enemies, Vector2 from) {
    int best = -1;
    auto distance = [&](int i) { return std::abs(enemies[i].x-from.x) + std::abs(terrain().enemyY(i)-from.y); };
    for (int i = 0; i < int(enemies.size()); ++i) {
        if (enemies[i].hp <= 0 || !terrain().inView(i) || !terrain().canHit(from, i, 360)) continue;
        if (best < 0 || distance(i) < distance(best)) best = i;
    }
    return best;
}

// The shared timer is in world seconds. Hero dt is slowed during a perfect block.
int perfectFrame(float remaining) {
    constexpr float cuts[] = {.56f, .50f, .40f, .30f, .20f, .12f, .06f};
    int frame = 0;
    while (frame < FrameCount-1 && remaining <= cuts[frame]) ++frame;
    return frame;
}

int jumpFrame(float verticalSpeed) {
    // The first cell is a grounded crouch. Shared movement has already moved
    // the player off the floor by the time the airborne pose is drawn.
    if (verticalSpeed < -170) return 1;
    if (verticalSpeed < -100) return 2;
    if (verticalSpeed < -30) return 3;
    if (verticalSpeed < 100) return 4;
    return 5;
}

struct SpriteSheet {
    Texture2D texture;
    int columns;

    explicit SpriteSheet(const char* file, int count = FrameCount) : columns(count) {
        const std::string path = std::string(GetApplicationDirectory()) + "resources/elf_archer/" + file;
        texture = LoadTexture(path.c_str());
        if (texture.id) SetTextureFilter(texture, TEXTURE_FILTER_POINT);
    }

    SpriteSheet(const SpriteSheet&) = delete;
    SpriteSheet& operator=(const SpriteSheet&) = delete;
    ~SpriteSheet() { if (texture.id) UnloadTexture(texture); }

    void draw(int frame, int facing, Rectangle dest, Vector2 origin = {0, 0}, float rotation = 0,
              Color tint = WHITE) const {
        const float width = float(texture.width / columns);
        DrawTexturePro(texture, {frame*width, 0, facing*width, float(texture.height)}, dest, origin, rotation, tint);
    }
};

struct Release {
    int frame;
    float tipColumn, tipRow;
    Vector2 airTip{}; // Optional arrowhead position on the preceding airborne draw pose.
};

struct Attack {
    float frameTime;
    int damagePerArrow;
    std::initializer_list<Release> releases;
};
constexpr Release QuickRelease{3, 190, 99, {191,130}};
constexpr Release RetreatRelease{2, 178, 108};
constexpr Release StormRelease{4, 199, 115};
constexpr float RetreatFrameTime = 1.f/30;
constexpr Attack attacks[] = {
    {1.f/22, 24, {QuickRelease}},
    {1.f/20, 22, {{2, 176, 135, {191,130}}, {5, 175, 135, {188,135}}}},
};

// The three flight phases share these columns: nock, half draw, full draw,
// release, recoil, second draw, second release, tuck. Keep one combo clock
// across takeoff and landing so changing pose never fires an extra arrow.
constexpr int AirPoses[][FrameCount] = {
    {0, 1, 2, 3, 4, 6, 7, 7},
    {0, 2, 3, 1, 5, 6, 4, 7},
};

enum class Shot { Regular, Storm, Blade, Retreat };

struct Arrow {
    Vector2 tip, velocity, sweepFrom;
    int damage;
    float gravity, age = 0;
    bool wind, spent = false;
    int target = -1;
    Shot kind = Shot::Regular;
    Vector2 carry{};
    float distanceLeft = RetreatRange;
    std::vector<size_t> pierced{};
};

struct ArrowImpact {
    Vector2 point;
    int target = -1; // Enemy slot, or a fixed surface if negative.
    float rotation = 0, age = 0;
    float duration() const { return target < 0 ? .32f : .18f; }
};

// The pier gives an exact intersection. Editor levels sample up to two pixels
// inside a tile, which may also be a wall or ceiling. Aim the spray into air.
ArrowImpact surfaceImpact(Vector2 from, Vector2 end) {
    if (!terrain().solid(end)) return {end};
    for (int i = 0; i < 8; ++i) {
        const Vector2 mid{(from.x+end.x)/2, (from.y+end.y)/2};
        if (terrain().solid(mid)) end = mid;
        else from = mid;
    }
    if (!terrain().solid({end.x, from.y})) return {end, -1, from.y <= end.y ? 0.f : 180.f};
    return {end, -1, from.x <= end.x ? -90.f : 90.f};
}

// Narrow the part of the arrow's swept segment that lies inside one axis of the hitbox.
bool clipAxis(float start, float end, float low, float high, float& enter, float& exit) {
    const float delta = end - start;
    if (delta == 0) return start >= low && start <= high;
    const float a = (low - start)/delta, b = (high - start)/delta;
    enter = std::max(enter, std::min(a, b));
    exit = std::min(exit, std::max(a, b));
    return enter <= exit;
}

class ElfArcher final : public Character {
    SpriteSheet idle{"idle.png"}, run{"run.png"}, jump{"jump.png"};
    SpriteSheet freeFall{"free_fall.png"}, heavyLand{"heavy_land.png"};
    SpriteSheet jumpGust{"jump_takeoff.png"}, landGust{"jump_land.png"};
    SpriteSheet hurtPose{"hurt.png"}, deathPose{"death.png"};
    SpriteSheet first{"attack1.png"}, second{"attack2.png"};
    SpriteSheet runLegs{"run_shot_legs.png"}, runBow{"run_shot_bow.png"};
    SpriteSheet runBowUp{"run_shot_bow_up.png"}, runBowDown{"run_shot_bow_down.png"};
    SpriteSheet airRise{"air_attack_rise.png"}, airApex{"air_attack_apex.png"}, airFall{"air_attack_fall.png"};
    SpriteSheet dash{"dash.png"}, retreat{"skill_q_retreat.png"};
    SpriteSheet retreatArrow{"skill_q_arrow.png"}, retreatBurst{"skill_q_burst.png"}, retreatTrail{"skill_q_trail.png"};
    SpriteSheet dashShot{"dash_shot.png"}, dashTrail{"dash_trail.png"};
    SpriteSheet airDash{"air_dash.png"}, airDashShot{"air_dash_shot.png"}, airTrail{"air_dash_wind.png"};
    SpriteSheet block{"block.png"}, blockWalk{"block_walk.png"}, blockHit{"block_hit.png"};
    SpriteSheet perfectBlock{"perfect_block.png"};
    SpriteSheet flight{"arrow_flight.png"}, windFlight{"arrow_flight_wind.png"};
    SpriteSheet arrowHit{"arrow_hit.png"}, arrowGround{"arrow_ground.png"};
    SpriteSheet sky{"ultimate.png"}, skyArrow{"ultimate_arrow.png"};
    SpriteSheet aura{"ultimate_aura.png"}, bind{"ultimate_bind.png"};
    SpriteSheet skyEnd{"ultimate_end.png"}, auraEnd{"ultimate_aura_end.png"}, bindEnd{"ultimate_bind_end.png"};
    SpriteSheet windJump{"wind_jump.png"}, windRing{"wind_jump_ring.png"};
    SpriteSheet stormCast{"skill_r.png"}, stormArrow{"skill_r_arrow.png"};
    SpriteSheet tornado{"skill_r_tornado.png", 2*FrameCount}; // 8 looping, then 8 bursting
    SpriteSheet rainCast{"skill_e.png"}, rainArrow{"skill_e_arrow.png"}, rainField{"skill_e_rain.png",16};
    std::vector<Arrow> arrows;
    std::vector<ArrowImpact> impacts;

    float rainCastAge = -1;
    struct Rain {
        Vector2 origin{}, center{};
        int facing = 1, shots = 0, nextTick = 1;
        float age = 0, retarget = 0, flight[3]{};
        int ticks() const { return shots*RainTicksPerShot; }
        float duration() const { return ticks()*RainInterval; }
    } rain;
    float rainRadius() const { return RainRadius*(windLeft > 0 ? RainGrowth : 1); }

    float stormAge = -1, stormX = 0;
    int stormFacing = 1;
    struct Vortex {
        Vector2 center{};
        float age = -1;
        bool empowered = false;
        int nextTick = 1;
        float radius() const { return StormRadius*(empowered ? StormGrowth : 1); }
    } vortex;
    std::vector<size_t> pulled;

    float skyAge = -1;
    int skyFacing = 1;
    Vector2 skyOrigin{};
    float windLeft = 0;
    float windEndAge = WindEndDuration;
    bool windEndPose = false;
    int windEndFrame() const {
        return std::min(FrameCount-1, int((windEndAge+TimeEpsilon)*FrameCount/WindEndDuration));
    }
    float actionRate() const { return windLeft > 0 ? WindTempo : 1.f; }
    int pulsesLeft = 0;
    struct WindTarget { float x = 0, feet = 0; bool alive = false; };
    std::vector<WindTarget> boundEnemies;
    struct WindStep { Vector2 origin; float age; };
    std::vector<WindStep> windSteps;
    float windJumpAge = WindJumpTime;
    struct GroundGust {
        Vector2 feet;
        bool landing;
        float strength, age = 0;
        float duration() const { return landing ? .22f + .16f*strength : .26f; }
    };
    std::vector<GroundGust> groundGusts;
    Vector2 lastGround{};
    bool haveGround = false;
    float fallSpeed = 0, fallAcceleration = 0, lastAirY = 0;
    float apexY = 0, freeFallAge = -1, heavyLandAge = -1;

    int stage = -1, attackFacing = 1, retreatFacing = 1;
    int releaseFrame = -1;
    float runDistance = 0, runX = 0;
    int runDirection = 1;
    bool haveRunX = false;
    float attackTime = 0, comboTime = 0;
    bool queued = false, running = false, airborne = false;
    float poseTime = 0, landTime = 0, deathAge = 0;
    float retreatAge = -1, retreatTime = 0; // Pose continues after the horizontal move.
    bool retreatFromAir = false;
    Vector2 kickPoint{};
    float kickAge = RetreatBurstTime;
    int dashFrame = -1, dashFacing = 1;
    Vector2 dashAxis{};
    bool aerialDash() const { return dashAxis.x != 0 || dashAxis.y != 0; }
    bool dashOpener = false;
    float dashAge = -1, dashRecovery = 0;
    int seenBlocks = -1;
    float guardAge = 0, guardExit = 0, hitTime = 0, walkDistance = 0, lastX = 0;
    bool walkingGuard = false;

    int stride() const { return int(runDistance/RunStep)%FrameCount; }

    Vector2 beltOffset() const {
        const Vector2 belt = RunBelt[stride()];
        return {runDirection*(belt.x-128), belt.y-132};
    }

    void updateStride(const Player& p, float dt) {
        // Track displacement after collision. Keep the same phase through both
        // attacks, including hit stop and changes in attack or movement speed.
        const int direction = int(IsKeyDown(KEY_D))-int(IsKeyDown(KEY_A));
        const float previous = haveRunX ? runX : p.position.x-direction*movementSettings().runSpeed*dt;
        const float dx = p.position.x-terrain().previousX(previous);
        runX = p.position.x;
        haveRunX = true;
        if (dt <= 0) return;
        running = !airborne && !p.staggered() && !p.dodging() && !p.blocking
            && retreatTime <= 0 && std::abs(dx) > TimeEpsilon;
        if (!running) { runDistance = 0; return; }
        runDirection = dx < 0 ? -1 : 1;
        runDistance = std::fmod(runDistance+std::abs(dx), FrameCount*RunStep);
    }

    void drawRunShot(int frame, Rectangle body) const {
        const int step = stride();
        runLegs.draw(step, runDirection, body);
        const Vector2 offset = beltOffset();
        body.x += offset.x*SpriteScale;
        body.y += offset.y*SpriteScale;
        const SpriteSheet& bow = step%4 == 1 ? runBowUp : step%4 == 2 ? runBowDown : runBow;
        bow.draw(RunShots[stage][frame], attackFacing, body);
    }

    bool inDash() const { return dashFrame >= 0 && dashFrame <= 5; }

    // A dash opener fires at 60 ms (and 150 ms on the double shot).
    // Dashing into an existing attack never retimes an arrow already in progress.
    float drawInterval() const {
        return dashOpener ? (stage == 0 ? .020f : .030f) : attacks[stage].frameTime;
    }

    bool dashShooting() const {
        if (stage < 0) return false;
        if (inDash()) return true;
        // Finish the release even when a tap ends partway through the draw.
        return dashOpener && attackTime < (stage == 0 ? .21f : .25f);
    }

    int attackCell() const {
        if (releaseFrame >= 0) return releaseFrame;
        const Attack& attack = attacks[stage];
        if (!dashOpener) return std::min(FrameCount-1, int(attackTime/attack.frameTime));
        const int last = (attack.releases.end()-1)->frame;
        const float release = last*drawInterval();
        // Redistribute recovery over the rest of the original combo window.
        if (attackTime < release) return int(attackTime/drawInterval());
        const float recovery = (attackTime-release)/(FrameCount*attack.frameTime-release);
        return std::min(FrameCount-1, last + int(recovery*(FrameCount-last)));
    }

    void beginAttack(int next, const Player& p, const std::vector<Enemy>& enemies) {
        stage = next;
        dashOpener = inDash();
        releaseFrame = -1;
        attackTime = comboTime = 0;
        attackFacing = p.facing;
        if (windLeft > 0) {
            const int target = closestEnemy(enemies, p.position);
            if (target >= 0) attackFacing = enemies[target].x < p.position.x ? -1 : 1;
        }
        queued = false;
    }

    void releaseArrow(const Player& p, const std::vector<Enemy>& enemies,
                      const Release& release, int damage, int facing,
                      bool fromAir, bool wind = false, Shot kind = Shot::Regular) {
        const bool boosted = windLeft > 0;
        const bool piercing = kind == Shot::Retreat;
        const int target = boosted && !piercing ? closestEnemy(enemies, p.position) : -1;
        const bool fromDash = kind == Shot::Regular && !wind && dashShooting();
        if (fromDash) facing = attackFacing = dashFacing;
        else if (target >= 0) facing = enemies[target].x < p.position.x ? -1 : 1;
        const float speed = piercing ? RetreatArrowSpeed : ArrowSpeed*(boosted ? WindSpeed : 1);
        if (fromDash && aerialDash()) {
            // Project along the bow axis, including strictly vertical shots.
            const Vector2 tip{p.position.x+dashAxis.x*62*SpriteScale,
                              p.position.y+dashAxis.y*62*SpriteScale};
            const float carry = p.dodging() && !boosted ? movementSettings().dashSpeed : 0.f;
            arrows.push_back({tip, {dashAxis.x*speed,dashAxis.y*speed}, p.position,
                              boosted ? int(std::round(damage*WindDamage)) : damage,
                              0, 0, boosted, false, target, kind, {dashAxis.x*carry,dashAxis.y*carry}});
            return;
        }
        const float angle = fromAir ? AirShotAngle*DEG2RAD : 0.f;
        const Vector2 velocity{facing*speed*std::cos(angle), speed*std::sin(angle)};
        Vector2 pixel = fromAir && release.airTip.x > 0
            ? release.airTip : Vector2{release.tipColumn,release.tipRow};
        if (fromDash) {
            // Start at the low bow. F's steering takes over on the first flight step.
            pixel = release.frame == 5 ? Vector2{190,147} : Vector2{189,148};
        } else if (running && !fromAir && kind == Shot::Regular && !wind) {
            const Vector2 offset = beltOffset();
            pixel = {178 + facing*offset.x, 101 + offset.y};
            attackFacing = facing;
        }
        const Vector2 tip{p.position.x + facing*(pixel.x - BodyFrame/2)*SpriteScale,
                          p.position.y + FootOffset + (pixel.y - FootRow)*SpriteScale};
        // Include the arrow's segment from the archer to the bow tip on its first frame.
        const float timeToTip = (tip.x - p.position.x)/velocity.x;
        const Vector2 sweepFrom{p.position.x, tip.y - velocity.y*timeToTip};
        if (boosted) damage = int(std::round(damage*WindDamage));
        const float gravity = fromAir || boosted || piercing || kind == Shot::Storm ? 0.f : GroundShotGravity;
        const float carry = fromDash && p.dodging() && !boosted ? facing*movementSettings().dashSpeed : 0.f;
        arrows.push_back({tip, velocity, sweepFrom, damage, gravity, 0, wind || boosted, false, target, kind, {carry,0}});
    }

    void advanceArrows(std::vector<Enemy>& enemies, float dt) {
        for (ArrowImpact& impact : impacts) impact.age += dt;
        impacts.erase(std::remove_if(impacts.begin(), impacts.end(), [](const ArrowImpact& impact) {
            return impact.age >= impact.duration();
        }), impacts.end());

        for (Arrow& arrow : arrows) {
            if (arrow.target >= 0) {
                if (arrow.target >= int(enemies.size()) || enemies[arrow.target].hp <= 0)
                    arrow.target = closestEnemy(enemies, arrow.tip);
                if (arrow.target >= 0) {
                    const float dx = enemies[arrow.target].x-arrow.tip.x;
                    const float dy = terrain().enemyY(arrow.target)+FootOffset-EnemyHeight/2-arrow.tip.y;
                    const float distance = std::hypot(dx, dy);
                    if (distance > TimeEpsilon) {
                        const float scale = (arrow.kind == Shot::Blade ? ArrowSpeed : ArrowSpeed*WindSpeed)/distance;
                        arrow.velocity = {dx*scale, dy*scale};
                    }
                }
            }
            const bool piercing = arrow.kind == Shot::Retreat;
            float flightDt = dt;
            if (piercing) {
                // Clip the sweep before testing terrain and enemies, including on a long frame.
                const float travel = std::min(arrow.distanceLeft, RetreatArrowSpeed*dt);
                arrow.distanceLeft -= travel;
                flightDt = travel/RetreatArrowSpeed;
            }
            Vector2 end{arrow.tip.x + arrow.velocity.x*flightDt,
                        arrow.tip.y + (arrow.velocity.y + arrow.gravity*flightDt/2)*flightDt};
            // Carry both arrows only for the remainder of the same dash.
            // Otherwise the faster archer can catch the first arrow during a redraw.
            if (dashAge < 0 || (dashAge == 0 && arrow.age > 0)) arrow.carry = {};
            end.x += arrow.carry.x*dt;
            end.y += arrow.carry.y*dt;
            const bool hitsGround = terrain().hitsGround(arrow.sweepFrom, end);
            // The wider wind arrow still clips a standing target at the top of the Q hop.
            const float radius = piercing ? RetreatArrowRadius : ArrowRadius;
            Enemy* nearest = nullptr;
            float firstHit = 1;
            for (size_t i = 0; i < enemies.size(); ++i) {
                Enemy& e = enemies[i];
                if (e.hp <= 0) continue;
                const float feet = terrain().enemyY(i) + FootOffset;
                float enter = 0, exit = firstHit;
                if (!clipAxis(arrow.sweepFrom.x, end.x, e.x - EnemyHalfWidth, e.x + EnemyHalfWidth, enter, exit)
                    || !clipAxis(arrow.sweepFrom.y, end.y, feet - EnemyHeight - radius, feet + radius, enter, exit)) continue;
                if (piercing) {
                    if (std::find(arrow.pierced.begin(), arrow.pierced.end(), i) != arrow.pierced.end()) continue;
                    arrow.pierced.push_back(i);
                    e.hp = std::max(0, e.hp-arrow.damage);
                    impacts.push_back({{}, int(i)});
                } else if (!nearest || enter < firstHit) {
                    firstHit = enter;
                    nearest = &e;
                }
            }
            if (nearest) {
                nearest->hp = std::max(0, nearest->hp - arrow.damage);
                const int index = int(nearest-enemies.data());
                if (arrow.kind != Shot::Blade) impacts.push_back({{}, index});
                if (arrow.kind == Shot::Storm) {
                    vortex = {{nearest->x, terrain().enemyY(index)}, 0, arrow.wind, 1};
                    nearest->forcedMoveTime = std::max(nearest->forcedMoveTime, .06f);
                }
            } else if (hitsGround && arrow.kind != Shot::Blade) {
                impacts.push_back(surfaceImpact(arrow.sweepFrom, end));
            }
            arrow.tip = arrow.sweepFrom = end;
            arrow.velocity.y += arrow.gravity*dt;
            arrow.age += dt*actionRate(); // Visual phase only; velocity already includes WindSpeed.
            if (piercing) {
                arrow.spent = hitsGround || arrow.distanceLeft <= 0;
                continue;
            }
            const Rectangle view = terrain().view();
            arrow.spent = nearest || hitsGround || end.x < view.x-32 || end.x > view.x+view.width+32
                || end.y < view.y-32 || end.y > view.y+view.height+32;
        }
        arrows.erase(std::remove_if(arrows.begin(), arrows.end(), [](const Arrow& arrow) {
            return arrow.spent;
        }), arrows.end());
        // Levels rebuild the enemy snapshot each tick. Follow the same slot through
        // knockback without keeping a pointer into the previous snapshot.
        for (ArrowImpact& impact : impacts) {
            const int i = impact.target;
            if (i >= 0 && i < int(enemies.size()))
                impact.point = {enemies[i].x, terrain().enemyY(i) + FootOffset - EnemyHeight/2};
        }
    }

    // E locks a ground point on release. During F, use the midpoint of the
    // widest pair in the largest group that fits, preferring the current pack on ties.
    Vector2 rainTarget(const std::vector<Enemy>& enemies, Vector2 from, int facing, Vector2 fallback) const {
        std::vector<Vector2> candidates;
        float nearest = 1e9f;
        Vector2 best = fallback;
        for (size_t i = 0; i < enemies.size(); ++i) {
            const Enemy& e = enemies[i];
            if (e.hp <= 0 || !terrain().inView(i) || !terrain().canHit(from,i,360)) continue;
            const Vector2 pos{e.x,terrain().enemyY(i)};
            if (windLeft > 0) candidates.push_back(pos);
            else {
                const float distance = std::hypot(pos.x-from.x,pos.y-from.y);
                if ((pos.x-from.x)*facing >= 0 && distance < nearest) {
                    best = pos;
                    nearest = distance;
                }
            }
        }
        int most = 0;
        for (Vector2 left : candidates) {
            int count = 0;
            float right = left.x;
            for (Vector2 pos : candidates) {
                if (pos.x < left.x || pos.x > left.x+2*RainRadius*RainGrowth ||
                    std::abs(pos.y-left.y) > EnemyHeight) continue;
                ++count;
                right = std::max(right,pos.x);
            }
            Vector2 center{(left.x+right)/2,left.y};
            const float distance = std::hypot(center.x-fallback.x,center.y-fallback.y);
            if (count < most || (count == most && distance >= nearest) || terrain().solid(center)) continue;
            best = center;
            most = count;
            nearest = distance;
        }
        return best;
    }

    bool updateRainCast(Player& p, const std::vector<Enemy>& enemies, bool canAct, float dt) {
        if (!canAct || p.dodging() || airborne) {
            rainCastAge = -1;
            return false;
        }
        if (rainCastAge < 0) {
            if (stage >= 0 || retreatAge >= 0 || !IsKeyPressed(KEY_E) || !p.skills[SkillE].ready())
                return false;
            rain = {};
            rain.origin = p.position;
            rain.facing = p.facing;
            const Rectangle view = terrain().view();
            const float ahead = std::max(view.x,std::min(view.x+view.width,p.position.x+p.facing*160));
            const float x = terrain().reach(p.position,ahead);
            rain.center = {x,terrain().floorBelow({x,p.position.y})-FootOffset};
            if (windLeft > 0) {
                rain.center = rainTarget(enemies,p.position,p.facing,rain.center);
                rain.facing = rain.center.x < p.position.x ? -1 : 1;
            }
            rainCastAge = 0;
            comboTime = landTime = dashRecovery = guardAge = guardExit = hitTime = 0;
            dashFrame = -1;
            running = walkingGuard = queued = false;
        } else {
            rainCastAge += dt*actionRate();
            while (rain.shots < 3 && rainCastAge+TimeEpsilon >= RainCuts[1+2*rain.shots]) {
                if (!rain.shots) {
                    p.skills[SkillE].start(RainCooldown);
                    rain.center = rainTarget(enemies,rain.origin,rain.facing,rain.center);
                    rain.age = -.65f/actionRate();
                }
                rain.flight[rain.shots++] = 0;
            }
            if (rainCastAge >= RainRecovery) { rainCastAge = -1; return false; }
        }
        p.position.x = rain.origin.x;
        p.facing = rain.facing;
        return true;
    }

    void updateRain(std::vector<Enemy>& enemies, float dt) {
        if (!rain.shots || dt <= 0) return;
        for (int i = 0; i < rain.shots; ++i) rain.flight[i] += dt*actionRate();
        rain.age += dt;
        if (rain.nextTick > rain.ticks()) {
            if (rain.age >= rain.duration()+RainFade) rain.shots = 0;
            return;
        }
        if (windLeft > 0) {
            rain.retarget -= dt;
            if (rain.retarget <= 0) {
                rain.center = rainTarget(enemies,rain.origin,rain.facing,rain.center);
                rain.retarget = .05f;
            }
        }
        if (rain.age < 0) return;
        // Each arrow already launched contributes one second of rain, even if interrupted.
        int damage = 0;
        while (rain.nextTick <= rain.ticks() && rain.age+TimeEpsilon >= rain.nextTick*RainInterval) {
            damage += RainDamage;
            ++rain.nextTick;
        }
        for (size_t i = 0; i < enemies.size(); ++i) {
            Enemy& e = enemies[i];
            if (e.hp <= 0 || std::abs(e.x-rain.center.x) > rainRadius() ||
                std::abs(terrain().enemyY(i)-rain.center.y) > EnemyHeight ||
                !terrain().canHit(rain.center,i,EnemyHeight)) continue;
            pulse(e,damage,dt,RainSlow);
        }
    }

    void drawRain() const {
        constexpr float tipX[] = {180,167,163}, tipY[] = {73,70,63}, degrees[] = {25,32,40};
        for (int i = 0; i < rain.shots; ++i) {
            const float t = rain.flight[i];
            if (t > .65f) continue;
            const float vx = 365*std::cos(degrees[i]*DEG2RAD)*rain.facing;
            const float vy = -365*std::sin(degrees[i]*DEG2RAD);
            const float decay = std::exp(-4*t);
            const float x = rain.origin.x+rain.facing*(tipX[i]-BodyFrame/2)*SpriteScale+vx*(1-decay)/4;
            const float y = rain.origin.y+FootOffset+(tipY[i]-FootRow)*SpriteScale+(vy-440*t)*t;
            rainArrow.draw(int(t*32)%FrameCount,1,{x,y,36,18},{35,9},std::atan2(vy-880*t,vx*decay)*RAD2DEG);
        }
        if (!rain.shots || rain.age < 0) return;
        constexpr float height = 156;
        // Frame 1 is contact. The ellipse's horizontal edges are at columns 4 and 252.
        const float width = rainRadius()*256/124;
        const float opacity = std::min(rain.age,rain.duration()+RainFade-rain.age)/RainFade;
        rainField.draw((1+int((rain.age+TimeEpsilon)*20))%16,1,
                       {rain.center.x-width/2,rain.center.y+FootOffset-height*231/256,width,height},
                       {0,0},0,Fade(WHITE,opacity));
    }

    bool updateStorm(Player& p, const std::vector<Enemy>& enemies, bool canAct, float dt) {
        if (!canAct || p.dodging() || airborne || skyAge >= 0) {
            stormAge = -1;
            return false;
        }
        if (stormAge < 0) {
            if (rainCastAge >= 0 || stage >= 0 || retreatAge >= 0 || !IsKeyPressed(KEY_R) || !p.skills[SkillR].ready())
                return false;
            const int target = windLeft > 0 ? closestEnemy(enemies, p.position) : -1;
            stormFacing = target < 0 ? p.facing : (enemies[target].x < p.position.x ? -1 : 1);
            stormX = p.position.x;
            stormAge = 0;
            comboTime = landTime = dashRecovery = guardAge = guardExit = hitTime = 0;
            dashFrame = -1;
            running = walkingGuard = queued = false;
        } else {
            const float before = stormAge;
            stormAge += dt*actionRate();
            if (before < StormFire && stormAge >= StormFire) {
                releaseArrow(p, enemies, StormRelease, StormImpact, stormFacing, false, false, Shot::Storm);
                p.skills[SkillR].start(StormCooldown);
            }
            if (stormAge >= StormRecovery) { stormAge = -1; return false; }
        }
        p.position.x = stormX;
        p.facing = stormFacing;
        return true;
    }

    void updateVortex(std::vector<Enemy>& enemies, float dt) {
        if (vortex.age < 0 || dt <= 0) return;
        const float before = vortex.age;
        vortex.age += dt;
        if (vortex.age >= StormSeconds+BurstTime) { vortex.age = -1; return; }
        if (vortex.nextTick > StormTicks) return;

        const Vector2 eye = vortex.center;
        const float radius = vortex.radius();
        // Take the empowered state from the shot. Leaving F mid-storm doesn't
        // shrink the field or remove blades that have already been fired.
        if (vortex.empowered && before < .5f && vortex.age >= .5f) {
            for (int side : {-1,1}) {
                Vector2 start{eye.x + side*radius*.48f, eye.y - radius*.62f};
                if (terrain().hitsGround(eye, start)) start = eye;
                const int target = closestEnemy(enemies, start);
                arrows.push_back({start, {side*ArrowSpeed, 0}, start, BladeDamage, 0, 0,
                                  true, false, target, Shot::Blade});
            }
        }

        int damage = 0;
        while (vortex.nextTick <= StormTicks && vortex.age+TimeEpsilon >= vortex.nextTick*StormInterval) {
            damage += StormTick;
            if (vortex.nextTick == StormTicks) damage += StormBurst;
            ++vortex.nextTick;
        }
        const float pull = StormPull*std::min(dt, std::max(0.f, StormSeconds-before));
        pulled.clear();
        for (size_t i = 0; i < enemies.size(); ++i) {
            const Enemy& e = enemies[i];
            if (e.hp <= 0 || std::abs(eye.x-e.x) > radius*StormPullRange) continue;
            const float y = terrain().enemyY(i);
            if (std::abs(y-eye.y) > EnemyHeight || !terrain().canHit(eye, i, EnemyHeight)) continue;
            pulled.push_back(i);
        }
        // Preserve left-to-right order and keep small groups' health bars readable.
        std::sort(pulled.begin(), pulled.end(), [&](size_t a, size_t b) {
            return enemies[a].x < enemies[b].x;
        });
        const float mid = (float(pulled.size())-1)*.5f;
        const float spacing = std::min(12.f, radius*.25f/std::max(.5f,mid));
        for (size_t slot = 0; slot < pulled.size(); ++slot) {
            const size_t i = pulled[slot];
            Enemy& e = enemies[i];
            const float dx = eye.x + (float(slot)-mid)*spacing-e.x;
            const float step = std::max(-pull, std::min(pull, dx));
            e.x = terrain().reach({e.x,terrain().enemyY(i)}, e.x+step);
            e.windup = 0;
            if (vortex.nextTick <= StormTicks)
                e.forcedMoveTime = std::max(e.forcedMoveTime, .06f);
            // The outer current draws enemies in without damaging them until they enter.
            if (std::abs(e.x-eye.x) <= radius) e.hp = std::max(0,e.hp-damage);
        }
    }

    void drawVortex() const {
        if (vortex.age < 0) return;
        const float burst = vortex.age-StormSeconds;
        const int frame = burst < 0 ? int(vortex.age*20)%FrameCount
            : FrameCount + std::min(FrameCount-1, int(burst*FrameCount/BurstTime));
        const float size = vortex.radius()*2.5f*std::min(1.f, .45f+vortex.age*4);
        tornado.draw(frame, 1, {vortex.center.x-size/2,
            vortex.center.y+FootOffset-size*222/256, size, size});
    }

    bool updateSky(Player& p, bool canAct, float dt) {
        if (!canAct || p.dodging() || airborne) {
            skyAge = -1; // Interrupting the windup costs nothing. A released arrow stays released.
            return false;
        }
        if (skyAge < 0) {
            if (rainCastAge >= 0 || stormAge >= 0 || stage >= 0 || retreatAge >= 0 || !IsKeyPressed(KEY_F) || !p.skills[Ultimate].ready())
                return false;
            skyFacing = p.facing;
            skyOrigin = p.position;
            skyAge = 0;
            comboTime = landTime = dashRecovery = guardAge = guardExit = hitTime = 0;
            dashFrame = -1;
            running = walkingGuard = queued = false;
        } else {
            const float before = skyAge;
            skyAge += dt*WindTempo;
            if (before < SkyRelease && skyAge >= SkyRelease) {
                p.skills[Ultimate].start(WindDuration);
                pulsesLeft = int(WindDuration);
                boundEnemies.clear();
            }
            if (skyAge >= SkyRecovery) { skyAge = -1; return false; }
        }
        p.position.x = skyOrigin.x;
        p.facing = skyFacing;
        return true;
    }

    void updateFall(const Player& p, bool grounded, float dt) {
        if (dt <= 0) return;
        landTime = std::max(0.f, landTime-dt*actionRate());
        if (heavyLandAge >= 0) {
            heavyLandAge += dt;
            if (heavyLandAge+TimeEpsilon >= HeavyLandTime) heavyLandAge = -1;
        }
        for (GroundGust& gust : groundGusts) gust.age += dt;
        groundGusts.erase(std::remove_if(groundGusts.begin(), groundGusts.end(), [](const GroundGust& gust) {
            return gust.age >= gust.duration();
        }), groundGusts.end());

        if (grounded) {
            freeFallAge = -1;
            lastGround = {p.position.x, p.position.y + FootOffset};
            haveGround = true;
            if (airborne) {
                // Both controllers zero speed on contact. Extrapolate through
                // the remaining distance, not a full frame past the platform.
                const float drop = std::max(0.f, p.position.y-lastAirY);
                const bool dive = p.airDashing() && p.airDashDir.y > 0;
                float speed = dive ? p.airDashDir.y*movementSettings().dashSpeed
                    : std::sqrt(fallSpeed*fallSpeed + 2*fallAcceleration*drop);
                if (!dive && windLeft > 0 && !IsKeyDown(KEY_S)) speed = std::min(speed, WindGlideSpeed);
                const bool heavy = dive || (p.position.y-apexY >= HighDrop && speed >= HeavyImpactSpeed);
                heavyLandAge = heavy ? 0.f : -1.f;
                landTime = heavy ? 0.f : LandTime;
                const float strength = heavy ? 1.f : std::max(0.f, std::min(1.f, (speed-80)/320));
                groundGusts.push_back({lastGround, true, strength});
            }
        } else {
            // Preview the drop below the boots so the loop can start before the
            // last few frames. Only the actual distance counts on touchdown.
            if (!airborne) apexY = haveGround ? lastGround.y-FootOffset : p.position.y;
            if (p.verticalSpeed < 0 || p.position.y < apexY) apexY = p.position.y;
            const Vector2 feet{p.position.x, p.position.y+FootOffset};
            if (p.verticalSpeed >= FreeFallSpeed && !p.airDashing() &&
                (p.position.y-apexY >= HighDrop || terrain().floorBelow(feet)-FootOffset-apexY >= HighDrop))
                freeFallAge = freeFallAge < 0 ? 0.f : freeFallAge+dt;
            else freeFallAge = -1;
        }
        if (!grounded && !airborne && p.verticalSpeed < 0 && retreatAge < 0) {
            // Use the launch surface, not the already rising body. Ignore walking
            // off a ledge and keep F's midair steps on their own ring animation.
            if (haveGround) groundGusts.push_back({lastGround, false, 1});
            else {
                // A jump can be the very first input after spawning.
                const float floor = terrain().floorBelow(p.position);
                if (floor-p.position.y-FootOffset <= -p.verticalSpeed*dt+1)
                    groundGusts.push_back({{p.position.x, floor}, false, 1});
            }
        }
        const float speed = grounded ? 0.f : std::max(0.f, p.verticalSpeed);
        fallAcceleration = fallSpeed > 0 ? std::max(0.f, (speed-fallSpeed)/dt) : 0.f;
        fallSpeed = speed;
        lastAirY = p.position.y;
    }

    void drawGroundGusts() const {
        for (const GroundGust& gust : groundGusts) {
            const SpriteSheet& sheet = gust.landing ? landGust : jumpGust;
            const int frame = std::min(FrameCount-1, int(gust.age*FrameCount/gust.duration()));
            const float sx = gust.landing ? .19f + .32f*gust.strength : SpriteScale;
            const float sy = gust.landing ? .15f + .36f*gust.strength : SpriteScale;
            const float w = sheet.texture.width/FrameCount*sx, h = sheet.texture.height*sy;
            // Both strips have an eight-pixel transparent margin under the floor.
            sheet.draw(frame, 1, {gust.feet.x, gust.feet.y, w, h}, {w/2, h-8*sy},
                       0, Fade(WHITE, .72f+.28f*gust.strength));
        }
    }

    void updateWind(Player& p, std::vector<Enemy>& enemies, float dt) {
        // Leave each ring in the world, even if another jump starts or F ends.
        for (WindStep& step : windSteps) step.age += dt;
        windSteps.erase(std::remove_if(windSteps.begin(), windSteps.end(), [](const WindStep& step) {
            return step.age >= WindRingTime;
        }), windSteps.end());
        windJumpAge = airborne ? std::min(WindJumpTime, windJumpAge+dt) : WindJumpTime;

        // The shared cooldown counts world seconds, even during a perfect parry.
        const bool wasActive = windLeft > 0;
        windLeft = p.skills[Ultimate].left;
        if (wasActive && windLeft <= 0) {
            windEndAge = 0;
            windEndPose = true;
        } else {
            windEndAge = windLeft > 0 ? WindEndDuration : std::min(WindEndDuration, windEndAge+dt);
            if (windEndAge >= WindEndDuration) windEndPose = false;
        }
        while (pulsesLeft > 0 && windLeft <= pulsesLeft-1+TimeEpsilon) {
            p.hp = std::min(100, p.hp+WindHeal);
            for (size_t i = 0; i < std::min(boundEnemies.size(), enemies.size()); ++i) {
                if (boundEnemies[i].alive && enemies[i].hp > 0)
                    pulse(enemies[i], WindTickDamage, dt);
            }
            --pulsesLeft;
        }
        if (windLeft <= 0) {
            if (windEndAge >= WindEndDuration) {
                boundEnemies.clear();
                return;
            }
            // Only the enemies bound at expiry shed wind. Follow moving targets
            // and finish at the last known position if the final pulse kills one.
            for (size_t i = 0; i < std::min(boundEnemies.size(), enemies.size()); ++i) {
                WindTarget& target = boundEnemies[i];
                if (!target.alive || enemies[i].hp <= 0) continue;
                target.x = enemies[i].x;
                target.feet = terrain().enemyY(i) + FootOffset;
            }
            return;
        }
        p.stamina = std::min(100.f, p.stamina+WindStamina*dt);
        // The shared controller consumes a grounded jump first. In the air
        // consume each buffered press once, including presses during hit stop.
        if (airborne && dt > 0 && p.jumpBuffer > 0 && !p.staggered()) {
            p.jumpBuffer = 0;
            p.verticalSpeed = -222.f*MovementTimeScale*actionRate();
            windJumpAge = 0;
            // The boot in the first 256px cell touches the air at (117,175).
            windSteps.push_back({{p.position.x - p.facing*11*SpriteScale,
                                  p.position.y + FootOffset + (175-FootRow)*SpriteScale}, 0});
        }
        // Renew only this frame so switching heroes doesn't transfer invulnerability.
        p.invulnerable = std::max(p.invulnerable, TimeEpsilon);
        boundEnemies.resize(enemies.size());
        for (size_t i = 0; i < enemies.size(); ++i) {
            Enemy& enemy = enemies[i];
            WindTarget& target = boundEnemies[i];
            if (enemy.hp <= 0) { target = {}; continue; }
            if (!terrain().inView(i)) { target.alive = false; continue; }
            target.x = enemy.x;
            target.feet = terrain().enemyY(i) + FootOffset;
            target.alive = true;
        }
    }

    void drawWind(const Player& p, Rectangle body) const {
        const bool ending = windLeft <= 0;
        if (p.hp <= 0 || (ending && windEndAge >= WindEndDuration)) return;
        const float age = (WindDuration-windLeft)*WindTempo;
        const int frame = ending ? windEndFrame() : int(age*14)%FrameCount;
        const SpriteSheet& bindings = ending ? bindEnd : bind;
        for (const WindTarget& target : boundEnemies)
            if (target.alive) bindings.draw(frame, 1, {target.x-body.width/2, target.feet-FootRow*SpriteScale, body.width, body.height});
        (ending ? auraEnd : aura).draw(frame, 1, body);
        if (ending) return;
        // Fly independently from the release point, including if the archer moves.
        if (age < .65f) {
            constexpr float angle = 66, speed = 500;
            const float x = skyOrigin.x + skyFacing*(16*SpriteScale+speed*age*std::cos(angle*DEG2RAD));
            const float y = skyOrigin.y + FootOffset - 132*SpriteScale-speed*age*std::sin(angle*DEG2RAD);
            skyArrow.draw(int(age*32)%FrameCount, 1, {x,y,36,18}, {35,9},
                          skyFacing > 0 ? -angle : angle-180);
        }
    }

    void updateRetreat(Player& p, const std::vector<Enemy>& enemies, bool canAttack, float dt) {
        bool fire = false;
        if (!canAttack || p.dodging()) {
            retreatTime = 0;
            retreatAge = -1;
            return;
        }
        if (IsKeyPressed(KEY_Q) && p.skills[SkillQ].ready()) {
            retreatFacing = stage >= 0 ? attackFacing : p.facing;
            retreatAge = 0;
            retreatFromAir = airborne;
            retreatTime = RetreatDuration;
            p.skills[SkillQ].start(RetreatCooldown);
            p.verticalSpeed = std::min(p.verticalSpeed, -RetreatLift*actionRate());
        } else if (retreatAge >= 0) {
            const float releaseTime = RetreatRelease.frame*RetreatFrameTime;
            const float previous = retreatAge;
            retreatAge += dt;
            fire = previous < releaseTime && retreatAge >= releaseTime;
            if (retreatTime <= 0 && !airborne && landTime <= 0) retreatAge = -1;
        }
        if (retreatTime > 0) {
            const float step = std::min(retreatTime, dt);
            const float retreatX = p.position.x - retreatFacing*RetreatSpeed*step;
            p.position.x = terrain().reach(p.position, retreatX);
            retreatTime -= step;
        }
        if (fire) {
            // Frame 3: anchor the pressure wave at the extended boot after moving.
            kickPoint = {p.position.x + retreatFacing*(187-BodyFrame/2)*SpriteScale,
                         p.position.y + FootOffset + (128-FootRow)*SpriteScale};
            kickAge = 0;
            releaseArrow(p, enemies, RetreatRelease, RetreatDamage, retreatFacing, retreatFromAir, true, Shot::Retreat);
        }
    }

    int retreatFrame() const {
        if (kickAge == 0) return RetreatRelease.frame; // A long frame can cross two animation cells.
        if (retreatAge < 3*RetreatFrameTime) return int(retreatAge/RetreatFrameTime);
        if (retreatTime > 0) return 3;
        if (airborne) return retreatAge < .24f ? 4 : 5;
        return landTime > LandTime/2 ? 6 : 7;
    }

    void updateDash(const Player& p, float dt) {
        // A dive can touch down before the dodge timer expires. Let the
        // landing pose take over without shortening the protection window.
        if (p.airDashing() && !airborne) {
            dashAge = -1;
            dashFrame = -1;
            dashRecovery = 0;
            dashAxis = {};
            return;
        }
        // movePlayer has already subtracted this step, including any hold extension.
        const bool start = p.dodging() && (dashAge < 0 || p.airDashStarted ||
            (!p.airDashing() && p.dashCanExtend && IsKeyPressed(KEY_LEFT_SHIFT)));
        if (dt <= 0 && !start) return;
        if (p.dodging()) {
            if (start) {
                dashAge = 0;
                dashFacing = p.facing;
                dashAxis = p.airDashDir;
            } else dashAge += dt;
            const int tick = int((dashAge+TimeEpsilon)/DashFrameTime);
            // At high refresh rates the last cell spans several updates. Stay low
            // until the shared movement code decides whether to extend the dash.
            if (tick >= 5 && p.dashTime*actionRate() + dt <= DashFrameTime + TimeEpsilon)
                dashFrame = p.dashCanExtend ? 4 : 5;
            else
                dashFrame = tick < 2 ? tick : 2 + (tick-2)%3;
            dashRecovery = 0;
        } else if (dashAge >= 0) {
            dashAge = -1;
            dashFrame = 5;
            dashRecovery = LandTime;
        } else if (dashRecovery > TimeEpsilon && (aerialDash() || !airborne) && !p.staggered()) {
            dashFrame = dashRecovery > LandTime/2 + TimeEpsilon ? 6 : 7;
            dashRecovery = std::max(0.f, dashRecovery-dt);
        } else {
            dashFrame = -1;
            dashRecovery = 0;
        }
    }

    void drawAirDash(const Player& p) const {
        const bool shooting = dashShooting();
        const float size = BodyFrame*SpriteScale;
        const Rectangle dest{p.position.x,p.position.y,size,size};
        const Vector2 pivot{size/2,size/2};
        const float angle = std::atan2(dashAxis.y*dashFacing, std::abs(dashAxis.x))*RAD2DEG;
        if (dashFrame >= 0) airTrail.draw(dashFrame,dashFacing,dest,pivot,angle);
        const int frame = shooting ? DashShots[stage][attackCell()] : dashFrame;
        const float blend = shooting || frame < 6 ? 1.f : frame == 6 ? .5f : 0.f;
        (shooting ? airDashShot : airDash).draw(frame,dashFacing,dest,pivot,angle*blend);
    }

    void updateGuard(const Player& p, float dt) {
        const bool blocked = newBlock(p);
        seenBlocks = p.blockedHits;
        const float distance = std::abs(p.position.x-lastX);
        lastX = p.position.x;
        hitTime = std::max(0.f, (blocked ? GuardHit : hitTime)-dt);
        if (p.perfectTime > 0 || p.dodging() || p.staggered() || stage >= 0 || retreatAge >= 0) {
            hitTime = guardExit = guardAge = walkDistance = 0;
            walkingGuard = false;
            if (p.perfectTime > 0) guardAge = GuardRaise + .16f;
            return;
        }

        if (p.blocking || p.parryTime > 0 || hitTime > 0) {
            guardAge += dt;
            guardExit = 0;
        } else {
            guardExit = guardAge >= GuardRaise ? GuardRelease : std::max(0.f, guardExit-dt);
            guardAge = 0;
        }
        walkingGuard = p.blocking && guardAge >= GuardRaise && !airborne && hitTime <= 0
            && (dt > 0 ? distance > 0 : walkingGuard);
        walkDistance = walkingGuard ? std::fmod(walkDistance+distance, FrameCount*GuardWalkStep) : 0;
    }

    // Enemy hits are resolved after update(), so draw must see them immediately too.
    bool newBlock(const Player& p) const {
        return seenBlocks >= 0 && p.blockedHits != seenBlocks;
    }

    void drawGuard(const Player& p, Rectangle body) const {
        if (p.perfectTime > 0) {
            constexpr float perfectDuration = .6f; // Shared parry window stays in world seconds.
            const float remaining = perfectDuration - (perfectDuration-p.perfectTime)*actionRate();
            perfectBlock.draw(perfectFrame(remaining), p.facing, body);
        } else if (hitTime > 0 || newBlock(p)) {
            const float t = newBlock(p) ? 0.f : GuardHit-hitTime;
            const int frame = t < .08f ? int(t/.04f) : 2 + int((t-.08f)/.05f);
            blockHit.draw(std::min(7, frame), p.facing, body);
        } else if (walkingGuard) {
            blockWalk.draw(int(walkDistance/GuardWalkStep), p.facing, body);
        } else if (guardExit > 0) {
            block.draw(guardExit > .06f ? 1 : 0, p.facing, body);
        } else {
            const int frame = guardAge < GuardRaise ? int(guardAge/.06f)
                : 2 + int((guardAge-GuardRaise)/.08f)%6;
            block.draw(frame, p.facing, body);
        }
    }

public:
    MovementSettings movementSettings() const override {
        MovementSettings settings;
        const float rate = actionRate();
        settings.runSpeed = skyAge >= 0 || stormAge >= 0 || rainCastAge >= 0 ? 0 : 155*(windLeft > 0 ? WindRun : 1)*rate;
        settings.dashSpeed = 360*MovementTimeScale*rate;
        settings.dashCost = 12;
        settings.dashDuration = DashDuration/rate;
        settings.heldDashDuration = HeldDashDuration/rate;
        settings.dashHasCooldown = false;
        settings.directionalAirDash = true;
        settings.jumpTimeScale = MovementTimeScale*rate;
        if (windLeft > 0 && !IsKeyDown(KEY_S)) settings.maxFallSpeed = WindGlideSpeed;
        settings.jumpBufferTime = 0.1f;
        settings.idleDashFacing = stage >= 0 ? attackFacing : 0;
        return settings;
    }

    void update(Player& p, std::vector<Enemy>& enemies, float dt) override {
        deathAge = 0;
        kickAge = std::min(RetreatBurstTime, kickAge+dt);
        if (dt > 0) releaseFrame = -1;
        const bool grounded = terrain().onGround(p);
        if (grounded) p.airDashUsed = false;
        const float moveRate = actionRate(); // Used by shared movement just before update().
        if (!airborne && !grounded && moveRate > 1 && dt > 0) {
            // Shared movement applies a whole gravity step before moving. At 2x
            // speed that costs extra height. Recover it over the remaining ascent
            // without moving through ceilings or changing ordinary jumps and Q.
            const float launch = 222.f*MovementTimeScale*moveRate;
            const float gravityStep = launch + p.verticalSpeed;
            if (gravityStep > 0 && gravityStep < launch/2)
                p.verticalSpeed -= .5f*(1-1/moveRate)*gravityStep*launch/(launch-gravityStep);
        }
        updateFall(p, grounded, dt);
        airborne = !grounded;
        const bool canAttack = !p.staggered() && !p.blocking
            && p.parryTime <= 0 && p.perfectTime <= 0;
        const bool casting = updateSky(p, canAttack, dt);
        updateWind(p, enemies, dt);
        updateVortex(enemies, dt);
        updateRain(enemies, dt);
        if (moveRate != actionRate()) {
            // Keep the trajectory and the remaining dash distance on expiry.
            p.verticalSpeed *= actionRate()/moveRate;
            p.dashTime *= moveRate/actionRate();
        }
        if (casting || updateStorm(p, enemies, canAttack, dt) || updateRainCast(p, enemies, canAttack, dt)) {
            heavyLandAge = -1;
            windEndPose = false;
            runX = p.position.x;
            runDistance = 0;
            if (dt > 0) advanceArrows(enemies, dt);
            return;
        }
        const float actionDt = dt*actionRate();
        if (windLeft > 0 && p.blocking && !p.dodging() && dt > 0) {
            // Shared guard walking bypasses runSpeed. Repeat the actual step
            // through reach() so walls and the pier bounds still stop it.
            const int direction = int(IsKeyDown(KEY_D))-int(IsKeyDown(KEY_A));
            const float start = terrain().previousX(p.position.x-direction*55*dt);
            const float extra = (p.position.x-start)*(WindTempo-1);
            p.position.x = terrain().reach(p.position, p.position.x+extra);
        }
        updateDash(p, actionDt);
        updateRetreat(p, enemies, canAttack, actionDt);
        updateStride(p, dt);
        if (!canAttack) {
            stage = -1;
            comboTime = 0;
            queued = false;
        } else if (stage < 0) {
            comboTime = std::max(0.f, comboTime - dt);
            if (p.attackPressed) beginAttack(comboTime > 0 ? 1 : 0, p, enemies);
        } else {
            queued = queued || p.attackPressed;
            const Attack& attack = attacks[stage];
            const float previous = attackTime;
            attackTime += actionDt*(windLeft > 0 ? WindAttack : 1);
            for (const Release& release : attack.releases) {
                const float releaseTime = release.frame*drawInterval();
                if (previous < releaseTime && attackTime >= releaseTime) {
                    // F can advance more than one cell per step. Show the release
                    // on the shot's first draw, without delaying the next arrow.
                    if (airborne || running || dashShooting()) releaseFrame = release.frame;
                    releaseArrow(p, enemies, release, attack.damagePerArrow, attackFacing, airborne);
                }
            }
            if (attackTime >= FrameCount*attack.frameTime) {
                if (queued) beginAttack(1 - stage, p, enemies);
                else {
                    comboTime = stage == 0 ? ComboWindow : 0;
                    stage = -1;
                }
            }
        }

        if ((stage >= 0 || freeFallAge >= 0 || heavyLandAge >= 0) && retreatTime <= 0) retreatAge = -1;
        updateGuard(p, actionDt);
        if (running || (stage >= 0 && !dashShooting()) || retreatAge >= 0 || guardAge > 0) dashRecovery = 0;
        // A dive may still have dodge time left on impact. Keep its protection
        // while letting any new action cancel the landing pose permanently.
        if (airborne || running || !canAttack || stage >= 0 || retreatAge >= 0 ||
            (p.dodging() && !p.airDashing()) || guardAge > 0 || hitTime > 0)
            heavyLandAge = -1;
        const bool playingLanding = heavyLandAge >= 0 || (landTime > 0 && !p.dodging());
        // Only replace idle. Once interrupted, never resume halfway through the pose.
        if (!canAttack || running || airborne || playingLanding || p.dodging() || dashFrame >= 0 ||
            stage >= 0 || retreatAge >= 0 || guardAge > 0 || guardExit > 0 || hitTime > 0)
            windEndPose = false;
        poseTime = !running && stage < 0 && grounded && !playingLanding && !p.staggered()
            && !windEndPose ? poseTime + actionDt : 0;
        if (dt > 0) advanceArrows(enemies, dt);
    }

    void updateDead(Player& p, float dt) override {
        // The shared death timer includes falling. Hold the recoil in the air,
        // then let the knees give way only once the body reaches the floor.
        deathAge = std::min(deathAge+dt, terrain().onGround(p) ? 1.f : .15f);
        rainCastAge = -1;
        rain = {};
        stormAge = -1;
        vortex = {};
        arrows.clear();
        impacts.clear();
        skyAge = -1;
        windLeft = 0;
        windEndAge = WindEndDuration;
        windEndPose = false;
        windSteps.clear();
        windJumpAge = WindJumpTime;
        groundGusts.clear();
        haveGround = false;
        fallSpeed = fallAcceleration = lastAirY = 0;
        freeFallAge = heavyLandAge = -1;
        pulsesLeft = 0;
        boundEnemies.clear();
        stage = -1;
        running = false;
        haveRunX = false;
        runDistance = 0;
        airborne = false;
        poseTime = landTime = retreatTime = 0;
        retreatAge = dashAge = -1;
        kickAge = RetreatBurstTime;
        dashAxis = {};
        dashFrame = -1;
        dashRecovery = guardAge = guardExit = hitTime = walkDistance = 0;
        seenBlocks = p.blockedHits;
        walkingGuard = false;
    }

    void drawScreenEffects() const override {
        if (windLeft <= 0) return;
        constexpr Color mint{116, 255, 211, 255};
        DrawRectangle(8,58,82,18,{24,47,61,245});
        DrawText(TextFormat("WIND   %02ds", int(std::ceil(windLeft))), 14,60,10,mint);
        DrawRectangle(14,72,int(70*windLeft/WindDuration),2,mint);
    }

    void draw(const Player& p) const override {
        const float size = BodyFrame*SpriteScale;
        const Rectangle body{std::round((p.position.x - size/2)*3)/3,
                             std::round((p.position.y + FootOffset - FootRow*SpriteScale)*3)/3,
                             size, size};
        // Hits can arrive after update(). React on the very same draw.
        if (p.hp <= 0) {
            deathPose.draw(reactionFrame(deathAge, DeathCuts), p.facing, body);
            return;
        }
        drawGroundGusts();
        if (kickAge < RetreatTrailTime)
            retreatTrail.draw(int(kickAge*FrameCount/RetreatTrailTime), retreatFacing, body);
        for (const WindStep& step : windSteps) {
            const int frame = std::min(FrameCount-1, int(step.age*FrameCount/WindRingTime));
            windRing.draw(frame, 1, {step.origin.x, step.origin.y, 192*SpriteScale, 128*SpriteScale},
                          {96*SpriteScale, 29*SpriteScale});
        }
        if (p.staggered()) {
            hurtPose.draw(reactionFrame(HurtDuration-p.staggerTime, HurtCuts), p.facing, body);
        } else if (rainCastAge >= 0) {
            int frame = 0;
            while (frame < FrameCount-1 && rainCastAge+TimeEpsilon >= RainCuts[frame]) ++frame;
            rainCast.draw(frame, rain.facing, body);
        } else if (stormAge >= 0) {
            stormCast.draw(stormFrame(stormAge), stormFacing, body);
        } else if (skyAge >= 0) {
            sky.draw(skyFrame(skyAge), skyFacing, body);
        } else if (p.perfectTime > 0 || newBlock(p) || hitTime > 0 || guardAge > 0 || guardExit > 0) {
            drawGuard(p, body);
        } else if (aerialDash() && (inDash() || dashShooting() ||
                   (dashFrame >= 6 && airborne && stage < 0 && windJumpAge >= WindJumpTime))) {
            drawAirDash(p);
        } else if (dashShooting()) {
            // The trail loops with movement, while the archer follows the attack clock.
            if (dashFrame >= 0) dashTrail.draw(dashFrame, dashFacing, body);
            const bool settling = !inDash() && releaseFrame < 0 && attackTime >= (stage == 0 ? .14f : .20f);
            dashShot.draw(settling ? 7 : DashShots[stage][attackCell()], dashFacing, body);
        } else if (inDash()) {
            dash.draw(dashFrame, dashFacing, body);
        } else if (retreatAge >= 0) {
            retreat.draw(retreatFrame(), retreatFacing, body);
        } else if (stage >= 0) {
            const int frame = attackCell();
            if (airborne) {
                const float speed = p.verticalSpeed/(MovementTimeScale*actionRate());
                const SpriteSheet& sheet = speed < -80 ? airRise : speed < 100 ? airApex : airFall;
                sheet.draw(AirPoses[stage][frame], attackFacing, body);
            } else if (running) {
                drawRunShot(frame, body);
            } else {
                (stage == 0 ? first : second).draw(frame, attackFacing, body);
            }
        } else if (airborne && freeFallAge >= 0 && p.verticalSpeed > 0) {
            freeFall.draw(int((freeFallAge+TimeEpsilon)*FrameCount/FreeFallLoop)%FrameCount, p.facing, body);
        } else if (airborne && windJumpAge < WindJumpTime) {
            const int frame = std::min(FrameCount-1, int(windJumpAge*FrameCount/WindJumpTime));
            windJump.draw(frame, p.facing, body);
        } else if (airborne) {
            jump.draw(jumpFrame(p.verticalSpeed/(MovementTimeScale*actionRate())), p.facing, body);
        } else if (heavyLandAge >= 0) {
            heavyLand.draw(reactionFrame(heavyLandAge, HeavyLandCuts), p.facing, body);
        } else if (dashFrame >= 6 && !running) {
            dash.draw(dashFrame, dashFacing, body);
        } else if (landTime > 0 && !p.dodging()) {
            jump.draw(landTime > LandTime/2 ? 6 : 7, p.facing, body);
        } else if (running) {
            run.draw(stride(), runDirection, body);
        } else if (windEndPose) {
            skyEnd.draw(windEndFrame(), p.facing, body);
        } else {
            idle.draw(int(poseTime*10)%FrameCount, p.facing, body);
        }

        if (kickAge < RetreatBurstTime)
            retreatBurst.draw(int(kickAge*FrameCount/RetreatBurstTime), retreatFacing,
                              {kickPoint.x-size/2, kickPoint.y-size/2, size, size});
        drawVortex();
        drawRain();
        drawWind(p, body);
        for (const Arrow& arrow : arrows) {
            if (arrow.kind == Shot::Retreat) {
                const float angle = std::atan2(arrow.velocity.y, arrow.velocity.x)*RAD2DEG;
                retreatArrow.draw(int(arrow.age*24)%FrameCount, 1, {arrow.tip.x,arrow.tip.y,64,32},
                                  {63,16}, angle);
                continue;
            }
            if (arrow.kind == Shot::Blade) {
                const float angle = std::atan2(arrow.velocity.y,arrow.velocity.x)*RAD2DEG;
                DrawRing(arrow.tip, 8, 12, angle-74, angle+74, 12, {32,222,204,185});
                DrawRing(arrow.tip, 11, 12, angle-72, angle+72, 12, {209,255,255,245});
                continue;
            }
            if (arrow.kind == Shot::Storm) {
                const float angle = std::atan2(arrow.velocity.y,arrow.velocity.x)*RAD2DEG;
                stormArrow.draw(int(arrow.age*24)%FrameCount, 1, {arrow.tip.x,arrow.tip.y,56,28},
                                {54,14}, angle);
                continue;
            }
            constexpr float width = 64*SpriteScale, height = 32*SpriteScale;
            const int facing = arrow.velocity.x > 0 ? 1 : -1;
            const float rotation = facing*std::atan2(arrow.velocity.y, std::abs(arrow.velocity.x))*RAD2DEG;
            const SpriteSheet& sprite = arrow.wind ? windFlight : flight;
            sprite.draw(int(arrow.age*24)%FrameCount, facing, {arrow.tip.x, arrow.tip.y, width, height},
                        {facing > 0 ? width : 0.f, height/2}, rotation);
        }
        for (const ArrowImpact& impact : impacts) {
            const bool ground = impact.target < 0;
            const SpriteSheet& sprite = ground ? arrowGround : arrowHit;
            const int frame = std::min(FrameCount-1, int(impact.age*FrameCount/impact.duration()));
            const float scale = ground ? SpriteScale : .625f;
            const float w = sprite.texture.width / FrameCount * scale;
            const float h = sprite.texture.height * scale;
            // Floor spray has eight pixels of transparent padding below the contact.
            sprite.draw(frame, 1, {impact.point.x, impact.point.y, w, h},
                        {w/2, ground ? h-8*scale : h/2}, impact.rotation);
        }
    }
};

RegisterCharacter<ElfArcher> registration("elf_archer");
}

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
constexpr float ArrowSpeed = 360, ArrowRadius = 2, AirShotAngle = 15, GroundShotGravity = 18;
constexpr float RetreatDuration = 0.20f/MovementTimeScale, RetreatSpeed = 60/RetreatDuration;
constexpr float RetreatLift = 96*MovementTimeScale, RetreatCooldown = 6;
constexpr int RetreatDamage = 24;
constexpr float DashDuration = .12f/MovementTimeScale, HeldDashDuration = .24f/MovementTimeScale;
constexpr float DashFrameTime = DashDuration/6;
constexpr float TimeEpsilon = .00001f;
constexpr float GuardRaise = .12f, GuardRelease = .11f, GuardHit = .38f;
constexpr float GuardWalkStep = 6*SpriteScale; // Ground distance covered by one cell.

// F: timings in seconds. The fourth cell holds full draw, the fifth releases it.
constexpr float SkyRelease = .72f, SkyRecovery = 1.04f;
constexpr float WindDuration = 30, WindRun = 1.4f, WindAttack = 1.5f;
constexpr float WindDamage = 1.5f, WindSpeed = 1.6f;
constexpr int WindHeal = 3, WindTickDamage = 6; // Once per second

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

    explicit SpriteSheet(const char* file) {
        const std::string path = std::string(GetApplicationDirectory()) + "resources/elf_archer/" + file;
        texture = LoadTexture(path.c_str());
        if (texture.id) SetTextureFilter(texture, TEXTURE_FILTER_POINT);
    }

    SpriteSheet(const SpriteSheet&) = delete;
    SpriteSheet& operator=(const SpriteSheet&) = delete;
    ~SpriteSheet() { if (texture.id) UnloadTexture(texture); }

    void draw(int frame, int facing, Rectangle dest, Vector2 origin = {0, 0}, float rotation = 0) const {
        const float width = float(texture.width / FrameCount);
        DrawTexturePro(texture, {frame*width, 0, facing*width, float(texture.height)}, dest, origin, rotation, WHITE);
    }
};

struct Release {
    int frame;
    float tipColumn, tipRow;
};

struct Attack {
    float frameTime;
    int damagePerArrow;
    std::initializer_list<Release> releases;
};
constexpr Release QuickRelease{3, 190, 99};
constexpr Release RetreatRelease{2, 178, 108};
constexpr float RetreatFrameTime = 1.f/30;
constexpr Attack attacks[] = {
    {1.f/22, 24, {QuickRelease}},
    {1.f/20, 22, {{2, 176, 135}, {5, 175, 135}}},
};

struct Arrow {
    Vector2 tip, velocity, sweepFrom;
    int damage;
    float gravity, age = 0;
    bool wind, spent = false;
    int target = -1;
};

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
    SpriteSheet first{"attack1.png"}, second{"attack2.png"};
    SpriteSheet dash{"dash.png"}, retreat{"skill_q_retreat.png"};
    SpriteSheet block{"block.png"}, blockWalk{"block_walk.png"}, blockHit{"block_hit.png"};
    SpriteSheet perfectBlock{"perfect_block.png"};
    SpriteSheet flight{"arrow_flight.png"}, windFlight{"arrow_flight_wind.png"};
    SpriteSheet sky{"ultimate.png"}, skyArrow{"ultimate_arrow.png"};
    SpriteSheet aura{"ultimate_aura.png"}, bind{"ultimate_bind.png"};
    std::vector<Arrow> arrows;

    float skyAge = -1;
    int skyFacing = 1;
    Vector2 skyOrigin{};
    float windLeft = 0;
    int pulsesLeft = 0;
    struct WindTarget { float x = 0, feet = 0; int scheduled = 0; bool alive = false; };
    std::vector<WindTarget> boundEnemies;

    int stage = -1, attackFacing = 1, retreatFacing = 1;
    float attackTime = 0, comboTime = 0;
    bool queued = false, running = false, airborne = false;
    float poseTime = 0, landTime = 0;
    float retreatAge = -1, retreatTime = 0; // Pose continues after the horizontal move.
    bool retreatFromAir = false;
    int dashFrame = -1, dashFacing = 1;
    float dashAge = -1, dashRecovery = 0;
    int seenBlocks = -1;
    float guardAge = 0, guardExit = 0, hitTime = 0, walkDistance = 0, lastX = 0;
    bool walkingGuard = false;

    void beginAttack(int next, const Player& p, const std::vector<Enemy>& enemies) {
        stage = next;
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
                      bool fromAir, bool wind = false) {
        const bool boosted = windLeft > 0;
        const int target = boosted ? closestEnemy(enemies, p.position) : -1;
        if (target >= 0) facing = enemies[target].x < p.position.x ? -1 : 1;
        const float speed = ArrowSpeed*(boosted ? WindSpeed : 1);
        const float angle = fromAir ? AirShotAngle*DEG2RAD : 0.f;
        const Vector2 velocity{facing*speed*std::cos(angle), speed*std::sin(angle)};
        const Vector2 tip{p.position.x + facing*(release.tipColumn - BodyFrame/2)*SpriteScale,
                          p.position.y + FootOffset + (release.tipRow - FootRow)*SpriteScale};
        // Include the arrow's segment from the archer to the bow tip on its first frame.
        const float timeToTip = (tip.x - p.position.x)/velocity.x;
        const Vector2 sweepFrom{p.position.x, tip.y - velocity.y*timeToTip};
        if (boosted) damage = int(std::round(damage*WindDamage));
        arrows.push_back({tip, velocity, sweepFrom, damage, fromAir || boosted ? 0.f : GroundShotGravity,
                          0, wind || boosted, false, target});
    }

    void advanceArrows(std::vector<Enemy>& enemies, float dt) {
        for (Arrow& arrow : arrows) {
            if (arrow.target >= 0) {
                if (arrow.target >= int(enemies.size()) || enemies[arrow.target].hp <= 0)
                    arrow.target = closestEnemy(enemies, arrow.tip);
                if (arrow.target >= 0) {
                    const float dx = enemies[arrow.target].x-arrow.tip.x;
                    const float dy = terrain().enemyY(arrow.target)+FootOffset-EnemyHeight/2-arrow.tip.y;
                    const float distance = std::hypot(dx, dy);
                    if (distance > TimeEpsilon) {
                        const float scale = ArrowSpeed*WindSpeed/distance;
                        arrow.velocity = {dx*scale, dy*scale};
                    }
                }
            }
            Vector2 end{arrow.tip.x + arrow.velocity.x*dt,
                        arrow.tip.y + (arrow.velocity.y + arrow.gravity*dt/2)*dt};
            const bool hitsGround = terrain().hitsGround(arrow.sweepFrom, end);
            Enemy* nearest = nullptr;
            float firstHit = 1;
            for (size_t i = 0; i < enemies.size(); ++i) {
                Enemy& e = enemies[i];
                if (e.hp <= 0) continue;
                const float feet = terrain().enemyY(i) + FootOffset;
                float enter = 0, exit = firstHit;
                if (!clipAxis(arrow.sweepFrom.x, end.x, e.x - EnemyHalfWidth, e.x + EnemyHalfWidth, enter, exit)
                    || !clipAxis(arrow.sweepFrom.y, end.y, feet - EnemyHeight - ArrowRadius, feet + ArrowRadius, enter, exit)) continue;
                if (!nearest || enter < firstHit) {
                    firstHit = enter;
                    nearest = &e;
                }
            }
            if (nearest) nearest->hp = std::max(0, nearest->hp - arrow.damage);
            arrow.tip = arrow.sweepFrom = end;
            arrow.velocity.y += arrow.gravity*dt;
            arrow.age += dt;
            const Rectangle view = terrain().view();
            arrow.spent = nearest || hitsGround || end.x < view.x-32 || end.x > view.x+view.width+32
                || end.y < view.y-32 || end.y > view.y+view.height+32;
        }
        arrows.erase(std::remove_if(arrows.begin(), arrows.end(), [](const Arrow& arrow) {
            return arrow.spent;
        }), arrows.end());
    }

    bool updateSky(Player& p, bool canAct, float dt) {
        if (!canAct || p.dodging() || airborne) {
            skyAge = -1; // Interrupting the windup costs nothing. A released arrow stays released.
            return false;
        }
        if (skyAge < 0) {
            if (stage >= 0 || retreatAge >= 0 || !IsKeyPressed(KEY_F) || !p.skills[Ultimate].ready())
                return false;
            skyFacing = p.facing;
            skyOrigin = p.position;
            skyAge = 0;
            comboTime = landTime = dashRecovery = guardAge = guardExit = hitTime = 0;
            dashFrame = -1;
            running = walkingGuard = queued = false;
        } else {
            const float before = skyAge;
            skyAge += dt;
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

    void updateWind(Player& p, std::vector<Enemy>& enemies) {
        // The shared cooldown counts world seconds, even during a perfect parry.
        windLeft = p.skills[Ultimate].left;
        while (pulsesLeft > 0 && windLeft <= pulsesLeft-1+TimeEpsilon) {
            p.hp = std::min(100, p.hp+WindHeal);
            // A previous hero's binding may still occupy the shared effect slot.
            // Apply only the unscheduled tick directly, preserving that binding.
            for (size_t i = 0; i < std::min(boundEnemies.size(), enemies.size()); ++i) {
                const WindTarget& target = boundEnemies[i];
                if (target.alive && target.scheduled != pulsesLeft)
                    enemies[i].hp = std::max(0, enemies[i].hp-WindTickDamage);
            }
            --pulsesLeft;
        }
        if (windLeft <= 0) return;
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
            // Schedule one pulse at a time. The arena handles numbers, time stop
            // and kills without triggering a global hit stop for each wind tick.
            // Two independent float clocks can cross a second on different frames.
            if (enemy.effect.remaining <= 0 && target.scheduled != pulsesLeft && pulsesLeft > 0) {
                EnemyEffect pulse;
                pulse.remaining = windLeft-(pulsesLeft-1);
                pulse.ticksLeft = 1;
                pulse.tickInterval = 1;
                pulse.tickDamage = WindTickDamage;
                enemy.effect = pulse;
                target.scheduled = pulsesLeft;
            }
        }
    }

    void drawWind(const Player& p, Rectangle body) const {
        if (windLeft <= 0 || p.hp <= 0) return;
        const float age = WindDuration-windLeft;
        const int frame = int(age*14)%FrameCount;
        for (const WindTarget& target : boundEnemies)
            if (target.alive) bind.draw(frame, 1, {target.x-body.width/2, target.feet-FootRow*SpriteScale, body.width, body.height});
        aura.draw(frame, 1, body);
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
            p.verticalSpeed = std::min(p.verticalSpeed, -RetreatLift);
        } else if (retreatAge >= 0) {
            const float releaseTime = RetreatRelease.frame*RetreatFrameTime;
            const float previous = retreatAge;
            retreatAge += dt;
            if (previous < releaseTime && retreatAge >= releaseTime) {
                // A ground Q lifts the player before the release, but still fires horizontally.
                releaseArrow(p, enemies, RetreatRelease, RetreatDamage, retreatFacing, retreatFromAir, true);
            }
            if (retreatTime <= 0 && !airborne && landTime <= 0) retreatAge = -1;
        }
        if (retreatTime > 0) {
            const float step = std::min(retreatTime, dt);
            const float retreatX = p.position.x - retreatFacing*RetreatSpeed*step;
            p.position.x = terrain().reach(p.position, retreatX);
            retreatTime -= step;
        }
    }

    int retreatFrame() const {
        if (retreatAge < 3*RetreatFrameTime) return int(retreatAge/RetreatFrameTime);
        if (retreatTime > 0) return 3;
        if (airborne) return retreatAge < .24f ? 4 : 5;
        return landTime > LandTime/2 ? 6 : 7;
    }

    void updateDash(const Player& p, float dt) {
        // movePlayer has already subtracted this step, including any hold extension.
        const bool start = p.dodging() && (dashAge < 0 || (p.dashCanExtend && IsKeyPressed(KEY_LEFT_SHIFT)));
        if (dt <= 0 && !start) return;
        if (p.dodging()) {
            if (start) {
                dashAge = 0;
                dashFacing = p.facing;
            } else dashAge += dt;
            const int tick = int((dashAge+TimeEpsilon)/DashFrameTime);
            // At high refresh rates the last cell spans several updates. Stay low
            // until the shared movement code decides whether to extend the dash.
            if (tick >= 5 && p.dashTime + dt <= DashFrameTime + TimeEpsilon)
                dashFrame = p.dashCanExtend ? 4 : 5;
            else
                dashFrame = tick < 2 ? tick : 2 + (tick-2)%3;
            dashRecovery = 0;
        } else if (dashAge >= 0) {
            dashAge = -1;
            dashFrame = 5;
            dashRecovery = LandTime;
        } else if (dashRecovery > TimeEpsilon && !airborne && !p.staggered()) {
            dashFrame = dashRecovery > LandTime/2 + TimeEpsilon ? 6 : 7;
            dashRecovery = std::max(0.f, dashRecovery-dt);
        } else {
            dashFrame = -1;
            dashRecovery = 0;
        }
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
            perfectBlock.draw(perfectFrame(p.perfectTime), p.facing, body);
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
        settings.runSpeed = skyAge >= 0 ? 0 : 155*(windLeft > 0 ? WindRun : 1);
        settings.dashSpeed = 360*MovementTimeScale;
        settings.dashCost = 12;
        settings.dashDuration = DashDuration;
        settings.heldDashDuration = HeldDashDuration;
        settings.dashHasCooldown = false;
        settings.jumpTimeScale = MovementTimeScale;
        settings.jumpBufferTime = 0.1f;
        settings.idleDashFacing = stage >= 0 ? attackFacing : 0;
        return settings;
    }

    void update(Player& p, std::vector<Enemy>& enemies, float dt) override {
        const bool grounded = terrain().onGround(p);
        landTime = grounded && airborne ? LandTime : std::max(0.f, landTime - dt);
        airborne = !grounded;
        const bool canAttack = !p.staggered() && !p.blocking
            && p.parryTime <= 0 && p.perfectTime <= 0;
        const bool casting = updateSky(p, canAttack, dt);
        updateWind(p, enemies);
        if (casting) {
            if (dt > 0) advanceArrows(enemies, dt);
            return;
        }
        updateDash(p, dt);
        updateRetreat(p, enemies, canAttack, dt);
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
            attackTime += dt*(windLeft > 0 ? WindAttack : 1);
            for (const Release& release : attack.releases) {
                const float releaseTime = release.frame*attack.frameTime;
                if (previous < releaseTime && attackTime >= releaseTime)
                    releaseArrow(p, enemies, release, attack.damagePerArrow, attackFacing, airborne);
            }
            if (attackTime >= FrameCount*attack.frameTime) {
                if (queued) beginAttack(1 - stage, p, enemies);
                else {
                    comboTime = stage == 0 ? ComboWindow : 0;
                    stage = -1;
                }
            }
        }

        if (stage >= 0 && retreatTime <= 0) retreatAge = -1;
        updateGuard(p, dt);
        const bool moving = stage < 0 && grounded && !p.staggered()
            && (IsKeyDown(KEY_A) != IsKeyDown(KEY_D));
        if (moving || stage >= 0 || retreatAge >= 0 || guardAge > 0) dashRecovery = 0;
        const bool playingLanding = landTime > 0 && !p.dodging();
        const float poseStep = moving && windLeft > 0 ? dt*WindRun : dt;
        poseTime = moving == running && stage < 0 && grounded && !playingLanding ? poseTime + poseStep : 0;
        running = moving;
        if (dt > 0) advanceArrows(enemies, dt);
    }

    void updateDead(Player& p, float) override {
        skyAge = -1;
        windLeft = 0;
        pulsesLeft = 0;
        boundEnemies.clear();
        stage = -1;
        running = false;
        airborne = false;
        poseTime = landTime = retreatTime = 0;
        retreatAge = dashAge = -1;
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
        if (skyAge >= 0 && p.hp > 0) {
            sky.draw(skyFrame(skyAge), skyFacing, body);
        } else if (p.hp > 0 && (p.perfectTime > 0 || newBlock(p)
                         || hitTime > 0 || guardAge > 0 || guardExit > 0)) {
            drawGuard(p, body);
        } else if (dashFrame >= 0 && dashFrame <= 5) {
            dash.draw(dashFrame, dashFacing, body);
        } else if (retreatAge >= 0) {
            retreat.draw(retreatFrame(), retreatFacing, body);
        } else if (stage >= 0) {
            const int frame = std::min(FrameCount - 1, int(attackTime/attacks[stage].frameTime));
            (stage == 0 ? first : second).draw(frame, attackFacing, body);
        } else if (airborne) {
            jump.draw(jumpFrame(p.verticalSpeed/MovementTimeScale), p.facing, body);
        } else if (dashFrame >= 6 && !running) {
            dash.draw(dashFrame, dashFacing, body);
        } else if (landTime > 0 && !p.dodging()) {
            jump.draw(landTime > LandTime/2 ? 6 : 7, p.facing, body);
        } else {
            const int frame = int(poseTime*(running ? 15 : 10))%FrameCount;
            (running ? run : idle).draw(frame, p.facing, body);
        }

        drawWind(p, body);
        for (const Arrow& arrow : arrows) {
            constexpr float width = 64*SpriteScale, height = 32*SpriteScale;
            const int facing = arrow.velocity.x > 0 ? 1 : -1;
            const float rotation = facing*std::atan2(arrow.velocity.y, std::abs(arrow.velocity.x))*RAD2DEG;
            const SpriteSheet& sprite = arrow.wind ? windFlight : flight;
            sprite.draw(int(arrow.age*24)%FrameCount, facing, {arrow.tip.x, arrow.tip.y, width, height},
                        {facing > 0 ? width : 0.f, height/2}, rotation);
        }
    }
};

RegisterCharacter<ElfArcher> registration("elf_archer");
}

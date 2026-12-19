#include "character.h"
#include <cmath>
#include <initializer_list>
#include <string>

namespace {
constexpr int FrameCount = 8;
constexpr float BodyFrame = 256, SpriteScale = 0.375f, FootRow = 192;
constexpr float DeckY = 264, FootOffset = 22, GroundY = DeckY - FootOffset, WorldWidth = 640;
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
    std::vector<Arrow> arrows;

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

    void beginAttack(int next, const Player& p) {
        stage = next;
        attackTime = comboTime = 0;
        attackFacing = p.facing;
        queued = false;
    }

    void releaseArrow(const Player& p, const Release& release, int damage, int facing,
                      bool fromAir, bool wind = false) {
        const float angle = fromAir ? AirShotAngle*DEG2RAD : 0.f;
        const Vector2 velocity{facing*ArrowSpeed*std::cos(angle), ArrowSpeed*std::sin(angle)};
        const Vector2 tip{p.position.x + facing*(release.tipColumn - BodyFrame/2)*SpriteScale,
                          p.position.y + FootOffset + (release.tipRow - FootRow)*SpriteScale};
        // Include the arrow's segment from the archer to the bow tip on its first frame.
        const float timeToTip = (tip.x - p.position.x)/velocity.x;
        const Vector2 sweepFrom{p.position.x, tip.y - velocity.y*timeToTip};
        arrows.push_back({tip, velocity, sweepFrom, damage, fromAir ? 0.f : GroundShotGravity, 0, wind});
    }

    void advanceArrows(std::vector<Enemy>& enemies, float dt) {
        for (Arrow& arrow : arrows) {
            Vector2 end{arrow.tip.x + arrow.velocity.x*dt,
                        arrow.tip.y + (arrow.velocity.y + arrow.gravity*dt/2)*dt};
            const bool hitsGround = end.y >= DeckY;
            if (hitsGround) {
                const float fraction = (DeckY - arrow.tip.y)/(end.y - arrow.tip.y);
                end = {arrow.tip.x + (end.x - arrow.tip.x)*fraction, DeckY};
            }
            Enemy* nearest = nullptr;
            float firstHit = 1;
            for (Enemy& e : enemies) {
                if (e.hp <= 0) continue;
                float enter = 0, exit = firstHit;
                if (!clipAxis(arrow.sweepFrom.x, end.x, e.x - EnemyHalfWidth, e.x + EnemyHalfWidth, enter, exit)
                    || !clipAxis(arrow.sweepFrom.y, end.y, DeckY - EnemyHeight - ArrowRadius, DeckY + ArrowRadius, enter, exit)) continue;
                if (!nearest || enter < firstHit) {
                    firstHit = enter;
                    nearest = &e;
                }
            }
            if (nearest) nearest->hp = std::max(0, nearest->hp - arrow.damage);
            arrow.tip = arrow.sweepFrom = end;
            arrow.velocity.y += arrow.gravity*dt;
            arrow.age += dt;
            arrow.spent = nearest || hitsGround;
        }
        arrows.erase(std::remove_if(arrows.begin(), arrows.end(), [](const Arrow& arrow) {
            return arrow.spent;
        }), arrows.end());
    }

    void updateRetreat(Player& p, bool canAttack, float dt) {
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
                releaseArrow(p, RetreatRelease, RetreatDamage, retreatFacing, retreatFromAir, true);
            }
            if (retreatTime <= 0 && !airborne && landTime <= 0) retreatAge = -1;
        }
        if (retreatTime > 0) {
            constexpr float edgeInset = 17;
            const float step = std::min(retreatTime, dt);
            const float retreatX = p.position.x - retreatFacing*RetreatSpeed*step;
            p.position.x = std::max(edgeInset, std::min(WorldWidth - edgeInset, retreatX));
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
        settings.runSpeed = 155;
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
        const bool grounded = p.position.y >= GroundY;
        landTime = grounded && airborne ? LandTime : std::max(0.f, landTime - dt);
        airborne = !grounded;
        const bool canAttack = !p.staggered() && !p.blocking
            && p.parryTime <= 0 && p.perfectTime <= 0;
        updateDash(p, dt);
        updateRetreat(p, canAttack, dt);
        if (!canAttack) {
            stage = -1;
            comboTime = 0;
            queued = false;
        } else if (stage < 0) {
            comboTime = std::max(0.f, comboTime - dt);
            if (p.attackPressed) beginAttack(comboTime > 0 ? 1 : 0, p);
        } else {
            queued = queued || p.attackPressed;
            const Attack& attack = attacks[stage];
            const float previous = attackTime;
            attackTime += dt;
            for (const Release& release : attack.releases) {
                const float releaseTime = release.frame*attack.frameTime;
                if (previous < releaseTime && attackTime >= releaseTime)
                    releaseArrow(p, release, attack.damagePerArrow, attackFacing, airborne);
            }
            if (attackTime >= FrameCount*attack.frameTime) {
                if (queued) beginAttack(1 - stage, p);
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
        poseTime = moving == running && stage < 0 && grounded && !playingLanding ? poseTime + dt : 0;
        running = moving;
        if (dt > 0) advanceArrows(enemies, dt);
    }

    void updateDead(Player& p, float) override {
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

    void draw(const Player& p) const override {
        const float size = BodyFrame*SpriteScale;
        const Rectangle body{std::round((p.position.x - size/2)*3)/3,
                             std::round((p.position.y + FootOffset - FootRow*SpriteScale)*3)/3,
                             size, size};
        if (p.hp > 0 && (p.perfectTime > 0 || newBlock(p)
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

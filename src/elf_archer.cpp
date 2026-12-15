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
constexpr Attack attacks[] = {
    {1.f/22, 24, {QuickRelease}},
    {1.f/20, 22, {{2, 176, 135}, {5, 175, 135}}},
};

struct Arrow {
    Vector2 tip, velocity, sweepFrom;
    int damage;
    float gravity, age = 0;
    bool spent = false;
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
    SpriteSheet flight{"arrow_flight.png"};
    std::vector<Arrow> arrows;

    int stage = -1, attackFacing = 1, retreatFacing = 1;
    float attackTime = 0, comboTime = 0;
    bool queued = false, running = false, airborne = false;
    float poseTime = 0, landTime = 0, retreatTime = 0;

    void beginAttack(int next, const Player& p) {
        stage = next;
        attackTime = comboTime = 0;
        attackFacing = p.facing;
        queued = false;
    }

    void releaseArrow(const Player& p, const Release& release, int damage, int facing) {
        const float angle = airborne ? AirShotAngle*DEG2RAD : 0.f;
        const Vector2 velocity{facing*ArrowSpeed*std::cos(angle), ArrowSpeed*std::sin(angle)};
        const Vector2 tip{p.position.x + facing*(release.tipColumn - BodyFrame/2)*SpriteScale,
                          p.position.y + FootOffset + (release.tipRow - FootRow)*SpriteScale};
        // Include the arrow's segment from the archer to the bow tip on its first frame.
        const float timeToTip = (tip.x - p.position.x)/velocity.x;
        const Vector2 sweepFrom{p.position.x, tip.y - velocity.y*timeToTip};
        arrows.push_back({tip, velocity, sweepFrom, damage, airborne ? 0.f : GroundShotGravity});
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
            return;
        }
        if (IsKeyPressed(KEY_Q) && p.skills[SkillQ].ready()) {
            retreatFacing = stage >= 0 ? attackFacing : p.facing;
            retreatTime = RetreatDuration;
            p.skills[SkillQ].start(RetreatCooldown);
            p.verticalSpeed = std::min(p.verticalSpeed, -RetreatLift);
            releaseArrow(p, QuickRelease, RetreatDamage, retreatFacing);
        }
        if (retreatTime > 0) {
            constexpr float edgeInset = 17;
            const float step = std::min(retreatTime, dt);
            const float retreatX = p.position.x - retreatFacing*RetreatSpeed*step;
            p.position.x = std::max(edgeInset, std::min(WorldWidth - edgeInset, retreatX));
            retreatTime -= step;
        }
    }

public:
    MovementSettings movementSettings() const override {
        MovementSettings settings;
        settings.runSpeed = 155;
        settings.dashSpeed = 360*MovementTimeScale;
        settings.dashCost = 12;
        settings.dashDuration = 0.12f/MovementTimeScale;
        settings.heldDashDuration = 0.24f/MovementTimeScale;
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
                if (previous < releaseTime && attackTime >= releaseTime) releaseArrow(p, release, attack.damagePerArrow, attackFacing);
            }
            if (attackTime >= FrameCount*attack.frameTime) {
                if (queued) beginAttack(1 - stage, p);
                else {
                    comboTime = stage == 0 ? ComboWindow : 0;
                    stage = -1;
                }
            }
        }

        const bool moving = stage < 0 && grounded && !p.staggered()
            && (p.dodging() || IsKeyDown(KEY_A) != IsKeyDown(KEY_D));
        const bool playingLanding = landTime > 0 && !p.dodging();
        poseTime = moving == running && stage < 0 && grounded && !playingLanding ? poseTime + dt : 0;
        running = moving;
        if (dt > 0) advanceArrows(enemies, dt);
    }

    void updateDead(Player&, float) override {
        stage = -1;
        running = false;
        airborne = false;
        poseTime = landTime = retreatTime = 0;
    }

    void draw(const Player& p) const override {
        const float size = BodyFrame*SpriteScale;
        const Rectangle body{std::round((p.position.x - size/2)*3)/3,
                             std::round((p.position.y + FootOffset - FootRow*SpriteScale)*3)/3,
                             size, size};
        if (stage >= 0) {
            const int frame = std::min(FrameCount - 1, int(attackTime/attacks[stage].frameTime));
            (stage == 0 ? first : second).draw(frame, attackFacing, body);
        } else if (retreatTime > 0) {
            const int frame = QuickRelease.frame + int((RetreatDuration - retreatTime)/attacks[0].frameTime);
            first.draw(frame, retreatFacing, body);
        } else if (airborne) {
            jump.draw(jumpFrame(p.verticalSpeed/MovementTimeScale), p.facing, body);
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
            flight.draw(int(arrow.age*24)%FrameCount, facing, {arrow.tip.x, arrow.tip.y, width, height},
                        {facing > 0 ? width : 0.f, height/2}, rotation);
        }
    }
};

RegisterCharacter<ElfArcher> registration("elf_archer");
}

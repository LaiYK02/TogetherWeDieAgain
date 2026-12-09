#include "character.h"
#include <cmath>
#include <initializer_list>
#include <string>

namespace {
constexpr int FrameCount = 8;
constexpr float BodyFrame = 256, SpriteScale = 0.375f, FootRow = 192;
constexpr float DeckY = 264, GroundY = DeckY - 22, WorldWidth = 640;
constexpr float EnemyHalfWidth = 9, EnemyHeight = 36;
constexpr float ComboWindow = 0.4f, LandTime = 0.12f;
constexpr float ArrowSpeed = 360, ArrowRange = 255, ArrowRadius = 2;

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

    void draw(int frame, int facing, Rectangle dest) const {
        const float width = float(texture.width / FrameCount);
        DrawTexturePro(texture, {frame*width, 0, facing*width, float(texture.height)}, dest, {0, 0}, 0, WHITE);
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
constexpr Attack attacks[] = {
    {1.f/18, 20, {{3, 190, 99}}},
    {1.f/16, 18, {{2, 176, 135}, {5, 175, 135}}},
};

struct Arrow {
    Vector2 tip;
    int facing, damage;
    float sweepFrom;
    float remaining = ArrowRange, age = 0;
};

class ElfArcher final : public Character {
    SpriteSheet idle{"idle.png"}, run{"run.png"}, jump{"jump.png"};
    SpriteSheet first{"attack1.png"}, second{"attack2.png"};
    SpriteSheet flight{"arrow_flight.png"};
    std::vector<Arrow> arrows;

    int stage = -1, attackFacing = 1;
    float attackTime = 0, attackX = 0, comboTime = 0;
    bool queued = false, running = false, airborne = false;
    float poseTime = 0, landTime = 0;

    void beginAttack(int next, const Player& p) {
        stage = next;
        attackTime = comboTime = 0;
        attackX = p.position.x;
        attackFacing = p.facing;
        queued = false;
    }

    void releaseArrow(const Release& release, int damage) {
        const float tipX = attackX + attackFacing*(release.tipColumn - BodyFrame/2)*SpriteScale;
        const float tipY = DeckY + (release.tipRow - FootRow)*SpriteScale;
        arrows.push_back({{std::max(0.f, std::min(WorldWidth, tipX)), tipY}, attackFacing, damage, attackX});
    }

    void advanceArrows(std::vector<Enemy>& enemies, float dt) {
        for (Arrow& arrow : arrows) {
            const float edge = arrow.facing > 0 ? WorldWidth - arrow.tip.x : arrow.tip.x;
            const float travel = std::min({ArrowSpeed*dt, arrow.remaining, edge});
            const float end = arrow.tip.x + arrow.facing*travel;
            const float left = std::min(arrow.sweepFrom, end);
            const float right = std::max(arrow.sweepFrom, end);
            Enemy* nearest = nullptr;
            for (Enemy& e : enemies) {
                if (e.hp <= 0 || e.x + EnemyHalfWidth < left || e.x - EnemyHalfWidth > right) continue;
                if (arrow.tip.y + ArrowRadius < DeckY - EnemyHeight || arrow.tip.y - ArrowRadius > DeckY) continue;
                if (!nearest || (e.x - nearest->x)*arrow.facing < 0) nearest = &e;
            }
            if (nearest) nearest->hp = std::max(0, nearest->hp - arrow.damage);
            arrow.tip.x = arrow.sweepFrom = end;
            arrow.age += dt;
            arrow.remaining = nearest || travel >= edge ? 0.f : arrow.remaining - travel;
        }
        arrows.erase(std::remove_if(arrows.begin(), arrows.end(), [](const Arrow& arrow) {
            return arrow.remaining <= 0;
        }), arrows.end());
    }

public:
    void update(Player& p, std::vector<Enemy>& enemies, float dt) override {
        const bool grounded = p.position.y >= GroundY;
        landTime = grounded && airborne ? LandTime : std::max(0.f, landTime - dt);
        airborne = !grounded;
        const bool canAttack = grounded && !p.dodging() && !p.staggered() && !p.blocking
            && p.parryTime <= 0 && p.perfectTime <= 0;
        if (!canAttack) {
            stage = -1;
            comboTime = 0;
            queued = false;
        } else if (stage < 0) {
            comboTime = std::max(0.f, comboTime - dt);
            if (p.attackPressed) beginAttack(comboTime > 0 ? 1 : 0, p);
        } else {
            p.position.x = attackX;
            p.facing = attackFacing;
            queued = queued || p.attackPressed;
            const Attack& attack = attacks[stage];
            const float previous = attackTime;
            attackTime += dt;
            for (const Release& release : attack.releases) {
                const float releaseTime = release.frame*attack.frameTime;
                if (previous < releaseTime && attackTime >= releaseTime) releaseArrow(release, attack.damagePerArrow);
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
        poseTime = landTime = 0;
    }

    void draw(const Player& p) const override {
        const float size = BodyFrame*SpriteScale;
        const Rectangle body{std::round((p.position.x - size/2)*3)/3,
                             std::round((p.position.y + (DeckY - GroundY) - FootRow*SpriteScale)*3)/3,
                             size, size};
        if (stage >= 0) {
            const int frame = std::min(FrameCount - 1, int(attackTime/attacks[stage].frameTime));
            (stage == 0 ? first : second).draw(frame, attackFacing, body);
        } else if (airborne) {
            jump.draw(jumpFrame(p.verticalSpeed), p.facing, body);
        } else if (landTime > 0 && !p.dodging()) {
            jump.draw(landTime > LandTime/2 ? 6 : 7, p.facing, body);
        } else {
            const int frame = int(poseTime*(running ? 12 : 8))%FrameCount;
            (running ? run : idle).draw(frame, p.facing, body);
        }

        for (const Arrow& arrow : arrows) {
            constexpr float width = 64*SpriteScale, height = 32*SpriteScale;
            flight.draw(int(arrow.age*24)%FrameCount, arrow.facing,
                        {arrow.facing > 0 ? arrow.tip.x - width : arrow.tip.x, arrow.tip.y - height/2, width, height});
        }
    }
};

RegisterCharacter<ElfArcher> registration("elf_archer");
}

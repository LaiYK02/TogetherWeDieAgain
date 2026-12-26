// Enemies and NPCs. See units.h.
#include "units.h"
#include "audio.h"
#include "play_test.h"      // drawDummy
#include "rlgl.h"
#include <algorithm>
#include <cmath>

const char* const unitNames[] = {"swordsman", "archer", "npc"};

namespace {
// The same numbers as the enemies of main.cpp. What can be changed in the editor is in unitFields (level.cpp).
constexpr float SightHeight = 50, SwordStop = 26, SwordReach = 33, BowReach = 19;
constexpr float ArrowSpeed = 170;
constexpr float KnockSpeed = 160, KnockDrag = 10, SpikePause = .8f;     // SpikePause: the same as for the player
constexpr float Recover = SkeletonArt::Recovery, HurtTime = .3f, FadeTime = .35f, NumberTime = .8f, TalkDistance = 60;

float windupOf(const Unit& unit) { return SkeletonArt::windup(unit.kind == UnitKind::Archer); }
TileKind kindUnder(const Level& level, const TileSet& set, float x, float y) {
    return kindAt(level, set, int(std::floor(x/TileSize)), int(std::floor(y/TileSize)));
}
// No solid tile between two points
bool clearPath(const Level& level, const TileSet& set, Vector2 a, Vector2 b) {
    const int steps = std::max(1, int(std::hypot(b.x - a.x, b.y - a.y)/8));
    for (int i = 0; i <= steps; i++) {
        const float t = float(i)/steps;
        if (kindUnder(level, set, a.x + (b.x - a.x)*t, a.y + (b.y - a.y)*t) == TileKind::Solid) return false;
    }
    return true;
}
Texture2D silhouette(Texture2D picture) {
    if (!picture.id) return {};
    Image image = LoadImageFromTexture(picture);
    ImageFormat(&image, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    Color* pixels = static_cast<Color*>(image.data);
    for (int i = 0; pixels && i < image.width*image.height; i++) pixels[i].r = pixels[i].g = pixels[i].b = 255;
    const Texture2D white = LoadTextureFromImage(image);
    UnloadImage(image);
    return white;
}
// Enemies stop at the edge of a platform and in front of spikes
bool safeStep(const Level& level, const TileSet& set, Vector2 p, int dir) {
    const float front = p.x + dir*BodyHalfWidth, feet = p.y + BodyFeet;
    const TileKind floor = kindUnder(level, set, front, feet + 1);
    return (floor == TileKind::Solid || floor == TileKind::OneWay) && kindUnder(level, set, front, feet - 1) != TileKind::Hazard;
}
}

UnitArt::UnitArt() {
    skeletons.load();
}
UnitArt::~UnitArt() {
    skeletons.unload();
    forgetLooks();
}
void UnitArt::forgetLooks() {
    for (auto& entry : looks) entry.second->unload();
    looks.clear();
    for (auto& entry : lookSilhouettes) if (entry.second.id) UnloadTexture(entry.second);
    lookSilhouettes.clear();
}
UnitArt::Pictures UnitArt::pictures(const Unit& unit, SheetRow row, int frame, Vector2 p, int facing, Rectangle source) {
    Pictures out{};
    if (const SpriteCharacter* c = look(unit.look)) {
        Texture2D& mask = lookSilhouettes[unit.look];
        if (!mask.id) mask = silhouette(c->texture);
        out.body = c->texture; out.mask = mask;
        c->place(row, frame, {p.x, p.y + BodyFeet}, facing, out.source, out.dest);
        return out;
    }
    const bool archer = unit.kind == UnitKind::Archer;
    out.body = skeletons.frames[archer]; out.mask = skeletons.white[archer];
    out.source = source;
    out.dest = {p.x - 32, p.y + BodyFeet - 48, 64, 64};
    return out;
}
const SpriteCharacter* UnitArt::look(const std::string& id) {
    if (id.empty()) return nullptr;
    std::unique_ptr<SpriteCharacter>& found = looks[id];
    if (!found) { found.reset(new SpriteCharacter); found->load(id); }
    return found->texture.id ? found.get() : nullptr;       // Deleted character: normal picture
}
void UnitArt::drawNormal(UnitKind kind, Vector2 p, int facing, Rectangle source, float walk, Color tint) const {
    if (kind == UnitKind::Npc) { drawDummy(p, facing, walk*12, false, ColorTint(tint, GetColor(0xffd27fff))); return; }
    const Texture2D& picture = skeletons.frames[kind == UnitKind::Archer];
    if (picture.id) DrawTexturePro(picture, source, {p.x - 32, p.y + BodyFeet - 48, 64, 64}, {0, 0}, 0, tint);
    else drawDummy(p, facing, walk*12, false, ColorTint(tint, PINK));
}
void UnitArt::drawIdle(const Unit& unit, Vector2 p, Color tint) {
    if (const SpriteCharacter* c = look(unit.look)) c->draw(RowIdle, 0, {p.x, p.y + BodyFeet}, unit.facing, tint);
    else drawNormal(unit.kind, p, unit.facing, SkeletonArt::pose(unit.kind==UnitKind::Archer,unit.facing,0,0,-1,-1), 0, tint);
}

UnitWorld::UnitWorld(const Level& l, const TileSet& s, UnitArt& a) : level(l), set(s), art(a) { reset(); }
void UnitWorld::reset() {
    actors.clear(); arrows.clear(); numbers.clear();
    for (const Unit& unit : level.units) {
        Actor a;
        a.unit = unit;
        a.body.position = standOn(unit.x, unit.y);
        a.hp = float(unit.hp);
        a.facing = unit.facing;
        actors.push_back(a);
    }
}
int UnitWorld::enemiesLeft() const {
    return int(std::count_if(actors.begin(), actors.end(), [](const Actor& a) { return a.unit.kind != UnitKind::Npc && a.deadAge < 0; }));
}

float UnitWorld::advanceEffect(Actor& a, float dt, bool stopped) {      // Like updateEnemies() in main.cpp
    EnemyEffect& e = a.effect;
    if (e.remaining <= 0) return dt;
    const float step = dt - std::min(dt, e.remaining)*(1 - e.speed);
    e.remaining -= dt;
    while (e.ticksLeft > 0 && e.remaining <= (e.ticksLeft - 1)*e.tickInterval + .00001f) {
        const int loss = std::min(int(std::ceil(a.hp)), e.tickDamage);
        if (stopped) {
            a.stored = std::min(int(std::ceil(a.hp)), a.stored + loss);
            --e.ticksLeft;
            continue;
        }
        a.hp -= loss;
        const int side = --e.ticksLeft%2 ? 1 : -1;
        numbers.push_back({{a.body.position.x + side*10, a.body.position.y - 20}, loss, 0});
        a.hurtAge = 0;
        if (a.hp <= 0) { a.hp = 0; a.deadAge = 0; a.attackAge = -1; e = {}; return 0; }
    }
    const bool bound = e.speed == 0;
    if (e.remaining <= 0) e = {};
    return bound ? 0 : step;
}
float UnitWorld::updateEnemy(Actor& a, size_t index, float dt, Vector2 player, bool playerAlive, bool dodging, Defender* defender) {
    const bool archer = a.unit.kind == UnitKind::Archer;
    const float strength = unitStat(a.unit, &Unit::attack), windup = windupOf(a.unit), dx = player.x - a.body.position.x, dy = player.y - a.body.position.y;
    a.cooldown = std::max(0.f, a.cooldown - dt);
    const bool sees = playerAlive && std::abs(dx) <= unitStat(a.unit, &Unit::sight) && std::abs(dy) <= SightHeight
        && clearPath(level, set, a.body.position, player);
    if (a.attackAge >= windup) {            // The blow is over
        if ((a.attackAge += dt) >= windup + Recover) a.attackAge = -1;
        return 0;
    }
    if (!sees) { a.attackAge = -1; return 0; }
    a.facing = dx >= 0 ? 1 : -1;
    if (a.attackAge >= 0) {
        a.attackAge += dt;
        GuardResult guard = GuardResult::Standard;
        const Vector2 hand{a.body.position.x, a.body.position.y + 5};
        if (!archer && defender)
            guard = defender->intercept({index, false, hand, {hand.x + SwordReach*a.facing, hand.y}, {0, 0}, int(strength),
                                         std::max(0.f, windup - a.attackAge)}, asEnemy(a));
        if (a.attackAge < windup && guard != GuardResult::Intercepted) return 0;
        a.attackAge = std::max(a.attackAge, windup);
        a.cooldown = unitStat(a.unit, &Unit::pause);
        if (!archer) {
            if (guard == GuardResult::Intercepted || std::abs(dx) > SwordReach || std::abs(dy) >= 20 || dodging) return 0;
            if (!defender) return strength;
            defender->hit(int(strength), guard, {player.x - 7*a.facing, std::max(player.y - 10, std::min(hand.y, player.y + 10))});
            return 0;
        }
        Vector2 from{a.body.position.x + BowReach*a.facing, a.body.position.y + 5};
        if (!clearPath(level, set, a.body.position, from)) from.x = a.body.position.x + 8*a.facing;     // Never inside a wall
        const float ax = player.x - from.x, ay = player.y - from.y, length = std::max(1.f, std::hypot(ax, ay));
        arrows.push_back({from, {ax/length*ArrowSpeed, ay/length*ArrowSpeed}, index, strength});
        a.shotReleased = true;
        playSfx(Sfx::Arrow);
    } else if (!archer && std::abs(dx) > SwordStop) {
        a.moving = a.body.grounded && safeStep(level, set, a.body.position, a.facing);
    } else if (archer && a.shotReleased && a.unit.look.empty() && a.cooldown > 0 && std::abs(dx) < SkeletonArt::RetreatRange) {
        Vector2 behind = a.body.position;
        behind.x -= a.facing*unitStat(a.unit, &Unit::speed)*dt;
        a.moving = a.body.grounded && safeStep(level, set, behind, -a.facing);
        if (!a.moving) a.speed = 0;
    } else if (a.cooldown <= 0 && !dodging) a.attackAge = 0;
    return 0;
}

float UnitWorld::update(float dt, Vector2 player, bool playerAlive, bool dodging, Defender* defender) {
    float damage = 0;
    size_t index = 0;
    for (Actor& a : actors) {
        if (a.deadAge >= 0) a.deadAge += dt;
        if (a.hurtAge >= 0 && (a.hurtAge += dt) >= HurtTime) a.hurtAge = -1;
        a.idle += dt;
        a.moving = a.talking = false;
        float walkStep = dt;
        const float dx = player.x - a.body.position.x;
        if (a.deadAge < 0) {
            if (a.unit.kind == UnitKind::Npc) {     // Turns to the player and talks
                a.talking = std::abs(dx) <= TalkDistance && std::abs(player.y - a.body.position.y) <= SightHeight;
                if (a.talking && std::abs(dx) > 4) a.facing = dx > 0 ? 1 : -1;
            } else {
                const bool held = a.effect.remaining > 0 && a.effect.speed == 0;
                const float own = advanceEffect(a, dt);
                walkStep = own; // Match the pier's slow, without slowing gravity or knockback.
                a.forcedTime = std::max(0.f, a.forcedTime - dt);
                if (held || a.forcedTime > 0) a.push = a.speed = 0;
                if (a.forcedTime > 0) a.attackAge = -1;
                else if (own > 0 && a.deadAge < 0) damage += updateEnemy(a, index, own, player, playerAlive, dodging, defender);
            }
        }
        if (a.unit.kind != UnitKind::Npc) index++;
        a.walk = a.moving ? a.walk + walkStep : 0;
        a.body.verticalSpeed += level.pull()*dt;
        if (a.body.grounded) a.ground = groundPhysics(level, set, a.body);
        const bool retreat = a.unit.kind == UnitKind::Archer;
        const float room = retreat ? SkeletonArt::RetreatRange - std::abs(dx) : std::abs(dx) - SwordStop;
        const float walk = a.moving && dt > 0 ? std::min(unitStat(a.unit, &Unit::speed)*a.ground.speed/100*(walkStep/dt), std::max(0.f,room)/dt) : 0;
        a.speed = approachSpeed(a.speed, (retreat ? -1 : 1)*a.facing*walk, a.ground.friction, dt);
        const float previousX = a.body.position.x;
        moveBody(level, set, a.body, (a.speed + a.push + (a.body.grounded ? a.ground.push : 0))*dt, a.body.verticalSpeed*dt, false);
        if (a.body.hitWall) a.speed = 0;
        if(dt>0) a.stride = walk>0 && previousX!=a.body.position.x ? a.stride+std::abs(previousX-a.body.position.x) : 0;
        bounceBody(level, set, a.body);
        a.push *= std::exp(-KnockDrag*std::max(.1f, a.ground.friction/100)*dt);     // Slides further on ice
        a.spikes = std::max(0.f, a.spikes - dt);
        const float spikes = hazardDamage(level, set, a.body.position);
        if (spikes > 0 && a.spikes <= 0 && a.deadAge < 0 && a.unit.kind != UnitKind::Npc) {
            a.spikes = SpikePause;
            a.hp = std::max(0.f, a.hp - spikes);
            a.hurtAge = 0;
            numbers.push_back({{a.body.position.x, a.body.position.y - 26}, int(spikes), 0});
            if (a.hp <= 0) { a.deadAge = 0; a.attackAge = -1; }
        }
        if (a.deadAge < 0 && a.body.position.y - BodyHead > level.height*TileSize) { a.hp = 0; a.deadAge = 100; }   // Fell out
    }
    for (Arrow& arrow : arrows) {
        const Vector2 from = arrow.position;
        arrow.position = {from.x + arrow.velocity.x*dt, from.y + arrow.velocity.y*dt};
        const bool outside = arrow.position.y < -TileSize || arrow.position.y > (level.height + 1)*TileSize;
        bool spent = outside || !clearPath(level, set, from, arrow.position);
        GuardResult guard = GuardResult::Standard;
        const Actor* source = enemy(arrow.source);
        if (!spent && playerAlive && defender && source)
            guard = defender->intercept({arrow.source, true, from, arrow.position, arrow.velocity, int(arrow.damage), 0}, asEnemy(*source));
        if (guard == GuardResult::Intercepted) spent = true;
        else if (!spent && playerAlive && !dodging && CheckCollisionCircles(arrow.position, 2, player, 10)) {
            if (defender) defender->hit(int(arrow.damage), guard, arrow.position); else damage += arrow.damage;
            spent = true;
        }
        if (spent) arrow.velocity = {0, 0};
    }
    arrows.erase(std::remove_if(arrows.begin(), arrows.end(), [](const Arrow& a) { return a.velocity.x == 0 && a.velocity.y == 0; }), arrows.end());
    for (Number& n : numbers) { n.age += dt; n.position.y -= 40*dt; }
    numbers.erase(std::remove_if(numbers.begin(), numbers.end(), [](const Number& n) { return n.age >= NumberTime; }), numbers.end());
    return damage;
}

void UnitWorld::strike(Vector2 player, int facing, float range, float damage, int swing) {
    const Rectangle area{facing > 0 ? player.x : player.x - range, player.y - BodyHead, range, BodyHead + BodyFeet};
    for (Actor& a : actors) {
        const Vector2 p = a.body.position;
        if (a.unit.kind == UnitKind::Npc || a.deadAge >= 0 || a.lastSwing == swing) continue;
        if (!CheckCollisionRecs(area, {p.x - BodyHalfWidth, p.y - BodyHead, 2*BodyHalfWidth, BodyHead + BodyFeet})
            || !clearPath(level, set, player, p)) continue;
        a.lastSwing = swing;
        if (damage <= 0) continue;
        playSfx(Sfx::Hit);
        a.hp = std::max(0.f, a.hp - damage);
        a.push = KnockSpeed*facing;
        a.hurtAge = 0;
        a.attackAge = -1;                       // A hit stops its attack
        a.cooldown = std::max(a.cooldown, HurtTime);
        numbers.push_back({{p.x, p.y - 26}, int(damage), 0});
        if (a.hp <= 0) a.deadAge = 0;
    }
}

const UnitWorld::Actor* UnitWorld::enemy(size_t index) const {
    for (const Actor& a : actors) if (a.unit.kind != UnitKind::Npc && index-- == 0) return &a;
    return nullptr;
}
Vector2 UnitWorld::enemyPosition(size_t index) const {
    const Actor* a = enemy(index);
    return a ? a->body.position : Vector2{};
}
bool UnitWorld::reachable(Vector2 from, size_t index, float height) const {
    const Actor* a = enemy(index);
    return a && std::abs(a->body.position.y - from.y) <= height && clearPath(level, set, from, a->body.position);
}
Enemy UnitWorld::asEnemy(const Actor& a) {
    Enemy e{a.unit.kind == UnitKind::Archer, a.body.position.x};
    const float windup = windupOf(a.unit);
    e.cooldown = a.cooldown;
    e.windup = a.attackAge >= 0 && a.attackAge < windup ? windup - a.attackAge : 0;
    e.hp = a.deadAge >= 0 ? 0 : std::max(1, int(std::ceil(a.hp)));
    e.facing = a.facing;
    e.effect = a.effect;
    e.forcedMoveTime = a.forcedTime;
    e.storedDamage = a.stored;
    return e;
}
std::vector<Enemy> UnitWorld::enemies() const {
    std::vector<Enemy> list;
    for (const Actor& a : actors) if (a.unit.kind != UnitKind::Npc) list.push_back(asEnemy(a));
    return list;
}
void UnitWorld::updateStopped(float dt) {
    for (Actor& a : actors) if (a.unit.kind != UnitKind::Npc && a.deadAge < 0) advanceEffect(a, dt, true);
}
std::vector<UnitWorld::Hit> UnitWorld::releaseStored() {
    std::vector<Hit> hits;
    for (Actor& a : actors) {
        const int loss = std::min(int(std::ceil(a.hp)), a.stored);
        a.stored = 0;
        if (loss <= 0 || a.deadAge >= 0) continue;
        a.hp -= loss;
        a.hurtAge = 0;
        if (a.hp <= 0) { a.hp = 0; a.deadAge = 0; a.attackAge = -1; }
        hits.push_back({a.body.position, loss});
    }
    return hits;
}
std::vector<UnitWorld::Hit> UnitWorld::heroActed(const std::vector<Enemy>& before, const std::vector<Enemy>& after, float playerX, int facing, float dt, bool timeStopped) {
    std::vector<Hit> hits;
    size_t next = 0;
    for (Actor& a : actors) {
        if (a.unit.kind == UnitKind::Npc) continue;
        const Enemy &old = before[next], &now = after[next];
        next++;
        if (a.deadAge >= 0) continue;
        a.effect = now.effect;
        int damage = old.hp - now.hp;
        if (damage > 0 && a.effect.bonusDamage > 0) {
            const float bonus = damage*a.effect.bonusDamage + a.effect.carry;
            const int extra = int(std::round(bonus));
            a.effect.carry = bonus - extra;
            damage = std::min(old.hp, damage + extra);
        }
        if (timeStopped) {                      // Nothing moves; the damage waits
            if (damage > 0) { a.stored = std::min(old.hp, a.stored + damage); a.hurtAge = 0; }
            continue;
        }
        a.cooldown = now.cooldown;
        a.forcedTime = now.forcedMoveTime;
        if (old.windup > 0 && now.windup <= 0) a.attackAge = -1;
        // Lured on foot (slowly) it stops at edges; dragged only walls stop it and it does not fall meanwhile
        const bool dragged = a.forcedTime > 0 || std::abs(now.x - old.x) > 100*dt;
        if (now.x != old.x && (dragged || (a.body.grounded && safeStep(level, set, a.body.position, now.x > old.x ? 1 : -1)))) {
            Body moved = a.body;
            moveBody(level, set, moved, now.x - old.x, 0, false);
            a.body.position.x = moved.position.x;
            if (dragged) a.body.verticalSpeed = 0;
        }
        if (damage <= 0) continue;
        playSfx(Sfx::Hit);
        a.hp = float(old.hp - damage);
        a.hurtAge = 0;
        a.push = KnockSpeed*((a.body.position.x - playerX)*facing < -8 ? -facing : facing);     // Away from the player
        if (a.hp <= 0) { a.deadAge = 0; a.attackAge = -1; }
        hits.push_back({a.body.position, damage});
    }
    return hits;
}

void UnitWorld::drawActor(const Actor& a, const TimeStop* stop, Vector2 view) {
    const Vector2 p = a.body.position;
    const SpriteCharacter* look = art.look(a.unit.look);
    const float gone = look ? look->length(RowDeath) : a.unit.kind==UnitKind::Npc ? 0 : SkeletonArt::DeathTime;
    if (a.deadAge >= gone + FadeTime) return;
    const float alpha = a.deadAge < gone ? 1 : 1 - (a.deadAge - gone)/FadeTime;
    SheetRow row = a.moving ? RowRun : RowIdle;
    int frame = 0;
    const Rectangle source = SkeletonArt::pose(a.unit.kind==UnitKind::Archer,a.facing,a.idle,a.stride,a.attackAge,a.deadAge);
    const Color tint = Fade(a.hurtAge >= 0 && a.hurtAge < .12f ? Color{255, 130, 130, 255} : WHITE, alpha);
    if (look) {
        frame = look->loopFrame(row, a.moving ? a.walk : a.idle);
        if (a.deadAge >= 0) frame = look->onceFrame(row = RowDeath, a.deadAge);
        else if (a.attackAge >= 0)              // Stretched over the whole attack
            frame = look->onceFrame(row = RowAction, a.attackAge/(windupOf(a.unit) + Recover)*look->length(RowAction));
        else if (a.hurtAge >= 0) frame = look->onceFrame(row = RowHurt, a.hurtAge);
        look->draw(row, frame, {p.x, p.y + BodyFeet}, a.facing, tint);
    } else art.drawNormal(a.unit.kind, p, a.facing, source, a.walk, tint);
    if (a.deadAge < 0 && a.effect.draw) {       // Drawn for the height of the pier
        rlPushMatrix(); rlTranslatef(0, p.y - 242, 0);
        a.effect.draw(p.x, a.effect.remaining);
        rlPopMatrix();
    }
    if (a.deadAge < 0 && stop && stop->spirit && a.unit.kind != UnitKind::Npc) {    // Works on one screen
        const UnitArt::Pictures pic = art.pictures(a.unit, row, frame, {p.x - view.x, p.y - view.y}, a.facing, source);
        rlPushMatrix(); rlTranslatef(view.x, view.y, 0);
        stop->spirit(float(stop->remaining), pic.body, pic.mask, pic.source, pic.dest, a.stored, p.x - stop->casterX);
        rlPopMatrix();
    }
    if (a.deadAge < 0 && a.hp < a.unit.hp) {
        DrawRectangleRec({p.x - 13, p.y - 30, 26, 4}, GetColor(0x243444ff));
        DrawRectangleRec({p.x - 12, p.y - 29, 24*a.hp/a.unit.hp, 2}, GetColor(0xe08a78ff));
    }
}

void UnitWorld::draw(const TimeStop* stop, Vector2 view) {
    for (const Actor& a : actors) drawActor(a, stop, view);
    for (const Arrow& arrow : arrows) {
        const Vector2 back{arrow.position.x - arrow.velocity.x*.07f, arrow.position.y - arrow.velocity.y*.07f};
        DrawLineEx(back, arrow.position, 1, GetColor(0x5a4444ff));
        DrawCircleV(arrow.position, 2, GetColor(0xf9edbfff));
    }
    const Font font = GetFontDefault();
    for (const Actor& a : actors) if (a.talking && !a.unit.text.empty()) {
        const Vector2 size = MeasureTextEx(font, a.unit.text.c_str(), 10, 1), p = a.body.position;
        // Kept inside the level, so the text at the border can be read
        const float x = std::max(4.f, std::min(p.x - size.x/2, level.width*TileSize - size.x - 4)), y = p.y - 46;
        DrawRectangleRec({x - 4, y - 3, size.x + 8, 16}, Fade(GetColor(0x243444ff), .9f));
        DrawTextEx(font, a.unit.text.c_str(), {x, y}, 10, 1, RAYWHITE);
    }
    for (const Number& n : numbers) {
        const char* text = TextFormat("%d", n.value);
        DrawTextEx(font, text, {n.position.x - MeasureTextEx(font, text, 10, 1).x/2, n.position.y - 10}, 10, 1, Fade(GetColor(0xffe066ff), 1 - n.age/NumberTime));
    }
}

// Coded heroes in levels from the editor. See hero_play.h.
#include "hero_play.h"
#include "audio.h"
#include "rlgl.h"
#include <algorithm>
#include <cctype>
#include <cmath>

const std::vector<LevelHero> levelHeroes = {{"enjin", 4.8f}, {"sorcerer_supreme", 3}, {"elf_archer", 1.5f}, {"wargreymon", 2}};
std::vector<std::string> playableHeroes() {
    std::vector<std::string> found;
    for (const LevelHero& h : levelHeroes) if (heroFactory(h.id)) found.push_back(h.id);
    return found;
}
std::string heroLabel(const std::string& id) {
    std::string text = id;
    for (char& c : text) c = c == '_' ? ' ' : char(std::toupper(static_cast<unsigned char>(c)));
    return text + " (hero)";
}
void drawStanding(const Character& hero, Vector2 position, int facing) {
    Player shown;
    shown.position.x = position.x;
    shown.facing = facing;
    rlPushMatrix(); rlTranslatef(0, position.y - shown.position.y, 0);     // On the pier it stands
    hero.draw(shown);
    rlPopMatrix();
}

namespace {
constexpr float ViewWidth = 640, ViewHeight = 360;
constexpr float HazardPause = .8f;      // The same as for imported characters
constexpr float PierY = 242;            // Standing on the pier, where the shared movement works
int tileOf(float v) { return int(std::floor(v/TileSize)); }
}

HeroPlay::HeroPlay(const Level& l, const TileSet& s, const std::string& id, UnitArt& art, bool test)
    : LevelPlay(l, s, art, test), factory(heroFactory(id.c_str())), deathTime(2) {
    for (const LevelHero& h : levelHeroes) if (id == h.id) deathTime = h.deathTime;
    levelTerrain() = this;
    respawn(false);
}

void HeroPlay::respawn(bool died) {
    player = Player{};
    body = Body{};
    before = body.position = player.position = level.startPosition();
    body.grounded = true;               // A start in the air falls from the first frame on
    player.facing = level.startFacing;
    ground = TilePhysics{};
    speed = hazardTime = 0;
    hero.reset(factory());
    if (died) hero->onRevive();
    if (!done) units.reset();
}

// ---------- terrain ----------
float HeroPlay::floorBelow(Vector2 from) const {
    const int x = std::max(0, std::min(tileOf(from.x), level.width - 1));
    int y = std::max(0, std::min(tileOf(from.y), level.height - 1));
    if (kindAt(level, set, x, y) == TileKind::Solid) {      // Inside a wall: its top
        while (y > 0 && kindAt(level, set, x, y - 1) == TileKind::Solid) y--;
        return float(y*TileSize);
    }
    for (; y < level.height; y++) {
        const TileKind kind = kindAt(level, set, x, y);
        if ((kind == TileKind::Solid || kind == TileKind::OneWay) && y*TileSize >= from.y) return float(y*TileSize);
    }
    return float(level.height*TileSize + 60);               // A pit
}
float HeroPlay::reach(Vector2 from, float x) const {
    if (!bodyFits(level, set, from)) return x;              // settle() stops it
    Body b;
    b.position = from;
    moveBody(level, set, b, x - from.x, 0, false);
    return b.position.x;
}
bool HeroPlay::solid(Vector2 p) const { return kindAt(level, set, tileOf(p.x), tileOf(p.y)) == TileKind::Solid; }
float HeroPlay::clearDistance(Vector2 from, int dir, float distance) const {
    for (float d = 0; d < distance; d += 2) if (solid({from.x + dir*d, from.y})) return d;
    return distance;
}
bool HeroPlay::hitsGround(Vector2 from, Vector2& to) const {
    const Vector2 way{to.x - from.x, to.y - from.y};
    const int steps = std::max(1, int(std::ceil(std::hypot(way.x, way.y)/2)));
    for (int i = 0; i <= steps; i++) {
        const Vector2 at{from.x + way.x*i/steps, from.y + way.y*i/steps};
        if (solid(at)) { to = at; return true; }
    }
    return false;
}
// Like on the pier, a jump does not take the enemies out of reach that stand level with the ground below
bool HeroPlay::canHit(Vector2 from, size_t enemy, float height) const {
    if (units.reachable(from, enemy, height)) return true;
    if (body.grounded) return false;
    const Vector2 ground{from.x, floorBelow(from) - BodyFeet};
    return ground.y > from.y && ground.y < level.height*TileSize && units.reachable(from, enemy, 2*TileSize)
        && units.reachable(ground, enemy, height);
}
Rectangle HeroPlay::view() const { return viewAt(player.position); }
void HeroPlay::glide(Player& p) {
    body.position = before;
    p.position.y = before.y;
    p.verticalSpeed = 0;
}

// ---------- one frame ----------
// The shared movement of main.cpp runs on its flat pier; what it moved is then done in the level
void HeroPlay::move(float dt) {
    const bool standing = body.grounded, drop = standing && IsKeyPressed(KEY_S);
    if (dt > 0 && standing && ground.push != 0) {           // Conveyor belt
        Body b = body;
        moveBody(level, set, b, ground.push*dt, 0, false);
        body.position.x = b.position.x;
    }
    before = body.position;
    const Vector2 pier{ViewWidth/2, standing ? PierY : PierY - 100};
    player.position = pier;
    const bool wasDashing = player.dashTime > 0;
    MovementSettings movement = hero->movementSettings();
    // Apply the fall limit only after accounting for this level's gravity.
    const float maxFallSpeed = movement.maxFallSpeed;
    movement.maxFallSpeed = 0;
    heroMove(player, dt, movement);
    if (standing && player.verticalSpeed < 0) playSfx(Sfx::Jump);
    if (!hero->customCombatSounds()) {
        if (!wasDashing && player.dashTime > 0) playSfx(Sfx::Dash);
        if (player.attackPressed) playSfx(Sfx::Attack);
    }
    float dx = player.position.x - pier.x, dy = player.position.y - pier.y;
    if (dt > 0) {
        if (player.airDashing()) {
            // The dash supplies both axes. Still resolve walls and ceilings below.
            if (standing && dy == 0) dy = .02f;
        } else if (standing && player.verticalSpeed == 0) {        // Nothing holds it up when the tile ends
            player.verticalSpeed = level.pull()*dt;
            dy = player.verticalSpeed*dt;
        } else if (level.gravity != 100) {                  // The shared movement fell with the pier's gravity
            const float jump = movement.jumpTimeScale;
            const float extra = (IsKeyDown(KEY_S) ? 1000 : BodyGravity)*jump*jump*(level.gravity - 100)/100*dt;
            player.verticalSpeed += extra;
            dy += extra*dt;
        }
        if (!player.airDashing() && maxFallSpeed > 0 && player.verticalSpeed > maxFallSpeed) {
            player.verticalSpeed = maxFallSpeed;
            dy = maxFallSpeed*dt;
        }
        if (player.airDashing()) speed = 0;
        else if (player.dodging()) speed = dx/dt;
        else {
            speed = approachSpeed(speed, dx/dt*ground.speed/100, ground.friction, dt);
            dx = speed*dt;
        }
        body.verticalSpeed = player.verticalSpeed;
        moveBody(level, set, body, dx, dy, drop);
        if (body.hitWall) speed = 0;
        player.verticalSpeed = body.verticalSpeed;
        if (body.grounded) ground = groundPhysics(level, set, body);
    }
    player.position = body.position;
}
void HeroPlay::settle() {
    if (std::abs(player.position.y - body.position.y) > .001f) {     // The hero also decides the height
        Body b;
        b.position = before;
        moveBody(level, set, b, player.position.x - before.x, player.position.y - before.y, false);
        const bool ceiling = b.position.y > player.position.y + .01f;
        body.position = b.position;
        Body probe = b;
        moveBody(level, set, probe, 0, .02f, false);
        body.grounded = b.grounded || (probe.grounded && player.verticalSpeed >= 0);
        if ((ceiling && player.verticalSpeed < 0) || (body.grounded && player.verticalSpeed > 0)) player.verticalSpeed = 0;
        speed = 0;
    } else if (std::abs(player.position.x - body.position.x) > .001f) {
        Body b = body;
        moveBody(level, set, b, player.position.x - body.position.x, 0, false);
        body.position.x = b.position.x;
        speed = 0;                      // The hero moves by itself: no sliding on
    }
    body.verticalSpeed = player.verticalSpeed;
    player.position = body.position;
}

void HeroPlay::hit(int damage, GuardResult guard, Vector2 contact) {
    if (done) return;
    const int had = player.hp;
    heroHurt(player, hero->incomingDamage(damage), guard == GuardResult::Standard);
    if (player.hp < had) playSfx(player.hp > 0 ? Sfx::Hurt : Sfx::Death);
    if (player.hp < had) effects.shake(hero->onHurt(contact));
}
void HeroPlay::step(float dt, float realTime) {
    float worldStep = dt;
    hazardTime = std::max(0.f, hazardTime - dt);
    if (player.hp > 0) {
        const float own = heroStep(player, dt);
        move(own);
        const std::vector<Enemy> old = units.enemies();
        std::vector<Enemy> now = old;
        Cooldown skillsBefore[SkillCount];
        std::copy(player.skills, player.skills + SkillCount, skillsBefore);
        hero->update(player, now, own);
        if (!hero->customCombatSounds()) for (int i = 0; i < SkillCount; i++)
            if (skillsBefore[i].ready() && (!player.skills[i].ready() || (player.skills[i].readyAge == 0 && skillsBefore[i].readyAge != 0))) playSfx(Sfx::Skill);
        settle();
        heroSkills(player, own, realTime);
        for (const UnitWorld::Hit& hit : units.heroActed(old, now, player.position.x, player.facing, own, player.timeStop.remaining > 0)) {
            effects.add(player, hit.position, hit.damage);
            worldStep = 0;
        }
        if (own > 0) { if (bounceBody(level, set, body)) playSfx(Sfx::Bounce); player.verticalSpeed = body.verticalSpeed; }
    } else {
        player.deadTime += dt;
        if (dt > 0) {
            body.verticalSpeed += level.pull()*dt;
            moveBody(level, set, body, 0, body.verticalSpeed*dt, false);
        }
        player.position = body.position;
        player.verticalSpeed = body.verticalSpeed;
        hero->updateDead(player, dt);
        if (player.deadTime >= deathTime) { falls++; respawn(true); return; }
    }
    if (worldStep > 0) {
        TimeStop& stop = player.timeStop;
        if (stop.remaining > 0) {
            units.updateStopped(worldStep);
            if (stop.advance(worldStep)) {
                stop = {};
                for (const UnitWorld::Hit& hit : units.releaseStored()) effects.add(player, hit.position, hit.damage);
            }
        } else units.update(worldStep, player.position, player.hp > 0, player.dodging(), this);
        const float spikes = hazardDamage(level, set, player.position);
        if (spikes > 0 && hazardTime <= 0 && !done) { hit(int(spikes), GuardResult::PassThrough, {player.position.x, player.position.y + BodyFeet}); hazardTime = HazardPause; }
    }
    effects.update(worldStep);
    checkWon(dt, player.position, player.hp > 0);
    if (body.position.y - BodyHead > level.height*TileSize) { falls++; playSfx(Sfx::Death); respawn(false); }     // Fell out of the bottom
}

void HeroPlay::update(float dt) {
    if (IsKeyPressed(KEY_T)) { restart(); respawn(false); return; }
    time += dt;
    step(effects.step(dt), dt);
}

void HeroPlay::draw(int screenWidth, int screenHeight) {
    const float scale = std::min(screenWidth/ViewWidth, screenHeight/ViewHeight);
    const Rectangle seen = view();
    drawBackground(screenWidth, screenHeight, seen);
    BeginMode2D(effects.camera(player, {seen.x, seen.y}, hero->useParryCamera()));
        drawWorld(seen, player.timeStop.remaining > 0 ? &player.timeStop : nullptr);
        const float floor = body.grounded ? player.position.y + BodyFeet : floorBelow(player.position);
        if (floor < level.height*TileSize) DrawEllipse(int(player.position.x), int(floor) - 1, 8, 2, Fade(GetColor(0x735957ff), player.shadow));
        hero->draw(player);
        effects.draw();
    EndMode2D();
    Camera2D grid{};
    grid.zoom = scale;
    BeginMode2D(grid);
        hero->drawScreenEffects();
        heroHud(player, *hero);
    EndMode2D();
    DrawText(TextFormat("Deaths %d", falls), 450, 31, 20, RAYWHITE);
    drawStatus(580);
    drawClear(screenWidth);
    const char* hint = TextFormat("A D move | W / Space jump | S drop | Shift dash | LMB attack | RMB block | Q E R F skills | T restart | M sound | %s",
                                  testing ? "F5 or Esc back to editor" : "Esc choose a level");
    DrawRectangle(0, screenHeight - 34, screenWidth, 34, Fade(BLACK, .45f));
    DrawText(hint, 24, screenHeight - 27, 20, RAYWHITE);
}

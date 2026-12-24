// Play test of a level. See play_test.h.
#include "play_test.h"
#include "audio.h"
#include "character.h"      // MovementSettings: the same running and dashing speed as the heroes
#include "rlgl.h"
#include <algorithm>
#include <cmath>

namespace {
constexpr float FastFall = 1000/BodyGravity;     // Holding S, same as movePlayer() in main.cpp
constexpr float ViewWidth = 640, ViewHeight = 360;
constexpr float SafeTime = .8f;
}

void drawGoal(Vector2 p, float time) {
    const float ground = p.y + BodyFeet, pole = p.x - 9, top = ground - 44;
    DrawRectangleRec({pole - 4, ground - 3, 10, 3}, GetColor(0x5d4650ff));
    DrawRectangleRec({pole, top, 2, 44}, GetColor(0xeac394ff));
    DrawCircleV({pole + 1, top - 1}, 2.5f, GetColor(0xffcc55ff));
    for (int x = 0; x < 6; x++) for (int y = 0; y < 4; y++)     // Waves more the further it is from the pole
        DrawRectangleRec({pole + 2 + x*4, top + 1 + y*4 + std::sin(time*5 - x*.9f)*x*.35f, 4, 4}, (x + y)%2 ? GetColor(0x243444ff) : RAYWHITE);
}

void drawDummy(Vector2 p, int facing, float walk, bool airborne, Color tint) {
    const Color dark = ColorTint(GetColor(0x243444ff), tint), body = ColorTint(GetColor(0x4fb3a5ff), tint);
    const Color light = ColorTint(GetColor(0xf4e3c1ff), tint);
    const float swing = airborne ? 4.f : 5*std::sin(walk);
    const float feet = p.y + BodyFeet;
    DrawLineEx({p.x, p.y + 8}, {p.x - swing, feet - 1}, 4, dark);
    DrawLineEx({p.x, p.y + 8}, {p.x + swing, feet - (airborne ? 5 : 1)}, 4, dark);
    DrawRectangleRounded({p.x - 6, p.y - 7, 12, 17}, .4f, 4, body);
    DrawLineEx({p.x, p.y - 3}, {p.x + facing*6 + swing*.5f, p.y + 5}, 3, dark);
    DrawCircleV({p.x, p.y - 12}, 6, light);
    DrawRectangleRec({p.x + (facing > 0 ? 2.f : -4.f), p.y - 14, 2, 3}, dark);  // The eye shows where it looks
}

LevelPlay::LevelPlay(const Level& l, const TileSet& s, UnitArt& art, bool test)
    : level(l), set(s), units(l, s, art), testing(test), hasEnemies(units.enemiesLeft() > 0) {
    background.load(level.background);
    startMusic(this, level.music, level.musicVolume);
}
LevelPlay::~LevelPlay() { stopMusic(this); }
void LevelPlay::drawBackground(int width, int height, Rectangle view) const {
    background.draw({0, 0, float(width), float(height)}, view.x/std::max(1.f, level.width*TileSize - view.width));
}
void LevelPlay::checkWon(float dt, Vector2 player, bool alive) {
    if (done) return;
    clock += dt;
    done = level.hasGoal() ? alive && touchesGoal(level, player) : hasEnemies && units.enemiesLeft() == 0;
    if (done) playSfx(Sfx::Clear);
}
Rectangle LevelPlay::viewAt(Vector2 player) const {
    return {std::max(0.f, std::min(player.x - ViewWidth/2, level.width*TileSize - ViewWidth)),
            std::max(0.f, std::min(player.y - ViewHeight/2, level.height*TileSize - ViewHeight)), ViewWidth, ViewHeight};
}
void LevelPlay::drawWorld(Rectangle view, const TimeStop* stop) {
    drawTiles(level, set, view);
    if (level.hasGoal()) drawGoal(standOn(level.goalX, level.goalY), time);
    if (stop && stop->background) {
        rlPushMatrix(); rlTranslatef(view.x, view.y, 0);
        stop->background(float(stop->remaining));
        rlPopMatrix();
    }
    units.draw(stop, {view.x, view.y});
}
void LevelPlay::drawStatus(int x) const {
    DrawText(TextFormat("Enemies left %d   Time %d:%02d%s", units.enemiesLeft(), int(clock)/60, int(clock)%60,
                        level.hasGoal() ? "   Reach the flag" : hasEnemies ? "   Defeat all enemies" : ""), x, 31, 20, RAYWHITE);
}
void LevelPlay::drawClear(int screenWidth) const {
    if (!done) return;
    const char* title = "LEVEL CLEAR";
    const char* line = TextFormat("Time %d:%02d   Deaths %d   |   %s   |   T: play again", int(clock)/60, int(clock)%60, falls,
                                  testing ? "F5: back to editor" : level.next.empty() ? "Enter: choose a level" : "Enter: next level");
    DrawRectangle(0, 170, screenWidth, 170, Fade(GetColor(0x1c2835ff), .85f));
    DrawText(title, (screenWidth - MeasureText(title, 70))/2, 190, 70, GetColor(0xffdb9fff));
    DrawText(line, (screenWidth - MeasureText(line, 28))/2, 285, 28, RAYWHITE);
    if (level.next.empty()) return;
    const char* next = TextFormat("Next: %s", level.next.c_str());
    DrawText(next, screenWidth - 40 - MeasureText(next, 28), 190, 28, GetColor(0xffdb9fff));
}

PlayTest::PlayTest(const Level& l, const TileSet& s, const SpriteCharacter* c, UnitArt& art, bool test)
    : LevelPlay(l, s, art, test), character(c) {
    if (character) stats = character->stats;
    respawn();
}
float PlayTest::length(SheetRow row) const { return character && stats.frames[row] ? character->length(row) : .35f; }
bool PlayTest::striking() const {
    const float part = actionTime/length(RowAction);
    return actionTime >= 0 && part >= .25f && part < .75f;
}

void PlayTest::respawn() {
    body = Body{};
    body.position = level.startPosition();
    facing = level.startFacing;
    hp = stats.hp;
    dashTime = speed = 0;
    ground = TilePhysics{};
    actionTime = hurtTime = deadTime = -1;
    safeTime = SafeTime;
    if (!done) units.reset();
}
void PlayTest::hurt(float damage) {
    if (damage <= 0 || safeTime > 0 || deadTime >= 0 || done) return;     // Nobody dies after winning
    hp = std::max(0.f, hp - damage);
    safeTime = SafeTime;
    actionTime = -1;
    playSfx(hp > 0 ? Sfx::Hurt : Sfx::Death);
    if (hp > 0) hurtTime = 0; else { deadTime = 0; dashTime = 0; hurtTime = -1; }
}

void PlayTest::update(float dt) {
    const MovementSettings movement;
    if (IsKeyPressed(KEY_T)) { restart(); respawn(); return; }
    // Plays an animation once, then switches it off
    auto age = [dt](float& t, float end) { if (t >= 0 && (t += dt) >= end) t = -1; };
    safeTime = std::max(0.f, safeTime - dt);
    idleTime += dt;
    time += dt;
    age(actionTime, length(RowAction));
    age(hurtTime, length(RowHurt));
    const bool alive = deadTime < 0;
    if (!alive && (deadTime += dt) >= length(RowDeath) + .7f) { falls++; respawn(); return; }

    const int direction = alive ? int(IsKeyDown(KEY_D)) - int(IsKeyDown(KEY_A)) : 0;
    if (dashTime <= 0 && direction && actionTime < 0) facing = direction;
    if (alive && IsKeyPressed(KEY_LEFT_SHIFT) && dashTime <= 0) { dashTime = movement.dashDuration; playSfx(Sfx::Dash); }
    if (alive && body.grounded && (IsKeyPressed(KEY_W) || IsKeyPressed(KEY_SPACE))) {
        body.verticalSpeed = -std::sqrt(2*BodyGravity*stats.jumpHeight*TileSize);
        playSfx(Sfx::Jump);
    }
    if (alive && IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && actionTime < 0) { actionTime = 0; hurtTime = -1; swing++; playSfx(Sfx::Attack); }
    const bool dropDown = alive && body.grounded && IsKeyPressed(KEY_S);
    body.verticalSpeed += level.pull()*(alive && IsKeyDown(KEY_S) ? FastFall : 1)*dt;
    if (body.grounded) ground = groundPhysics(level, set, body);
    // After a dash on ice the character slides on at running speed
    if (dashTime > 0) speed = stats.runSpeed*facing;
    else speed = approachSpeed(speed, stats.runSpeed*direction*ground.speed/100, ground.friction, dt);
    const float step = (dashTime > 0 ? stats.dashSpeed*facing : speed) + (body.grounded ? ground.push : 0);
    dashTime = std::max(0.f, dashTime - dt);
    moving = direction != 0;
    walkTime = moving ? walkTime + dt : 0;
    moveBody(level, set, body, step*dt, body.verticalSpeed*dt, dropDown);
    if (body.hitWall) speed = 0;
    if (bounceBody(level, set, body)) playSfx(Sfx::Bounce);

    if (striking()) units.strike(body.position, facing, stats.attackRange, stats.attackDamage, swing);
    hurt(units.update(dt, body.position, alive, dashTime > 0));
    checkWon(dt, body.position, deadTime < 0);
    hurt(hazardDamage(level, set, body.position));
    if (body.position.y - BodyHead > level.height*TileSize) { falls++; playSfx(Sfx::Death); respawn(); }     // Fell out of the bottom
}

void PlayTest::draw(int screenWidth, int screenHeight) {
    const float zoom = std::min(screenWidth/ViewWidth, screenHeight/ViewHeight);
    const Rectangle view = viewAt(body.position);
    const float left = std::round(view.x*zoom)/zoom, top = std::round(view.y*zoom)/zoom;     // Whole screen pixels: no seams between tiles

    Camera2D camera{};
    camera.target = {left, top};
    camera.zoom = zoom;
    drawBackground(screenWidth, screenHeight, view);
    BeginMode2D(camera);
        drawWorld({left, top, ViewWidth, ViewHeight});
        const Vector2 p = body.position;
        const bool blink = safeTime > 0 && std::fmod(safeTime, .16f) > .08f;
        const Color tint = blink ? Color{255, 150, 150, 255} : WHITE;
        if (character) {
            SheetRow row = moving ? RowRun : RowIdle;
            int frame = character->loopFrame(row, moving ? walkTime : idleTime);
            if (deadTime >= 0) frame = character->onceFrame(row = RowDeath, deadTime);
            else if (actionTime >= 0) frame = character->onceFrame(row = RowAction, actionTime);
            else if (hurtTime >= 0) frame = character->onceFrame(row = RowHurt, hurtTime);
            else if (!body.grounded) {      // First frame at take-off, last frame when falling as fast as it jumped
                row = RowJump;
                const float jump = std::max(1.f, std::sqrt(2*BodyGravity*stats.jumpHeight*TileSize));
                const int count = std::max(1, stats.frames[RowJump]);
                frame = std::max(0, std::min(int((body.verticalSpeed/jump + 1)/2*count), count - 1));
            }
            character->draw(row, frame, {p.x, p.y + BodyFeet}, facing, tint);
        } else drawDummy(p, facing, walkTime*12, !body.grounded, deadTime >= 0 ? GRAY : tint);
        if (testing && striking()) DrawRectangleLinesEx({facing > 0 ? p.x : p.x - stats.attackRange, p.y - BodyHead, stats.attackRange, BodyHead + BodyFeet},
                                             1, GetColor(0xf04a4aff));     // Where the attack reaches
    EndMode2D();

    drawStatus(340);
    DrawRectangle(24, 24, 300, 34, GetColor(0x243444ff));
    DrawRectangle(28, 28, int(292*hp/stats.hp), 26, GetColor(0xe08a78ff));
    DrawText(TextFormat("HP %.0f / %.0f   Deaths %d", hp, stats.hp, falls), 36, 31, 20, RAYWHITE);
    drawClear(screenWidth);
    const char* hint = testing ? "A D move | W / Space jump | S drop | Shift dash | LMB attack | T restart | M sound | F5 or Esc back to editor"
                               : "A D move | W / Space jump | S drop | Shift dash | LMB attack | T restart | M sound | Esc choose a level";
    DrawRectangle(0, screenHeight - 44, screenWidth, 44, Fade(BLACK, .45f));
    DrawText(hint, 24, screenHeight - 33, 22, RAYWHITE);
}

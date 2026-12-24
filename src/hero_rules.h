#pragma once
// The rules and pictures every hero shares on the pier, for levels from the editor. All of it is
// main.cpp's own code (end of that file), so a change there counts in both places.
#include "character.h"
#include <memory>

CharacterFactory heroFactory(const char* id);       // nullptr when it is not in this build
float heroStep(Player& p, float dt);                // Slower during a perfect block; call once per frame
void heroMove(Player& p, float dt, const MovementSettings& movement);   // Keys, stamina, guard, jump; on the flat pier
void heroHurt(Player& p, int damage, bool canGuard);
void heroSkills(Player& p, float step, float dt);   // Cooldowns
void heroHud(const Player& p, const Character& hero);   // On the 640x360 grid

// Hit stop, shake, sparks and damage numbers at any height
class HitEffects {
    struct Data;
    std::unique_ptr<Data> data;
public:
    HitEffects();
    ~HitEffects();
    void add(const Player& p, Vector2 enemy, int damage);   // enemy: its centre
    void shake(float seconds);              // When the player is hurt
    float step(float dt);                   // The time that passes in the game: 0 during a hit stop
    void update(float step);
    void draw() const;
    Camera2D camera(const Player& p, Vector2 view, bool parryCamera) const;     // view: top left corner
};

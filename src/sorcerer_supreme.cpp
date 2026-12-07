#include "character.h"
#include <cmath>

namespace {
class SorcererSupreme final : public Character {
    float attackCooldown = 0;
public:


    // Add Q/E/R/F skills and character-specific state here.
    void update(Player& p, std::vector<Enemy>& enemies, float dt) override {
        attackCooldown = std::max(0.0f, attackCooldown - dt);
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && attackCooldown <= 0 && !p.blocking) {
            attackCooldown = 0.33f;
            for (Enemy& e : enemies) {
                float forward = (e.x - p.position.x) * p.facing;
                if (e.hp > 0 && forward >= -8 && forward <= 44 && std::abs(p.position.y - 241) <= 27)
                    e.hp = std::max(0, e.hp - 20);
            }
        }
    }
    void draw(const Player& p) const override {
        int x = static_cast<int>(p.position.x), y = static_cast<int>(p.position.y);
        DrawCircle(x, y, 10, Color{59,67,87,255});
        DrawCircle(x, y, 9, Color{196,220,224,255});
        DrawCircle(x-1, y-2, 7, RAYWHITE);
        if (attackCooldown > 0.22f)
            DrawLineEx({float(x + 10*p.facing),float(y+3)}, {float(x + 44*p.facing),float(y-4)}, 2, RAYWHITE);
    }
};
RegisterCharacter<SorcererSupreme> registration("sorcerer_supreme");
}


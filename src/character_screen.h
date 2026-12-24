#pragma once
// Character screen of the level editor: choose who the play test uses, import a sprite sheet, look at its animations and
// change the Player Properties. Drawn on the editor's 1920x1080 canvas.
#include "hero_play.h"
#include "sprite_character.h"

// Slider with a label and its value; the value moves in steps
void propertySlider(Rectangle area, const char* label, float& value, float low, float high, float step);

class CharacterScreen {
    std::vector<std::string> names, heroes = playableHeroes();
    SpriteCharacter current;            // The chosen one is this or the hero
    std::string heroId;                 // Empty = no hero chosen
    std::unique_ptr<Character> hero;
    CharacterStats saved;               // What the file holds, to notice changes
    std::string status;
    bool bad = false;
    int scroll = 0, row = RowIdle;
    float time = 0;
    void say(const std::string& text, bool error = false) { status = text; bad = error; }
    void open(const std::string& id);
    void openHero(const std::string& id);
    void drawHero() const;
    void takeDroppedFiles();
    void drawSheet();
    void drawProperties();
public:
    CharacterScreen();
    ~CharacterScreen() { current.unload(); }
    const SpriteCharacter* chosen() const { return current.texture.id ? &current : nullptr; }  // Used by the play test
    const std::string& chosenHero() const { return heroId; }
    void drawChosen(Vector2 position, int facing) const;    // Standing still, position like a body
    void enter();                       // Reads the folder again
    enum Result { Stay, Back, Play };
    Result frame(float dt);
};

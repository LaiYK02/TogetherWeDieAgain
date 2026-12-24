#pragma once
// What is behind the tiles of a level: a sky made by code, or a picture that slides slowly.
#include "raylib.h"
#include <string>
#include <vector>

class Background {
    std::string id = "?";                   // Nothing loaded yet
    std::string error;
    Texture2D picture{};
public:
    Background() = default;
    ~Background() { if (picture.id) UnloadTexture(picture); }
    Background(const Background&) = delete;
    Background& operator=(const Background&) = delete;
    // "" or "@day", "@night", "@cave": made by code. Otherwise resources/backgrounds/<id>.png.
    // Does nothing when it is loaded already. Returns an error, empty when fine; then the sunset is shown.
    const std::string& load(const std::string& newId);
    void draw(Rectangle area, float across) const;      // across: 0 = left end of the level, 1 = right end
};
std::vector<std::string> listBackgrounds();             // The skies first, then the pictures
std::string backgroundLabel(const std::string& id);
bool validBackground(const std::string& id);
std::string importBackground(const std::string& file, std::string& newId);     // Returns an error, empty when fine

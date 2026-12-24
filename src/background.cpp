// Backgrounds of levels. See background.h.
#include "background.h"
#include "level.h"
#include <algorithm>

namespace {
struct Sky { const char* id; const char* label; unsigned top, bottom; bool stars; };
const Sky skies[] = {{"", "sunset", 0x696d99ff, 0xffcaa1ff, false}, {"@day", "day", 0x4f9fdcff, 0xd6f0f4ff, false},
                     {"@night", "night", 0x0d1230ff, 0x3d4a7cff, true}, {"@cave", "cave", 0x15121cff, 0x3a3140ff, false}};
const Sky* findSky(const std::string& id) {
    for (const Sky& sky : skies) if (id == sky.id) return &sky;
    return nullptr;
}
constexpr int MaxSide = 8192;
std::string folder() { return std::string(GetApplicationDirectory()) + "resources/backgrounds"; }
}

bool validBackground(const std::string& id) { return findSky(id) || validId(id); }
std::string backgroundLabel(const std::string& id) { const Sky* sky = findSky(id); return sky ? sky->label : id; }
std::vector<std::string> listBackgrounds() {
    std::vector<std::string> all;
    for (const Sky& sky : skies) all.push_back(sky.id);
    for (const std::string& id : listFiles(folder(), ".png")) all.push_back(id);
    return all;
}

const std::string& Background::load(const std::string& newId) {
    if (newId == id) return error;
    if (picture.id) UnloadTexture(picture);
    picture = Texture2D{};
    id = newId;
    error.clear();
    if (findSky(id)) return error;
    const std::string path = folder() + "/" + id + ".png";
    if (FileExists(path.c_str())) picture = LoadTexture(path.c_str());
    if (!picture.id) error = "Background \"" + id + "\" has no picture";
    return error;
}
void Background::draw(Rectangle area, float across) const {
    if (picture.id) {       // Fills the area; what does not fit slides past
        const float zoom = std::max(area.width/picture.width, area.height/picture.height);
        const float w = area.width/zoom, h = area.height/zoom;
        DrawTexturePro(picture, {(picture.width - w)*std::max(0.f, std::min(across, 1.f)), picture.height - h, w, h}, area, {0, 0}, 0, WHITE);
        return;
    }
    const Sky* sky = findSky(id);
    if (!sky) sky = &skies[0];
    DrawRectangleGradientV(int(area.x), int(area.y), int(area.width), int(area.height), GetColor(sky->top), GetColor(sky->bottom));
    if (sky->stars) for (int i = 0; i < 90; i++) {
        const float size = std::max(1.f, area.height/540)*(i%5 ? 1 : 2);
        DrawRectangleRec({area.x + area.width*((i*7919)%1000/1000.f), area.y + area.height*.7f*((i*104729)%997/997.f), size, size}, Fade(WHITE, .3f + (i%7)*.1f));
    }
}

std::string importBackground(const std::string& file, std::string& newId) {
    if (!IsFileExtension(file.c_str(), ".png")) return "Only .png pictures can be imported";
    const Image image = LoadImage(file.c_str());
    if (!image.data) return "Could not read the picture";
    const int width = image.width, height = image.height;
    UnloadImage(image);
    if (width > MaxSide || height > MaxSide) return "The picture is too large. The limit is 8192 x 8192.";
    return copyFile(file, folder(), newId);
}

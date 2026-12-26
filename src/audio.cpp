// Sound effects and music. See audio.h.
#include "audio.h"
#include "level.h"
#include "raylib.h"
#include <algorithm>
#include <map>

const char* const sfxNames[SfxCount] = {"jump", "dash", "attack", "skill", "hit", "hurt", "death", "arrow", "bounce", "clear"};

namespace {
const char* const musicTypes[] = {".ogg", ".mp3", ".wav"};
constexpr double SameSoundPause = .06;      // Many hits at once are not many times as loud

std::string musicFolder() { return std::string(GetApplicationDirectory()) + "resources/music"; }
std::string musicPath(const std::string& id) {
    for (const char* type : musicTypes) {
        const std::string path = musicFolder() + "/" + id + type;
        if (FileExists(path.c_str())) return path;
    }
    return "";
}

// Open lazily on the first level or hero sound, including practice.
struct Audio {
    struct Clip { Sound sound{}; double last=-1; };
    std::map<std::string,Clip> clips;
    Sound sounds[SfxCount]{};
    double played[SfxCount]{};
    Music music{};
    const void* owner = nullptr;
    bool ready = false, quiet = false;
    void open() {
        if (ready) return;
        if (!IsAudioDeviceReady()) InitAudioDevice();
        if (!IsAudioDeviceReady()) return;
        ready = true;
        SetMasterVolume(quiet ? 0.f : 1.f);
        for (int i = 0; i < SfxCount; i++) {
            const std::string path = std::string(GetApplicationDirectory()) + "resources/sounds/" + sfxNames[i] + ".wav";
            if (FileExists(path.c_str())) sounds[i] = LoadSound(path.c_str());
        }
    }
    void endMusic() {
        if (IsMusicValid(music)) { StopMusicStream(music); UnloadMusicStream(music); }
        music = Music{};
        owner = nullptr;
    }
    ~Audio() {
        if (!ready) return;
        endMusic();
        for(auto& pair : clips) if(IsSoundValid(pair.second.sound)) UnloadSound(pair.second.sound);
        for (Sound& sound : sounds) if (IsSoundValid(sound)) UnloadSound(sound);
        CloseAudioDevice();
    }
};
Audio& audio() { static Audio one; return one; }
}

void playHeroSfx(const char* relativePath,float volume,float pitch) {
    Audio& a=audio();
    if(a.quiet) return;
    a.open();
    if(!a.ready) return;
    auto found=a.clips.emplace(relativePath,Audio::Clip{});
    auto& clip=found.first->second;
    if(found.second) {
        std::string path=std::string(GetApplicationDirectory())+"resources/"+relativePath;
        if(FileExists(path.c_str())) clip.sound=LoadSound(path.c_str());
    }
    if(!IsSoundValid(clip.sound) || GetTime()-clip.last<SameSoundPause) return;
    clip.last=GetTime();
    SetSoundPitch(clip.sound,pitch);
    SetSoundVolume(clip.sound,volume);
    PlaySound(clip.sound);
}
void playSfx(Sfx sound) {
    Audio& a = audio();
    a.open();
    const int i = int(sound);
    if (!a.ready || !IsSoundValid(a.sounds[i]) || GetTime() - a.played[i] < SameSoundPause) return;
    a.played[i] = GetTime();
    PlaySound(a.sounds[i]);
}
void startMusic(const void* owner, const std::string& id, int volume) {
    Audio& a = audio();
    a.open();
    if (!a.ready) return;
    a.endMusic();
    const std::string path = id.empty() ? "" : musicPath(id);
    if (path.empty()) return;
    a.music = LoadMusicStream(path.c_str());
    if (!IsMusicValid(a.music)) return;
    a.owner = owner;
    a.music.looping = true;
    SetMusicVolume(a.music, volume/100.f);
    PlayMusicStream(a.music);
}
void stopMusic(const void* owner) { if (audio().owner == owner) audio().endMusic(); }
void updateAudio() { if (audio().owner) UpdateMusicStream(audio().music); }
void toggleMute() {
    Audio& a = audio();
    a.quiet = !a.quiet;
    if (a.ready) SetMasterVolume(a.quiet ? 0.f : 1.f);
}
bool muted() { return audio().quiet; }

std::vector<std::string> listMusic() {
    std::vector<std::string> all;
    for (const char* type : musicTypes) for (const std::string& id : listFiles(musicFolder(), type)) all.push_back(id);
    std::sort(all.begin(), all.end());
    all.erase(std::unique(all.begin(), all.end()), all.end());
    return all;
}
bool isMusicFile(const std::string& path) { return IsFileExtension(path.c_str(), ".ogg;.mp3;.wav"); }
std::string importMusic(const std::string& file, std::string& newId) {
    if (!isMusicFile(file)) return "Only .ogg, .mp3 and .wav files can be imported as music";
    Audio& a = audio();
    a.open();
    if (a.ready) {                          // Without a sound device it cannot be checked
        const Music test = LoadMusicStream(file.c_str());
        const bool good = IsMusicValid(test);
        if (good) UnloadMusicStream(test);
        if (!good) return "Could not read this music file";
    }
    return copyFile(file, musicFolder(), newId);
}

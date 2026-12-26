#pragma once
// Sound effects and music of the levels. Everything stays silent when there is no sound device or file.
#include <string>
#include <vector>

// resources/sounds/<name>.wav; replace a file to change the sound
enum class Sfx { Jump, Dash, Attack, Skill, Hit, Hurt, Death, Arrow, Bounce, Clear };
constexpr int SfxCount = 10;
extern const char* const sfxNames[SfxCount];
void playSfx(Sfx sound);
void playHeroSfx(const char* relativePath, float volume, float pitch=1.f);

// resources/music/<id>.ogg, .mp3 or .wav, repeated until stopMusic() of the same owner
void startMusic(const void* owner, const std::string& id, int volume);     // volume in percent
void stopMusic(const void* owner);
void updateAudio();                 // Every frame, or the music stops
void toggleMute();
bool muted();

std::vector<std::string> listMusic();
bool isMusicFile(const std::string& path);
std::string importMusic(const std::string& file, std::string& newId);      // Returns an error, empty when fine

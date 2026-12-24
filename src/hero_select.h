#pragma once

// Hero select screen (raygui). Call it after InitWindow().
// Shows the four heroes with their idle animation. The player picks one by clicking a card,
// with keys 1-4 or Left / Right (A / D), and then what to do: play levels, practice at the pier, or edit levels.
//   preselected : RegisterCharacter id highlighted when the screen opens (nullptr = first hero)
//                 (the last choice wins when the screen opens again)
//   returns     : the chosen RegisterCharacter id for PRACTICE, or nullptr if the window was closed (Esc)
// Also returned when the player clicks LEVEL EDITOR: open the editor, then select again.
extern const char* const LevelEditorChoice;
extern const char* const MyLevelsChoice;     // The same for MY LEVELS
const char* lastHeroChoice();       // Hero that was selected when the screen closed, nullptr before that
const char* selectHero(const char* preselected = nullptr);

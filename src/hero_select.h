#pragma once

// Hero select screen (raygui). Call it after InitWindow().
// Shows the four heroes with their idle animation. The player picks one by clicking a card,
// with keys 1-4 or Left / Right (A / D), and starts with the START button or Enter.
//   preselected : RegisterCharacter id highlighted when the screen opens (nullptr = first hero)
//   returns     : the chosen RegisterCharacter id, or nullptr if the window was closed (Esc)
// Also returned when the player clicks LEVEL EDITOR: open the editor, then select again.
extern const char* const LevelEditorChoice;
extern const char* const MyLevelsChoice;     // The same for MY LEVELS
const char* selectHero(const char* preselected = nullptr);

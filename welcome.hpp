#pragma once
#include <cstdint>

namespace RouletteWelcome {
struct Line { const char* text; uint32_t color; };
inline constexpr Line Lines[]{
    {"Welcome to Blood Money Roulette", 0xFFFFCC66},
    {"GETTING STARTED", 0xFF89BEF5},
    {"Select your game profile and difficulty first. Professional is recommended.", 0xFFF4F6FA},
    {"Normal roulette: start a fresh mission and bring your Silverballer.", 0xFFF4F6FA},
    {"Roguelike: press Ctrl+F9 to begin a run in a random mission.", 0xFFF4F6FA},
    {"Kill each target with the HUD's required weapon or method and disguise.", 0xFFF4F6FA},
    {"A wrong kill fails the mission. Finish the other objectives and exit normally.", 0xFFF4F6FA},
    {"ROGUELIKE SCORING", 0xFF89BEF5},
    {"Earn 1 point per mission, or 5 total for Silent Assassin. The next mission loads automatically.", 0xFFF4F6FA},
    {"Conditions are locked. Death, failure, restart or loading a save ends your run.", 0xFFF4F6FA},
    {"Current score resets when the run ends. Your best score is kept.", 0xFFF4F6FA},
    {"CONTROLS", 0xFF89BEF5},
    {"Ctrl+F10: toggle HUD | Ctrl+F11: reroll normal mode before any kills", 0xFFF4F6FA},
    {"For news/updates, join my Discord server:", 0xFFFFCC66},
    {"https://discord.gg/Wahw4kty3W", 0xFF89BEF5},
    {"Ctrl+F7: hide this screen for all future launches", 0xFFFFCC66},
    {"Ctrl+F8: close / reopen this welcome screen", 0xFFB8C4D4},
};
}

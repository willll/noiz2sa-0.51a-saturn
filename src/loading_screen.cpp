/**
 * Loading screen: text printed with the SRL debug font, over the back colour that
 * SRL::Core::Initialize() set (the game's NOIZ2SA_POST_LOAD_BG colour).
 */

#include "loading_screen.h"

#include <srl.hpp>
#include <srl_log.hpp>
#include <srl_string.hpp>

namespace
{
// Character cells (SRL::Debug::Print columns and rows): 320x224 at 8 px a cell.
constexpr int kScreenCols = 40;
constexpr int kScreenRows = 28;
constexpr int kColLeft = 1;
constexpr int kRowTitle = 1;
constexpr int kRowPercent = 3;
constexpr int kRowBar = 4;
constexpr int kRowStep = 6;
constexpr int kBarWidth = 20;
constexpr int kStepWidth = kScreenCols - 2 * kColLeft;

// Same names as the credits page (attractmanager.cpp kCredits).
const char *const kCreditLines[] = {
    "Copyright 2002 Kenta Cho.", // the licence's notice, word for word
    "All rights reserved.",
    "",
    "Ported to SEGA Saturn by:",
    "https://github.com/willll/",
    "",
    "Using:",
    "SaturnRingLib",
    "Ponesound by ponut64",
    "Ponesound-SRL by Maschine",
};
constexpr int kCreditLineCount = (int)(sizeof(kCreditLines) / sizeof(kCreditLines[0]));

/** @brief Waits for the next vertical blank (VDP2 TVSTAT bit 3) by polling: Synchronize()
 *  deadlocks in Mednafen once initSDL() ran. */
void waitVblankStart()
{
    volatile uint16_t *const tvstat = (volatile uint16_t *)0x25F80004;
    while (*tvstat & 0x0008) {}
    while (!(*tvstat & 0x0008)) {}
}
} // namespace

/** @brief Prints the loading screen; every line is padded to its full width, so a new
 *  value overwrites the old one without clearing the screen (no flicker). */
void LoadingScreen::Update(const char *step, int percent)
{
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;

    char bar[kBarWidth + 3]; // '[' + fill + ']' + '\0'
    const int filled = (percent * kBarWidth) / 100;
    bar[0] = '[';
    for (int i = 0; i < kBarWidth; i++)
    {
        bar[i + 1] = (i < filled) ? '#' : '-';
    }
    bar[kBarWidth + 1] = ']';
    bar[kBarWidth + 2] = '\0';

    char percentLine[24];
    char stepLine[kStepWidth + 1];
    snprintf(percentLine, sizeof(percentLine), "Loading... %d%%  ", percent);
    snprintf(stepLine, sizeof(stepLine), "%s", step != nullptr ? step : "Loading");
    for (int i = (int)strlen(stepLine); i < kStepWidth; i++) // spaces over a longer old step
    {
        stepLine[i] = ' ';
    }
    stepLine[kStepWidth] = '\0';

    if (!_shown)
    {
        SRL::Debug::PrintClearScreen(); // once: later updates overwrite in place
        _shown = true;
    }
    SRL::Debug::PrintColorSet(1);
    SRL::Debug::Print(kColLeft, kRowTitle, "NOIZ2SA");
    SRL::Debug::Print(kColLeft, kRowPercent, percentLine);
    SRL::Debug::Print(kColLeft, kRowBar, bar);
    SRL::Debug::Print(kColLeft, kRowStep, stepLine);

    // Credits, centred in the rows below the step line.
    const int creditsFirstRow = kRowStep + 2;
    const int creditsTopPad = (kScreenRows - creditsFirstRow - kCreditLineCount) / 2;
    for (int i = 0; i < kCreditLineCount; i++)
    {
        const int col = (kScreenCols - (int)strlen(kCreditLines[i])) / 2;
        SRL::Debug::Print((uint8_t)col, (uint8_t)(creditsFirstRow + creditsTopPad + i), kCreditLines[i]);
    }

#if !HW_DEBUG // HW_DEBUG: Synchronize may stall during early loading on some hardware sessions
    if (!_syncDisabled)
    {
        SRL::Core::Synchronize();
    }
#endif
}

/** @brief Clears the loading text at the start of a vertical blank, so no frame shows it half gone. */
void LoadingScreen::Clear()
{
    waitVblankStart();
    SRL::Debug::PrintClearScreen();
    SRL::Debug::PrintColorRestore();
}

LoadingScreen g_loadingScreen;

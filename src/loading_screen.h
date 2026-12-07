/*
 * Boot-time loading screen: title, percentage, progress bar, current step and credits,
 * printed with the SRL debug font on the text layer.
 */

#pragma once

class LoadingScreen
{
public:
    /**
     * @brief Displays the loading screen with current progress.
     * @param step Current loading step text, or nullptr for the default label.
     * @param percent Progress percentage, clamped to [0, 100].
     */
    void Update(const char *step, int percent);

    /** @brief Clears the loading text, at the start of a vertical blank. */
    void Clear();

    /**
     * @brief Enable or disable the per-update VDP frame sync.
     *
     * SRL::Core::Synchronize() deadlocks in Mednafen after VDP2 layers are
     * configured by initSDL(). Call SetSyncEnabled(false) before initSDL()
     * to skip the sync during the VDP-heavy loading phase while keeping all
     * visual progress updates working via natural VBLank refresh.
     */
    void SetSyncEnabled(bool enabled) { _syncDisabled = !enabled; }

private:
    // Both start false (zero in BSS), so the instance works without a constructor having run.
    bool _syncDisabled;
    bool _shown; ///< the screen was cleared by the first Update()
};

// Global loading screen instance; defined in loading_screen.cpp.
extern LoadingScreen g_loadingScreen;

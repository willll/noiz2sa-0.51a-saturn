/*
 * $Id: attractmanager.c,v 1.4 2003/02/09 07:34:15 kenta Exp $
 *
 * Copyright 2002 Kenta Cho. All rights reserved.
 */

/**
 * Attraction(score/title/gameover) manager.
 *
 * @version $Revision: 1.4 $
 */
#include "SDL.h"
#include <srl_cd.hpp>
#include <srl_memory.hpp> // for malloc/free
#include <srl_log.hpp>    // for file I/O logging
#include <srl_string.hpp> // for string functions

#include "noiz2sa.h"
#include "screen.h"
#include "clrtbl.h"
#include "letterrender.h"
#include "attractmanager.h"
#include "bonus.h"
#include "brgmng_mtd.h"
#include "soundmanager.h"
#include "degutil.h"
#if NOIZ2SA_ENABLE_BACKUP_PERSISTENCE
#include "hiscore_persistence.h"
#endif

int score;
static int nextExtend, neAdd;
static int dsc; ///< number on the left panel: score, or on the title menu a hi-score
static int slcStg; ///< stage box selected on the title menu
int left, stage;
static int ssSc;
static int hsScene, hsScSc, hsOfs;

static HiScore hiScore;

#define DEFAULT_HISCORE 100000
#define DEFAULT_SCENE_HISCORE 10000

static void initHiScore()
{
  int i, j;
  for (i = 0; i < STAGE_NUM; i++)
  {
    hiScore.stageScore[i] = DEFAULT_HISCORE;
    for (j = 0; j < SCENE_NUM; j++)
    {
      hiScore.sceneScore[i][j] = DEFAULT_SCENE_HISCORE;
    }
  }
  for (i = 0; i < ENDLESS_STAGE_NUM; i++)
  {
    hiScore.stageScore[i + STAGE_NUM] = DEFAULT_HISCORE;
  }
  hiScore.stage = 0;
  hiScore.colorTheme = colorTheme;
  hiScore.screenOrientation = screenOrientation;
  hiScore.musicVolume = musicVolume;
  hiScore.sfxVolume = sfxVolume;
}

// Load preference: the defaults, replaced by the backup-memory save if there is one.
void loadPreference()
{
  initHiScore();
#if !HW_DEBUG && NOIZ2SA_ENABLE_BACKUP_PERSISTENCE
  // Not in HW_DEBUG: intermittent backup bus issues can stall that soak build at boot.
  loadHiScorePersistence(&hiScore); // a failed load leaves the defaults untouched
#endif
  // Saved options; a save without them (-1) or a damaged value keeps the defaults.
  if (hiScore.colorTheme >= 0 && hiScore.colorTheme < COLOR_THEME_COUNT && hiScore.colorTheme != colorTheme)
    setColorTheme(hiScore.colorTheme);
  if (hiScore.screenOrientation >= 0 && hiScore.screenOrientation < SCREEN_ORIENTATION_COUNT &&
      hiScore.screenOrientation != screenOrientation)
    setScreenOrientation(hiScore.screenOrientation);
  if (hiScore.musicVolume >= 0 && hiScore.musicVolume <= MAX_VOLUME)
    setMusicVolume(hiScore.musicVolume);
  if (hiScore.sfxVolume >= 0 && hiScore.sfxVolume <= MAX_VOLUME)
    sfxVolume = hiScore.sfxVolume;
  SRL::Logger::LogInfo("[HISCORE] options: saved colorTheme=%d screenOrientation=%d, using %d %d",
                       hiScore.colorTheme, hiScore.screenOrientation, colorTheme, screenOrientation);
}

// Save preference.
void savePreference()
{
  hiScore.colorTheme = colorTheme;
  hiScore.screenOrientation = screenOrientation;
  hiScore.musicVolume = musicVolume;
  hiScore.sfxVolume = sfxVolume;
#if HW_DEBUG
  return;
#else
#if NOIZ2SA_ENABLE_BACKUP_PERSISTENCE
  if (saveHiScorePersistence(&hiScore) == HiScoreSaveStatus::Saved)
  {
    return;
  }
#endif

  // CD media is read-only on Saturn; keep in-memory highscores only.
#endif
}

void initGameState(int stg)
{
  score = 0;
  ssSc = 0;
  nextExtend = 200000;
  neAdd = 300000;
  dsc = -1;
#if HW_DEBUG
  // left is stock count, and game over happens when it drops below 0.
  // Total ships = left + 1, so clamp to at least one starting ship.
  int hwDebugStartingShips = HW_DEBUG_STARTING_SHIPS;
  if (hwDebugStartingShips < 1)
  {
    hwDebugStartingShips = 1;
  }
  left = hwDebugStartingShips - 1;
#else
  left = 2;
#endif
  hiScore.stage = stage = stg;
  hsScene = -1;
  drawRPanel();
}

void addScore(int s)
{
  score += s;
  if (score >= nextExtend)
  {
    nextExtend += neAdd;
    neAdd = 500000;
    if (extendShip())
    {
      playChunk(6);
    }
  }
}

int extendShip()
{
  if (left > 8)
    return 0;
  left++;
  drawRPanel();
  return 1;
}

int decrementShip()
{
  left--;
  drawRPanel();
  if (left < 0)
    return 1;
  return 0;
}

void addLeftBonus()
{
  nextExtend = 999999999;
  addScore(left * 100000);
}

void setClearScore()
{
  int rss = hiScore.sceneScore[stage][scene];
  int ss = score - ssSc;
  hsScene = scene;
  hsOfs = ss - rss;
  hsScSc = ss;
  if (ss > rss)
  {
    hiScore.sceneScore[stage][scene] = ss;
  }
  drawRPanel();
  ssSc = score;
}

void setHiScore()
{
  if (score > hiScore.stageScore[stage])
  {
    hiScore.stageScore[stage] = score;
  }
}

void showScore()
{
  dsc = -1;
}

void drawScore()
{
  static uint32_t sLastScoreDrawMs = 0;
  static bool sDrewMenu = false;
  // On the title menu the panel shows the selected stage's saved hi-score (-2: QUIT and
  // OPTIONS have none), in game the score.
  const bool menu = status == TITLE;
  const int shown = !menu ? score : slcStg < STAGE_NUM + ENDLESS_STAGE_NUM ? hiScore.stageScore[slcStg] : -2;
  if (dsc == shown && menu == sDrewMenu)
    return;
  // In game at most twice a second: a redraw clears the panel, redraws the digits and
  // re-uploads the panel by DMA, which cost 2-3 ms a frame when the score changed every
  // frame. dsc == -1 (showScore(), new game) and the menu still redraw at once.
  const uint32_t nowMs = SDL_GetTicks();
  if (!menu && !sDrewMenu && dsc != -1 && nowMs - sLastScoreDrawMs < 500u)
    return;
  sLastScoreDrawMs = nowMs;
  dsc = shown;
  sDrewMenu = menu;
  clearLPanel();
  if (shown >= 0)
    drawNum(shown, 118 / SCREEN_DIVISOR, 24 / SCREEN_DIVISOR, 28, NUMBOXCOLOR1, NUMBOXCOLOR2);
  if (!menu)
    drawNum(bonusScore, 24 / SCREEN_DIVISOR, 14 / SCREEN_DIVISOR, 16, NUMBOX_COLOR1, NUMBOX_COLOR2);
}

#define SCENE_STAT_X (77 / SCREEN_DIVISOR)
#define SCENE_STAT_SIZE (9 / SCREEN_DIVISOR)

void drawRPanel()
{

  int y;
  const char *str = "LEFT";
  clearRPanel();
  if (left >= 0)
  {
    drawString(str, 34 / SCREEN_DIVISOR, 272 / SCREEN_DIVISOR, 24, 3, NUMBOXCOLOR1, NUMBOXCOLOR2, rpbuf);
    drawLetter(left, 34 / SCREEN_DIVISOR, 450 / SCREEN_DIVISOR, 24, 3, LIVES_COLOR1, LIVES_COLOR2, rpbuf);
  }
  y = 24 / SCREEN_DIVISOR;
  if (!endless)
  {
    y = drawNumRight(stage + 1, 124 / SCREEN_DIVISOR, y, 24, NUMBOXCOLOR1, NUMBOXCOLOR2);
    drawLetter(38, 124 / SCREEN_DIVISOR, y, 24, 3, NUMBOXCOLOR1, NUMBOXCOLOR2, rpbuf);
    y += ((Fxp::Convert(24) * 1.7f) / Fxp::Convert(SCREEN_DIVISOR)).As<int>();
    if (scene >= 10)
    {
      drawLetter('E' - 'A' + 10, 124 / SCREEN_DIVISOR, y, 24, 3, NUMBOXCOLOR1, NUMBOXCOLOR2, rpbuf);
      return;
    }
  }
  drawNumRight(scene + 1, 124 / SCREEN_DIVISOR, y, 24, NUMBOXCOLOR1, NUMBOXCOLOR2);
  if (hsScene >= 0)
  {
    y = SCENE_STAT_SIZE;
    y = drawNumRight(stage + 1, SCENE_STAT_X, y, SCENE_STAT_SIZE, NUMBOXCOLOR1, NUMBOXCOLOR2);
    drawLetter(38, SCENE_STAT_X, y, SCENE_STAT_SIZE, 3, NUMBOXCOLOR1, NUMBOXCOLOR2, rpbuf);
    y += SCENE_STAT_SIZE * 1.7f;
    y = drawNumRight(hsScene + 1, SCENE_STAT_X, y, SCENE_STAT_SIZE, NUMBOXCOLOR1, NUMBOXCOLOR2);
    y += SCENE_STAT_SIZE * 1.7f * 2;
    y = drawNumRight(hsScSc, SCENE_STAT_X, y, SCENE_STAT_SIZE, NUMBOXCOLOR1, NUMBOXCOLOR2);
    y += SCENE_STAT_SIZE * 1.7f;
    if (hsOfs >= 0)
    {
      drawLetter(39, SCENE_STAT_X, y, SCENE_STAT_SIZE, 3, HISCORE_AHEAD_COLOR1, HISCORE_AHEAD_COLOR2, rpbuf);
      y += SCENE_STAT_SIZE * 1.7f;
      drawNumRight(hsOfs, SCENE_STAT_X, y, SCENE_STAT_SIZE, HISCORE_AHEAD_COLOR1, HISCORE_AHEAD_COLOR2);
    }
    else
    {
      drawLetter(38, SCENE_STAT_X, y, SCENE_STAT_SIZE, 3, HISCORE_BEHIND_COLOR1, HISCORE_BEHIND_COLOR2, rpbuf);
      y += SCENE_STAT_SIZE * 1.7f;
      drawNumRight(-hsOfs, SCENE_STAT_X, y, SCENE_STAT_SIZE, HISCORE_BEHIND_COLOR1, HISCORE_BEHIND_COLOR2);
    }
  }
}

#define STG_BOX_SIZE (40 / SCREEN_DIVISOR)
#define STG_BOX_NUM 16
#define QUIT_BOX (STAGE_NUM + ENDLESS_STAGE_NUM)
#define OPTIONS_BOX (QUIT_BOX + 1) ///< opens the options screen

#define STG_WIDE_BOX_SIZE (64 / SCREEN_DIVISOR) ///< boxes with a two-character label
#define STG_BOX_GAP (STG_BOX_SIZE / 5)

static int stageX[STG_BOX_NUM], stageY[STG_BOX_NUM], stageW[STG_BOX_NUM];

void initAttractManager()
{
  int i, j, x, y, s;
  for (s = 0; s < STG_BOX_NUM; s++)
  {
    const bool twoChars = s == STAGE_NUM - 1 || (s > STAGE_NUM && s < QUIT_BOX) || s == OPTIONS_BOX;
    stageW[s] = twoChars ? STG_WIDE_BOX_SIZE : STG_BOX_SIZE;
  }
  y = LAYER_HEIGHT / 3 + STG_BOX_SIZE / 2;
  s = 0;
  for (i = 0; i < 6; i++, y += STG_BOX_SIZE * 1.2f)
  {
    x = STG_BOX_SIZE / 2 + STG_BOX_SIZE / 2;
    switch (i)
    {
    case 0:
    case 1:
    case 2:
    case 3:
    case 4: // the four endless boxes
      for (j = 0; j <= (i < 4 ? i : 3); j++, s++, x += stageW[s - 1] / 2 + STG_BOX_GAP + stageW[s] / 2)
      {
        stageX[s] = x;
        stageY[s] = y;
      }
      break;
    case 5:
      y += STG_BOX_SIZE / 3;
      stageX[s] = x;
      stageY[s] = y;
      s++;
      // OPTIONS_BOX, beside QUIT, under the last box of the row above.
      stageX[s] = stageX[s - 2];
      stageY[s] = y;
      break;
    }
  }
}

static int titleCnt;
static int mnp;

// Options screen, opened from OPTIONS_BOX: one row per option, CREDITS, then BACK.
enum OptionRow
{
  OPTION_COLORS,
  OPTION_SCREEN,
  OPTION_MUSIC,
  OPTION_SFX,
  OPTION_CREDITS,
  OPTION_BACK,
  OPTION_ROW_COUNT
};
static bool inOptions = false;
static int optSel;
static bool inCredits = false; ///< the credits page, opened from the options
bool creditsShown() { return inCredits; }
static int creditsScroll;      ///< pixels the credits have moved up

int initTitleAtr()
{
  SRL::Logger::LogDebug("[CDDA] initTitleAtr: stopMusic()");
  stopMusic();
  titleCnt = 0;
  slcStg = hiScore.stage;
  mnp = 0;
  inOptions = false;
  inCredits = false;
  return slcStg;
}

void drawTitle()
{
  static constexpr int kTitleSpriteCount = 7;
  static constexpr int kOriginalVideoWidth = 640;
  static constexpr int kOriginalLayerWidth = 320;
  static constexpr int kOriginalTitleVideoX = 162;
  static constexpr int kOriginalTitleVideoY = 16;
  static constexpr int kOriginalTitleStep = 46;
  static constexpr int kOriginalLayerOffsetX = (kOriginalVideoWidth - kOriginalLayerWidth) / 2;

  for (int i = 0; i < kTitleSpriteCount; i++)
  {
    drawSprite(
        i,
        (kOriginalTitleVideoX - kOriginalLayerOffsetX + i * kOriginalTitleStep) / SCREEN_DIVISOR,
        kOriginalTitleVideoY / SCREEN_DIVISOR);
  }
}

// Per box: where up, right, down and left move the selection, as an index offset.
static int stgMv[STG_BOX_NUM][4] = {
    {0, 0, 1, 0},
    {-1, 1, 2, 0},
    {0, 0, 2, -1},
    {-2, 1, 3, 0},
    {-2, 1, 3, -1},
    {0, 0, 3, -1},
    {-3, 1, 4, 0},
    {-3, 1, 4, -1},
    {-3, 1, 4, -1},
    {0, 0, 3, -1},
    {-4, 1, 4, 0},
    {-4, 1, 3, -1},
    {-4, 1, 2, -1},
    {0, 0, 2, -1},
    {-4, 1, 0, 0},
    {-2, 0, 0, -1},
};

/** @brief Changes the selected option: dir 1 is the next value, -1 the previous. */
static void changeOption(int dir)
{
  switch (optSel)
  {
  case OPTION_COLORS:
    setColorTheme((colorTheme + dir + COLOR_THEME_COUNT) % COLOR_THEME_COUNT);
    break;
  case OPTION_SCREEN:
    setScreenOrientation((screenOrientation + dir + SCREEN_ORIENTATION_COUNT) % SCREEN_ORIENTATION_COUNT);
    break;
  case OPTION_MUSIC: // stops at 0 and MAX_VOLUME rather than wrapping from silent to loud
    setMusicVolume(musicVolume + dir);
    break;
  case OPTION_SFX:
    changeSfxVolume(dir);
    break;
  }
}

/** @brief Options screen: up/down picks a row, left/right or A/B changes it, A/B on BACK leaves. */
static void moveOptionsMenu(int p, int btn)
{
  if (!mnp)
    return;
  if (p == 0 || p == 2)
  {
    optSel = (optSel + (p == 2 ? 1 : OPTION_ROW_COUNT - 1)) % OPTION_ROW_COUNT;
    mnp = 0;
  }
  else if (p == 1 || p == 3)
  {
    changeOption(p == 1 ? 1 : -1);
    mnp = 0;
  }
  else if (btn & PAD_BUTTON1)
  {
    if (optSel == OPTION_CREDITS)
    {
      inCredits = true;
      creditsScroll = 0;
    }
    else if (optSel == OPTION_BACK)
    {
      inOptions = false;
      if (colorTheme != hiScore.colorTheme || screenOrientation != hiScore.screenOrientation ||
          musicVolume != hiScore.musicVolume || sfxVolume != hiScore.sfxVolume)
        savePreference(); // only when an option changed: saving takes a moment
    }
    else
      changeOption(1);
    mnp = 0;
  }
}

void moveTitleMenu()
{
  int pad = getPadState();
  int btn = getButtonState();
  int p = -1;
  int sm;
#if NOIZ2SA_TEST_MENU_AUTOSELECT > 0
  // Test only (title_menu_smoke_test): starts the selected stage after N title ticks.
  {
    static int testTicks = 0;
    if (++testTicks == NOIZ2SA_TEST_MENU_AUTOSELECT)
    {
      mnp = 1;
      btn = PAD_BUTTON1;
    }
  }
#endif
  if (pad & PAD_DOWN)
  {
    p = 2;
  }
  else if (pad & PAD_UP)
  {
    p = 0;
  }
  else if (pad & PAD_RIGHT)
  {
    p = 1;
  }
  else if (pad & PAD_LEFT)
  {
    p = 3;
  }
  else if (btn == 0)
  {
    mnp = 1;
  }
  if (inCredits)
  {
    creditsScroll++;
    if (mnp && (btn & PAD_BUTTON1)) // A or B: back to the options
    {
      inCredits = false;
      mnp = 0;
    }
    titleCnt++;
    return;
  }
  if (inOptions)
  {
    moveOptionsMenu(p, btn);
    titleCnt++;
    return;
  }
  if (mnp && p >= 0)
  {
    mnp = 0;
    sm = stgMv[slcStg][p];
    slcStg += sm;
    if (sm != 0 && slcStg != OPTIONS_BOX) // OPTIONS_BOX has no stage: keep the demo running
    {
      initTitleStage(slcStg);
    }
    titleCnt = 16;
  }
  if (mnp && (btn & PAD_BUTTON1) && slcStg == OPTIONS_BOX)
  {
    inOptions = true;
    optSel = OPTION_COLORS;
    mnp = 0; // wait for the button to be released
    return;
  }
  if (mnp && (btn & PAD_BUTTON1))
  {
    if (slcStg == QUIT_BOX)
    {
      quitLast();
      return;
    }
    hiScore.stage = slcStg;
    initGame(slcStg);
  }
  titleCnt++;
}

#define MENU_LETTER_SIZE 12
#define MENU_LINE2_Y (80 / SCREEN_DIVISOR)

/** @brief Draws menu text centred across the playfield. */
static void drawMenuString(const char *str, int y, int c1, int c2)
{
  const int x = (LAYER_WIDTH - ((int)strlen(str) - 1) * letterAdvance(MENU_LETTER_SIZE, true)) / 2;
  drawStringBuf(str, x, y, MENU_LETTER_SIZE, 2, c1, c2, buf, 0, true);
}

/**
 * @brief Draws the options screen, the selected row highlighted. COLORS and SCREEN show their
 * value on the line below, the volumes theirs at the end of the row.
 */
static void drawOptionsMenu()
{
  static const char *const themeNames[COLOR_THEME_COUNT] = {"PSP", "ORIGINAL", "COLORBLIND"};
  static const char *const screenNames[SCREEN_ORIENTATION_COUNT] = {"NORMAL", "TATE CW", "TATE CCW"};
  const char *const names[OPTION_ROW_COUNT] = {"COLORS", "SCREEN", "MUSIC", "SFX", "CREDITS", "BACK"};
  const char *const values[OPTION_ROW_COUNT] = {themeNames[colorTheme], screenNames[screenOrientation], "", "", "", ""};
  char volumes[2][2] = {{(char)('0' + musicVolume), 0}, {(char)('0' + sfxVolume), 0}};
  int y = 90 / SCREEN_DIVISOR;
  for (int i = 0; i < OPTION_ROW_COUNT; i++)
  {
    const int c1 = i == optSel ? SELECTED_COLOR1 : MENU_COLOR1;
    const int c2 = i == optSel ? SELECTED_COLOR2 : MENU_COLOR2;
    drawStringBuf(names[i], 20 / SCREEN_DIVISOR, y, MENU_LETTER_SIZE, 2, c1, c2, buf, 0, true);
    if (i == OPTION_MUSIC || i == OPTION_SFX)
      drawStringBuf(volumes[i - OPTION_MUSIC], 240 / SCREEN_DIVISOR, y, MENU_LETTER_SIZE, 2, c1, c2, buf, 0, true);
    if (values[i][0] == '\0')
    {
      y += 54 / SCREEN_DIVISOR;
      continue;
    }
    // Indented, unless that would push a long value (COLORBLIND) off the right edge.
    const int centred = (LAYER_WIDTH - ((int)strlen(values[i]) - 1) * letterAdvance(MENU_LETTER_SIZE, true)) / 2;
    const int vx = centred < 60 / SCREEN_DIVISOR ? centred : 60 / SCREEN_DIVISOR;
    drawStringBuf(values[i], vx, y + 44 / SCREEN_DIVISOR, MENU_LETTER_SIZE, 2, c1, c2, buf, 0, true);
    y += 100 / SCREEN_DIVISOR;
  }
}

// Credits, scrolled up a frame below the title. A line starting with '*' is a heading.
// Drawn in the 8x8 system font, so a line holds CREDITS_COLUMNS characters.
static constexpr const char *kCredits[] = {
    "*NOIZ2SA", "Sega Saturn port", "",
    "*Original game", "Kenta Cho", "ABA Games", "(c) 2002", "",
    "*Saturn port", "willll", "",
    "*BulletML", "Kenta Cho", "", "*libBulletML", "shinichiro.h", "",
    "*Based on", "noiz2sa PC 0.51,", "the GP32 port and", "the colours of the", "noiz2sa PSP port", "",
    "*SaturnRingLib", "ReyeMe", "Roberto Duarte", "7shades", "willll", "nemesis-saturn", "jae686",
    "MIT licence", "",
    "*SGL", "SEGA", "",
    "*SaturnMathPP", "Roberto Duarte", "MIT licence", "",
    "*TLSF allocator", "Matthew Conte", "BSD licence", "",
    "*Ponesound driver", "ponut64", "",
    "*Ponesound-SRL,", "*SMPC backup,", "*decompression", "Maschine", "MIT licence", "",
    "*Music", "Stages 1-5:", "noiz2sa original", "", "Stages 6-10:", "",
    "Neon Techno", "Drozerix", "", "absolute xtc", "m0d", "", "wild perspective", "m0d", "",
    "Bassline Techno", "Katie Cadet", "", "Mecanum Overdrive", "Drozerix", "",
    "Spectrum", "peak & Drozerix", "", "Technological", "Messup", "Centurion_of_war", "",
    "ZenoStar", "Centurion_of_war", "", "Public domain", "and CC0", "",
    "*Tools", "GCC SH-2", "CMake", "Mednafen", "libopenmpt", "",
    "*With the help of", "Vbt", "Claude (Anthropic)", "", "",
    "Thank you", "for playing!",
};
static constexpr int kCreditsLines = sizeof(kCredits) / sizeof(kCredits[0]);
#define CREDITS_GLYPH 8
#define CREDITS_COLUMNS ((LAYER_WIDTH - 4) / CREDITS_GLYPH)
static constexpr bool creditsFit()
{
  for (const char *line : kCredits)
  {
    int n = line[0] == '*' ? -1 : 0;
    while (*line++)
      n++;
    if (n > CREDITS_COLUMNS)
      return false;
  }
  return true;
}
static_assert(creditsFit(), "a credits line is wider than the panel");
#define CREDITS_LINE_HEIGHT 11
#define CREDITS_TOP 32 ///< just below the title logo

/** @brief The 8x8 system font, one byte per row, from SRL's text layer tiles in VDP2 VRAM
 *  (4 bits a pixel, a tile per character from ' '). Copied once: VRAM reads are slow. */
static const uint8_t *creditsFont()
{
  static uint8_t font[96][CREDITS_GLYPH];
  static bool loaded = false;
  if (!loaded)
  {
    const volatile uint8_t *tiles = (const volatile uint8_t *)(VDP2_VRAM_B1 + 0x1D400);
    for (int c = 0; c < 96; c++)
      for (int y = 0; y < CREDITS_GLYPH; y++)
      {
        uint8_t bits = 0;
        for (int x = 0; x < CREDITS_GLYPH; x++)
        {
          const uint8_t pair = tiles[c * 32 + y * 4 + x / 2];
          if ((x & 1 ? pair & 0x0F : pair >> 4) != 0)
            bits |= 0x80 >> x;
        }
        font[c][y] = bits;
      }
    loaded = true;
  }
  return &font[0][0];
}

/** @brief Draws str in the system font from (x, y), keeping rows inside [top, bottom). */
static void drawCreditsString(const char *str, int x, int y, int top, int bottom, Canvas::Pixel color)
{
  const uint8_t *font = creditsFont();
  for (; *str; str++, x += CREDITS_GLYPH)
  {
    const int c = (uint8_t)*str;
    if (c <= ' ' || c >= 128)
      continue;
    const uint8_t *glyph = font + (c - ' ') * CREDITS_GLYPH;
    for (int gy = 0; gy < CREDITS_GLYPH; gy++)
    {
      const int py = y + gy;
      if (py < top || py >= bottom)
        continue;
      Canvas::Pixel *row = buf + py * LAYER_WIDTH + x;
      for (int gx = 0; gx < CREDITS_GLYPH; gx++)
        if (glyph[gy] & (0x80 >> gx))
          row[gx] = color;
    }
  }
}

/** @brief Draws the credits in a see-through frame, moved up by creditsScroll; starts again
 *  once the last line has left the top. */
static void drawCredits()
{
  const int top = CREDITS_TOP + 2;
  const int bottom = LAYER_HEIGHT - 2;
  // Dark text on the light background (original theme), light text on the dark ones.
  const int ink = kBgColors[colorTheme].base[0] < 128 ? MENU_COLOR1 : MENU_COLOR2;
  drawBox(LAYER_WIDTH / 2, (CREDITS_TOP + LAYER_HEIGHT) / 2, LAYER_WIDTH, LAYER_HEIGHT - CREDITS_TOP,
          0, ink, buf); // index 0 is transparent: the background shows through
  const int height = bottom - top + kCreditsLines * CREDITS_LINE_HEIGHT;
  const int first = bottom - (creditsScroll / 2) % height; // the first line starts below the panel
  for (int i = 0; i < kCreditsLines; i++)
  {
    const int y = first + i * CREDITS_LINE_HEIGHT;
    if (y + CREDITS_GLYPH <= top || y >= bottom)
      continue;
    const char *str = kCredits[i];
    const bool heading = str[0] == '*';
    if (heading)
      str++;
    const int x = (LAYER_WIDTH - (int)strlen(str) * CREDITS_GLYPH) / 2;
    drawCreditsString(str, x, y, top, bottom, heading ? SELECTED_COLOR2 : ink);
  }
}

/** @brief Draws two letters (letter indices) side by side in (wide) stage box i. */
static void drawBoxLetters(int i, int a, int b)
{
  const int ofs = letterAdvance(MENU_LETTER_SIZE, true) / 2;
  drawLetterBuf(a, stageX[i] - ofs, stageY[i], MENU_LETTER_SIZE, 2, 0, LETTER_EDGE_COLOR, buf, 0);
  drawLetterBuf(b, stageX[i] + ofs, stageY[i], MENU_LETTER_SIZE, 2, 0, LETTER_EDGE_COLOR, buf, 0);
}

void drawTitleMenu()
{
  int i;
  if (inCredits)
  {
    drawCredits();
    return;
  }
  if (inOptions)
  {
    drawOptionsMenu();
    return;
  }
  for (i = 0; i < STG_BOX_NUM; i++)
  {
    if (i == slcStg)
    {
      const int grow = (6 + sctbl[(titleCnt * 16) & (DIV - 1)] / 24) / SCREEN_DIVISOR;
      drawBox(stageX[i], stageY[i], stageW[i] + grow, STG_BOX_SIZE + grow, SELECTED_COLOR1, SELECTED_COLOR2, buf);
      // The box's name would sit behind the title; only the endless modes are named, below it.
      if (i >= STAGE_NUM && i < QUIT_BOX)
      {
        static const char *const modes[ENDLESS_STAGE_NUM] = {"ENDLESS", "HARD", "EXTREME", "INSANE"};
        drawMenuString(modes[i - STAGE_NUM], MENU_LINE2_Y, MENU_COLOR1, MENU_COLOR2);
      }
    }
    drawBox(stageX[i], stageY[i], stageW[i], STG_BOX_SIZE, SELECT_COLOR1, SELECT_COLOR2, buf);
    switch (i)
    {
    case 9:
      drawBoxLetters(i, 1, 0);
      break;
    case 10:
      drawLetterBuf('E' - 'A' + 10, stageX[i], stageY[i], MENU_LETTER_SIZE, 2, 0, LETTER_EDGE_COLOR, buf, 0);
      break;
    case 11:
      drawBoxLetters(i, 'E' - 'A' + 10, 'H' - 'A' + 10);
      break;
    case 12:
      drawBoxLetters(i, 'E' - 'A' + 10, 'E' - 'A' + 10);
      break;
    case 13:
      drawBoxLetters(i, 'E' - 'A' + 10, 'I' - 'A' + 10);
      break;
    case QUIT_BOX:
      drawLetterBuf('Q' - 'A' + 10, stageX[i], stageY[i], MENU_LETTER_SIZE, 2, 0, LETTER_EDGE_COLOR, buf, 0);
      break;
    case OPTIONS_BOX:
      drawBoxLetters(i, 'O' - 'A' + 10, 'P' - 'A' + 10);
      break;
    default: // stages 1-9
      drawNumCenter(i + 1, stageX[i], stageY[i], MENU_LETTER_SIZE, 0, LETTER_EDGE_COLOR);
      break;
    }
  }
}

static int goCnt;

/** @brief Records the score and saves. At once when GAME OVER or STAGE CLEAR opens, as
 *  players switch off there instead of picking QUIT; again on leaving if the score rose
 *  meanwhile (bonus stars on STAGE CLEAR, shots still flying on GAME OVER). */
static void saveHiScore()
{
  setHiScore();
  savePreference();
}

void initGameoverAtr()
{
  goCnt = 0;
  mnp = 0;
  SRL::Logger::LogDebug("[CDDA] initGameoverAtr: fadeMusic()");
  fadeMusic(); // before the save: the music stops while it writes
  saveHiScore();
}

void moveGameover()
{
  int btn = getButtonState();
  if (goCnt > 900 || (goCnt > 128 && mnp && (btn & PAD_BUTTON1)))
  {
    if (score > hiScore.stageScore[stage])
      saveHiScore();
    initTitle();
    return;
  }
  if (btn == 0)
  {
    mnp = 1;
  }
  goCnt++;
}

void drawGameover()
{
  const char *goChr = "GAME OVER";
  int y;
  if (goCnt < 128)
  {
    y = LAYER_HEIGHT / 3 * goCnt / 128;
  }
  else
  {
    y = LAYER_HEIGHT / 3;
  }
  drawStringBuf(goChr, 24 / SCREEN_DIVISOR, y, 20, 2, GAMEOVER_COLOR, LETTER_EDGE_COLOR, buf, 0);
}

static int scCnt;

void initStageClearAtr()
{
  scCnt = 0;
  mnp = 0;
  SRL::Logger::LogDebug("[CDDA] initStageClearAtr: fadeMusic()");
  fadeMusic();
  saveHiScore();
}

void moveStageClear()
{
  int btn = getButtonState();
  if (scCnt > 900 || (scCnt > 128 && mnp && (btn & PAD_BUTTON1)))
  {
    if (score > hiScore.stageScore[stage])
      saveHiScore();
    initTitle();
    return;
  }
  if (btn == 0)
  {
    mnp = 1;
  }
  scCnt++;
}

void drawStageClear()
{
  const char *scChr = "STAGE CLEAR";
  int y;
  if (scCnt < 128)
  {
    y = LAYER_HEIGHT - LAYER_HEIGHT / 3 * 2 * scCnt / 128;
  }
  else
  {
    y = LAYER_HEIGHT / 3;
  }
  drawStringBuf(scChr, 24 / SCREEN_DIVISOR, y, 16, 2, STAGECLEAR_COLOR, LETTER_EDGE_COLOR, buf, 0);
}

static int psCnt = 0;

void movePause()
{
  psCnt++;
}

void drawPause()
{
  const char *psChr = "PAUSE";
  if ((psCnt & 63) < 32)
  {
    drawStringBuf(psChr, 92 / SCREEN_DIVISOR, LAYER_HEIGHT / 3, 20, 2, PAUSE_COLOR1, PAUSE_COLOR2, buf, 0);
  }
}

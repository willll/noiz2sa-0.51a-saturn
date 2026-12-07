/*
 * $Id: clrtbl.h,v 1.1.1.1 2002/11/03 11:08:24 kenta Exp $
 *
 * Copyright 2002 Kenta Cho. All rights reserved.
 */

/**
 * Color table header file.
 *
 * Three themes, cycled with Z: the blue theme of the NOIZ2SA PSP 0.8 port
 * (images/colors.txt; names in capitals are its keys) and the original noiz2sa
 * colours. The PSP keys follow the original colour pairs (fill, then border), so
 * each key replaces one original palette index; its original colour is kept here.
 * The third, colorblind, is a high-contrast theme for this port.
 *
 * @version $Revision: 1.1.1.1 $
 */
#pragma once

#include <srl_cram.hpp>
#include <srl_color.hpp>

#include "SDL.h"

// X(name, PSP r, g, b, original r, g, b, colorblind r, g, b). From FOE_HIT_COLOR on,
// names are not in colors.txt and the PSP theme keeps the original colour.
// Colorblind: high contrast on a near-black background, told apart by brightness and the
// blue-yellow axis (Okabe-Ito colours): bullets white/yellow, ship and shots blue,
// enemies orange/purple, explosions dim, menu text light.
#define NOIZ2SA_COLORS(X)                                   \
  X(NUMBOXCOLOR1, 0, 150, 220, 180, 180, 180, 86, 180, 233) \
  X(NUMBOXCOLOR2, 0, 254, 210, 45, 45, 45, 220, 240, 255) \
  X(NUMBOX_COLOR1, 20, 230, 10, 180, 180, 180, 86, 180, 233) \
  X(NUMBOX_COLOR2, 110, 255, 55, 45, 45, 45, 220, 240, 255) \
  X(BONUS_COLOR_1, 10, 10, 20, 85, 255, 85, 0, 90, 70)    \
  X(BONUS_COLOR_2, 0, 145, 180, 143, 143, 255, 0, 190, 140) \
  X(SHIP_COLOR1, 10, 80, 10, 255, 61, 61, 0, 60, 110)     \
  X(SHIP_COLOR2, 80, 225, 80, 121, 121, 255, 86, 180, 233) \
  X(SHIP_COLOR3, 30, 100, 30, 170, 255, 170, 0, 80, 130)  \
  X(SHIP_COLOR4, 100, 255, 100, 195, 255, 195, 130, 200, 240) \
  X(SHIP_COLOR5, 240, 255, 50, 134, 255, 134, 190, 225, 255) \
  X(SHIP_COLOR6, 250, 255, 245, 188, 188, 255, 240, 248, 255) \
  X(SHOT_COLOR1, 0, 200, 210, 154, 255, 255, 0, 114, 178) \
  X(SHOT_COLOR2, 125, 225, 250, 76, 255, 255, 86, 180, 233) \
  X(WAKE_COLOR, 40, 40, 50, 45, 45, 45, 55, 55, 55)       \
  X(BULLET_COLOR1, 250, 80, 80, 255, 136, 136, 255, 255, 255) \
  X(BULLET_COLOR2, 120, 0, 0, 255, 61, 61, 240, 228, 66)  \
  X(BULLET_COLOR3, 240, 155, 10, 136, 136, 255, 255, 255, 170) \
  X(BULLET_COLOR4, 80, 50, 5, 76, 76, 255, 230, 159, 0)   \
  X(BULLET_COLOR5, 200, 0, 200, 255, 136, 255, 255, 235, 250) \
  X(BULLET_COLOR6, 150, 0, 150, 255, 76, 255, 230, 140, 200) \
  X(PAUSE_COLOR1, 230, 0, 230, 255, 170, 170, 230, 0, 230) \
  X(PAUSE_COLOR2, 254, 250, 254, 15, 15, 15, 254, 250, 254) \
  X(STAGECLEAR_COLOR, 0, 235, 250, 170, 255, 170, 0, 235, 250) \
  X(GAMEOVER_COLOR, 250, 5, 0, 177, 177, 255, 250, 5, 0)  \
  X(FOE_COLOR1, 150, 0, 10, 76, 76, 255, 130, 45, 0)      \
  X(FOE_COLOR2, 255, 100, 110, 200, 200, 255, 213, 94, 0) \
  X(FOE_COLOR3, 180, 0, 180, 255, 61, 61, 110, 40, 90)    \
  X(FOE_COLOR4, 240, 180, 240, 255, 200, 200, 204, 121, 167) \
  X(FOE_COLOR5, 200, 0, 200, 255, 76, 255, 90, 40, 120)   \
  X(FOE_COLOR6, 250, 150, 250, 255, 181, 255, 170, 120, 210) \
  X(FOE_COLOR7, 0, 155, 80, 165, 165, 165, 80, 80, 80)    \
  X(FOE_COLOR8, 120, 250, 150, 60, 60, 60, 160, 160, 160) \
  X(FRAG_COLOR1, 224, 224, 100, 255, 200, 200, 170, 80, 20) \
  X(FRAG_COLOR2, 250, 250, 220, 255, 73, 73, 120, 55, 10) \
  X(FRAG_COLOR3, 214, 112, 110, 255, 134, 134, 150, 70, 120) \
  X(FRAG_COLOR4, 254, 144, 180, 255, 172, 172, 110, 50, 90) \
  X(FRAG_COLOR5, 223, 120, 120, 255, 255, 143, 170, 80, 20) \
  X(FRAG_COLOR6, 250, 100, 152, 255, 73, 73, 120, 55, 10) \
  X(FRAG_COLOR7, 224, 224, 110, 255, 134, 134, 150, 70, 120) \
  X(FRAG_COLOR8, 250, 250, 100, 255, 255, 87, 110, 50, 90) \
  X(FRAG_COLOR9, 234, 254, 120, 150, 150, 150, 100, 100, 100) \
  X(FRAG_COLOR10, 254, 242, 122, 75, 75, 75, 70, 70, 70)  \
  X(FRAG_COLOR11, 222, 215, 210, 75, 75, 75, 100, 100, 100) \
  X(FRAG_COLOR12, 254, 141, 146, 150, 150, 150, 70, 70, 70) \
  X(LIVES_COLOR1, 10, 240, 10, 255, 170, 170, 86, 180, 233) \
  X(LIVES_COLOR2, 110, 255, 55, 255, 61, 61, 0, 114, 178) \
  X(SELECT_COLOR1, 120, 120, 130, 210, 210, 210, 120, 120, 130) \
  X(SELECT_COLOR2, 230, 254, 250, 45, 45, 45, 230, 254, 250) \
  X(FOE_HIT_COLOR, 61, 255, 61, 61, 255, 61, 190, 190, 190) \
  X(LETTER_EDGE_COLOR, 15, 15, 15, 15, 15, 15, 15, 15, 15) \
  X(MENU_COLOR1, 210, 210, 210, 210, 210, 210, 255, 255, 255) \
  X(MENU_COLOR2, 30, 30, 30, 30, 30, 30, 190, 190, 190)      \
  X(SELECTED_COLOR1, 255, 219, 219, 255, 219, 219, 255, 219, 219) \
  X(SELECTED_COLOR2, 255, 85, 85, 255, 85, 85, 255, 85, 85) \
  X(HISCORE_AHEAD_COLOR1, 255, 195, 195, 255, 195, 195, 255, 195, 195) \
  X(HISCORE_AHEAD_COLOR2, 255, 85, 85, 255, 85, 85, 255, 85, 85) \
  X(HISCORE_BEHIND_COLOR1, 199, 199, 255, 199, 199, 255, 199, 199, 255) \
  X(HISCORE_BEHIND_COLOR2, 98, 98, 255, 98, 98, 255, 98, 98, 255)

/** Each colour owns 4 palette entries; its index is the last one. The others blend it
 *  toward the theme's background base, and colorDfs steps a pixel down them to 0
 *  (transparent), so trails fade into the background. */
static constexpr int kColorRampSize = 4;

enum ColorSlot
{
  COLOR_SLOT_NONE, ///< entries 0-3: index 0 is transparent
#define X(name, r, g, b, r0, g0, b0, r1, g1, b1) name##_SLOT,
  NOIZ2SA_COLORS(X)
#undef X
  COLOR_SLOT_COUNT
};
static_assert(COLOR_SLOT_COUNT * kColorRampSize <= 256, "palette full");

#define X(name, r, g, b, r0, g0, b0, r1, g1, b1) static constexpr int name = name##_SLOT * kColorRampSize + kColorRampSize - 1;
NOIZ2SA_COLORS(X)
#undef X

enum ColorTheme
{
  COLOR_THEME_PSP,
  COLOR_THEME_ORIGINAL,
  COLOR_THEME_COLORBLIND,
  COLOR_THEME_COUNT
};
extern int colorTheme;

/** Background (VDP2 NBG0) per theme: base between boards (BGMAIN_COLOR), board fill
 *  (BG_COLOR1) and board border (BG_COLOR2). */
struct BackgroundColors
{
  uint8_t base[3], fill[3], border[3];
};
static constexpr BackgroundColors kBgColors[COLOR_THEME_COUNT] = {
    {{0, 0, 0}, {0, 0, 80}, {0, 0, 140}},
    {{255, 255, 255}, {225, 225, 225}, {195, 195, 195}},
    {{0, 0, 0}, {22, 22, 22}, {60, 60, 60}}};

extern SRL::Types::HighColor color[256];
extern Uint8 colorDfs[256];

/** Fills color (entries 4-255) and colorDfs for colorTheme; call before either is read. */
void initColorTable();

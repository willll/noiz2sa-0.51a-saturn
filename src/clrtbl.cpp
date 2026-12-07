/*
 * $Id: clrtbl.c,v 1.1.1.1 2002/11/03 11:08:24 kenta Exp $
 *
 * Copyright 2002 Kenta Cho. All rights reserved.
 */

/**
 * Color table
 *
 * @version $Revision: 1.1.1.1 $
 */
#include "clrtbl.h"

SRL::Types::HighColor color[256] = {SRL::Types::HighColor(0, 0, 0)};
Uint8 colorDfs[256];
int colorTheme = COLOR_THEME_ORIGINAL; // boot colours; Z or the options cycle the themes

void initColorTable()
{
  static constexpr uint8_t kColors[][COLOR_THEME_COUNT][3] = {
#define X(name, r, g, b, r0, g0, b0, r1, g1, b1) {{r, g, b}, {r0, g0, b0}, {r1, g1, b1}},
      NOIZ2SA_COLORS(X)
#undef X
  };

  const uint8_t *bg = kBgColors[colorTheme].base;
  for (int i = 0; i < COLOR_SLOT_COUNT - 1; i++)
  {
    const uint8_t *c = kColors[i][colorTheme];
    const int base = (i + 1) * kColorRampSize;
    for (int k = 0; k < kColorRampSize; k++)
    {
      const int s = k + 1; // step k is (k + 1) / kColorRampSize of the way from bg to c
      color[base + k] = SRL::Types::HighColor((uint8_t)(bg[0] + (c[0] - bg[0]) * s / kColorRampSize),
                                              (uint8_t)(bg[1] + (c[1] - bg[1]) * s / kColorRampSize),
                                              (uint8_t)(bg[2] + (c[2] - bg[2]) * s / kColorRampSize));
      colorDfs[base + k] = (Uint8)(k == 0 ? 0 : base + k - 1);
    }
  }
}

// Fonts shared by the drawing files. Each is defined once, in fonts.cpp: the
// font headers define their data per file, so including them in several files
// would store each font several times in Flash.
#pragma once

#include <Adafruit_GFX.h>

extern const GFXfont FreeSans9pt7b;
extern const GFXfont FreeSans12pt7b;
extern const GFXfont FreeSans18pt7b;
extern const GFXfont FreeSansBold9pt7b;
extern const GFXfont FreeSansBold12pt7b;
extern const GFXfont FreeSansBold18pt7b;
extern const GFXfont FreeSansBold24pt7b;
// HebrewSans from the generated hebrew_font.h (see tools/generate-hebrew-font.py).
extern const GFXfont &HebrewSansFont;
extern const GFXfont &HebrewHeadlineFont;
// Then & Here (Gazette): 20 px body, 30 px section title, serif masthead.
extern const GFXfont &HebrewSmallFont;
extern const GFXfont &HebrewTitleFont;
extern const GFXfont &HebrewMastheadFont;
extern const GFXfont &LargeDigitsFont;
extern const GFXfont &SportDigitsFont;

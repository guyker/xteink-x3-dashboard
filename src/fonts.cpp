// The declarations in fonts.h come first, so these definitions get external
// linkage and every file shares one copy.
#include "fonts.h"

#include <Fonts/FreeSans9pt7b.h>
#include <Fonts/FreeSans12pt7b.h>
#include <Fonts/FreeSans18pt7b.h>
#include <Fonts/FreeSansBold9pt7b.h>
#include <Fonts/FreeSansBold12pt7b.h>
#include <Fonts/FreeSansBold18pt7b.h>
#include <Fonts/FreeSansBold24pt7b.h>
#include "hebrew_font.h"
#include "hebrew_headline.h"
#include "hebrew_masthead.h"
#include "hebrew_small.h"
#include "hebrew_title.h"
#include "large_digits.h"
#include "sport_digits.h"

const GFXfont &HebrewSansFont = HebrewSans;
const GFXfont &HebrewHeadlineFont = HebrewHeadline;
const GFXfont &HebrewSmallFont = HebrewSmall;
const GFXfont &HebrewTitleFont = HebrewTitle;
const GFXfont &HebrewMastheadFont = HebrewMasthead;
const GFXfont &LargeDigitsFont = LargeDigits;
const GFXfont &SportDigitsFont = SportDigits;

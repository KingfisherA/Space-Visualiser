#pragma once

// Icons of the Lucide icon font (Fonts/Lucide.ttf, merged into the interface's fonts: see
// Theme.cpp), as UTF-8 strings to put in labels, e.g. ICON_SEARCH " Find".
//
// Fonts/Lucide.ttf is a subset of Lucide 0.460.0 with only these glyphs: after adding one here
// (its code point is in lucide-font/lucide.css of the release, its UTF-8 bytes escaped), run
// Scripts/MakeFonts.sh, which reads the code points from the U+ comments here.
namespace SV::Icons
{
	// The range of code points the icons are in (for the font's glyph ranges)
	constexpr unsigned int FIRST = 0xE000;
	constexpr unsigned int LAST = 0xE5FF;
}

#define ICON_MENU "\xee\x84\x99" // U+E119
#define ICON_SEARCH "\xee\x85\x95" // U+E155
#define ICON_CAMERA "\xee\x81\xa8" // U+E068
#define ICON_SETTINGS "\xee\x85\x98" // U+E158
#define ICON_HELP "\xee\x82\x82" // U+E082
#define ICON_PLAY "\xee\x85\x80" // U+E140
#define ICON_PAUSE "\xee\x84\xb2" // U+E132
#define ICON_REWIND "\xee\x85\x8b" // U+E14B
#define ICON_CALENDAR "\xee\x81\xa7" // U+E067
#define ICON_CLOCK "\xee\x82\x8b" // U+E08B
#define ICON_CLOSE "\xee\x86\xb2" // U+E1B2
#define ICON_LABELS "\xee\x86\x83" // U+E183
#define ICON_ORBIT "\xee\x8f\xab" // U+E3EB
#define ICON_GRID "\xee\x83\xac" // U+E0EC
#define ICON_CONSTELLATIONS "\xee\x90\x97" // U+E417
#define ICON_GLOBE "\xee\x83\xab" // U+E0EB
#define ICON_SUN "\xee\x85\xbc" // U+E17C
#define ICON_MOON "\xee\x84\xa2" // U+E122
#define ICON_STAR "\xee\x85\xba" // U+E17A
#define ICON_BOOKMARK "\xee\x81\xa4" // U+E064
#define ICON_BOOKMARK_PLUS "\xee\x88\xbd" // U+E23D
#define ICON_CROSSHAIR "\xee\x82\xb0" // U+E0B0
#define ICON_FOLLOW "\xee\x87\x9b" // U+E1DB
#define ICON_GO_TO "\xee\x84\xa7" // U+E127
#define ICON_INFO "\xee\x83\xbe" // U+E0FE
#define ICON_CHEVRON_DOWN "\xee\x81\xb1" // U+E071
#define ICON_CHEVRON_RIGHT "\xee\x81\xb3" // U+E073
#define ICON_CHEVRON_UP "\xee\x81\xb4" // U+E074
#define ICON_CHEVRON_LEFT "\xee\x81\xb2" // U+E072
#define ICON_EYE "\xee\x82\xbe" // U+E0BE
#define ICON_EYE_OFF "\xee\x82\xbf" // U+E0BF
#define ICON_LAYERS "\xee\x84\x84" // U+E104
#define ICON_DEVELOPER "\xee\x86\xb1" // U+E1B1
#define ICON_KEYBOARD "\xee\x8a\x84" // U+E284
#define ICON_MOUSE "\xee\x8a\x8e" // U+E28E
#define ICON_RESET "\xee\x85\x8c" // U+E14C
#define ICON_DELETE "\xee\x86\x8e" // U+E18E
#define ICON_PLACE "\xee\x84\x95" // U+E115
#define ICON_BROWSE "\xee\x90\x8d" // U+E40D
#define ICON_COMET "\xee\x86\xb0" // U+E1B0
#define ICON_SLIDERS "\xee\x8a\x9a" // U+E29A
#define ICON_DISPLAY "\xee\x84\xa1" // U+E121
#define ICON_TEST "\xee\x83\x9a" // U+E0DA
#define ICON_BACK "\xee\x81\x8c" // U+E04C
#define ICON_HISTORY "\xee\x87\xb5" // U+E1F5
#define ICON_TELESCOPE "\xee\x97\x8a" // U+E5CA
#define ICON_GAUGE "\xee\x86\xbf" // U+E1BF
#define ICON_ASTEROIDS "\xee\x92\xb5" // U+E4B5
#define ICON_EARTH "\xee\x87\xb3" // U+E1F3
#define ICON_ATOM "\xee\x8f\x9b" // U+E3DB
#define ICON_LOADING "\xee\x84\x8e" // U+E10E
#define ICON_CHECK "\xee\x81\xb0" // U+E070
#define ICON_IMAGE "\xee\x83\xb9" // U+E0F9
#define ICON_FAST_FORWARD "\xee\x83\x81" // U+E0C1
#define ICON_EXIT "\xee\x84\x92" // U+E112
#define ICON_HAND "\xee\x87\x97" // U+E1D7
#define ICON_CLICK "\xee\x84\xa4" // U+E124
#define ICON_COMMAND "\xee\x82\x9e" // U+E09E
#define ICON_ALERT "\xee\x86\x93" // U+E193
#define ICON_SPARKLE "\xee\x92\x83" // U+E483
#define ICON_CONTRAST "\xee\x82\xa1" // U+E0A1
#define ICON_FLAME "\xee\x83\x97" // U+E0D7
#define ICON_ROCKET "\xee\x8a\x86" // U+E286
#define ICON_SATELLITE "\xee\x91\x8c" // U+E44C

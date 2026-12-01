/****************************************************************************
 * WiiMC
 *
 * menu_themes.cpp
 *
 * Themes (fix245): the look of the menu, chosen in Settings - General -
 * Theme (or, as before, with "theme=..." among the arguments in meta.xml).
 *
 * A theme is only a set of pictures, listed in the table below: background,
 * divider under the top bar, buttons at the bottom, small arrow, and the
 * WiiMC+ logo (small in the top bar, large in the screensaver). The "+" of
 * the logo is gold on cold backgrounds and blue on warm ones (user's choice).
 *
 * Custom themes (planned): the same ThemePictures filled from the files of a
 * folder on the SD; ApplyTheme() and the rest stay as they are. Every picture
 * of a theme must have the size of the default one (the GuiImageData are
 * reused, see ApplyTheme).
 ***************************************************************************/

#include <gccore.h>
#include <stdlib.h>
#include <string.h>

#include "libwiigui/gui.h"
#include "menu.h"
#include "menu_internal.h"
#include "menu_topbar.h" // TopBarFollowTheme
#include "settings.h"
#include "filelist.h"
#include "look/look.h" // LookSetTheme
#include "look/look_sdthemes.h"
#include "look/look_images.h" // LookBackground // LookSdThemeLoad
#include <stdio.h>
#include "appfiles.h" // AppFilePath: fundo.jpg
#include "utils/gettext.h"
#include "video.h" // screenwidth

extern char curTheme[];  // "theme=..." in meta.xml (wiimc.cpp)
extern bool isDynamic;   // "theme=dynamic": another theme now and then

typedef struct
{
	const char *id;         // in meta.xml (theme=blue)
	const char *name;       // in Settings, translated when shown
	const u8 *bg;           // background (jpg)
	const u32 *bgSize;
	const u8 *navDivider;   // line under the top bar
	const u8 *btnBottom;    // buttons at the bottom of the screen
	const u8 *btnBottomOver;
	const u8 *arrowSmall;   // arrow on the right of "Go back"
	const u8 *logo;         // the new logo (look_logo.png): the same in every theme (user 25/11)
	const u8 *logoLarge;    // 404x80, screensaver: the new logo large (look_logo_large.png)
} ThemePictures;

static const ThemePictures themes[THEME_COUNT] = {
	// the default is blue since 26/11 (the user: Viola too strong on the
	// CRT, Blue the favourite); Viola is a variant now, "Purple"
	{ "default", "Black Wii", bg_blue_jpg, &bg_blue_jpg_size, nav_divider_blue_png, button_bottom_blue_png,
	  button_bottom_over_blue_png, arrow_right_small_blue_png, look_logo_png, look_logo_large_png },
	{ "purple", "Purple", bg_jpg, &bg_jpg_size, nav_divider_png, button_bottom_png,
	  button_bottom_over_png, arrow_right_small_png, look_logo_png, look_logo_large_png },
	{ "green", "Green", bg_green_jpg, &bg_green_jpg_size, nav_divider_green_png, button_bottom_green_png,
	  button_bottom_over_green_png, arrow_right_small_green_png, look_logo_png, look_logo_large_png },
	{ "red", "Red", bg_red_jpg, &bg_red_jpg_size, nav_divider_red_png, button_bottom_red_png,
	  button_bottom_over_red_png, arrow_right_small_red_png, look_logo_png, look_logo_large_png },
	{ "orange", "Orange", bg_orange_jpg, &bg_orange_jpg_size, nav_divider_orange_png, button_bottom_orange_png,
	  button_bottom_over_orange_png, arrow_right_small_orange_png, look_logo_png, look_logo_large_png },
	{ "grey", "Grey", bg_grey_jpg, &bg_grey_jpg_size, nav_divider_grey_png, button_bottom_grey_png,
	  button_bottom_over_grey_png, arrow_right_small_grey_png, look_logo_png, look_logo_large_png },
	// colours of their own (look.cpp); the old pictures of the default
	{ "graphite-coral", "Graphite coral", bg_blue_jpg, &bg_blue_jpg_size, nav_divider_blue_png, button_bottom_blue_png,
	  button_bottom_over_blue_png, arrow_right_small_blue_png, look_logo_png, look_logo_large_png },
	{ "graphite-blue", "Graphite blue", bg_blue_jpg, &bg_blue_jpg_size, nav_divider_blue_png, button_bottom_blue_png,
	  button_bottom_over_blue_png, arrow_right_small_blue_png, look_logo_png, look_logo_large_png },
	{ "graphite-gold", "Graphite gold", bg_blue_jpg, &bg_blue_jpg_size, nav_divider_blue_png, button_bottom_blue_png,
	  button_bottom_over_blue_png, arrow_right_small_blue_png, look_logo_png, look_logo_large_png },
	{ "night", "Night", bg_blue_jpg, &bg_blue_jpg_size, nav_divider_blue_png, button_bottom_blue_png,
	  button_bottom_over_blue_png, arrow_right_small_blue_png, look_logo_png, look_logo_large_png },
	{ "wii", "Wii", bg_blue_jpg, &bg_blue_jpg_size, nav_divider_blue_png, button_bottom_blue_png,
	  button_bottom_over_blue_png, arrow_right_small_blue_png, look_logo_png, look_logo_large_png },
	{ "black-red", "Black Wii red", bg_blue_jpg, &bg_blue_jpg_size, nav_divider_blue_png, button_bottom_blue_png,
	  button_bottom_over_blue_png, arrow_right_small_blue_png, look_logo_png, look_logo_large_png },
	{ "black-purple", "Black Wii purple", bg_blue_jpg, &bg_blue_jpg_size, nav_divider_blue_png, button_bottom_blue_png,
	  button_bottom_over_blue_png, arrow_right_small_blue_png, look_logo_png, look_logo_large_png },
	{ "black-gold", "Black Wii gold", bg_blue_jpg, &bg_blue_jpg_size, nav_divider_blue_png, button_bottom_blue_png,
	  button_bottom_over_blue_png, arrow_right_small_blue_png, look_logo_png, look_logo_large_png },
	{ "wii-red", "Wii red", bg_blue_jpg, &bg_blue_jpg_size, nav_divider_blue_png, button_bottom_blue_png,
	  button_bottom_over_blue_png, arrow_right_small_blue_png, look_logo_png, look_logo_large_png },
	{ "wii-purple", "Wii purple", bg_blue_jpg, &bg_blue_jpg_size, nav_divider_blue_png, button_bottom_blue_png,
	  button_bottom_over_blue_png, arrow_right_small_blue_png, look_logo_png, look_logo_large_png },
	{ "wii-gold", "Wii gold", bg_blue_jpg, &bg_blue_jpg_size, nav_divider_blue_png, button_bottom_blue_png,
	  button_bottom_over_blue_png, arrow_right_small_blue_png, look_logo_png, look_logo_large_png },
	{ "paper", "Paper", bg_blue_jpg, &bg_blue_jpg_size, nav_divider_blue_png, button_bottom_blue_png,
	  button_bottom_over_blue_png, arrow_right_small_blue_png, look_logo_png, look_logo_large_png },
};

static int shownTheme = THEME_DEFAULT; // the theme on the screen

// the colour of the buttons drawn without pictures (the Sources button on the
// path line): a see-through white, so the theme's background shows through
// and gives the colour. A full colour per theme looked too strong (user's
// photo of the blue theme on the CRT)
GXColor ThemeButtonColor(bool over)
{
	return over ? (GXColor){255, 255, 255, 80} : (GXColor){255, 255, 255, 36};
}
static int appliedSetting = -1;
static int appliedBgPicture = -1; // WiiSettings.bgPicture when it was put on the screen
static char appliedSdTitle[64] = ""; // its name (theme.xml), shown in Settings
static char appliedSd[64] = "";  // WiiSettings.themeSd when it was put on the screen        // WiiSettings.theme when it was put on the screen

// another theme than the one on the screen, by chance
// The themes offered in Settings, in the order of the list (user 26/11):
// the Black Wii (the default) and its variants, then the Wii (white) and
// its. The others (Purple, Green, Red, Orange, Grey, the Graphites, Night)
// left the program: their colours stay in look.cpp. Random is not offered
static const int offeredThemes[] = {
	THEME_DEFAULT, THEME_BLACK_RED, THEME_BLACK_PURPLE, THEME_BLACK_GOLD,
	THEME_WII, THEME_WII_RED, THEME_WII_PURPLE, THEME_WII_GOLD,
	THEME_PAPER
};
#define OFFERED (int)(sizeof(offeredThemes) / sizeof(offeredThemes[0]))

bool ThemeOffered(int t)
{
	for(int i = 0; i < OFFERED; i++)
		if(offeredThemes[i] == t)
			return true;
	return false;
}

static int RandomTheme()
{
	// another of the offered themes
	int offered[THEME_COUNT], n = 0;
	for(int i = 0; i < THEME_COUNT; i++)
		if(ThemeOffered(i) && i != shownTheme)
			offered[n++] = i;
	return n > 0 ? offered[rand() % n] : THEME_DEFAULT;
}

// the theme of meta.xml ("theme=blue"), -1 if none or unknown
static int ThemeFromArgument()
{
	if(curTheme[0] == 0)
		return -1;
	if(strcmp(curTheme, "random") == 0 || isDynamic)
		return THEME_RANDOM;
	if(strcmp(curTheme, "gray") == 0) // old name of the default background
		return THEME_DEFAULT;
	if(strcmp(curTheme, "blue") == 0) // blue is the default since 26/11
		return THEME_DEFAULT;
	for(int i = 0; i < THEME_COUNT; i++)
		if(strcmp(curTheme, themes[i].id) == 0)
			return i;
	return -1;
}

// B held at the start (menu_bootscreen.cpp): the basic look this time, the
// settings untouched; until the theme is changed in the settings
static bool baseThisTime = false;
static int baseTheme;
static char baseSd[sizeof(WiiSettings.themeSd)];

void ThemeBaseThisTime()
{
	baseThisTime = true;
	baseTheme = WiiSettings.theme;
	snprintf(baseSd, sizeof(baseSd), "%s", WiiSettings.themeSd);
}

static bool BaseNow()
{
	if(baseThisTime && (WiiSettings.theme != baseTheme || strcmp(WiiSettings.themeSd, baseSd) != 0))
	{
		baseThisTime = false; // another theme chosen in the settings: that one
		printf("theme: another theme chosen, the basic look of the start is over\n");
	}
	return baseThisTime;
}

bool ThemeIsBase()
{
	return !WiiSettings.themeSd[0] && WiiSettings.theme == THEME_DEFAULT && ThemeFromArgument() < 0;
}

// the theme to show: the setting; meta.xml only while the setting is Default
static int WantedTheme()
{
	if(BaseNow())
		return THEME_DEFAULT;
	int t = WiiSettings.theme;
	if(t == THEME_DEFAULT)
	{
		int arg = ThemeFromArgument();
		if(arg >= 0)
			t = arg;
	}
	if(t == THEME_RANDOM)
		return RandomTheme();
	if(t < 0 || t >= THEME_COUNT || !ThemeOffered(t))
		return THEME_DEFAULT;
	return t;
}

/****************************************************************************
 * ApplyTheme
 *
 * Puts the wanted theme on the screen (main thread: SetupGui, after the
 * settings are loaded, leaving Settings - General; with theme=dynamic also
 * on some screen changes). The pictures are decoded into the existing
 * GuiImageData, so every theme has the same sizes.
 ***************************************************************************/
void ApplyTheme()
{
	int t = WantedTheme();
	const ThemePictures *th = &themes[t];

	SuspendGui();
	LookSetTheme(t); // new look: the theme is the colours (look.cpp)
	appliedSdTitle[0] = 0;
	if(WiiSettings.themeSd[0] && !baseThisTime && !LookSdThemeLoad(WiiSettings.themeSd, appliedSdTitle, sizeof(appliedSdTitle)))
		printf("theme: the theme of the SD \"%s\" could not be read: %s is used\n", WiiSettings.themeSd, themes[t].name);
	snprintf(appliedSd, sizeof(appliedSd), "%s", WiiSettings.themeSd);
	// WitFLIX: the picture of the app folder (fundo.jpg, or fundo.png) behind the menus
	if(WiiSettings.bgPicture && !LookBackground())
	{
		char path[1024];
		static const char *names[] = { "fundo.jpg", "fundo.png" };
		for(int i = 0; i < 2 && !LookBackground(); i++)
			if(AppFilePath(names[i], path, sizeof(path)))
				LookBackgroundUse(path);
	}
	appliedBgPicture = WiiSettings.bgPicture;
	ThemeBackgroundShow();
	TopBarFollowTheme();
	if(bg) bg->SetImage(th->bg, *th->bgSize);
	if(navDivider) navDivider->SetImage(th->navDivider, 0);
	if(btnBottom) btnBottom->SetImage(th->btnBottom, 0);
	if(btnBottomOver) btnBottomOver->SetImage(th->btnBottomOver, 0);
	if(arrowRightSmall) arrowRightSmall->SetImage(th->arrowSmall, 0);
	if(logo) logo->SetImage(th->logo, 0);
	shownTheme = t;
	appliedSetting = WiiSettings.theme;
	ResumeGui();
}

// the picture of the theme of the SD over the background colour, stretched
// to the whole screen (4:3 or 16:9), or hidden. GUI stopped (ApplyTheme)
void ThemeBackgroundShow()
{
	if(!bgPic)
		return;
	GuiImageData *d = LookBackground();
	if(!d)
	{
		bgPic->SetVisible(false);
		bgPic->SetImage((GuiImageData *)NULL);
		return;
	}
	bgPic->SetImage(d);
	// past the edges as the colour under it (LOOK_BG_OVER, menu.cpp)
	bgPic->SetScaleX((screenwidth + 2 * LOOK_BG_OVER) / (float)d->GetWidth());
	bgPic->SetScaleY((screenheight + 2 * LOOK_BG_OVER) / (float)d->GetHeight());
	bgPic->SetPosition(-LOOK_BG_OVER, -LOOK_BG_OVER);
	bgPic->SetVisible(true);
}

// the name of the theme of the SD on the screen (theme.xml), or its folder
const char *ThemeSdTitle()
{
	return appliedSdTitle[0] ? appliedSdTitle : WiiSettings.themeSd;
}

// leaving Settings - General: only if the setting changed (with Random the
// theme would change at every visit otherwise)
void ApplyThemeIfChanged()
{
	if(WiiSettings.theme != appliedSetting || WiiSettings.bgPicture != appliedBgPicture || strcmp(WiiSettings.themeSd, appliedSd) != 0)
		ApplyTheme();
}

// the large logo of the theme on the screen (screensaver)
const u8 *ThemeLogoLarge()
{
	return themes[shownTheme].logoLarge;
}

// the small logo of the theme on the screen (SetupGui creates the button)
const u8 *ThemeLogo()
{
	return themes[shownTheme].logo;
}

// the name of a theme for Settings (THEME_RANDOM: "Random")
const char *ThemeName(int t)
{
	if(t >= 0 && t < THEME_COUNT)
		return themes[t].name;
	return "Random";
}

/****************************************************************************
 * ThemeChoose (user 26/11: choosing the theme was awkward, one press for
 * the next theme, seen only leaving the page)
 *
 * A panel with every theme: the ones of the program, a line, the ones of
 * the SD. Four squares of colour show each one (background, selection,
 * ring, bottom bar); the tick is the theme in use. A puts the theme on at
 * once and the panel stays (the settings behind show it), B closes.
 ***************************************************************************/
#include "menu_choicepanel.h"

#define PICK_MAX 40 // the panel scrolls past what fits (26/11)
struct ThemePick
{
	int theme;      // THEME_* or -1: a theme of the SD
	char sd[LOOK_SDTHEME_NAME];
};

static bool PickIsOn(const ThemePick &p)
{
	if(p.theme < 0)
		return strcmp(WiiSettings.themeSd, p.sd) == 0;
	return !WiiSettings.themeSd[0] && WiiSettings.theme == p.theme;
}

static bool ThemePicked(ChoicePanel *panel, int row, void *data)
{
	ThemePick *picks = (ThemePick *)data;
	if(picks[row].theme < 0)
	{
		snprintf(WiiSettings.themeSd, sizeof(WiiSettings.themeSd), "%s", picks[row].sd);
		WiiSettings.theme = THEME_DEFAULT; // under the theme of the SD
	}
	else
	{
		WiiSettings.themeSd[0] = 0;
		WiiSettings.theme = picks[row].theme;
	}
	ApplyTheme();
	for(int i = 0; i < panel->Rows(); i++)
		panel->SetBox(i, PickIsOn(picks[i]));
	printf("theme: chosen in the list: %s\n", picks[row].theme < 0 ? picks[row].sd : themes[picks[row].theme].name);
	return true; // stays open: another one can be tried
}

void ThemeChoose()
{
	static ThemePick picks[PICK_MAX];
	static char sdNames[32][LOOK_SDTHEME_NAME];
	GXColor colours[PICK_MAX][LOOK_COLOR_COUNT];
	static char titles[PICK_MAX][64]; // the themes of the SD by their name (static: big for the stack)
	int n = 0;

	ChoicePanel panel(gettext("Theme"));
	panel.SetTitleIcon(look_area_settings_png);
	panel.SetCompact(true);
	panel.SetWidth(400); // "WiiMC Classic Orange" whole (variants of the SD, 26/11)
	panel.SetHint(gettext("A: try the theme \xc2\xb7 B: close"));

	SuspendGui(); // the colours are worked out in `look` for a moment
	for(int o = 0; o < OFFERED && n < PICK_MAX; o++)
	{
		int t = offeredThemes[o];
		picks[n].theme = t;
		picks[n].sd[0] = 0;
		LookThemeColours(t, colours[n]);
		n++;
	}
	int builtIn = n;
	int sd = LookSdThemeList(sdNames, 32);
	for(int i = 0; i < sd && n < PICK_MAX; i++)
	{
		picks[n].theme = -1;
		snprintf(picks[n].sd, sizeof(picks[n].sd), "%s", sdNames[i]);
		LookThemeColours(THEME_DEFAULT, colours[n]); // what a theme.xml does not give
		LookSdThemeColours(sdNames[i], colours[n], titles[n], sizeof(titles[n])); // listed by its name
		n++;
	}
	ResumeGui();
	if(sd > n - builtIn)
		printf("theme: %d themes of the SD, the list shows %d\n", sd, n - builtIn);

	int cursor = 0;
	for(int i = 0; i < n; i++)
	{
		bool on = PickIsOn(picks[i]);
		panel.Add(picks[i].theme < 0 ? titles[i] : gettext(themes[picks[i].theme].name), NULL,
			on ? CHOICE_BOX_ON : CHOICE_BOX_OFF, false, i == builtIn);
		GXColor sw[4] = { colours[i][0], colours[i][5], colours[i][6], colours[i][15] }; // bg, selection, ring, bottom bar
		panel.SetSwatches(i, sw, 4);
		if(on)
			cursor = i;
	}
	panel.SetCursor(cursor);
	panel.Run(screenwidth / 2 + 200, 40, ThemePicked, picks);
}

/****************************************************************************
 * WiiMC
 *
 * menu_settings_items.cpp
 * Every setting of the settings screens, and the sections they are in
 * (fix200, user's choice of sections and of what is advanced)
 *
 * A setting is three small functions: shown (optional), change (A on it)
 * and value (the text on its right), and one line in a section's table.
 * The code of each change/value is the one of the old screens
 * (menu_settings_global.cpp, menu_settings_music.cpp, MenuSettingsVideos/
 * DVD/Subtitles/OnlineMedia), moved here unchanged unless noted.
 * To move a setting to another section, move its line; to make it advanced
 * or not, change its second field.
 ***************************************************************************/

#include <gccore.h>
#include <ogcsys.h>
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <math.h>

#include "libwiigui/gui.h"
#include "menu.h"
#include "messages.h" // MessageShow, MessageAskRetry (docs/ERRORS.md)
#include "menu_internal.h"
#include "menu_settings.h"
#include "filelist.h" // the icons of the sections
#include "wiimc.h"
#include "versioncheck.h"
#include "settings.h"
#include "settings_table.h"
#include "menu_screenarea.h"
#include "menu_scrolling.h"
#include "player.h"       // Player_SetVolume, Player_SetTiled*, Player_Apply*, Player_UseMonoFont
#include "fileop.h"        // CleanupPath
#include "filebrowser.h"   // IsOnlineMediaPath
#include "musicplaylist.h" // MusicShuffleSwitch, MusicRepeatSwitch
#include "menu_nonstop.h"   // Non-stop music
#include "mylists.h"       // MyListsFolder
#include "settings_levels.h" // the choices made of more settings
#include "menu_choicepanel.h"
#include "look/look.h"       // LOOK_SAFE_RIGHT
#include "video.h"           // Video576pOn
#include "menu_calibrate.h"   // Calibrate the TV
#include "look/look_sdthemes.h" // the themes of the SD
#include "utils/gettext.h"
#include "utils/tls.h"         // tls_check_certs
#include "appfiles.h" // AppFilePath: the files in the app folder

#define V(...) snprintf(out, len, __VA_ARGS__)
// a section title in a table (user 28/11: the lists in sections, as Network):
// no change function; the title goes over the next setting shown
#define SECTION(t) { t, false, NULL, NULL, NULL, NULL }

// next value of a list of choices (the first one after the last)
static int NextOf(const int *list, int n, int current)
{
	for(int i = 0; i < n; i++)
		if(list[i] == current)
			return list[(i + 1) % n];
	return list[0];
}

// ---------------------------------------------------------------------------
// General
// ---------------------------------------------------------------------------

static void LanguageChange()
{
	// languages with a complete translation, in menu order
	switch (WiiSettings.language) {
		case LANG_ENGLISH:   WiiSettings.language = LANG_SPANISH; break;
		case LANG_SPANISH:   WiiSettings.language = LANG_FRENCH; break;
		case LANG_FRENCH:    WiiSettings.language = LANG_GERMAN; break;
		case LANG_GERMAN:    WiiSettings.language = LANG_ITALIAN; break;
		case LANG_ITALIAN:   WiiSettings.language = LANG_PORTUGUESE; break;
		case LANG_PORTUGUESE: WiiSettings.language = LANG_BRAZILIAN_PORTUGUESE; break;
		case LANG_BRAZILIAN_PORTUGUESE: WiiSettings.language = LANG_RUSSIAN; break;
		// the Cyrillic ones need cyr.ttf (loaded by menu_fonts.cpp)
		case LANG_RUSSIAN:   WiiSettings.language = LANG_UKRAINIAN; break;
		case LANG_UKRAINIAN: WiiSettings.language = LANG_BULGARIAN; break;
		case LANG_BULGARIAN: WiiSettings.language = LANG_JAPANESE; break;
		// Korean needs ko.ttf, once downloaded from wiimc.org (offline),
		// and its translation is incomplete
		default:             WiiSettings.language = LANG_ENGLISH; break;
	}
}
static void LanguageValue(char *out, int len)
{
	// the names in their own language (ISO-8859-1 bytes, as before)
	switch(WiiSettings.language)
	{
		case LANG_ENGLISH:              V("English"); break;
		case LANG_GERMAN:               V("Deutsch"); break;
		case LANG_FRENCH:               V("Fran\xe7" "ais"); break;
		case LANG_PORTUGUESE:           V("Portugu\xea" "s"); break;
		case LANG_BRAZILIAN_PORTUGUESE: V("Portugu\xea" "s (Brasil)"); break;
		case LANG_JAPANESE:             V("Japanese (Nihongo)"); break; // jp.lang shows it in Japanese
		case LANG_SPANISH:              V("Espa\xf1" "ol"); break;
		case LANG_ITALIAN:              V("Italiano"); break;
		// UTF-8 bytes (decoded as UTF-8 when valid; needs cyr.ttf)
		case LANG_RUSSIAN:              V("\xd0\xa0\xd1\x83\xd1\x81\xd1\x81\xd0\xba\xd0\xb8\xd0\xb9"); break;
		case LANG_UKRAINIAN:            V("\xd0\xa3\xd0\xba\xd1\x80\xd0\xb0\xd1\x97\xd0\xbd\xd1\x81\xd1\x8c\xd0\xba\xd0\xb0"); break;
		case LANG_BULGARIAN:            V("\xd0\x91\xd1\x8a\xd0\xbb\xd0\xb3\xd0\xb0\xd1\x80\xd1\x81\xd0\xba\xd0\xb8"); break;
		default:                        out[0] = 0; break;
	}
}

static void StartAreaChange()
{
	WiiSettings.startArea++;
	if(WiiSettings.startArea > MENU_BROWSE_ONLINEMEDIA)
		WiiSettings.startArea = MENU_BROWSE_VIDEOS;
	if(WiiSettings.startArea == MENU_DVD && WiiSettings.dvdDisabled)
		WiiSettings.startArea++;
}
// the network with WiiMC+ or only when a network source is opened: its start
// keeps the USB drive unreadable (about 40 s with no network), offline users
// would wait at every start (the user, 18/11)
static void NetworkStartChange() { SettingNext("networkStart"); }
static void NetworkStartValue(char *out, int len) { V("%s", WiiSettings.networkStart ? "When Needed" : "At Start"); }

static void StartAreaValue(char *out, int len)
{
	switch(WiiSettings.startArea)
	{
		case MENU_BROWSE_VIDEOS:      V("Videos"); break;
		case MENU_BROWSE_MUSIC:       V("Music"); break;
		case MENU_DVD:                V("DVD"); break;
		case MENU_BROWSE_ONLINEMEDIA: V("Online Media"); break;
		default:                      out[0] = 0; break;
	}
}

// fix245: Default, Blue, Green, Red, Orange, Grey, Random (menu_themes.cpp)
// new look: then the themes of the SD (temi/<folder>/tema.xml), A-Z, and
// back to Default (look_sdthemes.cpp)
// the list of the themes (menu_themes.cpp, user 26/11): it was one press
// for the next theme, seen only leaving the page
static void ThemeChange()
{
	ThemeChoose();
}
static void ThemeValue(char *out, int len)
{
	if(WiiSettings.themeSd[0])
		V("%s", ThemeSdTitle()); // its name in theme.xml (or the folder's)
	else
		V("%s", ThemeName(WiiSettings.theme));
}

static void RumbleChange() { WiiSettings.rumble ^= 1; }
static void RumbleValue(char *out, int len) { V("%s", WiiSettings.rumble ? "On" : "Off"); }

// the pointer (pointer.cpp, gui_filebrowser.cpp, gui_optionbrowser.cpp)
static void StableClickChange() { WiiSettings.pointerStableClick ^= 1; }
static void StableClickValue(char *out, int len) { V("%s", WiiSettings.pointerStableClick ? "On" : "Off"); }
static void StickyRowsChange() { WiiSettings.pointerStickyRows ^= 1; }
static void StickyRowsValue(char *out, int len) { V("%s", WiiSettings.pointerStickyRows ? "On" : "Off"); }
// fix322: four heights to choose from, the text grows with the row
static void RowSizeChange() { WiiSettings.listRowSize = (WiiSettings.listRowSize + 1) % 4; }
static void RowSizeValue(char *out, int len)
{
	static const char *names[] = { "Small", "Normal", "Large", "Extra Large" };
	V("%s", names[WiiSettings.listRowSize & 3]);
}
// the rows of the lists (user 01/12, after a WiiMC-SS user on GBAtemp: "MC+
// shows less of each file name"): Normal (48, text 20: the new look, made
// for CRT TVs and the pointer) or Compact (32, text 18: as WiiMC-SS)
// Rows: Compact (0), Medium (2, between the two: user 01/12), Normal (1)
static void RowHeightChange()
{
	int s = WiiSettings.listRowSize;
	WiiSettings.listRowSize = s == 0 ? 2 : s == 2 ? 1 : 0;
}
static void RowHeightValue(char *out, int len)
{
	int s = WiiSettings.listRowSize;
	V("%s", s == 0 ? "Compact" : s == 2 ? "Medium" : "Normal");
}
static void SteadyChange() { WiiSettings.pointerSteady = (WiiSettings.pointerSteady + 1) % (POINTER_STEADY_STRONG + 1); }
static void SteadyValue(char *out, int len)
{
	static const char *names[] = { "Off", "Light", "Strong" };
	V("%s", names[WiiSettings.pointerSteady]);
}

static void RemotePowerChange() // fix188, user's choice
{
	WiiSettings.remotePower = (WiiSettings.remotePower == REMOTE_POWER_EXIT) ?
		REMOTE_POWER_REMOTE : REMOTE_POWER_EXIT;
}
static void RemotePowerValue(char *out, int len)
{
	V("%s", WiiSettings.remotePower == REMOTE_POWER_REMOTE ? "Turns Off the Remote" : "Closes WiiMC");
}

static void SleepTimerChange()
{
	ResetSleepTimer();
	WiiSettings.sleepTimer += 30;
	if(WiiSettings.sleepTimer > 180)
		WiiSettings.sleepTimer = 0;
}
static void SleepTimerValue(char *out, int len)
{
	if(WiiSettings.sleepTimer > 0)
		V("%d %s", WiiSettings.sleepTimer, gettext("min"));
	else
		V("Switched Off"); // a choice of more values: a word, not the No pill (the drafts)
}

static void DiagnosticsChange()
{
	// each level adds to the previous one:
	// 1 logs, 2 + video stats panel, 3 + memory/cache/network and
	// detailed messages, 4 + heap check (slower). 5 (settings.xml
	// only, from the original code: remote 1 without pointer) and
	// anything else go back to Off
	WiiSettings.debug = (WiiSettings.debug >= 0 && WiiSettings.debug < 4) ? WiiSettings.debug + 1 : 0;
}
static void DiagnosticsValue(char *out, int len)
{
	switch(WiiSettings.debug)
	{
		case 0:  V("Off"); break;
		case 1:  V("Logs"); break;
		case 2:  V("Logs + Video Stats"); break;
		case 3:  V("Logs + Full Panel"); break;
		case 4:  V("Full (slower)"); break;
		default: V("%d", WiiSettings.debug); break;
	}
}

static void ExitActionChange()
{
	WiiSettings.exitAction++;
	if(WiiSettings.exitAction > EXIT_LOADER)
		WiiSettings.exitAction = 0;
}
static void ExitActionValue(char *out, int len)
{
	switch(WiiSettings.exitAction)
	{
		case EXIT_AUTO:     V("Auto"); break;
		case EXIT_WIIMENU:  V("Return to Wii Menu"); break;
		case EXIT_POWEROFF: V("Power Off Wii"); break;
		case EXIT_LOADER:   V("Return to Loader"); break;
		default:            out[0] = 0; break;
	}
}

static void InactivityChange()
{
	WiiSettings.inactivityShutdown++;
	if(WiiSettings.inactivityShutdown > 8)
		WiiSettings.inactivityShutdown = 0;
}
static void InactivityValue(char *out, int len)
{
	if(WiiSettings.inactivityShutdown > 0)
		V("%d %s", WiiSettings.inactivityShutdown, gettext("hours"));
	else
		V("Off");
}

static void ExtensionsChange() { WiiSettings.hideExtensions ^= 1; }
static void ExtensionsValue(char *out, int len) { V("%s", WiiSettings.hideExtensions ? "Hide" : "Show"); }

static void BrowserFoldersChange() { WiiSettings.lockFolders ^= 1; }
static void BrowserFoldersValue(char *out, int len) { V("%s", WiiSettings.lockFolders ? "Static" : "Use Last Browsed"); }

// fix320: a section of its own, the pointer settings are many and grow
// ---------------------------------------------------------------------------
// Choices made of more settings (settings_levels.h), in a panel (the drafts
// P3b, 9-Scelta): a row per level with what it does, the one in use ticked
// ---------------------------------------------------------------------------

static bool LevelPicked(ChoicePanel *, int, void *) { return false; } // the panel closes

// the panel near the right edge, under the path line (as Non-stop radio);
// the level chosen, or cur with B
static int LevelPanel(const char *title, const char *const *rows, int n, int cur, const char *hint = NULL)
{
	ChoicePanel p(title);
	p.SetTitleIcon(look_area_settings_png);
	if(hint)
		p.SetHint(hint);
	p.SetWidth(LOOK_SAFE_RIGHT - LOOK_SAFE_LEFT); // the widest a window may be (LOOK_SAFE_*)
	for(int i = 0; i < n; i++)
		p.Add(rows[i], NULL, i == cur ? CHOICE_BOX_ON : CHOICE_BOX_OFF);
	p.SetCursor(cur);
	int got = p.Run(LOOK_SAFE_RIGHT, 100, LevelPicked, NULL);
	// the A that chose is still down: let go first (else the row of the
	// settings under the panel took it as a click: as Non-stop radio)
	for(int i = 0; i < 5000 && !guiShutdown; i++)
	{
		WPADData *wp = userInput[0].wpad;
		bool down = (wp && (wp->btns_h & (WPAD_BUTTON_A | WPAD_CLASSIC_BUTTON_A))) ||
			(userInput[0].pad.btns_h & PAD_BUTTON_A);
		if(!down)
			break;
		usleep(200);
	}
	return got >= 0 && got < n ? got : cur;
}

static const char *const stabilityNames[] = { "Free", "Normal", "Stable", "Very Stable" };
static void StabilityChange()
{
	static const char *const rows[] = { "Free: no help", "Normal: less shaking, the click does not slip",
		"Stable: also keeps the pointer on the row", "Very Stable: shaking filtered out more" };
	int l = LevelPanel(gettext("Pointer Stability"), rows, STABILITY_LEVELS, PointerStabilityGet());
	PointerStabilitySet(l);
	printf("settings: pointer stability %s\n", stabilityNames[l]);
}
static void StabilityValue(char *out, int len) { V("%s", stabilityNames[PointerStabilityGet()]); }

static const char *const smoothNames[] = { "Best Quality", "Normal", "Smoothest" };
static void VideoSmoothChange()
{
	static const char *const rows[] = { "Best Quality: every frame",
		"Normal: frames skipped only when needed", "Smoothest: less detail, smoother" };
	int l = LevelPanel(gettext("Heavy Video Smoothness"), rows, SMOOTH_LEVELS, VideoSmoothGet());
	VideoSmoothSet(l);
	printf("settings: video smoothness %s\n", smoothNames[l]);
}
static void VideoSmoothValue(char *out, int len) { V("%s", smoothNames[VideoSmoothGet()]); }

static const char *const channelNames[] = { "Quality", "Smoothness" };
static void ChannelSmoothChange()
{
	static const char *const rows[] = { "Quality: frames skipped only when needed",
		"Smoothness: less detail, smoother" };
	int l = LevelPanel(gettext("Channel Smoothness"), rows, CHANNEL_LEVELS, ChannelSmoothGet());
	ChannelSmoothSet(l);
	printf("settings: channel smoothness %s\n", channelNames[l]);
}
static void ChannelSmoothValue(char *out, int len) { V("%s", channelNames[ChannelSmoothGet()]); }

// the buffers in words, the seconds in brackets (user 27/11): the place of
// the value in its list gives the word
static void BufferWords(char *out, int len, int secs, const int *list, int n)
{
	static const char *const five[] = { "Short", "Normal", "Long", "Very Long", "Longest" };
	static const char *const four[] = { "Short", "Normal", "Long", "Longest" };
	int i = 0;
	while(i < n - 1 && list[i] != secs)
		i++;
	snprintf(out, len, "%s (%d s)", gettext(n == 4 ? four[i] : five[i]), secs);
}

static const SettingItem pointerItems[] = {
	SECTION("Pointer"),
	{ "Pointer Stability",   false, NULL, StabilityChange,      StabilityValue, "Less shaking and a click that does not slip" },
	SECTION("Lists"),
	{ "Click on the Scroll Bar", false, NULL, ScrollClickChange,    ScrollClickValue, "Where a click on the bar takes you." },
	{ "Up/Down Held",        false, NULL, ScrollRepeatChange,   ScrollRepeatValue, "How the list scrolls." },
	SECTION("Wii Remote"),
	{ "Remote Rumble",       false, NULL, RumbleChange,         RumbleValue, "When the pointer goes over the buttons." },
	{ "Power Button",        false, NULL, RemotePowerChange,    RemotePowerValue, "What the Power button of the remote does" },
};

static void AboutChange()
{
	char text[400];
	int n = snprintf(text, sizeof(text), gettext("WitFLIX %s"), APPVERSION);
	n += snprintf(text + n, sizeof(text) - n, "\n%s", gettext("By gugasmhm"));
	n += snprintf(text + n, sizeof(text) - n, "\n%s", gettext("Based on WiiMC+ by Passha64 and WiiMC by Tantric."));
	n += snprintf(text + n, sizeof(text) - n, "\n%s", gettext("Free software under the GNU GPL v3."));
	snprintf(text + n, sizeof(text) - n, "\n%s", "github.com/gugasmhm/WiiMC_WitFLIX");
	WindowPrompt("About", text, "OK", NULL);
}
static void AboutValue(char *out, int len) { V("%s", APPVERSION); }

static void UpdateNowChange() { VersionCheckNow(); }
static void UpdateNowValue(char *out, int len) { V("%s", ""); }
static void UpdateCheckChange() { WiiSettings.updateCheck ^= 1; }
static void UpdateCheckValue(char *out, int len) { V("%s", WiiSettings.updateCheck ? "On" : "Off"); }

static const SettingItem generalItems[] = {
	SECTION("Language and start"),
	{ "Language",            false, NULL, LanguageChange,       LanguageValue, "The language of the menus and messages." },
	{ "Check for Updates",   false, NULL, UpdateCheckChange,    UpdateCheckValue, "Tells when a newer version is on GitHub." },
	SECTION("Turning off"),
	{ "Turn-off Timer",      false, NULL, SleepTimerChange,     SleepTimerValue, "Turns the Wii off after a while." },
	{ "Inactivity Shutdown", false, NULL, InactivityChange,     InactivityValue, "If you touch nothing." },
	{ "Action on Exit",      false, NULL, ExitActionChange,     ExitActionValue, "What Home > Exit does." },
	SECTION("About"),
	{ "About",               false, NULL, AboutChange,          AboutValue, "Version, credits and the project page." },
	{ "Check for Updates Now", false, NULL, UpdateNowChange,   UpdateNowValue, "Looks on GitHub for a newer version and says the result." },
	SECTION("Problems"),
	{ "Diagnostics",         false, NULL, DiagnosticsChange,    DiagnosticsValue, "Saves what happens, to send if something goes wrong." }, // user's choice: normal (to send logs)
};

// Look (user 27/11: the theme and how the lists look, in a page of their own)
static void BgPictureChange() { WiiSettings.bgPicture ^= 1; }
static void BgPictureValue(char *out, int len) { V("%s", WiiSettings.bgPicture ? "On" : "Off"); }

static const SettingItem lookItems[] = {
	SECTION("Screen"),
	{ "Background Picture",  false, NULL, BgPictureChange,      BgPictureValue, "The picture fundo.jpg of the app folder behind the menus." },
	{ "Zoom of the Interface", false, NULL, ScreenAreaZoomChange, ScreenAreaZoomValue, "Texts and buttons bigger or smaller." },
	SECTION("Lists"),
	{ "Rows",                false, NULL, RowHeightChange,      RowHeightValue, "Compact: more files and more of each name, as in WiiMC (lists of files)." },
	{ "Scroll Bar",          false, NULL, ScrollStyleChange,    ScrollStyleValue, "Always with its track: you see how far it goes." },
	{ "File Extensions",     false, NULL, ExtensionsChange,     ExtensionsValue, "Film.mkv or just Film." },
};

// leaving General: the language and the theme chosen, the sleep timer from now
static void GeneralLeave()
{
	ChangeLanguage();
	SetSleepTimer();
}

// leaving Look: the theme chosen
static void LookLeave()
{
	ApplyThemeIfChanged();
}

// ---------------------------------------------------------------------------
// Screen
// ---------------------------------------------------------------------------


static bool Is43TV() { return CONF_GetAspectRatio() != CONF_ASPECT_16_9; } // with a 16:9 TV it does nothing
static void FillNarrowChange() { WiiSettings.fillNarrow43 ^= 1; }
static void FillNarrowValue(char *out, int len) { V("%s", WiiSettings.fillNarrow43 ? "Fill" : "Whole"); }
static void VideoFullChange()
{
	WiiSettings.videoFull ^= 1;
	Player_ApplyFullScreen();
}
static void VideoFullValue(char *out, int len) { V("%s", WiiSettings.videoFull ? "Crop Sides" : "Black Bars"); }

static void ScreensaverDelayChange()
{
	static const int ssDelay[] = { 120, 300, 600, 900, 1800, 3600 };
	WiiSettings.screensaverDelay = NextOf(ssDelay, sizeof(ssDelay)/sizeof(int), WiiSettings.screensaverDelay);
}
static void ScreensaverDelayValue(char *out, int len) { V("%d %s", (int)(WiiSettings.screensaverDelay/60), gettext("min")); }

static void BurnInChange() { WiiSettings.screenDim ^= 1; }
static void BurnInValue(char *out, int len) { V("%s", WiiSettings.screenDim ? "On" : "Off"); }

bool Force576pShown() { return VIDEO_HaveComponentCable() && !hide576p; }
// "European Videos at 576p" (user 28/11, bozza 11-Scelta576): Off, During
// Videos Only (force576p 2: the Videos area and DVDs, playback.cpp
// Video576pApply), Always (1, as before). A TV that does not accept it shows
// nothing: a test that goes back by itself after 10 s
static const char *const v576Names[] = { "Switched Off", "During Videos Only", "Always" };
static int V576Level() { return WiiSettings.force576p == 1 ? 2 : WiiSettings.force576p == 2 ? 1 : 0; }
// the panel, the test and the message: menu_calibrate.cpp (Choose576p)
static void Force576pChange() { Choose576p(); }
static void Force576pValue(char *out, int len) { V("%s", v576Names[V576Level()]); }

/****************************************************************************
 * The manual settings of the picture and the sound (user 01/12, after a CRT
 * user on GBAtemp): Calibrate the TV sets them, and they can be changed by
 * hand, each in the section where it is looked for. A choice made by hand
 * stays until the calibration is done again
 ***************************************************************************/
// Double Strike (240p): the picture of the old consoles; not with 576p on
static bool DoubleStrikeShown() { return !hide240p && WiiSettings.force576p == 0; }
// the picture changes through ScreenChange (menu_calibrate.cpp): with the
// menu drawing at the same time the Wii froze (user 01/12)
static void DoubleStrikeApply()
{
	if(WiiSettings.doubleStrike) SetDoubleStrike(); else SetDoubleStrikeOff();
	if(WiiSettings.viWidth) SetVIscale(); else SetVIscaleback();
	if(!WiiSettings.night) { if(WiiSettings.videoDf) SetDf(); else SetDfOff(); }
}
static void DoubleStrikeChange()
{
	WiiSettings.doubleStrike ^= 1;
	ScreenChange(DoubleStrikeApply);
}
static void DoubleStrikeValue(char *out, int len) { V("%s", WiiSettings.doubleStrike ? "On" : "Off"); }

// Deflicker: Darker Screen keeps its own filter (the choice is kept, used
// when Darker Screen is off)
static void DeflickerApply() { if(WiiSettings.videoDf) SetDf(); else SetDfOff(); }
static void DeflickerChange()
{
	WiiSettings.videoDf ^= 1;
	if(!WiiSettings.night) ScreenChange(DeflickerApply); // with Darker Screen: used when it is turned off
}
static void DeflickerValue(char *out, int len) { V("%s", WiiSettings.videoDf ? "On" : "Off"); }

// the width of the picture: 640 as the Wii, or 720 (as wide as the signal)
static void PictureWidthApply() { if(WiiSettings.viWidth) SetVIscale(); else SetVIscaleback(); }
static void PictureWidthChange()
{
	WiiSettings.viWidth ^= 1;
	ScreenChange(PictureWidthApply);
}
static void PictureWidthValue(char *out, int len) { V("%s", WiiSettings.viWidth ? "720" : "640"); }

// Visible Area: the window of menu_screenarea.cpp (fix346, the one the user
// confirmed); the videos follow the area (fix347), so no zoom or position of
// the videos here (user 01/12)
static void ScreenEdgesChange() { ScreenAreaWindow(); }

// the videos wider than 670 drawn with more pixels (tiles): Off, On, Automatic
static void SharperHdChange()
{
	WiiSettings.tiledRender = (WiiSettings.tiledRender + 1) % 3;
	if(WiiSettings.tiledRender == 1) Player_SetTiledRender();
	else if(WiiSettings.tiledRender == 2) Player_SetTiledAuto();
	else Player_SetTiledOff();
}
static void SharperHdValue(char *out, int len)
{
	static const char *const n[] = { "Off", "On", "Automatic" };
	V("%s", n[WiiSettings.tiledRender % 3]);
}

// the delay of the sound, in seconds (- : the sound earlier)
static void SoundDelayChange()
{
	char delay[8];
	snprintf(delay, sizeof(delay), "%.2f", WiiSettings.audioDelay);
	if(OnScreenKeypad(delay, 7, true))
	{
		float d = delay[0] ? atof(delay) : 0;
		if(d < -2) d = -2;
		if(d > 2) d = 2;
		WiiSettings.audioDelay = d;
	}
}
static void SoundDelayValue(char *out, int len) { snprintf(out, len, "%.2f %s", WiiSettings.audioDelay, gettext("sec")); }

// the interlaced videos (DVDs above all), only with 480p: as they are, the
// TV, or softened
static bool InterlacedShown() { return CONF_GetProgressiveScan() > 0 && VIDEO_HaveComponentCable(); }
static void InterlacedChange() { WiiSettings.interlaceHandle = (WiiSettings.interlaceHandle + 1) % 3; }
static void InterlacedValue(char *out, int len)
{
	static const char *const n[] = { "As They Are", "The TV", "Softened" };
	V("%s", n[WiiSettings.interlaceHandle % 3]);
}

static void CalibrateValue(char *out, int len)
{
	switch(CalibrationState())
	{
		case CAL_DONE:    V("Calibrated"); break;
		case CAL_CHANGED: V("Redo: the Wii changed"); break;
		default:          V("Not done"); break;
	}
}

static void NightChange()
{
	WiiSettings.night ^= 1;
	if (WiiSettings.night == 1) {
		nightfade_cb(); // the deflicker is off while it is on, and comes back after (video.cpp)
	} else
		nofade_cb();
}
static void NightValue(char *out, int len) { V("%s", WiiSettings.night ? "On" : "Off"); }

static const SettingItem screenItems[] = {
	// user 28/11 (bozza 10-Schermo): the Calibration sets Visible Area, the
	// zoom and position of the videos, Enhanced Resolution, Double Strike,
	// Deflicker, VI width, Interlacing and Audio Delay (menu_calibrate.cpp)
	SECTION("The TV"),
	{ "Calibrate the TV",         false, NULL,              CalibrateTV,            CalibrateValue, "TV, sound and edges of the screen." },
	{ "European Videos at 576p",  false, Force576pShown,    Force576pChange,        Force576pValue, "Without jerks, if the TV accepts it. Component cable only." },
	{ "Double Strike (240p)",     false, DoubleStrikeShown, DoubleStrikeChange,     DoubleStrikeValue, "The picture of the old consoles: sharper on tube TVs." },
	{ "16:9 Video on 4:3 TV",     false, Is43TV,            VideoFullChange,        VideoFullValue, "A wide video on a 4:3 TV: with bands, or the whole screen." },
	{ "Narrow Videos on 4:3 TV",  false, Is43TV,            FillNarrowChange,       FillNarrowValue, "Bands at the sides: Fill makes every video as wide as the screen." },
	SECTION("Picture"),
	{ "Deflicker",                false, NULL,              DeflickerChange,        DeflickerValue, "Less flicker of thin lines on tube TVs; a little softer." },
	{ "Picture Width",            false, NULL,              PictureWidthChange,     PictureWidthValue, "720: as wide as the signal, no black edges on flat TVs." },
	{ "Visible Area",             false, NULL,              ScreenEdgesChange,      ScreenAreaValue, "Move the edges so that the whole menu is on the screen." },
	SECTION("In the evening"),
	{ "Darker Screen",            false, NULL,              NightChange,            NightValue, "Menus and videos darker, to watch in the evening." },
};

// ---------------------------------------------------------------------------
// Videos
// ---------------------------------------------------------------------------

static void AudioLanguageChange() { LanguageWindow(WiiSettings.audioLanguage); }
static void AudioLanguageValue(char *out, int len) { V("%s", languages[GetLangIndex(WiiSettings.audioLanguage)].language); }

static void AutoResumeChange() { WiiSettings.autoResume ^= 1; }
static void AutoResumeValue(char *out, int len) { V("%s", WiiSettings.autoResume ? "On" : "Off"); }

static void AutoPlayChange()
{
	WiiSettings.autoPlayNextVideo++;
	if (WiiSettings.autoPlayNextVideo > AUTOPLAY_CONTINUOUS)
		WiiSettings.autoPlayNextVideo = AUTOPLAY_OFF;
}
static void AutoPlayValue(char *out, int len)
{
	switch(WiiSettings.autoPlayNextVideo)
	{
		case AUTOPLAY_OFF:        V("Switched Off"); break;
		case AUTOPLAY_ON:         V("Through"); break;
		case AUTOPLAY_SHUFFLE:    V("Shuffle"); break;
		case AUTOPLAY_LOOP:       V("Loop"); break;
		case AUTOPLAY_CONTINUOUS: V("Continuous"); break;
		default:                  out[0] = 0; break;
	}
}

static const int skipTimes[] = { 5, 10, 15, 30, 60, 120, 300, 600, 1200 };
#define SKIP_TIMES (int)(sizeof(skipTimes)/sizeof(int))
static void SkipBackChange() { WiiSettings.skipBackward = NextOf(skipTimes, SKIP_TIMES, WiiSettings.skipBackward); }
static void SkipBackValue(char *out, int len) { V("%d %s", WiiSettings.skipBackward, gettext("sec")); }
static void SkipFwdChange() { WiiSettings.skipForward = NextOf(skipTimes, SKIP_TIMES, WiiSettings.skipForward); }
static void SkipFwdValue(char *out, int len) { V("%d %s", WiiSettings.skipForward, gettext("sec")); }

static void FrameDropChange()
{
	WiiSettings.frameDropping++;
	if (WiiSettings.frameDropping > 2)
		WiiSettings.frameDropping = 0;
}
static void FrameDropValue(char *out, int len)
{
	switch(WiiSettings.frameDropping)
	{
		case FRAMEDROPPING_AUTO:     V("Auto"); break;
		case FRAMEDROPPING_ALWAYS:   V("Always"); break;
		case FRAMEDROPPING_DISABLED: V("Disabled"); break;
		default:                     out[0] = 0; break;
	}
}

static void AspectChange()
{
	if(WiiSettings.aspectRatio > 2.34)
		WiiSettings.aspectRatio = -2;
	else if(WiiSettings.aspectRatio > 1.84)
		WiiSettings.aspectRatio = 2.35;
	else if(WiiSettings.aspectRatio > 1.77)
		WiiSettings.aspectRatio = 1.85;
	else if(WiiSettings.aspectRatio > 1.32)
		WiiSettings.aspectRatio = 1.7778;
	else if(WiiSettings.aspectRatio > -2.01)
		WiiSettings.aspectRatio = 1.3333;
	else
		WiiSettings.aspectRatio = -2;
}
static void AspectValue(char *out, int len)
{
	if(WiiSettings.aspectRatio > 2.34)      V("Force 2.35:1");
	else if(WiiSettings.aspectRatio > 1.84) V("Force 1.85:1");
	else if(WiiSettings.aspectRatio > 1.77) V("Force 16:9");
	else if(WiiSettings.aspectRatio > 1.32) V("Force 4:3");
	else                                    V("None (Auto)");
}

static void DeblockChange() { WiiSettings.skipLoop ^= 1; }
static void DeblockValue(char *out, int len) { V("%s", WiiSettings.skipLoop ? "On" : "Off"); }

static void NormalizerChange()
{
	WiiSettings.audioNorm += 1;
	if (WiiSettings.audioNorm > 2)
		WiiSettings.audioNorm = 0;
	Player_ApplyVolumeNorm();
	/* Only clear filters if they are enabled. */
	if (WiiSettings.audioNorm == 0)
		Player_VolumeNormOff();
}
static void NormalizerValue(char *out, int len) { V("%d%%", WiiSettings.audioNorm); }

// reserves in seconds (docs/NETWORK.md); their values: the settings table
static void VideoCacheChange() { SettingNext("videoReserve"); }
static void VideoCacheValue(char *out, int len) { static const int l[] = { 2, 5, 10, 20, 30 }; BufferWords(out, len, WiiSettings.videoReserve, l, 5); }

static void VideosFolderChange()
{
	OnScreenKeyboard(WiiSettings.videosFolder, MAXPATHLEN);
	CleanupPath(WiiSettings.videosFolder);
}
static void VideosFolderValue(char *out, int len) { V("%s", WiiSettings.videosFolder[0] ? WiiSettings.videosFolder : gettext("Not set")); }

static void HeavyWarningChange() { WiiSettings.heavyWarning ^= 1; }
static void HeavyWarningValue(char *out, int len) { V("%s", WiiSettings.heavyWarning ? "On" : "Off"); }

static const SettingItem videoItems[] = {
	SECTION("Language and resume"),
	{ "Language of the Audio",   false, NULL, AudioLanguageChange, AudioLanguageValue, "If the video has more than one." },
	{ "Resume Where You Were",   false, NULL, AutoResumeChange,    AutoResumeValue, "Remembers the spot of every video." },
	{ "Next Video",              false, NULL, AutoPlayChange,      AutoPlayValue, "When a video ends." },
	SECTION("Picture and sound"),
	{ "Heavy Video Smoothness",  false, NULL, VideoSmoothChange,   VideoSmoothValue, "If a video jerks, it takes away detail." },
	{ "Sharper HD Videos",       false, NULL, SharperHdChange,     SharperHdValue, "Wide videos with more pixels. Automatic: only those." },
	{ "Even Volume",             false, NULL, NormalizerChange,    NormalizerValue, "Raises low voices, lowers the bangs." },
	{ "Sound Delay",             false, NULL, SoundDelayChange,    SoundDelayValue, "If the voices come before or after the lips." },
	SECTION("Buttons"),
	{ "Jump Back",               false, NULL, SkipBackChange,      SkipBackValue, "How far back the button goes" },
	{ "Jump Forward",            false, NULL, SkipFwdChange,       SkipFwdValue, "How far forward the button goes" },
	SECTION("Videos from the network"),
	{ "Heavy Video Warning",     false, NULL, HeavyWarningChange,  HeavyWarningValue, "The screen saying a video is too heavy." },
	{ "Wait Before Playing",     false, NULL, VideoCacheChange,    VideoCacheValue, "Longer: it starts later, stops less." }, // was "Cache Fill"
};

// ---------------------------------------------------------------------------
// Music
// ---------------------------------------------------------------------------

// the two switches of the music player (user 25/11), also here
static void ShuffleChange() { MusicShuffleSwitch(); }
static void ShuffleValue(char *out, int len) { V("%s", WiiSettings.musicShuffle ? "On" : "Off"); }
// Non-stop music (menu_nonstop.cpp, user 25/11)
static void NonStopChange() { NonStopSwitch(); }
static void NonStopValue(char *out, int len) { V("%s", WiiSettings.nonStop ? "On" : "Off"); }
static void NonStopRadioChange() { NonStopChooseRadio(); }
static void NonStopRadioValue(char *out, int len)
{
	if(WiiSettings.nonStopName[0])
		snprintf(out, len, "%s", WiiSettings.nonStopName); // a name: not translated
	else
		V("No radio");
}
static void RepeatChange() { MusicRepeatSwitch(); }
static void RepeatValue(char *out, int len)
{
	switch(WiiSettings.musicRepeat)
	{
		case REPEAT_ALL: V("The Whole Queue"); break;
		case REPEAT_ONE: V("One Song"); break;
		default:         V("Switched Off"); break;
	}
}

static void SongNamesChange() // file name or title from the tags (browser/songtitles.cpp)
{
	WiiSettings.songNames = (WiiSettings.songNames == SONG_NAMES_FILE) ? SONG_NAMES_TITLE : SONG_NAMES_FILE;
}
static void SongNamesValue(char *out, int len) { V("%s", WiiSettings.songNames == SONG_NAMES_TITLE ? "Song Title" : "File Name"); }

static void VolumeChange()
{
	WiiSettings.volume += 10;
	if(WiiSettings.volume > 100)
		WiiSettings.volume = 0;
	Player_SetVolume(WiiSettings.volume);
}
static void VolumeValue(char *out, int len) { V("%d%%", WiiSettings.volume); }

// how many times a game song starts again from its loop point: None, 1, 2
// or 3 times (user 27/11; it was a number to type, 0000-9999)
static void LoopsChange() { WiiSettings.nativeLoops = WiiSettings.nativeLoops >= 3 ? 0 : WiiSettings.nativeLoops + 1; }
static void LoopsValue(char *out, int len)
{
	if(WiiSettings.nativeLoops <= 0)      V("No repeats");
	else if(WiiSettings.nativeLoops == 1) V("1 time");
	else                                  V(gettext("%d times"), WiiSettings.nativeLoops);
}

static void MusicFolderChange()
{
	OnScreenKeyboard(WiiSettings.musicFolder, MAXPATHLEN);
	CleanupPath(WiiSettings.musicFolder);
}
static void MusicFolderValue(char *out, int len) { V("%s", WiiSettings.musicFolder[0] ? WiiSettings.musicFolder : gettext("Not set")); }

static void ArtworkChange(); // Artwork section, below (the viewer is in Music now)
static void ArtworkValue(char *out, int len);
static const SettingItem musicItems[] = {
	SECTION("Order"),
	{ "Shuffle",        false, NULL, ShuffleChange,     ShuffleValue, "The queue in a random order." },
	{ "Repeat",         false, NULL, RepeatChange,      RepeatValue, "The whole queue or one song." },
	SECTION("When the queue ends"),
	{ "Music Without a Break", false, NULL, NonStopChange,     NonStopValue, "It goes on with more music." },
	{ "Radio Without a Break", false, NULL, NonStopRadioChange, NonStopRadioValue, "A radio starts." },
	SECTION("Listening"),
	{ "Volume",         false, NULL, VolumeChange,      VolumeValue, "The one it starts with." },
	{ "Song Names",     false, NULL, SongNamesChange,   SongNamesValue, "File name or title of the song." },
	{ "Artwork Viewer", false, NULL, ArtworkChange,     ArtworkValue, "A big cover while it plays." },
	{ "Repeats in Game Music", false, NULL, LoopsChange, LoopsValue, "ADX and BRSTM only: how many times it starts again." },
};

// ---------------------------------------------------------------------------
// Subtitles
// ---------------------------------------------------------------------------

static void SubVisibilityChange() { WiiSettings.subtitleVisibility ^= 1; }
static void SubVisibilityValue(char *out, int len) { V("%s", WiiSettings.subtitleVisibility ? "On" : "Off"); }

static void SubLanguageChange() { LanguageWindow(WiiSettings.subtitleLanguage); }
static void SubLanguageValue(char *out, int len) { V("%s", languages[GetLangIndex(WiiSettings.subtitleLanguage)].language); }

// the size in words (user 27/11): Normal is the size written in the file
// (2.5, ass_mp.c), the others 0.8, 1.25 and 1.5 times it
static const float subSizes[] = { 2.0f, 2.5f, 3.125f, 3.75f };
static const char *const subSizeNames[] = { "Small", "Normal", "Large", "Extra Large" };
static int SubSizeIndex()
{
	int best = 1;
	for(int i = 0; i < 4; i++)
		if(fabsf(WiiSettings.subtitleSize - subSizes[i]) < fabsf(WiiSettings.subtitleSize - subSizes[best]))
			best = i;
	return best;
}
static void SubSizeChange() { WiiSettings.subtitleSize = subSizes[(SubSizeIndex() + 1) % 4]; }
static void SubSizeValue(char *out, int len) { V("%s", subSizeNames[SubSizeIndex()]); }

static void SubDelayChange()
{
	char delay[8];
	snprintf(delay, sizeof(delay), "%.2f", WiiSettings.subtitleDelay);
	if(OnScreenKeypad(delay, 7, true))
	{
		if(delay[0] == 0)
			WiiSettings.subtitleDelay = 0;
		else
		{
			float delayValue = atof(delay);
			if(delayValue >= -60 && delayValue <= 60)
				WiiSettings.subtitleDelay = delayValue;
			else
				MessageShow(MSG_SUBTITLE_DELAY);
		}
	}
}
static void SubDelayValue(char *out, int len) { V("%.2f %s", WiiSettings.subtitleDelay, gettext("sec")); }

// the language of the text of subtitle files (user 27/11: was Codepage, a
// list of 27 codes): Automatic (fix498 guesses UTF-8, Western, Cyrillic,
// Greek), or the language, its codepage chosen here (the Windows one: the
// most common in subtitle files)
static const struct { const char *name; const char *cp; } textLangs[] = {
	{ "Automatic", "" }, { "Western Europe", "Windows-1252" }, { "Central Europe", "Windows-1250" },
	{ "Cyrillic", "Windows-1251" }, { "Greek", "Windows-1253" }, { "Turkish", "Windows-1254" },
	{ "Baltic", "Windows-1257" }, { "Arabic", "Windows-1256" }, { "Hebrew", "Windows-1255" },
	{ "Japanese", "shift_jis" }, { "Simplified Chinese", "gb2312" }, { "Traditional Chinese", "big5" },
	{ "Korean", "cp949" }, { "Vietnamese", "Windows-1258" }, { "Thai", "ISO-8859-11" } };
#define TEXT_LANGS (int)(sizeof(textLangs) / sizeof(textLangs[0]))
static int TextLangIndex()
{
	for(int i = 0; i < TEXT_LANGS; i++)
		if(strcasecmp(WiiSettings.subtitleCodepage, textLangs[i].cp) == 0)
			return i;
	return -1; // an older code (ISO-8859-5...): shown by its language
}
static void CodepageWindow()
{
	const char *rows[TEXT_LANGS];
	for(int i = 0; i < TEXT_LANGS; i++)
		rows[i] = gettext(textLangs[i].name);
	int cur = TextLangIndex();
	int l = LevelPanel(gettext("Language of the Subtitle Text"), rows, TEXT_LANGS, cur < 0 ? 0 : cur);
	snprintf(WiiSettings.subtitleCodepage, sizeof(WiiSettings.subtitleCodepage), "%s", textLangs[l].cp);
	printf("settings: subtitle text %s (%s)\n", textLangs[l].name, textLangs[l].cp[0] ? textLangs[l].cp : "guessed");
}
static void CodepageValue(char *out, int len)
{
	int i = TextLangIndex();
	if(i >= 0)
		V("%s", textLangs[i].name);
	else
		V("%s", gettext(codepages[GetCodepageIndex()].language));
}

static void SubColorChange()
{
	if(strcmp(WiiSettings.subtitleColor, "FFFFFF00") == 0) // white
		snprintf(WiiSettings.subtitleColor, sizeof(WiiSettings.subtitleColor), "00000000"); // black
	else if(strcmp(WiiSettings.subtitleColor, "00000000") == 0) // black
		snprintf(WiiSettings.subtitleColor, sizeof(WiiSettings.subtitleColor), "FFFF0000"); // yellow
	else if(strcmp(WiiSettings.subtitleColor, "FFFF0000") == 0) // yellow
		snprintf(WiiSettings.subtitleColor, sizeof(WiiSettings.subtitleColor), "FF000000"); // red
	else
		snprintf(WiiSettings.subtitleColor, sizeof(WiiSettings.subtitleColor), "FFFFFF00"); // white
}
static void SubColorValue(char *out, int len)
{
	if(strcmp(WiiSettings.subtitleColor, "FFFFFF00") == 0)      V("White");
	else if(strcmp(WiiSettings.subtitleColor, "00000000") == 0) V("Black");
	else if(strcmp(WiiSettings.subtitleColor, "FFFF0000") == 0) V("Yellow");
	else                                                        V("Red");
}

static void MonoChange()
{
	WiiSettings.monofont ^= 1;
	Player_UseMonoFont(WiiSettings.monofont);
}
static void MonoValue(char *out, int len) { V("%s", WiiSettings.monofont ? "On" : "Off"); }

static const SettingItem subtitleItems[] = {
	SECTION("Which ones"),
	{ "Show Subtitles", false, NULL, SubVisibilityChange, SubVisibilityValue, "With No only the forced ones start (parts in another language, signs)." },
	{ "Language",   false, NULL, SubLanguageChange,   SubLanguageValue, "Which track to choose." },
	SECTION("How they look"),
	{ "Text Size",  false, NULL, SubSizeChange,       SubSizeValue, "Of the text." },
	{ "Color",      false, NULL, SubColorChange,      SubColorValue, "Of the text" },
	SECTION("Corrections"),
	{ "Delay",      false, NULL, SubDelayChange,      SubDelayValue, "If they come before or after the voice." },
	{ "Language of the Subtitle Text", false, NULL, CodepageWindow, CodepageValue, "If the letters come out wrong." },
};

// ---------------------------------------------------------------------------
// Artwork and screensaver
// ---------------------------------------------------------------------------

static void ArtworkChange() { WiiSettings.artwork ^= 1; }
static void ArtworkValue(char *out, int len) { V("%s", WiiSettings.artwork ? "On" : "Off"); }

static void ArtFolderChange()
{
	OnScreenKeyboard(WiiSettings.artworkFolder, MAXPATHLEN);
	CleanupPath(WiiSettings.artworkFolder);
}
static void ArtFolderValue(char *out, int len) { V("%s", WiiSettings.artworkFolder[0] ? WiiSettings.artworkFolder : gettext("Not set")); }

static void ScreensaverArtChange()
{
	WiiSettings.screensaverArt++;
	if(WiiSettings.screensaverArt > ART_FULL_ALT)
		WiiSettings.screensaverArt = 0;
}
static void ScreensaverArtValue(char *out, int len)
{
	switch(WiiSettings.screensaverArt)
	{
		case ART_NONE:     V("Nothing"); break;
		case ART_TOP:      V("Top"); break;
		case ART_SIDE:     V("Side"); break;
		case ART_FULL:     V("Full"); break;
		case ART_FULL_ALT: V("Full Alt"); break;
		default:           out[0] = 0; break;
	}
}

static void BannersChange() // on/off: the number of banners is counted when shown
{
	WiiSettings.bannerLimit = (WiiSettings.bannerLimit != 0) ? 0 : 1;
}
static void BannersValue(char *out, int len) { V("%s, #%04d", WiiSettings.bannerLimit > 0 ? "On" : "Off", WiiSettings.bannerLimit); }

static void BannerFolderChange()
{
	OnScreenKeyboard(WiiSettings.bannerFolder, MAXPATHLEN);
	CleanupPath(WiiSettings.bannerFolder);
}
static void BannerFolderValue(char *out, int len) { V("%s", WiiSettings.bannerFolder[0] ? WiiSettings.bannerFolder : gettext("Not set")); }

static void JpegChange() { WiiSettings.jpegQuality ^= 1; }
static void JpegValue(char *out, int len) { V("%s", WiiSettings.jpegQuality ? "On" : "Off"); }

// Screensaver (user 27/11: its settings, from Screen and Artwork, together)
static const SettingItem artworkItems[] = {
	SECTION("When"),
	{ "Screensaver Delay",        false, NULL, ScreensaverDelayChange, ScreensaverDelayValue, "If you touch nothing" },
	{ "Screen Burn-in Reduction", false, NULL, BurnInChange,           BurnInValue, "Darkens the still picture (CRT and plasma TVs)." },
	SECTION("What it shows"),
	{ "Screensaver Art",     false, NULL, ScreensaverArtChange, ScreensaverArtValue, "The cover of the song playing." },
	{ "Screensaver Banners", false, NULL, BannersChange,        BannersValue, "Pictures of the Banner Folder, in the Videos section." },
};

// ---------------------------------------------------------------------------
// Online Media and radio
// ---------------------------------------------------------------------------

static bool OnlineFolderShown() { return !hide_onlinemediafolder; }
static void OnlineFolderChange()
{
	OnScreenKeyboard(WiiSettings.onlinemediaFolder, MAXPATHLEN);
	if(!IsOnlineMediaPath(WiiSettings.onlinemediaFolder))
		CleanupPath(WiiSettings.onlinemediaFolder);
}
static void OnlineFolderValue(char *out, int len) { V("%s", WiiSettings.onlinemediaFolder); }

// "My Lists": the folder of the .m3u/.pls files (browser/mylists.cpp)
static void ListsFolderChange()
{
	char dir[MAXPATHLEN];
	if(WiiSettings.listsFolder[0] == 0) // start from the folder in use
		MyListsFolder(WiiSettings.listsFolder, MAXPATHLEN);
	OnScreenKeyboard(WiiSettings.listsFolder, MAXPATHLEN);
	CleanupPath(WiiSettings.listsFolder);
	MyListsFolder(dir, sizeof(dir)); // the default again: shown, not stored
	char def[MAXPATHLEN];
	AppFilePath(APPFILE_LISTS, def, sizeof(def));
	if(strcmp(dir, def) == 0)
		WiiSettings.listsFolder[0] = 0;
}
static void ListsFolderValue(char *out, int len) { MyListsFolder(out, len); }

static void OnlineCacheChange() { SettingNext("onlineReserve"); }
static void OnlineCacheValue(char *out, int len) { static const int l[] = { 5, 10, 20, 30, 60 }; BufferWords(out, len, WiiSettings.onlineReserve, l, 5); }
static void RadioReserveChange() { SettingNext("radioReserve"); }
static void RadioReserveValue(char *out, int len) { static const int l[] = { 4, 8, 15, 30 }; BufferWords(out, len, WiiSettings.radioReserve, l, 4); }

static void OnlineBannersChange() { WiiSettings.onlineBanners = !WiiSettings.onlineBanners; }
static void OnlineBannersValue(char *out, int len) { V("%s", WiiSettings.onlineBanners ? "On" : "Off"); }

// TV channels and web videos (fix216, user's request: let the user choose
// the quality, the frame dropping and so on). Applied in playback.cpp
// (IsOnlineVideo) and stream_hls.c (quality)
static void OnlineQualityChange()
{
	if(++WiiSettings.onlineQuality >= ONLINE_QUALITY_MODES)
		WiiSettings.onlineQuality = 0;
}
static void OnlineQualityValue(char *out, int len)
{
	switch(WiiSettings.onlineQuality)
	{
		case ONLINE_QUALITY_LOWEST:  V("%s", gettext("Lowest")); break;
		case ONLINE_QUALITY_360:     V("%s 360p", gettext("Up to")); break;
		case ONLINE_QUALITY_480:     V("%s 480p", gettext("Up to")); break;
		case ONLINE_QUALITY_720:     V("%s 720p", gettext("Up to")); break;
		default:                     V("%s", gettext("Highest")); break;
	}
}

static void OnlineFrameDropChange()
{
	if(++WiiSettings.onlineFrameDrop > FRAMEDROPPING_ALWAYS)
		WiiSettings.onlineFrameDrop = FRAMEDROPPING_DISABLED;
}
static void OnlineFrameDropValue(char *out, int len)
{
	switch(WiiSettings.onlineFrameDrop)
	{
		case FRAMEDROPPING_AUTO:     V("Auto"); break;
		case FRAMEDROPPING_ALWAYS:   V("Always"); break;
		default:                     V("Disabled"); break;
	}
}

static void OnlineDeblockChange() { WiiSettings.onlineSkipLoop ^= 1; }
static void OnlineDeblockValue(char *out, int len) { V("%s", WiiSettings.onlineSkipLoop ? "On" : "Off"); }

static void OnlineStopSlowChange() { WiiSettings.onlineStopSlow ^= 1; }
static void OnlineStopSlowValue(char *out, int len) { V("%s", WiiSettings.onlineStopSlow ? "On" : "Off"); }

// https (fix224): Off opens a site whose certificate is not valid anyway
// (expired, or the Wii's date is wrong) and writes why in the log
static void OnlineCheckCertsChange()
{
	WiiSettings.onlineCheckCerts ^= 1;
	tls_check_certs = WiiSettings.onlineCheckCerts;
}
static void OnlineCheckCertsValue(char *out, int len) { V("%s", WiiSettings.onlineCheckCerts ? "On" : "Off"); }

static const SettingItem onlineItems[] = {
	SECTION("Channels and videos"),
	{ "Channel Quality",       false, NULL,              OnlineQualityChange, OnlineQualityValue, "Higher = heavier." },
	{ "Channel Smoothness",    false, NULL,              ChannelSmoothChange, ChannelSmoothValue, "If a channel jerks, it takes away detail." },
	{ "Stop the Channels Too Heavy", false, NULL,            OnlineStopSlowChange, OnlineStopSlowValue, "Instead of letting them jerk." },
	{ "Wait Before Playing",   false, NULL,              OnlineCacheChange,   OnlineCacheValue, "Longer: it starts later, stops less." }, // was "Cache Fill"
	SECTION("Radio"),
	{ "Reserve of the Radio",  false, NULL,              RadioReserveChange,  RadioReserveValue, "Longer: fewer breaks." },
	SECTION("Security"),
	{ "Check the Certificates", false, NULL,              OnlineCheckCertsChange, OnlineCheckCertsValue, "Safety of the https sites." },
};

// Folders (user 27/11: all of them in one place, as Kodi)
static const SettingItem folderItems[] = {
	SECTION("How they open"),
	{ "Browser Folders",     false, NULL,              BrowserFoldersChange, BrowserFoldersValue, "Each section starts from its own or from the last." },
	SECTION("The folders"),
	{ "Videos (folder)",     false, NULL,              VideosFolderChange,  VideosFolderValue, "Where the Videos section opens." },
	{ "Music (folder)",      false, NULL,              MusicFolderChange,   MusicFolderValue, "Where the Music section opens." },
	{ "Covers (folder)",     false, NULL,              ArtFolderChange,     ArtFolderValue, "Where it takes the covers from." },
	{ "Banners (folder)",    false, NULL,              BannerFolderChange,  BannerFolderValue, "The pictures of the screensaver." },
	{ "Lists (folder)",      false, NULL,              ListsFolderChange,   ListsFolderValue, "Where it saves your lists." },
	{ "Online Media (folder)", false, OnlineFolderShown, OnlineFolderChange,  OnlineFolderValue, "The file of the channels and radios." },
};

// ---------------------------------------------------------------------------
// DVD (advanced only: the RVL-001 Wii does not read video DVDs)
// ---------------------------------------------------------------------------

static void DvdMenuChange() // a number: 0 shows the menu, 1 skips to the main title, more: that title
{
	char title[4];
	snprintf(title, sizeof(title), "%02d", WiiSettings.dvdMenu);
	if(OnScreenKeypad(title, 2, true))
		WiiSettings.dvdMenu = (title[0] == 0) ? 0 : atoi(title);
}
static void DvdMenuValue(char *out, int len)
{
	switch(WiiSettings.dvdMenu)
	{
		case 0:  V("Show"); break;
		case 1:  V("Skip to Main Title"); break;
		default: V("%d", WiiSettings.dvdMenu); break;
	}
}

static void DvdSupportChange() { WiiSettings.dvdDisabled ^= 1; }
static void DvdSupportValue(char *out, int len) { V("%s", WiiSettings.dvdDisabled ? "Disabled" : "Enabled"); }

// leaving DVD: the DVD area button follows "DVD Support" (see menu_internal.h)
static void DvdLeave()
{
	SuspendGui();
	if(WiiSettings.dvdDisabled)
	{
		dvdBtn->SetVisible(false);
		dvdBtn->SetState(STATE_DISABLED);
	}
	else
	{
		dvdBtn->SetVisible(true);
		dvdBtn->SetState(STATE_DEFAULT);
	}
	PlaceTopIcons(); // online and settings move left or right with it
	ResumeGui();
}

static const SettingItem dvdItems[] = {
	{ "DVD Menu",    false, NULL, DvdMenuChange,    DvdMenuValue, "The menu of the disc, or straight to the film." },
	{ "DVD Support", false, NULL, DvdSupportChange, DvdSupportValue, "Video DVDs: only some Wii consoles can read them." },
	{ "Interlaced Videos", false, InterlacedShown, InterlacedChange, InterlacedValue, "DVDs in 480p: as they are, done by the TV, or softened." },
};

// ---------------------------------------------------------------------------
// The sections, in the order of the first settings screen
// ---------------------------------------------------------------------------

#define ITEMS(a) a, (int)(sizeof(a)/sizeof(a[0]))

// the tiles of the first screen (the drafts, tema-Impostazioni): an icon
// and a line under the name. TO BE REORDERED with the user (the drafts'
// eight sections; many settings will be the first start's questions)
const SettingSection settingSections[] = {
	{ MENU_SETTINGS_GLOBAL,      "General",                  false, ITEMS(generalItems),  GeneralLeave, look_set_general_png, "General" },
	{ MENU_SETTINGS_LOOK,        "Look",                     false, ITEMS(lookItems),     LookLeave,    look_set_look_png,    "Look" },
	{ MENU_SETTINGS_POINTER,     "Pointer and Remote",       false, ITEMS(pointerItems),  NULL,         look_set_pointer_png, "Pointer" },
	{ MENU_SETTINGS_SCREEN,      "Screen",                   false, ITEMS(screenItems),   NULL,         look_set_screen_png,  "Screen" },
	{ MENU_SETTINGS_VIDEOS,      "Videos",                   false, ITEMS(videoItems),    NULL,         look_set_video_png,   "Videos" },
	{ MENU_SETTINGS_MUSIC,       "Music",                    false, ITEMS(musicItems),    NULL,         look_set_music_png,   "Music" },
	{ MENU_SETTINGS_SUBTITLES,   "Subtitles",                false, ITEMS(subtitleItems), NULL,         look_set_subs_png,    "Subtitles" },
	{ MENU_SETTINGS_ARTWORK,     "Screensaver",              false, ITEMS(artworkItems),  NULL,         look_set_saver_png,   "Screensaver" },
	{ MENU_SETTINGS_ONLINEMEDIA, "Online Media and Radio",   false, ITEMS(onlineItems),   NULL,         look_set_online_png,  "Online and Radio" },
};
const int settingSectionCount = (int)(sizeof(settingSections)/sizeof(settingSections[0]));

const SettingSection *FindSettingSection(int menu)
{
	for(int i = 0; i < settingSectionCount; i++)
		if(settingSections[i].menu == menu)
			return &settingSections[i];
	return NULL;
}

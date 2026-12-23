/****************************************************************************
 * WiiMC+
 *
 * settings_table.cpp
 * The table of the saved settings and what it can't say (see
 * settings_table.h, docs/SETTINGS.md). The order of the lines is the order
 * in settings.xml.
 ***************************************************************************/

#include <gccore.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <ogc/conf.h>

#include "wiimc.h"
#include "menu.h"
#include "fileop.h"
#include "settings.h"
#include "settings_table.h"
#include "settings_levels.h"
#include "utils/tls.h"

#define W(f) &WiiSettings.f
#define N(a) (sizeof(a) / sizeof(a[0]))

// an int with a range / a list / no check; a float with a range; a text
#define INT_R(k, s, d, f, def, mn, mx, bad)   { k, s, d, SET_INT, W(f), 0, def, NULL, CHECK_RANGE, mn, mx, NULL, 0, bad, 0 }
#define INT_L(k, s, d, f, def, l, bad)        { k, s, d, SET_INT, W(f), 0, def, NULL, CHECK_LIST, 0, 0, l, (int)N(l), bad, 0 }
#define INT_N(k, s, d, f, def, fl)            { k, s, d, SET_INT, W(f), 0, def, NULL, CHECK_NONE, 0, 0, NULL, 0, def, fl }
#define INT_F(k, s, d, f, def)                { k, s, d, SET_INT, W(f), 0, def, NULL, CHECK_FIXED, 0, 0, NULL, 0, def, 0 }
#define FLT_R(k, s, d, f, def, mn, mx, bad)   { k, s, d, SET_FLOAT, W(f), 0, def, NULL, CHECK_RANGE, mn, mx, NULL, 0, bad, 0 }
#define TXT(k, s, d, f, def, fl)              { k, s, d, SET_TEXT, W(f), (int)sizeof(WiiSettings.f), 0, def, CHECK_NONE, 0, 0, NULL, 0, 0, fl }

static const int L01[] = { 0, 1 };
static const int languagesOffered[] = { // the Cyrillic ones use cyr.ttf
	LANG_ENGLISH, LANG_SPANISH, LANG_ITALIAN, LANG_FRENCH, LANG_GERMAN, LANG_PORTUGUESE,
	LANG_BRAZILIAN_PORTUGUESE, LANG_JAPANESE, LANG_RUSSIAN, LANG_UKRAINIAN, LANG_BULGARIAN };
static const int remotePowers[] = { REMOTE_POWER_EXIT, REMOTE_POWER_REMOTE };
static const int videoSorts[] = { SORT_NAME, SORT_DATE, SORT_TYPE };
static const int musicSorts[] = { SORT_TRACK, SORT_NAME, SORT_DATE };
static const int videoReserves[] = { 2, 5, 10, 20, 30 };
static const int onlineReserves[] = { 5, 10, 20, 30, 60 };
static const int radioReserves[] = { 4, 8, 15, 30 };
static const int guiZooms[] = { 100, 102, 104, 106, 108, 110, 112, 115, 120 };

#define G "Global"
#define V "Videos"
#define M "Music"
#define D "DVD"
#define O "Online Media"
#define S "Subtitles"

const SettingDef settingTable[] = {
	// Global
	INT_L("language", G, "Language", language, LANG_BRAZILIAN_PORTUGUESE, languagesOffered, LANG_BRAZILIAN_PORTUGUESE),
	INT_R("volume", G, "Volume", volume, 50, 0, 100, 50),
	INT_L("hideExtensions", G, "Hide filename extensions", hideExtensions, 1, L01, 1),
	INT_R("exitAction", G, "Exit action", exitAction, EXIT_AUTO, 0, EXIT_LOADER, EXIT_AUTO),
	INT_L("rumble", G, "Wiimote rumble", rumble, 1, L01, 1),
	INT_L("pointerStableClick", G, "Pointer: stable click", pointerStableClick, 1, L01, 0), // fix321: on by default, the user chose it
	INT_L("pointerStickyRows", G, "Pointer: sticky rows", pointerStickyRows, 0, L01, 0), // Pointer Stability Normal: off (user 27/11)
	INT_R("pointerSteady", G, "Pointer: steady", pointerSteady, POINTER_STEADY_LIGHT, POINTER_STEADY_OFF, POINTER_STEADY_STRONG, POINTER_STEADY_LIGHT), // fix320
	INT_R("listRowSize", G, "Rows: 0 compact, 1 normal, 2 medium", listRowSize, 1, 0, 3, 1),
	INT_N("listRowSizeV", G, "Row size names version (an older file is set to normal once)", listRowSizeV, 2, SET_NEW_IF_LOST),
	INT_R("guiAreaLeft", G, "Visible area of the menu: left edge (Settings > Screen > Visible Area)", guiAreaLeft, 0, -80, 80, 0),
	INT_R("guiAreaTop", G, "Visible area of the menu: top edge", guiAreaTop, 0, -60, 60, 0),
	INT_R("guiAreaWidth", G, "Visible area of the menu: width (640: the whole picture)", guiAreaWidth, 640, 480, 720, 640),
	INT_R("guiAreaHeight", G, "Visible area of the menu: height (480: the whole picture)", guiAreaHeight, 480, 360, 540, 480),
	INT_L("guiZoom", G, "Zoom of the menu over the visible area, % (videos are not zoomed)", guiZoom, 100, guiZooms, 100),
	INT_R("scrollStyle", G, "Scroll bar: 0 dots dark, 1 dots light, 2 dots soft, 3 equaliser, 4 glass, 5 equaliser with track, 6 glass with track", scrollStyle, 5, 0, 6, 5), // default: the equaliser with its track (user 26/11; the equaliser alone since 17/11)
	INT_R("scrollClick", G, "Scroll bar click: 0 go to the spot, 1 one page towards it", scrollClick, 0, 0, 1, 0),
	INT_R("scrollShow", G, "Show the scroll bar: 0 always, 1 while scrolling, 2 while scrolling or pointed at", scrollShow, 0, 0, 2, 0),
	INT_R("scrollRepeat", G, "Held up/down: 0 progressive, 1 constant", scrollRepeat, 0, 0, 1, 0),
	INT_L("dlnaFolderMemory", G, "DLNA folder memory", dlnaFolderMemory, 0, L01, 0),
	INT_R("screensaverDelay", G, "Screensaver delay", screensaverDelay, 300, 120, 3600, 300),
	INT_R("inactivityShutdown", G, "Inactivity shutdown", inactivityShutdown, 2, 0, 8, 2),
	INT_L("lockFolders", G, "Static folders", lockFolders, 0, L01, 0),
	INT_R("startArea", G, "Starting area", startArea, MENU_BROWSE_ONLINEMEDIA, MENU_BROWSE_VIDEOS, MENU_BROWSE_ONLINEMEDIA, MENU_BROWSE_VIDEOS),
	INT_R("theme", G, "Theme", theme, THEME_BLACK_GOLD, THEME_DEFAULT, THEME_RANDOM, THEME_BLACK_GOLD),
	TXT("themeSd", G, "Theme from the SD: a folder in temi (empty: the theme above)", themeSd, "", 0),
	INT_R("networkStart", G, "Network start: 0 with WiiMC+, 1 only when needed", networkStart, 1, 0, 1, 1), // default When Needed (the user, 19/11)
	INT_N("debug", G, "Debug", debug, 0, 0),
	INT_L("remotePower", G, "Wii Remote power button: 0 closes WiiMC, 1 turns off the remote", remotePower, REMOTE_POWER_EXIT, remotePowers, REMOTE_POWER_EXIT),
	INT_L("sortMode", G, "Sort mode (Videos): 0 name, 1 date, 2 type", sortMode, SORT_NAME, videoSorts, SORT_NAME),
	INT_L("musicSortMode", G, "Sort mode (Music): 3 track, 0 name, 1 date", musicSortMode, SORT_TRACK, musicSorts, SORT_TRACK),
	INT_N("sortDescending", G, "Sort direction (Videos): 0 ascending, 1 descending", sortDescending, -1, 0),      // checked in SettingsSpecialCheck
	INT_N("musicSortDescending", G, "Sort direction (Music): 0 ascending, 1 descending", musicSortDescending, -1, 0),
	INT_L("advancedSettings", G, "Settings screens: 0 normal, 1 advanced too", advancedSettings, 0, L01, 0),
	INT_R("artwork", G, "Artwork Viewer", artwork, 0, 0, 1, 0),
	TXT("artworkFolder", G, "Artwork folder", artworkFolder, "", SET_PATH),
	TXT("listsFolder", G, "My Lists folder (empty: lists in the WiiMC folder)", listsFolder, "", SET_PATH),
	INT_R("bannerLimit", G, "Amount of banners to shuffle", bannerLimit, 0, 0, 9999, 0),
	TXT("bannerFolder", G, "Banner folder", bannerFolder, "", SET_PATH),
	INT_R("jpegQuality", G, "JPEG Resample", jpegQuality, 1, 0, 1, 1), // always on: not in the menu since 27/11
	INT_R("night", G, "Night Filter", night, 0, 0, 1, 0),
	INT_R("screenDim", G, "Burn-in Reduction", screenDim, 0, 0, 1, 0), // default: the Wii's own (SettingsSpecialDefaults)
	INT_R("doubleStrike", G, "Double Strike", doubleStrike, 0, 0, 1, 0),
	INT_R("libass", G, "ASS Renderer", libass, 1, 0, 1, 1),
	INT_R("saveExit", G, "Only save to device on exit", saveExit, 1, 0, 1, 1),
	INT_R("force576p", G, "Force 576p 50Hz", force576p, 0, 0, 2, 0), // 1 always, 2 during videos only
	INT_R("tiledRender", G, "Render More Pixels", tiledRender, 0, 0, 2, 0),
	INT_R("calWii", G, "Calibrate the TV: the Wii's setup when done (0 never)", calWii, 0, 0, 1000, 0),
	INT_R("calTv", G, "Calibrate the TV: 1 CRT, 2 flat", calTv, 0, 0, 2, 0),
	INT_R("calAudio", G, "Calibrate the TV: 1 audio from the TV, 2 a sound system", calAudio, 0, 0, 2, 0),
	// Videos
	FLT_R("videoZoomHor", V, "Horizontal video zoom", videoZoomHor, 1, 0.5f, 1.5f, 1),
	FLT_R("videoZoomVert", V, "Vertical video zoom", videoZoomVert, 1, 0.5f, 1.5f, 1),
	INT_R("videoXshift", V, "Video X offset", videoXshift, 0, -50, 50, 0),
	INT_R("videoYshift", V, "Video Y offset", videoYshift, 0, -50, 50, 0),
	INT_R("frameDropping", V, "Frame dropping compensation", frameDropping, FRAMEDROPPING_AUTO, 0, FRAMEDROPPING_ALWAYS, FRAMEDROPPING_DISABLED),
	FLT_R("aspectRatio", V, "Aspect ratio", aspectRatio, -2, 0.0001f, 2.36f, -2), // -2: automatic
	INT_F("cacheFill", V, "Cache Fill %", cacheFill, 30),       // the reserves are in seconds now (videoReserve)
	INT_L("videoReserve", V, "Buffer Before Playing (s)", videoReserve, 5, videoReserves, 5),
	INT_L("onlineReserve", V, "Online Buffer Before Playing (s)", onlineReserve, 60, onlineReserves, 60),
	INT_L("radioReserve", V, "Radio Buffer (s)", radioReserve, 4, radioReserves, 4),
	INT_N("reserveV", V, "Reserves in seconds (an older file is converted once)", reserveV, 1, SET_NEW_IF_LOST),
	TXT("audioLanguage", V, "Audio language", audioLanguage, "", 0), // checked in SettingsSpecialCheck
	FLT_R("audioDelay", V, "Audio delay", audioDelay, 0, -2, 2, 0),
	INT_L("autoResume", V, "Auto-resume", autoResume, 1, L01, 1),
	INT_R("autoPlayNextVideo", V, "Auto-play next video", autoPlayNextVideo, AUTOPLAY_OFF, 0, AUTOPLAY_CONTINUOUS, AUTOPLAY_OFF),
	INT_R("skipBackward", V, "Skip backward", skipBackward, 10, 5, 1200, 10),
	INT_R("skipForward", V, "Skip forward", skipForward, 30, 5, 1200, 30),
	TXT("videosFolder", V, "Videos folder", videosFolder, "", SET_PATH),
	INT_R("videoFull", V, "Videos in Fullscreen", videoFull, 0, 0, 1, 0),
	INT_R("fillNarrow43", V, "Narrow videos fill a 4:3 TV", fillNarrow43, 0, 0, 1, 0),
	INT_R("audioNorm", V, "Volume Normalizer", audioNorm, 0, 0, 2, 0),
	INT_R("videoDf", V, "Deflicker", videoDf, 0, 0, 1, 0),
	INT_R("viWidth", V, "Set VI Width to Max", viWidth, 0, 0, 1, 0),
	INT_R("skipLoop", V, "Skip Deblocking Filter", skipLoop, 0, 0, 1, 0),
	INT_R("interlaceHandle", V, "How to handle interlacing", interlaceHandle, 1, 0, 2, 0), // 1: let the TV handle it
	// Music
	INT_R("playOrder", M, "Play order (old: converted once into musicShuffle and musicRepeat)", playOrder, PLAY_SINGLE, 0, PLAY_THROUGH, PLAY_SINGLE),
	INT_R("musicShuffle", M, "Shuffle: 1 the queue in a random order", musicShuffle, 0, 0, 1, 0),
	INT_R("musicRepeat", M, "Repeat: 0 off, 1 the whole queue, 2 one song", musicRepeat, REPEAT_OFF, REPEAT_OFF, REPEAT_ONE, REPEAT_OFF),
	INT_R("nonStop", M, "Non-stop music: 1 a radio starts when the queue is over", nonStop, 0, 0, 1, 0),
	TXT("nonStopUrl", M, "Non-stop music: the address of its radio", nonStopUrl, "", 0),
	TXT("nonStopName", M, "Non-stop music: the name of its radio", nonStopName, "", 0),
	INT_N("scrollV", G, "Scroll bar version (an older file is converted once)", scrollV, 1, SET_NEW_IF_LOST),
	INT_N("themeV", G, "Theme version (an older file is converted once)", themeV, 4, SET_NEW_IF_LOST),
	INT_N("musicOrderV", M, "Shuffle and Repeat version (an older file is converted once)", musicOrderV, 1, SET_NEW_IF_LOST),
	INT_R("playerQueue", M, "Music player: 1 shows the queue, 0 only the song", playerQueue, 1, 0, 1, 1),
	INT_R("songNames", M, "Song names: file name or title", songNames, SONG_NAMES_FILE, SONG_NAMES_FILE, SONG_NAMES_TITLE, SONG_NAMES_FILE),
	INT_N("screensaverArt", M, "Display Art on Screensaver", screensaverArt, ART_NONE, 0),
	INT_R("nativeLoops", M, "Number of loops", nativeLoops, 1, 0, 9999, 0),
	TXT("musicFolder", M, "Music folder", musicFolder, "", SET_PATH),
	// DVD
	INT_R("dvdMenu", D, "DVD Menu", dvdMenu, 1, -1000000, 12, 1),
	INT_L("dvdDisabled", D, "DVD Disabled", dvdDisabled, 1, L01, 1), // most Wii consoles (2008 and later) can't read DVD-Video
	// Online Media
	INT_F("onlineCacheFill", O, "Online Cache Fill %", onlineCacheFill, 20), // onlineReserve
	INT_R("onlineQuality", O, "TV channel quality (0 lowest, 1 360p, 2 480p, 3 720p, 4 highest)", onlineQuality, ONLINE_QUALITY_360, 0, ONLINE_QUALITY_MODES - 1, ONLINE_QUALITY_360),
	INT_R("onlineFrameDrop", O, "Online Media frame dropping (0 off, 1 auto, 2 always)", onlineFrameDrop, FRAMEDROPPING_ALWAYS, FRAMEDROPPING_DISABLED, FRAMEDROPPING_ALWAYS, FRAMEDROPPING_ALWAYS),
	INT_L("onlineSkipLoop", O, "Online Media: skip deblocking filter", onlineSkipLoop, 1, L01, 1),
	INT_L("bgPicture", O, "Background picture of the menus (fundo.jpg)", bgPicture, 1, L01, 1),
	INT_L("updateCheck", O, "Tell when a newer version is on GitHub", updateCheck, 1, L01, 1),
	INT_L("heavyWarning", O, "Warn about videos too heavy for the Wii", heavyWarning, 1, L01, 1),
	INT_L("onlineStopSlow", O, "Online Media: stop channels too heavy for the Wii", onlineStopSlow, 1, L01, 1),
	INT_L("onlineCheckCerts", O, "https: refuse sites with a certificate that is not valid (0/1)", onlineCheckCerts, 0, L01, 0), // the user's choice: open them anyway (fix224)
	TXT("onlinemediaFolder", O, "Online media folder", onlinemediaFolder, "", 0), // checked in SettingsSpecialCheck
	INT_R("onlineBanners", O, "Online Screensaver", onlineBanners, 1, 0, 1, 1),
	// Network: the shares, written by settings.cpp (Network section)
	// Subtitles
	INT_R("subtitleVisibility", S, "Subtitle visibility", subtitleVisibility, 0, 0, 1, 0),
	INT_N("settingsV", G, "Settings pages version (an older file is converted once)", settingsV, 3, SET_NEW_IF_LOST),
	INT_N("subsV", S, "Show subtitles version (an older file is set to Off once)", subsV, 1, SET_NEW_IF_LOST),
	FLT_R("subtitleDelay", S, "Subtitle delay", subtitleDelay, 0, -60, 60, 0),
	TXT("subtitleLanguage", S, "Subtitle language", subtitleLanguage, "", 0),
	TXT("subtitleCodepage", S, "Subtitle codepage", subtitleCodepage, "", 0),
	TXT("subtitleColor", S, "Subtitle color", subtitleColor, "FFFFFF00", 0),
	FLT_R("subtitleSize", S, "Subtitle size", subtitleSize, 2.5f, 1, 5, 2.0f),
	INT_R("borderstyle", S, "BorderStyle override", borderstyle, 0, 0, 4, 0),
	FLT_R("outline", S, "Outline override", outline, -1, -1, 10, -1),
	FLT_R("shadow", S, "Shadow override", shadow, -1, -1, 10, -1),
	INT_R("bold", S, "Always bold typeface", bold, 0, 0, 1, 0),
	INT_R("monofont", S, "Use monospaced font", monofont, 0, 0, 1, 0),
};
const int settingTableCount = N(settingTable);

const SettingSectionDef settingXmlSections[] = {
	{ "Global", "Global Settings" },
	{ "Videos", "Videos Settings" },
	{ "Music", "Music Settings" },
	{ "DVD", "DVD Settings" },
	{ "Online Media", "Online Media Settings" },
	{ "Network", "Network Settings" },
	{ "Subtitles", "Subtitle Settings" },
};
const int settingXmlSectionCount = N(settingXmlSections);

const SettingDef *SettingFind(const char *key)
{
	for(int i = 0; i < settingTableCount; i++)
		if(strcmp(settingTable[i].key, key) == 0)
			return &settingTable[i];
	return NULL;
}

static float GetValue(const SettingDef *s);
static void SetValue(const SettingDef *s, float v);

void SettingNext(const char *key)
{
	const SettingDef *s = SettingFind(key);
	if(!s || s->type != SET_INT)
		return;
	int v = *(int *)s->ptr;
	if(s->check == CHECK_LIST)
	{
		int i;
		for(i = 0; i < s->listCount && s->list[i] != v; i++);
		*(int *)s->ptr = s->list[(i + 1) % s->listCount]; // a value not in the list: the first
	}
	else if(s->check == CHECK_RANGE)
		*(int *)s->ptr = (v + 1 > (int)s->max) ? (int)s->min : v + 1;
}

static void SetValue(const SettingDef *s, float v)
{
	if(s->type == SET_INT)
		*(int *)s->ptr = (int)v;
	else if(s->type == SET_FLOAT)
		*(float *)s->ptr = v;
}

static float GetValue(const SettingDef *s)
{
	return s->type == SET_INT ? (float)*(int *)s->ptr : *(float *)s->ptr;
}

/****************************************************************************
 * What the table can't say
 ***************************************************************************/
static void SettingsSpecialDefaults()
{
	WiiSettings.screenDim = CONF_GetScreenSaverMode(); // as the Wii is set
	for(int i = 0; i < MAX_SHARES; i++)
	{
		WiiSettings.ftpConf[i].port = 21;
		WiiSettings.ftpConf[i].passive = 0;
	}
}

static bool InLanguages(const char *abbrev)
{
	for(int i = 0; i < LANGUAGE_SIZE; i++)
		if(strcmp(abbrev, languages[i].abbrev) == 0)
			return true;
	return false;
}

static void SettingsSpecialCheck()
{
	// no direction saved yet (settings of before fix203): "Date" showed the
	// newest first, so it keeps doing so; the other orders go A-Z
	if(WiiSettings.sortDescending != 0 && WiiSettings.sortDescending != 1)
		WiiSettings.sortDescending = (WiiSettings.sortMode == SORT_DATE);
	if(WiiSettings.musicSortDescending != 0 && WiiSettings.musicSortDescending != 1)
		WiiSettings.musicSortDescending = (WiiSettings.musicSortMode == SORT_DATE);
	// WitFLIX: only Online Media; no DVD
	WiiSettings.startArea = MENU_BROWSE_ONLINEMEDIA;
	WiiSettings.dvdDisabled = 1;
	// WitFLIX: one look only, no theme choice
	WiiSettings.theme = THEME_BLACK_GOLD;
	WiiSettings.themeSd[0] = 0;

	if(WiiSettings.audioLanguage[0] != 0 && !InLanguages(WiiSettings.audioLanguage))
		WiiSettings.audioLanguage[0] = 0;
	if(WiiSettings.subtitleLanguage[0] != 0 && !InLanguages(WiiSettings.subtitleLanguage))
		WiiSettings.subtitleLanguage[0] = 0;
	if(WiiSettings.subtitleCodepage[0] != 0)
	{
		bool found = false;
		for(int i = 0; i < CODEPAGE_SIZE && !found; i++)
			found = (strcmp(WiiSettings.subtitleCodepage, codepages[i].cpname) == 0);
		if(!found)
			WiiSettings.subtitleCodepage[0] = 0;
	}
	if(strcmp(WiiSettings.subtitleColor, "00000000") != 0 && strcmp(WiiSettings.subtitleColor, "FFFFFF00") != 0 &&
	   strcmp(WiiSettings.subtitleColor, "FFFF0000") != 0 && strcmp(WiiSettings.subtitleColor, "FF000000") != 0)
		snprintf(WiiSettings.subtitleColor, sizeof(WiiSettings.subtitleColor), "FFFFFF00");

	tls_check_certs = WiiSettings.onlineCheckCerts; // read by utils/tls.c
	if(!IsOnlineMediaPath(WiiSettings.onlinemediaFolder))
		CleanupPath(WiiSettings.onlinemediaFolder);

	for(int i = 0; i < MAX_SHARES; i++)
	{
		if(WiiSettings.ftpConf[i].port < 4 || WiiSettings.ftpConf[i].port > 49151)
			WiiSettings.ftpConf[i].port = 21;
		if(WiiSettings.ftpConf[i].passive != 0) // only 0 (active) or 1 (passive)
			WiiSettings.ftpConf[i].passive = 1;
	}
}

void SettingsTableAfterLoad()
{
	// fix327: the sizes got new names (Small, Normal, Large, Extra Large) and
	// Normal is the default; a file saved before has no listRowSizeV and
	// moves to Normal once, then the choice stays
	if(WiiSettings.listRowSizeV < 2)
	{
		printf("settings: Row Size %d of the old names, now Normal (once)\n", WiiSettings.listRowSize);
		WiiSettings.listRowSize = 1;
		WiiSettings.listRowSizeV = 2;
	}
	// the reserves were a percentage of the cache: a file saved before has no
	// reserveV and is converted once (the default 30% is 5 s, more is more);
	// web videos keep 60 s, as before (docs/NETWORK.md)
	if(WiiSettings.reserveV < 1)
	{
		int c = WiiSettings.cacheFill;
		WiiSettings.videoReserve = c <= 20 ? 2 : c <= 40 ? 5 : c <= 60 ? 10 : c <= 80 ? 20 : 30;
		WiiSettings.onlineReserve = 60;
		WiiSettings.radioReserve = 4;
		WiiSettings.reserveV = 1;
		printf("settings: Buffer Before Playing %d%% of the old kind, now %d s (once)\n", c, WiiSettings.videoReserve);
	}
	// the play order became two switches, Shuffle and Repeat (user 25/11): a
	// file saved before has no musicOrderV and its single choice is
	// converted once. "Single" becomes Repeat off (the song alone is now
	// "Stop after this song", in the music player's menu)
	// Blue became the default and Viola a variant in its place (user 26/11):
	// a file saved before with Blue chosen gets the default (the same
	// colours); with Default it shows blue now, as wanted
	// the default scroll bar became the equaliser with its track (user
	// 26/11): a file with the old default gets it, once
	// subtitles became off by default (user 27/11): a file saved before has no
	// subsV and gets Off once, then the choice stays
	// the settings pages remade (user 27/11): options removed from the menu
	// get the value they keep from now on, once
	if(WiiSettings.settingsV < 1)
	{
		WiiSettings.listRowSize = 1;        // Row Size gone (back 01/12 as Rows: Normal or Compact)
		WiiSettings.scrollShow = 0;         // Show Scroll Bar gone: always shown
		// only the scroll bars with their track (you see where the list ends)
		WiiSettings.scrollStyle = (WiiSettings.scrollStyle == 4 || WiiSettings.scrollStyle == 6) ? 6 : 5;
		WiiSettings.aspectRatio = -2;       // Video Aspect Correction gone: the Format button per video
		WiiSettings.jpegQuality = 1;        // JPEG Resample gone: always on
		if(WiiSettings.nativeLoops > 3)     // Repeats in game music: None, 1, 2, 3 times
			WiiSettings.nativeLoops = 3;
		WiiSettings.settingsV = 1;
		printf("settings: the options removed from the new settings pages set (once)\n");
	}
	// the choices made of more settings (user 27/11, settings_levels.h): the
	// old default of the pointer (light, sticky rows, stable click) becomes
	// Normal (no sticky rows), others the nearest level; the video and
	// channel settings the nearest level, once
	if(WiiSettings.settingsV < 2)
	{
		if(WiiSettings.pointerSteady == POINTER_STEADY_LIGHT && WiiSettings.pointerStickyRows && WiiSettings.pointerStableClick)
			PointerStabilitySet(STABILITY_NORMAL);
		else
			PointerStabilitySet(PointerStabilityGet());
		VideoSmoothSet(VideoSmoothGet());
		ChannelSmoothSet(ChannelSmoothGet());
		WiiSettings.settingsV = 2;
		printf("settings: pointer stability %d, smoothness %d / %d (once)\n", PointerStabilityGet(), VideoSmoothGet(), ChannelSmoothGet());
	}
	// the subtitles (user 27/11): the size one of four words (the nearest),
	// the codepage of the language (the Windows one, as the menu now gives)
	if(WiiSettings.settingsV < 3)
	{
		static const float sizes[] = { 2.0f, 2.5f, 3.125f, 3.75f };
		int best = 1;
		for(int i = 0; i < 4; i++)
		{
			float d = WiiSettings.subtitleSize - sizes[i], db = WiiSettings.subtitleSize - sizes[best];
			if((d < 0 ? -d : d) < (db < 0 ? -db : db))
				best = i;
		}
		WiiSettings.subtitleSize = sizes[best];
		static const char *const from[][2] = { { "ISO-8859-1", "Windows-1252" }, { "ISO-8859-2", "Windows-1250" },
			{ "ISO-8859-3", "Windows-1252" }, { "ISO-8859-4", "Windows-1257" }, { "ISO-8859-7", "Windows-1253" },
			{ "ISO-8859-9", "Windows-1254" }, { "ISO-8859-10", "Windows-1252" }, { "ISO-8859-13", "Windows-1257" },
			{ "ISO-8859-14", "Windows-1252" }, { "utf-8", "" } };
		for(unsigned i = 0; i < sizeof(from) / sizeof(from[0]); i++)
			if(strcasecmp(WiiSettings.subtitleCodepage, from[i][0]) == 0)
				snprintf(WiiSettings.subtitleCodepage, sizeof(WiiSettings.subtitleCodepage), "%s", from[i][1]);
		WiiSettings.settingsV = 3;
		printf("settings: subtitle size %.3f, text \"%s\" (once)\n", WiiSettings.subtitleSize, WiiSettings.subtitleCodepage);
	}
	if(WiiSettings.subsV < 1)
	{
		WiiSettings.subtitleVisibility = 0;
		WiiSettings.subsV = 1;
		printf("settings: Show subtitles of the old default, now Off (once)\n");
	}
	if(WiiSettings.scrollV < 1)
	{
		if(WiiSettings.scrollStyle == 3)
			WiiSettings.scrollStyle = 5;
		WiiSettings.scrollV = 1;
		printf("settings: scroll bar of the old default, now %d (once)\n", WiiSettings.scrollStyle);
	}
	if(WiiSettings.themeV < 1)
	{
		if(WiiSettings.theme == THEME_PURPLE) // index 1 was Blue
			WiiSettings.theme = THEME_DEFAULT;
		WiiSettings.themeV = 1;
		printf("settings: theme of the old kind, now %d (once)\n", WiiSettings.theme);
	}
	// only Blue (the default) and Red kept (user 26/11): another theme of
	// Settings, or Random, gets the default
	if(WiiSettings.themeV < 2)
	{
		if(WiiSettings.theme != THEME_DEFAULT && WiiSettings.theme != THEME_RED)
		{
			printf("settings: theme %d is no longer offered, now the default (once)\n", WiiSettings.theme);
			WiiSettings.theme = THEME_DEFAULT;
		}
		WiiSettings.themeV = 2;
	}
	// Red out of the program (user 26/11: Blue, Graphites, Night, Wii in
	// it; RossoVino is a theme of the SD): the default
	if(WiiSettings.themeV < 3)
	{
		if(WiiSettings.theme == THEME_RED)
		{
			printf("settings: theme %d is no longer offered, now the default (once)\n", WiiSettings.theme);
			WiiSettings.theme = THEME_DEFAULT;
		}
		WiiSettings.themeV = 3;
	}
	// the Black Wii is the default and the themes are its variants and the
	// Wii's (user 26/11): the Graphites and Night of a day, gone, get it
	if(WiiSettings.themeV < 4)
	{
		if(WiiSettings.theme >= THEME_GRAPHITE_CORAL && WiiSettings.theme <= THEME_NIGHT)
		{
			printf("settings: theme %d is no longer offered, now the default (once)\n", WiiSettings.theme);
			WiiSettings.theme = THEME_DEFAULT;
		}
		WiiSettings.themeV = 4;
	}
	if(WiiSettings.musicOrderV < 1)
	{
		int o = WiiSettings.playOrder;
		WiiSettings.musicShuffle = (o == PLAY_SHUFFLE) ? 1 : 0;
		WiiSettings.musicRepeat = (o == PLAY_CONTINUOUS || o == PLAY_SHUFFLE) ? REPEAT_ALL :
			(o == PLAY_LOOP) ? REPEAT_ONE : REPEAT_OFF;
		WiiSettings.musicOrderV = 1;
		printf("settings: play order %d of the old kind, now shuffle %d, repeat %d (once)\n",
			o, WiiSettings.musicShuffle, WiiSettings.musicRepeat);
	}
}

/****************************************************************************
 * The generic part
 ***************************************************************************/
void SettingsTableDefaults()
{
	memset(&WiiSettings, 0, sizeof(SWiiSettings));
	for(int i = 0; i < settingTableCount; i++)
	{
		const SettingDef *s = &settingTable[i];
		if(s->type == SET_TEXT)
			snprintf((char *)s->ptr, s->size, "%s", s->defText ? s->defText : "");
		else
			SetValue(s, s->def);
	}
	SettingsSpecialDefaults();
}

void SettingsTableBeforeLoad()
{
	for(int i = 0; i < settingTableCount; i++)
		if(settingTable[i].flags & SET_NEW_IF_LOST)
			SetValue(&settingTable[i], 0);
}

void SettingsTableCheck()
{
	for(int i = 0; i < settingTableCount; i++)
	{
		const SettingDef *s = &settingTable[i];
		if(s->type == SET_TEXT)
		{
			if(s->flags & SET_PATH)
				CleanupPath((char *)s->ptr);
			continue;
		}
		float v = GetValue(s);
		bool good = true;
		switch(s->check)
		{
			case CHECK_RANGE:
				good = !(v < s->min || v > s->max);
				break;
			case CHECK_LIST:
				good = false;
				for(int j = 0; j < s->listCount && !good; j++)
					good = ((int)v == s->list[j]);
				break;
			case CHECK_FIXED:
				good = (v == s->def);
				break;
			case CHECK_NONE:
				break;
		}
		if(!good)
			SetValue(s, s->bad);
	}
	SettingsSpecialCheck();
}

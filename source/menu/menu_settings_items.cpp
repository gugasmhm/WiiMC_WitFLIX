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

#include "libwiigui/gui.h"
#include "menu.h"
#include "menu_internal.h"
#include "menu_settings.h"
#include "wiimc.h"
#include "settings.h"
#include "player.h"       // Player_SetVolume, Player_SetTiled*, Player_Apply*, Player_UseMonoFont
#include "fileop.h"        // CleanupPath
#include "filebrowser.h"   // IsOnlineMediaPath
#include "mylists.h"       // MyListsFolder
#include "utils/gettext.h"
#include "utils/tls.h"         // tls_check_certs

#define V(...) snprintf(out, len, __VA_ARGS__)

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

// fix245: Default, Blue, Green, Red, Orange, Grey, Random (menu_themes.cpp)
static void ThemeChange() { WiiSettings.theme = (WiiSettings.theme + 1) % (THEME_RANDOM + 1); }
static void ThemeValue(char *out, int len) { V("%s", ThemeName(WiiSettings.theme)); }

static void RumbleChange() { WiiSettings.rumble ^= 1; }
static void RumbleValue(char *out, int len) { V("%s", WiiSettings.rumble ? "On" : "Off"); }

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
		V("Off");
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

static const SettingItem generalItems[] = {
	{ "Language",            false, NULL, LanguageChange,       LanguageValue },
	{ "Theme",               false, NULL, ThemeChange,          ThemeValue },
	{ "Wii Remote Rumble",   false, NULL, RumbleChange,         RumbleValue },
	{ "Remote Power Button", false, NULL, RemotePowerChange,    RemotePowerValue },
	{ "Sleep Timer",         false, NULL, SleepTimerChange,     SleepTimerValue },
	{ "Diagnostics",         false, NULL, DiagnosticsChange,    DiagnosticsValue }, // user's choice: normal (to send logs)
	{ "Exit Action",         true,  NULL, ExitActionChange,     ExitActionValue },
	{ "Inactivity Shutdown", true,  NULL, InactivityChange,     InactivityValue },
	{ "File Extensions",     true,  NULL, ExtensionsChange,     ExtensionsValue },
	{ "Browser Folders",     true,  NULL, BrowserFoldersChange, BrowserFoldersValue },
};

// leaving General: the language and the theme chosen, the sleep timer from now
static void GeneralLeave()
{
	ChangeLanguage();
	ApplyThemeIfChanged();
	SetSleepTimer();
}

// ---------------------------------------------------------------------------
// Screen
// ---------------------------------------------------------------------------

static void ZoomValue(char *out, int len) { V("%.2f%%, %.2f%%", WiiSettings.videoZoomHor*100, WiiSettings.videoZoomVert*100); }
static void PositionValue(char *out, int len) { V("%d, %d", WiiSettings.videoXshift, WiiSettings.videoYshift); }

static bool Is43TV() { return CONF_GetAspectRatio() != CONF_ASPECT_16_9; } // with a 16:9 TV it does nothing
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

static void EnhancedResChange()
{
	WiiSettings.tiledRender++;
	if (WiiSettings.tiledRender > 2)
		WiiSettings.tiledRender = 0;
	if (WiiSettings.tiledRender == 1)
		Player_SetTiledRender();
	else if (WiiSettings.tiledRender == 2)
		Player_SetTiledAuto();
	else if (!WiiSettings.tiledRender)
		Player_SetTiledOff();
}
static void EnhancedResValue(char *out, int len)
{
	switch(WiiSettings.tiledRender)
	{
		case 0:  V("Off"); break;
		case 1:  V("On"); break;
		default: V("Auto"); break;
	}
}

static bool Force576pShown() { return VIDEO_HaveComponentCable() && !hide576p; }
static void Force576pChange()
{
	if(WiiSettings.doubleStrike == 1) {
		SetDoubleStrikeOff();
		WiiSettings.doubleStrike = 0;
		WiiSettings.videoDf = 0;
	}
	WiiSettings.force576p ^= 1;
	if(WiiSettings.force576p == 1)
		Set576p();
	else
		Set576pOff();
	if(WiiSettings.viWidth == 1)
		SetVIscale();
	else
		SetVIscaleback();
}
static void Force576pValue(char *out, int len) { V("%s", WiiSettings.force576p ? "On" : "Off"); }

static bool DoubleStrikeShown() { return !hide240p; }
static void DoubleStrikeChange()
{
	if(WiiSettings.force576p == 1) {
		Set576pOff();
		WiiSettings.force576p = 0;
	}
	WiiSettings.doubleStrike ^= 1;
	if(WiiSettings.doubleStrike == 1) {
		SetDoubleStrike();
		WiiSettings.videoDf = 0; // Not necessary but if enabled when 240p gets turned off it will do nothing so reset it
	} else {
		SetDoubleStrikeOff();
		WiiSettings.videoDf = 0;
	}
	if(WiiSettings.viWidth == 1)
		SetVIscale();
	else
		SetVIscaleback();
}
static void DoubleStrikeValue(char *out, int len) { V("%s", WiiSettings.doubleStrike ? "On" : "Off"); }

static void DeflickerChange()
{
	WiiSettings.videoDf ^= 1;
	if (WiiSettings.night == 1) { // turn off night filter
		nofade_cb();
		WiiSettings.night = 0;
		WiiSettings.videoDf ^= 1;
	}
	if (WiiSettings.doubleStrike == 1) // No df in 240p mode
		WiiSettings.videoDf = 0;
	if (WiiSettings.videoDf == 1)
		SetDf();
	else
		SetDfOff();
}
static void DeflickerValue(char *out, int len) { V("%s", WiiSettings.videoDf ? "On" : "Off"); }

static void ViWidthChange()
{
	WiiSettings.viWidth ^= 1;
	if(WiiSettings.viWidth == 1)
		SetVIscale();
	else
		SetVIscaleback();
}
static void ViWidthValue(char *out, int len) { V("%s", WiiSettings.viWidth ? "On" : "Off"); }

static bool InterlacingShown() { return CONF_GetProgressiveScan() && VIDEO_HaveComponentCable(); }
static void InterlacingChange()
{
	++WiiSettings.interlaceHandle;
	if(WiiSettings.interlaceHandle > 2)
		WiiSettings.interlaceHandle = 0;
}
static void InterlacingValue(char *out, int len)
{
	switch(WiiSettings.interlaceHandle)
	{
		case 0:  V("Original"); break;
		case 1:  V("TV"); break;
		default: V("Blur"); break;
	}
}

static void NightChange()
{
	WiiSettings.night ^= 1;
	if (WiiSettings.night == 1) {
		WiiSettings.videoDf = 0;
		nightfade_cb();
	} else
		nofade_cb();
}
static void NightValue(char *out, int len) { V("%s", WiiSettings.night ? "On" : "Off"); }

static const SettingItem screenItems[] = {
	{ "Screen Zoom",              false, NULL,              ScreenZoomWindow,       ZoomValue },
	{ "Screen Position",          false, NULL,              ScreenPositionWindow,   PositionValue },
	{ "16:9 Video on 4:3 TV",     false, Is43TV,            VideoFullChange,        VideoFullValue },
	{ "Screensaver Delay",        false, NULL,              ScreensaverDelayChange, ScreensaverDelayValue },
	{ "Screen Burn-in Reduction", false, NULL,              BurnInChange,           BurnInValue },
	{ "Enhanced Resolution",      true,  NULL,              EnhancedResChange,      EnhancedResValue },
	{ "Force 576p",               true,  Force576pShown,    Force576pChange,        Force576pValue },
	{ "Double Strike",            true,  DoubleStrikeShown, DoubleStrikeChange,     DoubleStrikeValue },
	{ "Deflicker",                true,  NULL,              DeflickerChange,        DeflickerValue },
	{ "Set VI Width to 720",      true,  NULL,              ViWidthChange,          ViWidthValue },
	{ "Interlacing",              true,  InterlacingShown,  InterlacingChange,      InterlacingValue },
	{ "Night Filter",             true,  NULL,              NightChange,            NightValue },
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
		case AUTOPLAY_OFF:        V("Off"); break;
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

static void AudioDelayChange()
{
	char delay[8];
	snprintf(delay, sizeof(delay), "%.2f", WiiSettings.audioDelay);
	if(OnScreenKeypad(delay, 7, true))
	{
		if(delay[0] == 0)
			WiiSettings.audioDelay = 0;
		else
			WiiSettings.audioDelay = atof(delay);
	}
}
static void AudioDelayValue(char *out, int len) { V("%.1f %s", WiiSettings.audioDelay, gettext("sec")); }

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

static void VideoCacheChange()
{
	WiiSettings.cacheFill += 10;
	if (WiiSettings.cacheFill > 100)
		WiiSettings.cacheFill = 10;
}
static void VideoCacheValue(char *out, int len) { V("%d%%", WiiSettings.cacheFill); }

static void VideosFolderChange()
{
	OnScreenKeyboard(WiiSettings.videosFolder, MAXPATHLEN);
	CleanupPath(WiiSettings.videosFolder);
}
static void VideosFolderValue(char *out, int len) { V("%s", WiiSettings.videosFolder); }

static void HeavyWarningChange() { WiiSettings.heavyWarning ^= 1; }
static void HeavyWarningValue(char *out, int len) { V("%s", WiiSettings.heavyWarning ? "On" : "Off"); }

static const SettingItem videoItems[] = {
	{ "Audio Language",          false, NULL, AudioLanguageChange, AudioLanguageValue },
	{ "Auto-Resume",             false, NULL, AutoResumeChange,    AutoResumeValue },
	{ "Auto-Play Next Video",    false, NULL, AutoPlayChange,      AutoPlayValue },
	{ "Heavy Video Warning",     false, NULL, HeavyWarningChange,  HeavyWarningValue },
	{ "Skip Backward",           true,  NULL, SkipBackChange,      SkipBackValue },
	{ "Skip Forward",            true,  NULL, SkipFwdChange,       SkipFwdValue },
	{ "Audio Delay",             true,  NULL, AudioDelayChange,    AudioDelayValue },
	{ "Frame Dropping",          true,  NULL, FrameDropChange,     FrameDropValue },
	{ "Video Aspect Correction", true,  NULL, AspectChange,        AspectValue },
	{ "Skip Deblocking Filter",  true,  NULL, DeblockChange,       DeblockValue },
	{ "Volume Normalizer",       true,  NULL, NormalizerChange,    NormalizerValue },
	{ "Buffer Before Playing",   true,  NULL, VideoCacheChange,    VideoCacheValue }, // was "Cache Fill"
	{ "Videos Folder",           true,  NULL, VideosFolderChange,  VideosFolderValue },
};

// ---------------------------------------------------------------------------
// Music
// ---------------------------------------------------------------------------

static void PlayOrderChange()
{
	WiiSettings.playOrder++;
	if(WiiSettings.playOrder > PLAY_THROUGH)
		WiiSettings.playOrder = 0;
}
static void PlayOrderValue(char *out, int len)
{
	switch(WiiSettings.playOrder)
	{
		case PLAY_SINGLE:     V("Single"); break;
		case PLAY_CONTINUOUS: V("Continuous"); break;
		case PLAY_SHUFFLE:    V("Shuffle"); break;
		case PLAY_LOOP:       V("Loop"); break;
		case PLAY_THROUGH:    V("Through"); break;
		default:              out[0] = 0; break;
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

static void LoopsChange()
{
	char limit[8];
	snprintf(limit, sizeof(limit), "%04d", WiiSettings.nativeLoops);
	if(OnScreenKeypad(limit, 4, true))
		WiiSettings.nativeLoops = (limit[0] == 0) ? 0 : atoi(limit);
}
static void LoopsValue(char *out, int len) { V("%04d", WiiSettings.nativeLoops); }

static void MusicFolderChange()
{
	OnScreenKeyboard(WiiSettings.musicFolder, MAXPATHLEN);
	CleanupPath(WiiSettings.musicFolder);
}
static void MusicFolderValue(char *out, int len) { V("%s", WiiSettings.musicFolder); }

static const SettingItem musicItems[] = {
	{ "Play Order",     false, NULL, PlayOrderChange,   PlayOrderValue },
	{ "Song Names",     false, NULL, SongNamesChange,   SongNamesValue },
	{ "Volume",         false, NULL, VolumeChange,      VolumeValue },
	{ "Internal Loops", true,  NULL, LoopsChange,       LoopsValue },
	{ "Music Folder",   true,  NULL, MusicFolderChange, MusicFolderValue },
};

// ---------------------------------------------------------------------------
// Subtitles
// ---------------------------------------------------------------------------

static void SubVisibilityChange() { WiiSettings.subtitleVisibility ^= 1; }
static void SubVisibilityValue(char *out, int len) { V("%s", WiiSettings.subtitleVisibility ? "On" : "Off"); }

static void SubLanguageChange() { LanguageWindow(WiiSettings.subtitleLanguage); }
static void SubLanguageValue(char *out, int len) { V("%s", languages[GetLangIndex(WiiSettings.subtitleLanguage)].language); }

static void SubSizeChange()
{
	WiiSettings.subtitleSize += 0.5;
	if(WiiSettings.subtitleSize > 5)
		WiiSettings.subtitleSize = 1;
}
static void SubSizeValue(char *out, int len) { V("%.1f", WiiSettings.subtitleSize); }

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
				ErrorPrompt("Invalid subtitle delay.");
		}
	}
}
static void SubDelayValue(char *out, int len) { V("%.2f %s", WiiSettings.subtitleDelay, gettext("sec")); }

static void CodepageValue(char *out, int len)
{
	int i = GetCodepageIndex();
	if(i == 0)
		V("Default");
	else
		V("%s (%s)", codepages[i].cpname, gettext(codepages[i].language));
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
	{ "Visibility", false, NULL, SubVisibilityChange, SubVisibilityValue },
	{ "Language",   false, NULL, SubLanguageChange,   SubLanguageValue },
	{ "Size",       false, NULL, SubSizeChange,       SubSizeValue },
	{ "Delay",      true,  NULL, SubDelayChange,      SubDelayValue },
	{ "Codepage",   true,  NULL, CodepageWindow,      CodepageValue },
	{ "Color",      true,  NULL, SubColorChange,      SubColorValue },
	{ "Monospaced", true,  NULL, MonoChange,          MonoValue },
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
static void ArtFolderValue(char *out, int len) { V("%s", WiiSettings.artworkFolder); }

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
		case ART_NONE:     V("Off"); break;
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
static void BannerFolderValue(char *out, int len) { V("%s", WiiSettings.bannerFolder); }

static void JpegChange() { WiiSettings.jpegQuality ^= 1; }
static void JpegValue(char *out, int len) { V("%s", WiiSettings.jpegQuality ? "On" : "Off"); }

static const SettingItem artworkItems[] = {
	{ "Artwork Viewer",      false, NULL, ArtworkChange,        ArtworkValue },
	{ "Art Folder",          true,  NULL, ArtFolderChange,      ArtFolderValue },
	{ "Screensaver Art",     true,  NULL, ScreensaverArtChange, ScreensaverArtValue },
	{ "Screensaver Banners", true,  NULL, BannersChange,        BannersValue },
	{ "Banner Folder",       true,  NULL, BannerFolderChange,   BannerFolderValue },
	{ "JPEG Resample",       true,  NULL, JpegChange,           JpegValue },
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
	snprintf(def, sizeof(def), "%s/lists", appPath);
	if(strcmp(dir, def) == 0)
		WiiSettings.listsFolder[0] = 0;
}
static void ListsFolderValue(char *out, int len) { MyListsFolder(out, len); }

static void OnlineCacheChange()
{
	WiiSettings.onlineCacheFill += 5;
	if(WiiSettings.onlineCacheFill > 100)
		WiiSettings.onlineCacheFill = 5;
}
static void OnlineCacheValue(char *out, int len) { V("%d%%", WiiSettings.onlineCacheFill); }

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
	{ "Online Media Folder",   false, OnlineFolderShown, OnlineFolderChange,  OnlineFolderValue },
	{ "Lists Folder",          false, NULL,              ListsFolderChange,   ListsFolderValue },
	{ "Channel Quality",       false, NULL,              OnlineQualityChange, OnlineQualityValue },
	{ "Channel Frame Dropping", false, NULL,             OnlineFrameDropChange, OnlineFrameDropValue },
	{ "Stop Channels Too Heavy", false, NULL,            OnlineStopSlowChange, OnlineStopSlowValue },
	{ "Channel Skip Deblocking Filter", true, NULL,      OnlineDeblockChange, OnlineDeblockValue },
	{ "Buffer Before Playing", true,  NULL,              OnlineCacheChange,   OnlineCacheValue }, // was "Cache Fill"
	{ "Check Certificates",    true,  NULL,              OnlineCheckCertsChange, OnlineCheckCertsValue },
	{ "Banner Screensaver",    true,  NULL,              OnlineBannersChange, OnlineBannersValue },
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

// ---------------------------------------------------------------------------
// The sections, in the order of the first settings screen
// ---------------------------------------------------------------------------

#define ITEMS(a) a, (int)(sizeof(a)/sizeof(a[0]))

const SettingSection settingSections[] = {
	{ MENU_SETTINGS_GLOBAL,      "General",                  false, ITEMS(generalItems),  GeneralLeave },
	{ MENU_SETTINGS_SCREEN,      "Screen",                   false, ITEMS(screenItems),   NULL },
	{ MENU_SETTINGS_VIDEOS,      "Videos",                   false, ITEMS(videoItems),    NULL },
	{ MENU_SETTINGS_MUSIC,       "Music",                    false, ITEMS(musicItems),    NULL },
	{ MENU_SETTINGS_SUBTITLES,   "Subtitles",                false, ITEMS(subtitleItems), NULL },
	{ MENU_SETTINGS_ARTWORK,     "Artwork and Screensaver",  false, ITEMS(artworkItems),  NULL },
	{ MENU_SETTINGS_ONLINEMEDIA, "Online Media and Radio",   false, ITEMS(onlineItems),   NULL },
};
const int settingSectionCount = (int)(sizeof(settingSections)/sizeof(settingSections[0]));

const SettingSection *FindSettingSection(int menu)
{
	for(int i = 0; i < settingSectionCount; i++)
		if(settingSections[i].menu == menu)
			return &settingSections[i];
	return NULL;
}

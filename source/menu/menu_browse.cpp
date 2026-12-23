/****************************************************************************
 * WiiMC
 * Tantric 2009-2012
 *
 * menu_browse.cpp
 * The file browser screens - videos, music, online media and DVD
 * Split from menu.cpp
 ***************************************************************************/

#include <gccore.h>
#include <ogcsys.h>
#include <stdio.h>
#include <unistd.h>
#include <string.h>
#include <sys/stat.h>
#include <wiiuse/wpad.h>
#include <ogc/lwp_watchdog.h>

#include "libwiigui/gui.h"
#include "devices/dlna.h" // DLNA Folder Memory (fix322)
#include "menu.h"
#include "messages.h" // MessageShow, MessageAskRetry (docs/ERRORS.md)
#include "menu_internal.h"
#include "menu_userlists.h"
#include "userlists.h"
#include "look/look.h" // new look (docs/LOOK.md)
#include "menu_letterjump.h" // the page pill: go to a letter
#include "menu_pathline.h"   // the line under the bar of the areas
#include "pointer.h" // fileBrowserRows: rows of the list on screen
#include "player_state.h" // names shared with the other menu files
#include "errors.h"       // WII_ERROR_*, WiiErrorStoppedPlayback (docs/ERRORS.md)
#include "wiimc.h"
#include "versioncheck.h"
#include "settings.h"
#include "player.h"
#include "input.h"      // remoteHeld
#include "fileop.h"
#include "filebrowser.h"
#include "musicplaylist.h"
#include "menu_nonstop.h" // NonStopTakeStart
#include "songtitles.h"
#include "utils/gettext.h"
#include "utils/http.h"
#include "filelist.h"
#include "video.h" // videoScreenshot, vmode: the paused frame in the strip (fix287)

extern "C" {
#include "mplayer/stream/url.h"
}
#include "threads.h" // ThreadStart, ThreadJoin (docs/THREADS.md)
#include "menu_screenarea.h"
#include "appfiles.h" // AppFilePath: the files in the app folder

// stack of the cover thread: only MenuBrowse() starts it
#define THUMB_STACK (64*1024)
static u8 thumbstack[THUMB_STACK] ATTRIBUTE_ALIGN (32);

// WitFLIX: the poster of Online Media on a card: a soft shadow, a dark mat
// and a line of the accent colour. Drawn with the picture, so it follows it
// (fade, screensaver) and is gone when there is no picture
#define POSTER_PAD 6
class PosterImage : public GuiImage
{
	public:
		void Draw()
		{
			if(IsVisible() && GetImage() && width > 0 && height > 0)
			{
				// where the picture is drawn: scaled around its middle
				f32 sx = GetScaleX(), sy = GetScaleY();
				f32 w = width * sx, h = height * sy;
				f32 x = GetLeft() - width * (sx - 1) / 2 - POSTER_PAD;
				f32 y = GetTop() - height * (sy - 1) / 2 - POSTER_PAD;
				w += 2 * POSTER_PAD;
				h += 2 * POSTER_PAD;
				int a = GetAlpha();
				GXColor shadow = {0, 0, 0, (u8)(110 * a / 255)};
				GXColor none = {0, 0, 0, 0};
				GXColor mat = look.popup, line = look.ring;
				mat.a = a;
				line.a = a;
				LookDrawBox(x + 4, y + 5, w, h, 12, shadow, none, 0);
				LookDrawBox(x, y, w, h, 12, mat, line, 2);
			}
			GuiImage::Draw();
		}
};

extern bool isDynamic;
extern int wii_error; // to display a specific error when loading fails

static void CloseLoadedVideo(const char *why);

extern char onlinePLS[];

// "+" held this long in the Music list adds the whole folder (fix172)
#define PLUS_HOLD_MS 700

// "+" still down, on any controller (the same keys as trigPlus)
static bool PlusHeld()
{
	if(remoteHeld & (WPAD_BUTTON_PLUS | WPAD_CLASSIC_BUTTON_PLUS)) // fix187
		return true;
	if(userInput[0].pad.btns_h & PAD_BUTTON_Y)
		return true;
	return (userInput[0].cpad.data.down & CTR_BUTTON_Y) != 0;
}

// "-" still down, on any controller (the same keys as trigMinus)
static bool MinusHeld()
{
	if(remoteHeld & (WPAD_BUTTON_MINUS | WPAD_CLASSIC_BUTTON_MINUS))
		return true;
	if(userInput[0].pad.btns_h & PAD_BUTTON_X)
		return true;
	return (userInput[0].cpad.data.down & CTR_BUTTON_X) != 0;
}

// Volume with "+" and "-" in an Online Media list while a radio plays
// (fix261; in the Music area these keys handle the playlist). As in the
// video and music players: one step every 30 ms while the key is down
// (fix265, before a 400 ms pause after the first step); the volume bar of
// the strip shows the level and closes 2 s after the last change
#define VOLUME_REPEAT_FIRST_MS 30
#define VOLUME_REPEAT_MS       30
#define VOLUME_BAR_SHOWN_MS    2000
// PATHBAR_*, PILL_W: menu_pathline.h (the line with the path, Sort, page)
#define B_HOLD_MS              700 // B held this long: back to the sources
#define B_GAP_MS               150 // B not seen this long: released

static void OnlineMediaVolumeKeys()
{
	// a step at once, then one every 30 ms (the keys manager, keys.h)
	static KeyRepeat rep = KEY_REPEAT(VOLUME_REPEAT_FIRST_MS, VOLUME_REPEAT_MS);
	static u64 lastChange = 0;   // when the bar was last updated

	int dir = 0;
	if(Player_IsPlaying() && Player_IsAudioOnly())
	{
		if(PlusHeld()) dir = 1;
		else if(MinusHeld()) dir = -1;
	}

	u64 now = gettime();
	bool step = KeyRepeatUpdate(&rep, dir);

	if(step)
	{
		WiiSettings.volume += dir;
		if(WiiSettings.volume > 100) WiiSettings.volume = 100;
		if(WiiSettings.volume < 0) WiiSettings.volume = 0;
		Player_SetVolume(WiiSettings.volume);
		volumePopup->Show(WiiSettings.volume); // the window in the middle (look.h)
		lastChange = now;
	}
	else if(lastChange && !dir && diff_usec(lastChange, now) > VOLUME_BAR_SHOWN_MS*1000)
	{
		lastChange = 0;
		HideAudioVolumeLevelBar();
	}
}

// the Music list is showing the playlist itself, not a folder
static bool ViewingPlaylist()
{
	BrowserLock();
	bool in = browser.dir[0] != 0 && browser.first && browser.first->display &&
		strcmp(browser.first->display, "Exit Playlist") == 0;
	BrowserUnlock();
	return in;
}

/****************************************************************************
 * MenuBrowse
 ***************************************************************************/

extern "C" int verbose; // MPlayer message verbosity (mp_msg.c)

// One station on several servers (fix262, the list is recognized by
// ParsePlaylistFile): the addresses to try in order. While a server that is
// not the last one is tried, LoadNewFile() does not show the error, so the
// next one can be tried; loadServerFailed says that the server did not
// answer (and not that B cancelled or the network is off)
#define MAX_STATION_SERVERS 8
static char *stationServers[MAX_STATION_SERVERS];
static int stationServerCount = 0;
static bool quietLoadError = false;
static bool loadServerFailed = false;

static void ClearStationServers()
{
	for(int k = 0; k < stationServerCount; k++)
		free(stationServers[k]);
	stationServerCount = 0;
}

// a server chosen in the list of one station on several servers (the list
// is shown, user 24/11): it first, then the others in their order, kept in
// case it does not answer
static void StationServersFrom(BROWSERENTRY *chosen)
{
	ClearStationServers();
	if(!chosen || !chosen->file)
		return;
	stationServers[stationServerCount++] = strdup(chosen->file);
	for(BROWSERENTRY *e = browser.first; e && stationServerCount < MAX_STATION_SERVERS; e = e->next)
	{
		if(e == chosen || e->type != TYPE_FILE || !e->file || !IsWebAddress(e->file))
			continue;
		char *u = strdup(e->file);
		if(u)
			stationServers[stationServerCount++] = u;
	}
	if(!stationServers[0])
		stationServerCount = 0;
}

int LoadNewFile()
{
	BrowserRememberView(); // the folder as it is now, for B out of the file
	// debug level 3-4: MPlayer also writes its detailed messages (e.g. about
	// the HTTP connection) into the log kept in memory for wiimc_error_log.txt
	verbose = (WiiSettings.debug >= 3) ? 1 : 0;

	// a video is still paused behind the menu (e.g. a song is started from
	// the Music area): close it properly first, otherwise its picture and its
	// title stayed behind the music player
	if(VideoImgVisible())
	{
		char file[1024], display[128];
		snprintf(file, sizeof(file), "%s", loadedFile);
		snprintf(display, sizeof(display), "%s", loadedFileDisplay);
		CloseLoadedVideo("another file opens");
		snprintf(loadedFile, 1024, "%s", file);
		snprintf(loadedFileDisplay, 128, "%s", display);
	}

	snprintf(lastLoadFile, sizeof(lastLoadFile), "%s", loadedFile);
	HeapCheck("LoadNewFile");

	// a radio from Online Media: its picture in the music strip (fix266);
	// the logo of the list entry when the song has no cover
	loadedNameFromList = false;
	// the area of the list: from the player (a station changed there,
	// StationStep) the one it was opened from
	int fromArea = menuCurrent == MENU_PLAYER ? menuPrevious : menuCurrent;
	if(fromArea == MENU_BROWSE_ONLINEMEDIA && IsWebAddress(loadedFile))
	{
		char logo[512] = "", list[USERLIST_NAME_LEN];
		BrowserLock();
		// from one of the user's lists: the name given there is shown, not
		// the one the server sends (the user renamed it)
		loadedNameFromList = UserListFromPath(browser.dir, list, sizeof(list)) && loadedFileDisplay[0];
		if(browser.selIndex && browser.selIndex->file && browser.selIndex->image &&
			strcmp(browser.selIndex->file, loadedFile) == 0 && IsWebAddress(browser.selIndex->image))
			snprintf(logo, sizeof(logo), "%s", browser.selIndex->image);
		BrowserUnlock();
		RadioCoverStation(loadedFile, logo);
	}
	else
		RadioCoverStation(NULL, NULL);

	if(!ChangeInterface(loadedFile, NOTSILENT))
		return 0;

	PlayerOpeningBegin(fromArea); // player_state.cpp: the file is kept with the area it comes from

	ResetVideos();
	DisableVideoImg();
	Player_Open();

	SetNowPlayingLine(1, NULL);
	SetNowPlayingLine(2, NULL);
	SetNowPlayingLine(3, NULL);
	
	//dynamic themes, this is too much
/*	if(isDynamic) {
		ApplyTheme(); // theme=dynamic: another theme
	} */

	// wait until MPlayer is ready to take control (or return control).
	// B gives up (fix206: a TV channel took so long that the user had to
	// close WiiMC). Only a new press counts: B may still be down from before
	// (the progress thread reads B and asks the player to give up; a slow
	// server can still take some seconds, "Cancelling..." meanwhile)
	SetLoadingCancelable(2);
	while(!guiShutdown && !Player_HasGuiControl())
		usleep(THREAD_SLEEP);
	SetLoadingCancelable(0);
	bool cancelled = LoadingCancelled();

	if(cancelled && !guiShutdown)
	{
		// a video that started anyway is handled below as usual; otherwise
		// back to the list without an error message
		if(!Player_IsPlaying())
		{
			// the log of an opening given up with B (fix269: a channel that
			// stays loading left no trace, e.g. Pluto TV with fix268)
			SaveDebugLog("opening cancelled with B", loadedFile);
			CancelAction();
			PlayerHelpersResume(HELPER_DEVICE, "opening cancelled");
			printf("gui: opening cancelled, back to the list\n");
			MusicPlaylistForget("opening cancelled");
			PlayerOpeningEnd("cancelled with B");
			return 0;
		}
	}

	if(guiShutdown)
	{
		MusicPlaylistForget("a video plays");
		PopulateVideoPlaylist();
		
		PlayerOpeningEnd("video");
		return 1; // playing a video
	}

	// failed or we are playing audio
	PlayerHelpersResume(HELPER_DEVICE, "the menu keeps the screen");

	if(!Player_IsAudioOnly())
	{
		MusicPlaylistForget("the file did not open as audio");
		loadServerFailed = true;

		if(quietLoadError) // another server of the same station follows (fix262)
		{
			printf("menu: server did not answer, trying the next one: %s (error %d)\n", loadedFile[0] ? loadedFile : lastLoadFile, wii_error);
			wii_error = 0;
		}
		else if(!ShowVideoError())
		{
			SaveDebugLog("Error loading file! (no specific reason)", loadedFile[0] ? loadedFile : lastLoadFile);
			MessageShow(MSG_FILE_LOAD);
		}

		PlayerOpeningEnd("failed");
		return 0;
	}

	// we are playing audio

	// ...but if a video file from the Videos area plays without picture, its
	// video codec is not supported (e.g. HEVC): stop and say so instead of
	// silently playing it like a song
	if(menuCurrent == MENU_BROWSE_VIDEOS)
	{
		char ext[7];
		GetExt(loadedFile, ext);

		if(IsVideoExt(ext) && !IsAudioExt(ext))
		{
			Player_Stop();
			Player_WaitStopped();

			MusicPlaylistForget("video codec not supported");
			ShowVideoCodecError();
			PlayerOpeningEnd("video codec not supported");
			return 0;
		}
	}

	// clear any play icons
	BrowserLock(); // the parse thread may still be filling the list
	BROWSERENTRY *i = browser.first;
	while(i)
	{
		if(i->icon == ICON_PLAY)
		{
			if(menuCurrent == MENU_BROWSE_ONLINEMEDIA)
				i->icon = ICON_NONE;
			else if(MusicPlaylistFind(i))
				i->icon = ICON_FILE_CHECKED;
			else
				i->icon = ICON_FILE;
		}
		i = i->next;
	}
	BrowserUnlock();

	FindFile(); // try to find this file
	findLoadedFile = 2; // trigger browser to update

	Player_SetVolume(WiiSettings.volume);

	Player_SetPaused(false); // unpause playback

	// update the audio bar
	if(Player_GetDuration() > 0)
	{
		audiobarProgressBtn->SetVisible(true);
		audiobarProgressBtn->SetState(STATE_DEFAULT);
		audiobarProgressMidImg->SetVisible(true);
	}
	else // this is a stream - hide progress bar
	{
		audiobarProgressBtn->SetVisible(false);
		audiobarProgressBtn->SetState(STATE_DISABLED);
		audiobarProgressLeftImg->SetVisible(false);
		audiobarProgressMidImg->SetVisible(false);
		audiobarProgressLineImg->SetVisible(false);
		audiobarProgressRightImg->SetVisible(false);
	}
	PlayerOpeningEnd("audio");
	return 2; // playing audio
}


static GuiFileBrowser *fileBrowser = NULL;
bool loadedNameFromList = false; // menu_internal.h

void UpdateBrowser()
{
	if(!fileBrowser)
		return;
	
	fileBrowser->TriggerUpdate();
}

/****************************************************************************
 * CloseLoadedVideo
 *
 * Ends the video that is paused in the background (Home in the browser or
 * the X on the Resume bar). MPlayer saves the restore point as usual.
 ***************************************************************************/
// Gives the entries marked as playing (green icon) their normal icon back:
// the check mark if the video has a resume point now. Returns true if any.
static bool ClearPlayIcons()
{
	char path[MAXPATHLEN];
	bool found = false;

	BrowserLock(); // the parse thread may still be filling the list
	for(BROWSERENTRY *i = browser.first; i; i = i->next)
	{
		if(i->icon != ICON_PLAY)
			continue;
		found = true;
		i->icon = ICON_NONE;
		if(menuCurrent == MENU_BROWSE_VIDEOS && i->type == TYPE_FILE)
		{
			i->icon = ICON_VIDEO; // new look
			GetFullPath(i, path);
			if(Player_FindRestorePoint(path, GetPartitionLabel(path)))
				i->icon = ICON_CHECK;
		}
	}
	BrowserUnlock();
	return found;
}

// A video that ended by itself, or was stopped from the player, is not
// playing any more: drop its green icon and forget it (otherwise every new
// reading of the folder put the icon back next to it). Music has its own
// handling of the playing song.
static void ForgetFinishedVideo()
{
	static u64 lastCheck = 0;

	if(menuCurrent != MENU_BROWSE_VIDEOS && menuCurrent != MENU_BROWSE_ONLINEMEDIA)
		return;
	if(lastCheck && diff_usec(lastCheck, gettime()) < 500*1000)
		return; // twice a second is plenty
	lastCheck = gettime();

	if(VideoImgVisible() || Player_IsPlaying() || Player_IsStopping())
		return; // a video is loaded (paused in the menu) or still playing

	if(!Player_IsAudioOnly())
	{
		loadedFile[0] = 0;
		loadedFileDisplay[0] = 0;
	}
	if(ClearPlayIcons())
		UpdateBrowser();
}

static void CloseLoadedVideo(const char *why)
{
	if(!PlayerCloseVideo(why)) // player_state.cpp
		return;

	nowPlaying->SetVisible(false);

	// the green "playing" icon stayed next to the closed video
	ClearPlayIcons();
	UpdateBrowser();
}

void MenuBrowse(int menu)
{
	ShutoffRumble();
	thumbIndex = NULL; // the entries are freed now: the cover thread must not use them
	CancelParse(); // a paused folder must not be read on into the emptied list
	ResetFiles();

	// the folder this area was left in (filebrowser.cpp, docs/NAVIGATION.md)
	const char *areaFolder = AreaFolderToOpen(menu); // not a network folder without network
	if(!areaFolder)
		return;
	strcpy(browser.dir, areaFolder);

	browser.menu = menu;

	GuiTrigger trigPlus;
	trigPlus.SetButtonOnlyTrigger(-1, WPAD_BUTTON_PLUS | WPAD_CLASSIC_BUTTON_PLUS, PAD_BUTTON_Y, CTR_BUTTON_Y);

	GuiTrigger trigMinus;
	trigMinus.SetButtonOnlyTrigger(-1, WPAD_BUTTON_MINUS | WPAD_CLASSIC_BUTTON_MINUS, PAD_BUTTON_X, CTR_BUTTON_X);

	GuiButton upOneLevelBtn(0,0);
	upOneLevelBtn.SetTrigger(trigB);
	upOneLevelBtn.SetSelectable(false);

	// fix321: a line above the list says where it is ("SMB: Casa > Serie"),
	// with a big Sources button; B held down does the same. Videos and Music
	// (the user's choice: comfort before the number of rows)
	bool showPath = (menu == MENU_BROWSE_VIDEOS || menu == MENU_BROWSE_MUSIC || menu == MENU_BROWSE_ONLINEMEDIA);
	const int listTop = showPath ? PATHBAR_Y + PATHBAR_H + 10 : PATHBAR_Y; // 120: the first row as in the drafts
	GuiImage pathBg; // new look: no band behind the path, nothing drawn
	char pathText[300] = "";
	char pathShownFor[MAXPATHLEN] = "\x01"; // never a path: the first check fills it
	// the line under the bar of the areas: path, Sort, page (menu_pathline.cpp,
	// shared with the simulator)
	PathLine pl(menu);
	GuiButton &sourcesBtn = pl.sourcesBtn;
	GuiButton &sortBtn = pl.sortBtn;
	GuiButton &pageBtn = pl.pageBtn;
	// B held down: back to the sources. The state of the buttons is read in
	// more than one place, and a held button can look released for a
	// moment: released only after B_GAP_MS without it (keys.h)
	KeyHold bHold = KEY_HOLD_GAP(B_HOLD_MS, B_GAP_MS, "B (back to the sources)");
	int dlnaChangesSeen = DLNAListChanges(); // DLNA Folder Memory (fix322)

	if(isDynamic) {
		ApplyTheme(); // theme=dynamic: another theme
	}
	
	// The paused video (fix287, the user's choice "A" among three drawings):
	// a strip like the music one (menu_audiobar.cpp: same place, size, frame
	// and colours) instead of the old full-width "Title   Resume > | X" bar:
	// the frame where the video stopped, its title, "52:10 / 2:13:40" and a
	// thin line of the part watched; Play and X with tooltips. A click on the
	// picture or on the title resumes too.
	//   resumeBar     the strip (a window: removing it removes all of it)
	//   backBtn       over picture and title: resume (lights up when pointed)
	//   resumePlayBtn the Play icon: resume
	//   closeVideoBtn the X: close the video
	// the new look: as the music strip of the drafts (pl-Mini): 568x60, 30
	// px from the bottom; the frame 44 high, the title, under it the time,
	// the line (6 px) and the length; play (44) and X (36) on the right
	#define VSTRIP_W (screenwidth - 2 * LOOK_MARGIN) // 568 in 4:3; in 16:9 as wide as the list (user 26/11)
	#define VSTRIP_H 60
	#define VSTRIP_THUMB_H 44
	#define VSTRIP_TEXT_END (VSTRIP_W - 12 - 36 - 10 - 44 - 10)
	const int vstripThumbW = screenwidth > 640 ? 76 : 56; // 16:9 or 4:3, multiple of 4
	const int vstripTextX = 12 + vstripThumbW + 10;
	GuiWindow resumeBar(VSTRIP_W, VSTRIP_H);
	resumeBar.SetAlignment(ALIGN_CENTRE, ALIGN_BOTTOM);
	resumeBar.SetPosition(0, -30); // where the music strip goes
	// never in focus: the main window gave it the focus and its arrow
	// navigation used up the repeat of a held up/down (static timers of
	// GuiTrigger), so the list moved one row per press while a video was
	// paused (as audiobar->SetFocus(-1) in the music player)
	resumeBar.SetFocus(-1);
	// new look (docs/LOOK.md): a drawn panel of the theme with a ring
	LookBox vstripEdge(VSTRIP_W, VSTRIP_H, look.strip, 12);
	vstripEdge.SetRing(look.panelRing, 3); // as the music's mini player (27/11)
	GuiImage vstripBg; // nothing: the panel above is the whole strip
	LookBox vstripHover(VSTRIP_TEXT_END + 4, VSTRIP_H - 6, look.stripHover, 10);
	vstripHover.SetPosition(3, 3);
	vstripHover.SetCorners(LOOK_CORNERS_LEFT); // round as the strip on the left only (user 27/11)
	// the paused frame (the picture behind the menu, video.cpp TakeScreenshot)
	// drawn small: same texture, scaled
	GuiImage vstripThumb;
	vstripThumb.SetImage(videoScreenshot, vmode->fbWidth, vmode->efbHeight);
	vstripThumb.SetScaleX(vstripThumbW / (float)vmode->fbWidth);
	vstripThumb.SetScaleY(VSTRIP_THUMB_H / (float)vmode->efbHeight);
	vstripThumb.SetPosition(12, (VSTRIP_H - VSTRIP_THUMB_H) / 2);
	char vstripTitleText[128] = "";
	GuiText vstripTitle(NULL, 18, look.text);
	vstripTitle.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	vstripTitle.SetPosition(vstripTextX, 6);
	vstripTitle.SetMaxWidth(VSTRIP_TEXT_END - vstripTextX);
	GuiText vstripTime(NULL, LOOK_TEXT2, look.text2);   // "0:25" left of the line
	vstripTime.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	vstripTime.SetPosition(vstripTextX, 30);
	GuiText vstripLen(NULL, LOOK_TEXT2, look.text2);    // "5:00" right of it
	vstripLen.SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
	vstripLen.SetPosition(VSTRIP_TEXT_END - VSTRIP_W, 30);
	// the line: as long as the room between the times ("1:02:03" fits)
	#define VSTRIP_LINE_X (vstripTextX + 44)
	#define VSTRIP_LINE_W (VSTRIP_TEXT_END - 44 - VSTRIP_LINE_X)
	LookBox vstripLineBg(VSTRIP_LINE_W, 6, look.track, 3);
	vstripLineBg.SetPosition(VSTRIP_LINE_X, 39);
	LookBox vstripLineFill(6, 6, look.fill, 3);
	vstripLineFill.SetPosition(VSTRIP_LINE_X, 39);
	vstripLineFill.SetVisible(false);
	char vstripTimeShown[48] = "";
	u64 vstripTimeAt = 0;

	GuiButton backBtn(VSTRIP_W - 96, VSTRIP_H);
	backBtn.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	backBtn.SetImageOver(&vstripHover);
	backBtn.SetTrigger(trigA);
	backBtn.SetSelectable(false);

	// the drafts: round buttons (play in the colour of the chosen row)
	GuiImageData resumePlayData(look_plm_play_png); // the mini player's (24 px)
	GuiImage resumePlayImg(&resumePlayData);
	resumePlayImg.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	resumePlayImg.SetTint(look.text);
	LookBox resumePlayBox(44, 44, look.button, 22);
	resumePlayBox.SetRing(look.mainRing, 3); // the main button, as Pause (none in the built-in themes)
	LookBox resumePlayOver(44, 44, look.button, 22);
	resumePlayOver.SetRing(look.mainRingOn, 2);
	GuiTooltip resumePlayTip("Resume");
	resumePlayTip.SetAbove(true);
	GuiButton resumePlayBtn(44, 44);
	resumePlayBtn.SetPosition(VSTRIP_W - 12 - 36 - 10 - 44, (VSTRIP_H - 44) / 2);
	resumePlayBtn.SetImage(&resumePlayBox);
	resumePlayBtn.SetImageOver(&resumePlayOver);
	resumePlayBtn.SetIcon(&resumePlayImg);
	resumePlayBtn.SetTooltip(&resumePlayTip);
	resumePlayBtn.SetTrigger(trigA);
	resumePlayBtn.SetSelectable(false);
	resumePlayBtn.SetEffectGrow();

	// the x of the drafts, 16 px, not scaled: in the middle (photo of the
	// user 21/11: actionbar_close scaled by 0.55 was off centre)
	GuiImageData closeVideoData(look_x_png);
	GuiImage closeVideoImg(&closeVideoData);
	closeVideoImg.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	closeVideoImg.SetTint(look.text);
	LookBox closeVideoBox(36, 36, look.roundButton, 18);
	LookBox closeVideoImgOver(36, 36, look.roundOn, 18); // pointed at: roundOn (27/11, WiiMC Classic's halo)
	closeVideoImgOver.SetRing(look.ring, 2);
	GuiTooltip closeVideoTip("Close video");
	closeVideoTip.SetAbove(true);
	GuiButton closeVideoBtn(36, 36);
	closeVideoBtn.SetPosition(VSTRIP_W - 12 - 36, (VSTRIP_H - 36) / 2);
	closeVideoBtn.SetImage(&closeVideoBox);
	closeVideoBtn.SetImageOver(&closeVideoImgOver);
	closeVideoBtn.SetIcon(&closeVideoImg);
	closeVideoBtn.SetTooltip(&closeVideoTip);
	closeVideoBtn.SetTrigger(trigA);
	closeVideoBtn.SetSelectable(false);

	resumeBar.Append(&vstripEdge);
	resumeBar.Append(&vstripBg);
	resumeBar.Append(&backBtn); // its lit area goes under picture and title
	resumeBar.Append(&vstripThumb);
	resumeBar.Append(&vstripTitle);
	resumeBar.Append(&vstripTime);
	resumeBar.Append(&vstripLen);
	resumeBar.Append(&vstripLineBg);
	resumeBar.Append(&vstripLineFill);
	resumeBar.Append(&resumePlayBtn);
	resumeBar.Append(&closeVideoBtn);
	BrowseStrips strips; // the strip under the list (menu_strips.cpp)
	strips.Begin(menu, &resumeBar, showPath);
	PlayerRequestTake(PLAYER_REQ_CLOSE_VIDEO); // an old Home press is not for this list
	browseEnterTime = gettime();

	// the Sort icon: top right, before the logo (fix203: an icon with a menu
	// instead of the "Sort: Name" text, user's choice; menu_sortmenu.cpp).
	// Only for folders of files: Videos, Music. The arrow shows the direction,
	// the tooltip the order
	bool showSort = (menu == MENU_BROWSE_VIDEOS || menu == MENU_BROWSE_MUSIC);

	int play = -1;
	char origname[1024]; // store original filename when performing searches
	int pagesize = strips.RowsFor(strips.Initial());

	if(menu == MENU_BROWSE_ONLINEMEDIA || (WiiSettings.artwork && (menu == MENU_BROWSE_VIDEOS || menu == MENU_BROWSE_MUSIC)))
	{
		fileBrowser = new GuiFileBrowser(screenwidth-200, pagesize);
		fileBrowser->SetRightCutoff();
		thumbThreadHalt = 0; // before starting: the thread used to clear it itself and could miss a quick exit
		ThreadStart(&thumbthread, "ThumbThread", ThumbThread, NULL, thumbstack, THUMB_STACK, 60); // was the 8 KB default stack
	}
	else
	{
		fileBrowser = new GuiFileBrowser(screenwidth, pagesize);
	}

	fileBrowser->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	fileBrowser->SetPosition(0, listTop);

	if(menu == MENU_BROWSE_MUSIC)
		StartSongTitles(); // titles from the tags, if Song Names is Song Title

	GuiButton playlistAddBtn(0, 0);
	playlistAddBtn.SetTrigger(&trigPlus);
	playlistAddBtn.SetSelectable(false);

	GuiButton playlistResetBtn(0, 0);
	playlistResetBtn.SetTrigger(&trigMinus);
	playlistResetBtn.SetSelectable(false);

	// "+" pressed and not yet handled (fix172): 0, or when it went down
	// "+": a short press or held (keys.h)
	KeyHold plusHold = KEY_HOLD(PLUS_HOLD_MS, "+ (the whole folder to the playlist)");

	BROWSERENTRY *currentIndex = NULL;

	if(menu == MENU_BROWSE_ONLINEMEDIA)
	{
		if(!browserOnlineMedia.first)
		{
			// check if file exists
			struct stat buf;
			char filepath[1024];
			AppFilePath(APPFILE_ONLINEMEDIA, filepath, sizeof(filepath));

			if(stat(filepath, &buf) == 0)
				MessageShow(MSG_ONLINE_FILE_INVALID);
			//else
			//	ErrorPrompt("Online media file not found.");

			// the fallback list, unless the area opens on one of the user's
			// lists (they are on the card, not in onlinemedia.xml: Non-stop
			// music opens the favourite radios, user 25/11)
			char list[USERLIST_NAME_LEN];
			if(!UserListFromPath(browser.dir, list, sizeof(list)))
			{
				sprintf(filepath, "%s", onlinePLS);
				strcpy(browser.dir, filepath);
			}
			hide_onlinemediafolder = true;
			
		//	if(menuPrevious == MENU_BROWSE_ONLINEMEDIA)
		//		menuPrevious = MENU_BROWSE_VIDEOS;
		//	UndoChangeMenu();
		//	goto done;
		}

		thumbImg = new PosterImage;
		thumbImg->Watch("panel cover"); // the flashes seen on the Wii (21/11)
		thumbImg->SetVisible(false);
		// WitFLIX: a little lower, room for the card around the poster
		ArtworkPanelPlace(-34, listTop + 1 + POSTER_PAD);
		mainWindow->Append(thumbImg);
		
		// PLX desc/year
		fileYear = new GuiText(NULL, 16, (GXColor){200, 200, 200, 255});
		fileYear->SetAlignment(ALIGN_RIGHT, ALIGN_BOTTOM);
		fileYear->SetPosition(-26, -107);
		
		fileInfo = new GuiText(NULL, 14, look.text);
		fileInfo->SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
		fileInfo->SetPosition(CONF_GetAspectRatio() == CONF_ASPECT_16_9 ? 608 : 396, -92);
		fileInfo->SetWrap(true, 230);
		mainWindow->Append(fileInfo);
		mainWindow->Append(fileYear);
	} else if ((menu == MENU_BROWSE_VIDEOS || menu == MENU_BROWSE_MUSIC) && WiiSettings.artwork) {
		thumbImg = new GuiImage;
		thumbImg->Watch("panel cover"); // the flashes seen on the Wii (21/11)
		thumbImg->SetVisible(false);
		ArtworkPanelPlace(-34, listTop + 1); // under the path line (menu_artwork.cpp)
		mainWindow->Append(thumbImg);
		
		fileYear = new GuiText(NULL, 16, (GXColor){200, 200, 200, 255});
		fileYear->SetAlignment(ALIGN_RIGHT, ALIGN_BOTTOM);
	//	fileYear->SetVisible(false);
		fileYear->SetPosition(-26, -107);
		// description
		fileInfo = new GuiText(NULL, 14, look.text);
		fileInfo->SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	//	fileInfo->SetVisible(false);
		fileInfo->SetPosition(CONF_GetAspectRatio() == CONF_ASPECT_16_9 ? 608 : 396, -92);
		fileInfo->SetWrap(true, 230);
		mainWindow->Append(fileInfo);
		mainWindow->Append(fileYear);
	}

	strips.SetList(fileBrowser);

	if(strips.Initial() == STRIP_VIDEO) // a video is loaded
	{
		if(!nowPlaying->IsVisible())
		{
			// This fixes the filenames with a "."
			if(!WiiSettings.hideExtensions)
				StripExt(loadedFileDisplay);
			
			nowPlaying->SetText(loadedFileDisplay);
			nowPlaying->SetVisible(true);
		}

		// the strip of the paused video (fix287)
		snprintf(vstripTitleText, sizeof(vstripTitleText), "%s", loadedFileDisplay);
		vstripTitle.SetText(vstripTitleText);
		mainWindow->Append(&resumeBar); // the strip it begins with (BrowseStrips)
	}
	ResumeGui();

	// populate initial directory listing

	// check if USB drive is not yet mounted - delay if not
	static bool firstLoad = true;
	if(firstLoad && strncmp(browser.dir, "usb", 3) == 0 && !ChangeInterface(browser.dir, false))
	{
		firstLoad = false; // only do this on initial application load
		
		// wait to see if USB mounts soon
		int progsleep = 400000;

		while(progsleep > 0 && !guiShutdown)
		{
			if(ChangeInterface(browser.dir, false))
				break;
			usleep(THREAD_SLEEP);
			progsleep -= THREAD_SLEEP;
		}

		// still not mounted - wait an additional 8 seconds
		if(!ChangeInterface(browser.dir, false))
		{
			mainWindow->Append(disabled);
			mainWindow->SetState(STATE_DISABLED);
			ShowAction("Loading...");
			SetLoadingCancelable(3); // B: stop waiting, show the sources (fix299)
			u64 start = gettime();
			usleep(THREAD_SLEEP);

			while(diff_sec(start, gettime()) < 8 && !guiShutdown && !LoadingCancelled())
			{
				if(ChangeInterface(browser.dir, false))
					break;
				usleep(THREAD_SLEEP);
			}
			SetLoadingCancelable(0);
			if(LoadingCancelled())
				browser.dir[0] = 0; // the list of sources
		}
	}

	bool webStart = IsWebAddress(browser.dir);
	if(webStart)
	{
		mainWindow->Append(disabled);
		mainWindow->SetState(STATE_DISABLED);
		ShowAction("Loading...");
		SetLoadingCancelable(1); // B stops the web requests (fix299, as fix207)
	}

	BrowserChangeFolder(false);

	if(webStart)
	{
		SetLoadingCancelable(0);
		http_cancel = false; // set by B, if pressed: the next requests must work
	}

	if(mainWindow->Find(disabled))
	{
		CancelAction();
		mainWindow->Remove(disabled);
		mainWindow->SetState(STATE_DEFAULT);
	}

	if(findLoadedFile == 2)
	{
		findLoadedFile = 0;
		fileBrowser->TriggerUpdate();
	}

	// Non-stop music (menu_nonstop.cpp): the favourite radios opened for its
	// radio, which starts here, selected, as if chosen in the list
	bool nonStopHere = false;
	char nonStopUrl[512], nonStopName[128];
	if(menu == MENU_BROWSE_ONLINEMEDIA && NonStopTakeStart(nonStopUrl, sizeof(nonStopUrl), nonStopName, sizeof(nonStopName)))
	{
		char full[MAXPATHLEN];
		int n = 0;
		BrowserLock();
		for(BROWSERENTRY *e = browser.first; e; e = e->next, n++)
		{
			if(e->type != TYPE_FILE || !e->file)
				continue;
			GetFullPath(e, full);
			if(strcmp(full, nonStopUrl) == 0 || strcmp(e->file, nonStopUrl) == 0)
			{
				browser.selIndex = e;
				nonStopHere = true;
				break;
			}
		}
		BrowserUnlock();
		if(!nonStopHere)
			printf("non-stop: %d entries in %s\n", n, browser.dir);
		fileBrowser->TriggerUpdate();
		printf("non-stop: %s %s in the list\n", nonStopName, nonStopHere ? "selected" : "not found");
	}

	SuspendGui();
	mainWindow->Append(fileBrowser);
	mainWindow->Append(&upOneLevelBtn);
	if(showPath)
	{
		mainWindow->Append(&pathBg);
		pl.AppendTo(mainWindow, showSort);
	}
	else if(showSort)
		mainWindow->Append(&sortBtn);
	ResumeGui();

	// the music strip is made ready in every area with a list: Music has it
	// always, Online Media and Videos while music plays (PlayerStripFor), and a
	// song may start later (before fix363 Videos skipped this and a song
	// started there showed the bar as the last area had left it)
	if(menu == MENU_BROWSE_MUSIC || menu == MENU_BROWSE_ONLINEMEDIA || menu == MENU_BROWSE_VIDEOS)
	{
		SuspendGui();
		audiobar->SetState(STATE_DEFAULT);
		HideAudioVolumeLevelBar();

		if(menu == MENU_BROWSE_MUSIC) // add playlist functionality
		{
			AudiobarPlaylistButtons(true);
			mainWindow->Append(&playlistAddBtn);
			mainWindow->Append(&playlistResetBtn);
			mainWindow->Append(audiobar);
		}
		else // Online Media, Videos: the playlist buttons only with a song of the playlist (fix364)
		{
			AudiobarPlaylistButtons(PlayerPlaylistPlaying());

			if(strips.Initial() == STRIP_MUSIC) // the strip it begins with (BrowseStrips)
				mainWindow->Append(audiobar);
		}
		SetAudiobarWide(false); // the strip, with the buttons shown packed on the right

		if(Player_GetDuration() == 0)
		{
			audiobarProgressBtn->SetVisible(false);
			audiobarProgressBtn->SetState(STATE_DISABLED);
			audiobarProgressLeftImg->SetVisible(false);
			audiobarProgressMidImg->SetVisible(false);
		}
		ResumeGui();
	}

	if(nonStopHere && StartStation(nonStopUrl, nonStopName, true))
		ChangeMenu(MENU_PLAYER); // the big player, as a radio chosen here (fix447)

	while(menuCurrent == menu && !guiShutdown)
	{
		CheckFontLevel(); // names or titles in Japanese/Chinese/Korean: load the font for them
		UpdateNotice(); // takes the notice of "+" held down when its time is over
		VersionCheckNotice(); // WitFLIX: a newer version was found (versioncheck.cpp)
		usleep(THREAD_SLEEP);

		// DLNA Folder Memory (fix322): the folder shown is read again in the
		// background; when it came back different, the list is made again
		// from memory, the same entry selected
		if(WiiSettings.dlnaFolderMemory && strncmp(browser.dir, "dlna:", 5) == 0)
		{
			DLNAKeepFresh(browser.dir);
			int changes = DLNAListChanges();
			if(changes != dlnaChangesSeen && fileBrowser->GetState() != STATE_DISABLED &&
				!(userInput[0].wpad->btns_h & WPAD_BUTTON_A))
			{
				dlnaChangesSeen = changes;
				char keep[MAXPATHLEN] = "";
				if(browser.selIndex && browser.selIndex->file)
					snprintf(keep, sizeof(keep), "%s", browser.selIndex->file);
				printf("browser: %s changed on the server, listed again\n", browser.dir);
				snprintf(browser.lastdir, sizeof(browser.lastdir), "%s", keep);
				BrowserChangeFolder(false);
				fileBrowser->TriggerUpdate();
			}
		}
		else
			dlnaChangesSeen = DLNAListChanges();

		if(showPath)
		{
			// the line with the path follows the list (fix321)
			if(strcmp(pathShownFor, browser.dir) != 0)
			{
				snprintf(pathShownFor, sizeof(pathShownFor), "%s", browser.dir);
				if(menu == MENU_BROWSE_ONLINEMEDIA)
					BrowserPathLabelOnline(pathText, sizeof(pathText)); // "Online Media > Radio > ..."
				else
					BrowserPathLabel(pathText, sizeof(pathText));
				bool inSource = browser.dir[0] != 0;
				pl.SetPath(inSource ? pathText : gettext(menu == MENU_BROWSE_ONLINEMEDIA ? "Online Media" : "Sources"), inSource);
				// the drafts (tema-Sorgenti): no Sort on the list of the sources
				// (taken out of the window: SetVisible(true) on the window would show it again)
				if(showSort && inSource != mainWindow->Find(&sortBtn))
				{
					SuspendGui();
					if(inSource)
						mainWindow->Append(&sortBtn);
					else
						mainWindow->Remove(&sortBtn);
					ResumeGui();
				}
			}

			// the page of the list (new look): "2/5", only text that changed
			{
				char p[16] = "";
				int rows = fileBrowserRows > 0 ? fileBrowserRows : 1;
				int n = browser.numEntries;
				if(n > rows)
				{
					int pages = (n + rows - 1) / rows;
					int cur = (browser.pageIndex + rows - 1) / rows + 1;
					if(cur > pages) cur = pages;
					snprintf(p, sizeof(p), "%d/%d", cur, pages);
				}
				pl.SetPage(p);
			}

			// B held down: back to the sources. The press itself already went
			// up one folder, as before
			bool bHeld = (userInput[0].wpad->btns_h & (WPAD_BUTTON_B | WPAD_CLASSIC_BUTTON_B)) ||
				(userInput[0].pad.btns_h & PAD_BUTTON_B);
			bool goSources = false;
			if(KeyHoldUpdate(&bHold, bHeld) == KEY_LONG)
				goSources = browser.dir[0] != 0;
			if(sourcesBtn.GetState() == STATE_CLICKED)
			{
				sourcesBtn.ResetState();
				goSources = browser.dir[0] != 0;
			}
			if(goSources)
			{
				fileBrowser->SetState(STATE_DISABLED);
				BrowserBackToSources(menu); // filebrowser.cpp
				fileBrowser->ResetState();
				fileBrowser->TriggerUpdate();
			}
		}

		// a video was stopped by MPlayer (e.g. too heavy) - tell the user why.
		// Also in Online Media (fix217: a channel stopped as too heavy, or
		// whose stream was lost, closed without a word). Which errors: the
		// catalogue (main/errors.cpp, docs/ERRORS.md)
		if(WiiErrorStoppedPlayback(wii_error) &&
			(menu == MENU_BROWSE_VIDEOS || menu == MENU_BROWSE_ONLINEMEDIA) && !PlayerIsOpening())
			ShowVideoError();
		// the network failed while something played (a radio that stopped
		// answering for 30 s, a song or video whose server was gone): say so
		// in every list, the music one too (docs/NETWORK.md). Before, a radio
		// closed without a word
		else if(wii_error == WII_ERROR_NET && !PlayerIsOpening() && !wiiIsPlaying())
			ShowVideoError();

		ForgetFinishedVideo();

		if(menu == MENU_BROWSE_ONLINEMEDIA)
			OnlineMediaVolumeKeys();

		// the page pill: go to a letter
		if(pageBtn.GetState() == STATE_CLICKED)
		{
			pageBtn.ResetState();
			int letter = LetterJumpAsk(fileBrowserRows > 0 ? fileBrowserRows : pagesize);
			// the rows may have taken the A of the window as a click (the
			// row under the pointer opened, bench): forget it, as Sort does.
			// The new selection is set with the GUI stopped: the list puts
			// back the one of its highlighted row otherwise (bench)
			SuspendGui();
			fileBrowser->ResetState();
			LetterJumpApply(letter, fileBrowserRows > 0 ? fileBrowserRows : pagesize);
			fileBrowser->TriggerUpdate();
			ResumeGui();
		}

		// the order of the folder: the Sort menu (fix203)
		if(sortBtn.GetState() == STATE_CLICKED)
		{
			sortBtn.ResetState();
			bool changed = SortMenu(menu, &sortBtn);
			SuspendGui(); // the list is reordered: the GUI must not draw it meanwhile
			pl.SortChanged();
			if(changed)
			{
				ResortBrowser();
				fileBrowser->ResetState();
				fileBrowser->TriggerUpdate();
			}
			ResumeGui();
			if(changed)
				SongTagsTakeResort(); // already sorted with every tag known
		}

		// the title thread has read the tags of the whole folder: track
		// numbers and titles can change the order (fix189). Only when the
		// order depends on them; the cursor stays on its song
		if(SongTagsTakeResort() && menu == MENU_BROWSE_MUSIC &&
		   (WiiSettings.musicSortMode == SORT_TRACK ||
		    (WiiSettings.musicSortMode == SORT_NAME && WiiSettings.songNames == SONG_NAMES_TITLE)))
		{
			SuspendGui(); // the list is reordered: the GUI must not draw it meanwhile
			ResortBrowserKeepCursor(fileBrowser->GetRows());
			fileBrowser->TriggerUpdate();
			ResumeGui();
		}

		// Home while music plays: stop it (pressing Home again exits)
		if(PlayerRequestTake(PLAYER_REQ_STOP_AUDIO))
		{
			if(PlayerStopAudio("Home")) // player_state.cpp
			{
				SuspendGui();
				SetNowPlayingLine(1, NULL);
				SetNowPlayingLine(2, NULL);
				SetNowPlayingLine(3, NULL);
				BrowserLock(); // taken after SuspendGui(), never the other way round
				for(BROWSERENTRY *i = browser.first; i; i = i->next)
				{
					if(i->icon != ICON_PLAY)
						continue;
					if(menu == MENU_BROWSE_MUSIC)
						i->icon = MusicPlaylistFind(i) ? ICON_FILE_CHECKED : ICON_FILE;
					else
						i->icon = ICON_NONE;
				}
				BrowserUnlock();
				// Online Media, Videos: the player bar goes away and the list gets
				// its space back (in the Music area the bar stays: it holds the playlist)
				if(menu != MENU_BROWSE_MUSIC && strips.Shown() == STRIP_MUSIC)
					strips.Show(STRIP_NONE, true);
				ResumeGui();
				fileBrowser->TriggerUpdate();
			}
		}

		// close the paused video: X on the Resume bar or Home
		bool closeClicked = (closeVideoBtn.GetState() == STATE_CLICKED);
		if(closeClicked || PlayerRequestTake(PLAYER_REQ_CLOSE_VIDEO))
		{
			closeVideoBtn.ResetState();

			// also from the Music area (the video stays loaded there)
			if(VideoImgVisible())
			{
				CloseLoadedVideo(closeClicked ? "X on its strip" : "Home");
				strips.DropVideoIfGone(false);
				fileBrowser->TriggerUpdate();
			}
		}

		if(findLoadedFile == 2)
		{
			findLoadedFile = 0;
			fileBrowser->TriggerUpdate();
		}

		// devices were inserted or removed - update the filebrowser!
		if(devicesChanged)
		{
			devicesChanged = false;

			if(appDeviceGoneTell) // docs/DEVICES.md: told once
			{
				appDeviceGoneTell = false;
				MessageShow(MSG_APP_DEVICE_GONE);
			}
			if(usbNotAnswering) // fix305: told once per drive
			{
				usbNotAnswering = false;
				MessageShow(MSG_USB_NOT_ANSWERING);
			}

			// video is no longer loaded - remove its strip
			strips.DropVideoIfGone(false);

			if(!ChangeInterface(browser.dir, SILENT))
			{
				fileBrowser->SetState(STATE_DISABLED);
	
				if(!BrowserChangeFolder(false))
					goto done;
	
				fileBrowser->ResetState();
			}
		}

		// up one level
		if(upOneLevelBtn.GetState() == STATE_CLICKED)
		{
			upOneLevelBtn.ResetState();

			if(browser.selIndex && browser.selIndex->file && IsWebAddress(browser.selIndex->file))
			{
				mainWindow->Append(disabled);
				mainWindow->SetState(STATE_DISABLED);
				ShowAction("Loading...");
			}
			if(browser.dir[0] != 0)
			{
				fileBrowser->SetState(STATE_DISABLED);
				browser.selIndex = browser.first;
				if(!BrowserChangeFolder())
				{
					CancelAction();
					mainWindow->Remove(disabled);
					mainWindow->SetState(STATE_DEFAULT);
					goto done;
				}
			}
			fileBrowser->ResetState();
			CancelAction();
			mainWindow->Remove(disabled);
			mainWindow->SetState(STATE_DEFAULT);
		}

		// update file browser based on arrow buttons
		// request guiShutdown if A button pressed on a file
		for(int i=0; i<fileBrowser->GetRows(); i++) // fewer with a bigger Row Size (fix322)
		{
			if(fileBrowser->fileList[i]->GetState() == STATE_CLICKED)
			{
				fileBrowser->fileList[i]->ResetState();

				// the row pressed is the one to open: the selection may already
				// have moved to the row the pointer went to next (fix308)
				BrowserLock();
				BROWSERENTRY *clicked = PositionToEntry(&browser, browser.pageIndex + i);
				if(clicked)
					browser.selIndex = clicked;
				BrowserUnlock();

				// a station or a list of My Lists: A held opens its
				// options, a press opens it (menu_userlists.cpp)
				if(UserListsHoldA(fileBrowser->fileList[i]->GetTop() - 24, fileBrowser->GetRows()))
				{
					fileBrowser->ResetState();
					fileBrowser->TriggerUpdate(); // the row chosen by the options, not the first
					continue;
				}

				// check corresponding browser entry
				if(!browser.selIndex || !browser.selIndex->file || browser.selIndex->type == TYPE_FOLDER)
				{
					fileBrowser->SetState(STATE_DISABLED);

					if(!BrowserChangeFolder())
						goto done;

					fileBrowser->ResetState();
					continue;
				}

				if(browser.selIndex->type == TYPE_SEARCH)
				{
					char query[100] = {0};
					char escquery[100*3+1];
					OnScreenKeyboard(query, 100);

					if(query[0] == 0)
						continue;

					strcpy(origname, browser.selIndex->file); // save original URL
					url_escape_string(escquery, query); // escape the string for use in a URL

					//check original url for first asterisk, wildcard
					bool wild = false;
					char *dCh = strstr(browser.selIndex->file, "*");
					if(dCh != NULL)
						wild = true; // append query replacing asterisk
					if(wild) {
						char* loc_ast;
						loc_ast = strrchr(browser.selIndex->file,'*');
						if (loc_ast != NULL)
						*loc_ast = 0;
					}

					// append query to search URL
					char tmp[1024];
					if(wild)
						snprintf(tmp, 1024, "%s%s%s", browser.selIndex->file, escquery, dCh+1);
					else
						snprintf(tmp, 1024, "%s%s", browser.selIndex->file, escquery);
					mem2_free(browser.selIndex->file, MEM2_BROWSER);
					browser.selIndex->file = mem2_strdup(tmp, MEM2_BROWSER);
				}

				// this is a file
				char ext[7];
				GetExt(browser.selIndex->file, ext);
				int numItems = 0;

				/*if(strncmp(browser.selIndex->file, "http://www.youtube.", 19) == 0)
				{
					if(!mainWindow->Find(disabled))
						mainWindow->Append(disabled);
					mainWindow->SetState(STATE_DISABLED);
					ShowAction("Loading...");

					char url[MAXPATHLEN + 1];

					if(LoadYouTubeFile(browser.selIndex->file, url))
					{
						snprintf(loadedFileDisplay, 128, "%s", browser.selIndex->display);
						strcpy(loadedFile, url);
						int res = LoadNewFile();
						strcpy(loadedFile, browser.selIndex->file);
						CancelAction();

						if(res == 1) // loaded a video file
							goto done;
					}
					CancelAction();
					mainWindow->Remove(disabled);
					mainWindow->SetState(STATE_DEFAULT);
					MessageShow(MSG_YOUTUBE_LOAD);
					continue;
				}*/

				// identified as a playlist, or file is an unrecognized audio or video extension or allowed protocol
				// parse as a playlist
				if(!IsAllowedExt(ext) && !browser.selIndex->media &&
					(browser.selIndex->type == TYPE_PLAYLIST ||
					IsPlaylistExt(ext) || 
					!IsAllowedProtocol(browser.selIndex->file) || 
					(IsWebAddress(browser.selIndex->file) && !IsInternetStream(browser.selIndex->file)))
					)
				{
					if(IsWebAddress(browser.selIndex->file))
					{
						mainWindow->Append(disabled);
						mainWindow->SetState(STATE_DISABLED);
						ShowAction("Loading...");
					}

					fileBrowser->SetState(STATE_DISABLED);
					// the name of the list in the folder: the station's name
					// when its servers have no title (fix262)
					char listDisplay[128];
					GetDisplay(browser.selIndex, listDisplay, sizeof(listDisplay));
					ClearStationServers();
					bool web = IsWebAddress(browser.selIndex->file);
					if(web)
						SetLoadingCancelable(1); // B stops the check of the address (fix207)
					numItems = BrowserChangeFolder();
					if(web)
					{
						SetLoadingCancelable(0);
						if(LoadingCancelled())
						{
							http_cancel = false;
							CancelAction();
							mainWindow->Remove(disabled);
							mainWindow->SetState(STATE_DEFAULT);
							fileBrowser->ResetState();
							continue;
						}
					}

					if(numItems > 1)
					{
						char ext2[7];
						bool singleFile = false;
						// read the list under the lock, but change folder
						// (it waits for the parse thread) without it
						BrowserLock();
						GetExt(browser.first->next->file, ext2);
						// a list opens as a list, also with one radio in it
						// (user 24/11: "never start a radio before the list
						// opens"); only a web address of a list (a station of
						// Online Media, the globe) still plays at once:
						// its one file...
						if(web && numItems == 2 && IsPlaylistExt(ext) && !IsPlaylistExt(ext2))
						{
							singleFile = true;
							snprintf(loadedFile, sizeof(loadedFile), "%s", browser.first->next->file);
							GetDisplay(browser.first->next, loadedFileDisplay, sizeof(loadedFileDisplay));
						}
						// one station on several servers (fix262): it plays at
						// once from the first server, the others are kept in
						// case it does not answer
						else if(web && IsPlaylistExt(ext) && PlaylistIsOneStation())
						{
							singleFile = true;
							ClearStationServers();
							for(BROWSERENTRY *e = browser.first->next; e && stationServerCount < MAX_STATION_SERVERS; e = e->next)
							{
								char *u = strdup(e->file);
								if(u)
									stationServers[stationServerCount++] = u;
							}
							snprintf(loadedFile, sizeof(loadedFile), "%s", browser.first->next->file);
							if(PlaylistStationTitle()[0])
								snprintf(loadedFileDisplay, sizeof(loadedFileDisplay), "%s", PlaylistStationTitle());
							else
								snprintf(loadedFileDisplay, sizeof(loadedFileDisplay), "%s", listDisplay);
						}
						BrowserUnlock();
						if(singleFile)
						{
							// go up one level
							browser.selIndex = 0;
							BrowserChangeFolder();
							fileBrowser->ResetState();
						}
						else
						{
							CancelAction();
							mainWindow->Remove(disabled);
							mainWindow->SetState(STATE_DEFAULT);
							fileBrowser->ResetState();
							continue;
						}
					}
					else if(browser.selIndex->type != TYPE_FILE)
					{
						CancelAction();
						mainWindow->Remove(disabled);
						mainWindow->SetState(STATE_DEFAULT);

						if(browser.selIndex->type == TYPE_SEARCH)
						{
							strcpy(browser.selIndex->file, origname); // restore original URL
							MessageShow(MSG_SEARCH_NONE);
						}
						fileBrowser->ResetState();
						continue;
					}
				}

				if(numItems == 0)
				{
					if(menuCurrent == MENU_BROWSE_VIDEOS) 
					{
						char aux[1024];
						GetFullPath(browser.selIndex, aux);
						if(strcmp(loadedFile, aux) == 0)
						{
							Player_Resume();
							// wait until MPlayer is ready to take control (or return control)
							while(!guiShutdown && !Player_HasGuiControl())
								usleep(THREAD_SLEEP);

							goto done;
						}
					}

					// A on the song playing (the one with the play icon) in the
					// Music list: back to the music player, without starting
					// the song again (fix186, user's choice; as A on the paused
					// video just above). Before, the song started from the top.
					if(menu == MENU_BROWSE_MUSIC && Player_IsAudioOnly())
					{
						char aux[1024];
						GetFullPath(browser.selIndex, aux);
						if(strcmp(loadedFile, aux) == 0)
						{
							ChangeMenu(MENU_PLAYER);
							break;
						}
					}

					GetFullPath(browser.selIndex, loadedFile);
					GetDisplay(browser.selIndex, loadedFileDisplay, 128);

					// a server of one station on several servers, chosen in
					// its list (fix262): the others are kept in case it does
					// not answer
					{
						char dext[7];
						GetExt(browser.dir, dext);
						if(IsPlaylistExt(dext) && PlaylistIsOneStation() && IsWebAddress(loadedFile))
						{
							BrowserLock();
							StationServersFrom(browser.selIndex);
							BrowserUnlock();
							if(PlaylistStationTitle()[0])
								snprintf(loadedFileDisplay, sizeof(loadedFileDisplay), "%s", PlaylistStationTitle());
						}
					}

					// a song started from the Music list joins the playlist,
					// like with +: the player shows it, and songs added
					// afterwards play after it
					if(menu == MENU_BROWSE_MUSIC && browser.selIndex->type == TYPE_FILE)
					{
						char sext[7];
						GetExt(loadedFile, sext);
						if(IsAudioExt(sext) && !MusicPlaylistFind(browser.selIndex))
							MusicPlaylistEnqueue(browser.selIndex);
					}
				}

				MusicPlaylistFollow(loadedFile, "opened from the list");

				if(!mainWindow->Find(disabled))
					mainWindow->Append(disabled);
				mainWindow->SetState(STATE_DISABLED);

				ShowAction("Loading...");
				int res;
				if(stationServerCount > 1)
				{
					// fix262: the servers of the station in order, until one
					// answers; the error only after the last one
					for(int k = 0; k < stationServerCount; k++)
					{
						snprintf(loadedFile, sizeof(loadedFile), "%s", stationServers[k]);
						quietLoadError = (k < stationServerCount - 1);
						loadServerFailed = false;
						res = LoadNewFile();
						if(res != 0 || !loadServerFailed)
							break; // playing, or B / no network: no other server
					}
					quietLoadError = false;
					ClearStationServers();
				}
				else
				{
					ClearStationServers();
					res = LoadNewFile();
				}
				CancelAction();

				if(res == 1) // loaded a video file
					goto done;

				mainWindow->Remove(disabled);
				mainWindow->SetState(STATE_DEFAULT);

				if(res == 2) // loaded an audio-only file
				{
					selectLoadedFile = true;
					FindFile();

					// a song from the Music area: the player screen opens.
					// A radio too, from any area (user 25/11, choice 1: so
					// one knows the big player is there; B goes back to the
					// list with the strip, the player's arrows change station)
					if(menu == MENU_BROWSE_MUSIC || IsWebAddress(loadedFile))
					{
						printf("browser: %s started: the player opens\n", menu == MENU_BROWSE_MUSIC ? "a song" : "a radio");
						ChangeMenu(MENU_PLAYER);
						break;
					}

					// the music strip in place of what is at the bottom. Decided
					// by what is shown, not by the list's size: since the line
					// with the path both strips leave 8 rows, so a radio started
					// after a TV channel kept the channel's strip, which could
					// not be closed, and no music strip (user, 17/11)
					// (the strip of a closed video goes: it stayed behind the music player)
					if(strips.Show(STRIP_MUSIC, false))
						break;
				}
				else if(strips.DropVideoIfGone(false)) // video is no longer loaded
					break;
			}

			if((menu == MENU_BROWSE_ONLINEMEDIA && browser.selIndex != currentIndex)
				|| ((WiiSettings.artwork && (menu == MENU_BROWSE_VIDEOS || menu == MENU_BROWSE_MUSIC)) && browser.selIndex != currentIndex))
			{	
				currentIndex = browser.selIndex;
				thumbIndex = NULL;
				// these pointed to freed memory and the memset corrupted the heap
				if(fileInfo) fileInfo->SetText(NULL);
				if(fileYear) fileYear->SetText(NULL);
				
			//	ShowAreaInfo(MEM2_DESC);
				//ClearMem2Area(MEM2_DESC);

				if(currentIndex && currentIndex->image)
				{
					char ext[7];
					GetExt(currentIndex->image, ext);
					if(IsImageExt(ext))	thumbIndex = browser.selIndex;
				}
				thumbLoad = true;
			}
		}
		//timer for banner ss
		

		// the time and the line of the paused video's strip, once a second
		if(strips.Shown() == STRIP_VIDEO && (!vstripTimeAt || diff_usec(vstripTimeAt, gettime()) > 1000000))
		{
			vstripTimeAt = gettime();
			char t[48] = "", l[24] = "";
			int len = (int)Player_GetDuration();
			int pos = (int)Player_GetPosition();
			if(pos < 0) pos = 0;
			if(len > 0 && pos > len) pos = len;
			if(len > 0 && len >= 3600)
			{
				snprintf(t, sizeof(t), "%d:%02d:%02d", pos/3600, (pos/60)%60, pos%60);
				snprintf(l, sizeof(l), "%d:%02d:%02d", len/3600, (len/60)%60, len%60);
			}
			else if(len > 0)
			{
				snprintf(t, sizeof(t), "%d:%02d", pos/60, pos%60);
				snprintf(l, sizeof(l), "%d:%02d", len/60, len%60);
			}
			if(strcmp(t, vstripTimeShown) != 0)
			{
				snprintf(vstripTimeShown, sizeof(vstripTimeShown), "%s", t);
				vstripTime.SetText(vstripTimeShown[0] ? vstripTimeShown : NULL);
				vstripLen.SetText(l[0] ? l : NULL);
				// the line between the times as they are now: with the hours
				// ("1:02:10") they covered its ends (user 29/11)
				int x0 = VSTRIP_LINE_X, x1 = VSTRIP_LINE_X + VSTRIP_LINE_W;
				if(strlen(t) > 5) { int x = vstripTextX + vstripTime.GetTextWidth() + 8; if(x > x0) x0 = x; }
				if(strlen(l) > 5) { int x = VSTRIP_TEXT_END - vstripLen.GetTextWidth() - 8; if(x < x1) x1 = x; }
				vstripLineBg.SetSize(x1 - x0, 6);
				vstripLineBg.SetPosition(x0, 39);
				vstripLineFill.SetPosition(x0, 39);
				// a channel or a web video without a length: no line
				vstripLineBg.SetVisible(len > 0);
				int fw = len > 0 ? (int)((long long)(x1 - x0) * pos / len) : 0;
				vstripLineFill.SetSize(fw < 6 ? 6 : fw, 6);
				vstripLineFill.SetVisible(len > 0 && fw > 0);
			}
		}

		if(backBtn.GetState() == STATE_CLICKED || resumePlayBtn.GetState() == STATE_CLICKED)
		{
			backBtn.ResetState();
			resumePlayBtn.ResetState();
			Player_Resume(); // go back to MPlayer

			// wait until MPlayer is ready to take control (or return control)
			while(!guiShutdown && !Player_HasGuiControl())
				usleep(THREAD_SLEEP);
		}

		// "+" (fix172): a short press adds or removes the song under the
		// cursor when the key goes up; held for PLUS_HOLD_MS it adds every
		// song of the folder instead (user's request: the whole album)
		if(playlistAddBtn.GetState() == STATE_CLICKED)
		{
			playlistAddBtn.ResetState();
			KeyHoldDown(&plusHold);
		}

		if(KeyHoldIsDown(&plusHold) && PlusHeld())
		{
			if(KeyHoldLong(&plusHold))
			{
				if(!ViewingPlaylist()) // there every song is in it already
				{
					int songs = 0;
					int added = MusicPlaylistEnqueueAll(&browser, &songs);
					fileBrowser->TriggerUpdate();

					// fix173: the check marks alone say little in a long
					// folder, and nothing when every song was there already
					char msg[128];
					if(songs == 0)
						snprintf(msg, sizeof(msg), "%s", gettext("No songs in this folder"));
					else if(added == 0)
						snprintf(msg, sizeof(msg), "%s", gettext("The songs are already in the playlist"));
					else if(added == 1)
						snprintf(msg, sizeof(msg), "%s", gettext("1 song added to the playlist"));
					else
						snprintf(msg, sizeof(msg), gettext("%d songs added to the playlist"), added);
					ShowNotice(msg);
				}
			}
		}
		// released before PLUS_HOLD_MS: one song (after the long action: nothing)
		else if(KeyHoldIsDown(&plusHold) && KeyHoldUp(&plusHold))
		{
			BROWSERENTRY *addIndex = browser.selIndex;

			if(addIndex && addIndex != browser.first)
			{
				if(addIndex->icon == ICON_FILE_CHECKED || 
					addIndex->icon == ICON_FOLDER_CHECKED ||
					// the song playing shows the play icon instead of the check
					(addIndex->icon == ICON_PLAY && MusicPlaylistFind(addIndex)))
				{
					MusicPlaylistDequeue(addIndex);
				}
				else
				{
					ShowAction("Adding files to playlist...");
					MusicPlaylistEnqueue(addIndex);
					CancelAction();
				}
				fileBrowser->TriggerUpdate();
			}
		}

		// "-": empties the playlist. fix169: it asks first (one press by
		// mistake lost the whole playlist), the check marks of the folder
		// go at once, and the cursor stays where it was (it jumped to the top).
		// fix170: the song playing stays in the playlist (the music goes on)
		if(playlistResetBtn.GetState() == STATE_CLICKED)
		{
			playlistResetBtn.ResetState();

			if(browserMusic.numEntries > 0 &&
			   WindowPrompt("Clear Playlist", gettext("Remove all the songs from the playlist?"), "OK", "Cancel") == 1)
			{
				bool playingSong = Player_IsPlaying() && Player_IsAudioOnly() && loadedFile[0];
				MusicPlaylistClearExcept(playingSong ? loadedFile : NULL);

				bool inPlaylist = ViewingPlaylist();
				BrowserLock();
				for(BROWSERENTRY *e = browser.first; e; e = e->next)
				{
					if(e->icon == ICON_FILE_CHECKED) // the song kept stays checked
						e->icon = MusicPlaylistFind(e) ? ICON_FILE_CHECKED : ICON_FILE;
					else if(e->icon == ICON_FOLDER_CHECKED)
						e->icon = ICON_FOLDER;
				}
				BrowserUnlock();

				if(inPlaylist) // the playlist shown is gone: back to its folder
				{
					fileBrowser->SetState(STATE_DISABLED);
					browser.selIndex = browser.first;
					if(!BrowserChangeFolder())
					{
						CancelAction();
						mainWindow->Remove(disabled);
						mainWindow->SetState(STATE_DEFAULT);
						goto done;
					}
					fileBrowser->ResetState();
				}
				else
					fileBrowser->TriggerUpdate();
			}
			CancelAction();
			mainWindow->Remove(disabled);
			mainWindow->SetState(STATE_DEFAULT);
		}

		if(!mainWindow->Find(audiobar))
			continue; // updating audio bar elements is not required

		UpdateAudiobarPlay(menu, &play); // menu_audiobar.cpp
		strips.UpdatePlaylistButtons();   // outside Music: with a song of the playlist (fix364)

		// X of the Classic Controller, Z of the GameCube pad: back to the music
		// player from anywhere in the Music list (fix186, user's choice; no
		// key of the Wii Remote is free here: A on the song playing does it).
		// Read here (main thread, many turns a frame): only the moment it goes down
		{
			static bool openWasDown = false;
			bool openDown = (remoteHeld & WPAD_CLASSIC_BUTTON_X) || // fix187
				(userInput[0].pad.btns_h & PAD_TRIGGER_Z);
			bool pressed = openDown && !openWasDown;
			openWasDown = openDown;
			if(pressed && menu == MENU_BROWSE_MUSIC && Player_IsAudioOnly() &&
				mainWindow->GetState() != STATE_DISABLED)
				ChangeMenu(MENU_PLAYER);
		}

		// the title of the song playing, on the bar: back to the music player.
		// From any area, a radio or a song (the player shows a radio as a
		// radio, menu_player.cpp; user 19/11 and 25/11). The strip says so
		// under the pointer and with its enlarge button
		{
			// any area (user 25/11: in Videos and Online Media the strip of a
			// song did not light up nor open the player, unlike in Music)
			bool leads = Player_IsAudioOnly();
			AudiobarPlayerLink(leads);
			if(AudiobarPlayerAsked())
			{
				printf("browser: the strip opens the player\n");
				ChangeMenu(MENU_PLAYER);
			}
		}

		if(menu == MENU_BROWSE_ONLINEMEDIA)
			continue;

		UpdateAudiobarSong(); // menu_audiobar.cpp
	}
done:
	SuspendParseThread(); // halt parsing
	StopSongTitles(); // before the list is torn down: it redraws the list
	// Stop the cover thread *before* stopping the GUI: it suspends and resumes
	// the GUI itself, and doing that while we tear the menu down restarted the
	// drawing of objects about to be deleted
	if(thumbthread != LWP_THREAD_NULL)
	{
		thumbThreadHalt = 1;
		http_cancel = true; // don't wait for a cover still downloading from a slow server
		if(ExitRequested) ExitLog("browse: stopping cover thread");
		ThreadJoin(&thumbthread);
		if(ExitRequested) ExitLog("browse: cover thread stopped");
		http_cancel = false;
	}
	HideNotice(); // before SuspendGui: it suspends the drawing by itself
	SuspendGui();
	if(menu == MENU_BROWSE_ONLINEMEDIA || (WiiSettings.artwork && (menu == MENU_BROWSE_VIDEOS || menu == MENU_BROWSE_MUSIC)))
	{
		mainWindow->Remove(thumbImg);
		delete thumbImg;
		thumbImg = NULL; // the screensaver checks this pointer; don't leave it dangling
		// Prevent year/desc to remain stuck in some cases
		mainWindow->Remove(fileYear);
		mainWindow->Remove(fileInfo);
		delete fileYear; // were leaked every time the menu was opened
		delete fileInfo;
		fileYear = NULL;
		fileInfo = NULL;
	}
	mainWindow->Remove(fileBrowser);
	mainWindow->Remove(&upOneLevelBtn);
	mainWindow->Remove(&pathBg);
	pl.RemoveFrom(mainWindow);
	delete fileBrowser;
	fileBrowser = NULL;

	// always: backBtn is a local of this function. It was removed only if a
	// video was still loaded here; when the video had ended meanwhile (a TV
	// channel stopped as too heavy) the button stayed in mainWindow after
	// this function returned, and the GUI thread later drew freed stack
	// memory: Program exception in GuiButton::Draw (fix222, crash video
	// 23:03: B on a channel reopened after it had been stopped)
	mainWindow->Remove(&sortBtn);
	strips.End(); // the strips, resumeBar with its buttons (backBtn, Play, X: fix287)
	PlayerRequestTake(PLAYER_REQ_CLOSE_VIDEO);

	if(menu == MENU_BROWSE_MUSIC) // remove playlist functionality
	{
		mainWindow->Remove(&playlistAddBtn);
		mainWindow->Remove(&playlistResetBtn);
	}

	if(guiShutdown)
		SaveFolder();
}

void MenuDVD()
{
	ResumeGui();
	int device = -1;

	if(USBStorage_IsDVD())
	{
		if (ChangeInterface(DEVICE_DVD, -1, SILENT))
			device = DEVICE_DVD;
		else
			device = DEVICE_USB;
	}
	else if (ChangeInterface(DEVICE_DVD, -1, NOTSILENT))
	{
		device = DEVICE_DVD;
	}

	if (device == -1)
	{
		if(menuPrevious == MENU_DVD)
			menuPrevious = MENU_BROWSE_VIDEOS;
		UndoChangeMenu(); // go back to last menu
		return;
	}

	if(!Player_IsPlayingDVD())
	{
		if(WiiSettings.dvdMenu == 0)
			sprintf(loadedFile, "dvdnav://");
		else
			sprintf(loadedFile, "dvd://"); // e.g. 2|start-end, not working.

		if (device == DEVICE_DVD)
			sprintf(loadedDevice, "/dev/di");
		else
			sprintf(loadedDevice, "/dev/usb");

		sprintf(loadedFileDisplay, "DVD");
		mainWindow->SetState(STATE_DISABLED);
		mainWindow->Append(disabled);
		ShowAction("Loading...");
		ResetVideos();
		DisableVideoImg();
		Player_Open();

		// wait until MPlayer is ready to take or return control
		while(!guiShutdown && !Player_HasGuiControl())
			usleep(THREAD_SLEEP);

		CancelAction();
		SuspendGui();

		if(!guiShutdown) // load failed
		{
			if(menuPrevious == MENU_DVD)
				menuPrevious = MENU_BROWSE_VIDEOS;
			UndoChangeMenu(); // go back to last menu
			mainWindow->Remove(disabled);
			mainWindow->SetState(STATE_DEFAULT);
			MessageShow(MSG_DVD_FORMAT);
		}
	}
	else
	{
		LookBackBar backBtn("Resume", true); // drawn, new look (docs/LOOK.md)
		backBtn.SetTrigger(trigA);

		SuspendGui();
		mainWindow->Append(&backBtn);
		ResumeGui();

		while(menuCurrent == MENU_DVD && !guiShutdown)
		{
			if(backBtn.GetState() == STATE_CLICKED)
			{
				backBtn.ResetState();
				Player_Resume(); // go back to MPlayer

				// wait until MPlayer is ready to take control (or return control)
				while(!guiShutdown && !Player_HasGuiControl())
					usleep(THREAD_SLEEP);

				break;
			}
			usleep(THREAD_SLEEP);
		}
		CancelAction();
		SuspendGui();
		mainWindow->Remove(&backBtn);
	}
}

// A station started from here, not from the list on the screen (the one
// before / after, StationStep; the radio of Non-stop music, menu_nonstop.cpp):
// what plays ends, the station loads as from the list; name: its name in
// the list; nameWins: shown in place of the server's (a station of the
// user's favourites, as LoadNewFile does for the lists of the user). Menu
// thread. True: it plays
bool StartStation(const char *url, const char *name, bool nameWins)
{
	char file[MAXPATHLEN], display[128];
	snprintf(file, sizeof(file), "%s", url);
	snprintf(display, sizeof(display), "%s", name && name[0] ? name : url);
	if(Player_IsPlaying())
	{
		Player_Stop(); // the one playing ends
		Player_WaitStopped();
	}
	snprintf(loadedFile, sizeof(loadedFile), "%s", file);
	snprintf(loadedFileDisplay, sizeof(loadedFileDisplay), "%s", display);

	if(!mainWindow->Find(disabled))
		mainWindow->Append(disabled);
	mainWindow->SetState(STATE_DISABLED);
	ShowAction("Loading...");
	ClearStationServers();
	int res = LoadNewFile();
	CancelAction();
	mainWindow->Remove(disabled);
	mainWindow->SetState(STATE_DEFAULT);
	if(res == 2)
	{
		selectLoadedFile = true;
		FindFile();
		if(nameWins && name && name[0])
			NowPlayingRenamed(file, name); // its name, not the server's
	}
	return res == 2;
}

// A radio of a list playing: the station before (-1) or after (1) in that
// list, as the arrows of the TV channels (user 25/11: the player promised
// "previous / next station" and >> started the album played before).
// False: not a radio of the list on the screen (a song, a radio of the
// playlist): the caller does what it did. True: done, or nothing after it
bool StationStep(int dir)
{
	if(!IsWebAddress(loadedFile) || !Player_IsAudioOnly() || Player_GetDuration() > 0)
		return false;
	if(MusicPlaylistFindIndex(loadedFile))
		return false; // in the playlist: the playlist's order
	char path[MAXPATHLEN];
	BrowserLock();
	BROWSERENTRY *cur = NULL;
	// the one chosen in the list first: the same address can be there twice
	// (a list of the user with copies: from the copy, not from the first one)
	if(browser.selIndex && browser.selIndex->type == TYPE_FILE && browser.selIndex->file)
	{
		GetFullPath(browser.selIndex, path);
		if(strcmp(path, loadedFile) == 0)
			cur = browser.selIndex;
	}
	for(BROWSERENTRY *e = browser.first; e && !cur; e = e->next)
	{
		if(e->type != TYPE_FILE || !e->file)
			continue;
		GetFullPath(e, path);
		if(strcmp(path, loadedFile) == 0) { cur = e; break; }
	}
	// a station on several servers plays one of them: the one chosen
	if(!cur && browser.selIndex && browser.selIndex->type == TYPE_FILE &&
		browser.selIndex->file && IsWebAddress(browser.selIndex->file))
		cur = browser.selIndex;
	BROWSERENTRY *next = NULL;
	if(cur)
		for(BROWSERENTRY *e = dir > 0 ? cur->next : cur->prior; e; e = dir > 0 ? e->next : e->prior)
			if(e->type == TYPE_FILE && e->file && IsWebAddress(e->file)) { next = e; break; }
	if(!next)
	{
		BrowserUnlock();
		printf("radio: no station %s this one in the list\n", dir > 0 ? "after" : "before");
		return cur != NULL; // the first / last one: nothing (not the album)
	}
	browser.selIndex = next; // highlighted when we go back to the list
	GetFullPath(next, loadedFile);
	GetDisplay(next, loadedFileDisplay, 128);
	BrowserUnlock();
	printf("radio: the station %s: %s\n", dir > 0 ? "after" : "before", loadedFileDisplay);

	char file[MAXPATHLEN], display[128];
	snprintf(file, sizeof(file), "%s", loadedFile);
	snprintf(display, sizeof(display), "%s", loadedFileDisplay);
	StartStation(file, display, false); // LoadNewFile knows if the list is the user's
	return true;
}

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
#include "menu.h"
#include "menu_internal.h" // names shared with the other menu files
#include "wiimc.h"
#include "settings.h"
#include "player.h"
#include "input.h"      // remoteHeld
#include "fileop.h"
#include "filebrowser.h"
#include "musicplaylist.h"
#include "songtitles.h"
#include "utils/gettext.h"
#include "utils/http.h"
#include "filelist.h"
#include "video.h" // videoScreenshot, vmode: the paused frame in the strip (fix287)

extern "C" {
#include "mplayer/stream/url.h"
}

// stack of the cover thread: only MenuBrowse() starts it
#define THUMB_STACK (64*1024)
static u8 thumbstack[THUMB_STACK] ATTRIBUTE_ALIGN (32);

extern bool isDynamic;
extern int wii_error; // to display a specific error when loading fails

static void CloseLoadedVideo();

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

static void OnlineMediaVolumeKeys()
{
	static int heldDir = 0;      // +1 "+", -1 "-", 0 none
	static u64 nextStep = 0;     // when the held key repeats
	static u64 lastChange = 0;   // when the bar was last updated

	int dir = 0;
	if(Player_IsPlaying() && Player_IsAudioOnly())
	{
		if(PlusHeld()) dir = 1;
		else if(MinusHeld()) dir = -1;
	}

	u64 now = gettime();
	bool step = false;
	if(dir != heldDir)
	{
		heldDir = dir;
		if(dir)
		{
			step = true;
			nextStep = now + millisecs_to_ticks(VOLUME_REPEAT_FIRST_MS);
		}
	}
	else if(dir && now >= nextStep)
	{
		step = true;
		nextStep = now + millisecs_to_ticks(VOLUME_REPEAT_MS);
	}

	if(step)
	{
		WiiSettings.volume += dir;
		if(WiiSettings.volume > 100) WiiSettings.volume = 100;
		if(WiiSettings.volume < 0) WiiSettings.volume = 0;
		Player_SetVolume(WiiSettings.volume);
		ShowAudioVolumeLevelBar();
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

int LoadNewFile()
{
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
		CloseLoadedVideo();
		snprintf(loadedFile, 1024, "%s", file);
		snprintf(loadedFileDisplay, 128, "%s", display);
	}

	snprintf(lastLoadFile, sizeof(lastLoadFile), "%s", loadedFile);
	HeapCheck("LoadNewFile");

	// a radio from Online Media: its picture in the music strip (fix266);
	// the logo of the list entry when the song has no cover
	if(menuCurrent == MENU_BROWSE_ONLINEMEDIA && IsWebAddress(loadedFile))
	{
		char logo[512] = "";
		BrowserLock();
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

	isLoadingFile = true;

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
			ResumeDeviceThread();
			browserMusic.selIndex = NULL;
			isLoadingFile = false;
			return 0;
		}
	}

	if(guiShutdown)
	{
		browserMusic.selIndex = NULL;
		PopulateVideoPlaylist();
		
		isLoadingFile = false;
		return 1; // playing a video
	}

	// failed or we are playing audio
	ResumeDeviceThread();

	if(!Player_IsAudioOnly())
	{
		browserMusic.selIndex = NULL;
		loadServerFailed = true;

		if(quietLoadError) // another server of the same station follows (fix262)
		{
			printf("menu: server did not answer, trying the next one: %s (error %d)\n", loadedFile[0] ? loadedFile : lastLoadFile, wii_error);
			wii_error = 0;
		}
		else if(!ShowVideoError())
		{
			SaveDebugLog("Error loading file! (no specific reason)", loadedFile[0] ? loadedFile : lastLoadFile);
			ErrorPrompt("Error loading file!");
		}

		isLoadingFile = false;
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

			browserMusic.selIndex = NULL;
			ShowVideoCodecError();
			isLoadingFile = false;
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
	isLoadingFile = false;
	return 2; // playing audio
}


static GuiFileBrowser *fileBrowser = NULL;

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

static void CloseLoadedVideo()
{
	if(!VideoImgVisible())
		return;

	Player_Stop();
	Player_WaitStopped();

	DisableVideoImg();
	loadedFile[0] = 0;
	loadedFileDisplay[0] = 0;
	nowPlaying->SetVisible(false);
	ResetVideos();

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

	switch(menu)
	{
		case MENU_BROWSE_VIDEOS:
			strcpy(browser.dir, WiiSettings.videosFolder);
			break;
		case MENU_BROWSE_MUSIC:
			strcpy(browser.dir, WiiSettings.musicFolder);
			break;
		case MENU_BROWSE_ONLINEMEDIA:
			strcpy(browser.dir, WiiSettings.onlinemediaFolder);
			break;
		default:
			return;
	}

	browser.menu = menu;

	GuiTrigger trigPlus;
	trigPlus.SetButtonOnlyTrigger(-1, WPAD_BUTTON_PLUS | WPAD_CLASSIC_BUTTON_PLUS, PAD_BUTTON_Y, CTR_BUTTON_Y);

	GuiTrigger trigMinus;
	trigMinus.SetButtonOnlyTrigger(-1, WPAD_BUTTON_MINUS | WPAD_CLASSIC_BUTTON_MINUS, PAD_BUTTON_X, CTR_BUTTON_X);

	GuiButton upOneLevelBtn(0,0);
	upOneLevelBtn.SetTrigger(trigB);
	upOneLevelBtn.SetSelectable(false);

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
	#define VSTRIP_W 560 // multiples of 4 (colour blocks of GuiImage: fix198)
	#define VSTRIP_H 64
	#define VSTRIP_THUMB_H 44
	const int vstripThumbW = screenwidth > 640 ? 76 : 56; // 16:9 or 4:3, multiple of 4
	const int vstripTextX = 8 + vstripThumbW + 10;
	GuiWindow resumeBar(VSTRIP_W, VSTRIP_H);
	resumeBar.SetAlignment(ALIGN_CENTRE, ALIGN_BOTTOM);
	resumeBar.SetPosition(0, -36); // where the music strip goes
	GuiImage vstripEdge(VSTRIP_W, VSTRIP_H, (GXColor){90, 100, 130, 255});
	GuiImage vstripBg(VSTRIP_W - 4, VSTRIP_H - 4, (GXColor){10, 12, 20, 225});
	vstripBg.SetPosition(2, 2);
	GuiImage vstripHover(VSTRIP_W - 4 - 96, VSTRIP_H - 4, (GXColor){45, 55, 80, 230});
	vstripHover.SetPosition(2, 2);
	// the paused frame (the picture behind the menu, video.cpp TakeScreenshot)
	// drawn small: same texture, scaled
	GuiImage vstripThumb;
	vstripThumb.SetImage(videoScreenshot, vmode->fbWidth, vmode->efbHeight);
	vstripThumb.SetScaleX(vstripThumbW / (float)vmode->fbWidth);
	vstripThumb.SetScaleY(VSTRIP_THUMB_H / (float)vmode->efbHeight);
	vstripThumb.SetPosition(8, (VSTRIP_H - VSTRIP_THUMB_H) / 2);
	char vstripTitleText[128] = "";
	GuiText vstripTitle(NULL, 18, (GXColor){255, 255, 255, 255});
	vstripTitle.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	vstripTitle.SetPosition(vstripTextX, 10);
	vstripTitle.SetMaxWidth(VSTRIP_W - vstripTextX - 100);
	GuiText vstripTime(NULL, 14, (GXColor){190, 190, 190, 255});
	vstripTime.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	vstripTime.SetPosition(vstripTextX, 36);
	#define VSTRIP_LINE_TILES ((VSTRIP_W - 16) / 4)
	GuiImage vstripLineBg(4, 4, (GXColor){0, 0, 0, 160});
	vstripLineBg.SetTile(VSTRIP_LINE_TILES);
	vstripLineBg.SetPosition(8, VSTRIP_H - 8);
	GuiImage vstripLineFill(4, 4, (GXColor){120, 200, 255, 255});
	vstripLineFill.SetTile(0);
	vstripLineFill.SetPosition(8, VSTRIP_H - 8);
	char vstripTimeShown[48] = "";
	u64 vstripTimeAt = 0;

	GuiButton backBtn(VSTRIP_W - 96, VSTRIP_H);
	backBtn.SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	backBtn.SetImageOver(&vstripHover);
	backBtn.SetTrigger(trigA);
	backBtn.SetSelectable(false);

	GuiImage resumePlayImg(actionbarPlay);
	resumePlayImg.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	GuiTooltip resumePlayTip("Resume");
	resumePlayTip.SetAbove(true);
	GuiButton resumePlayBtn(40, 40);
	resumePlayBtn.SetPosition(VSTRIP_W - 10 - 40 - 40, (VSTRIP_H - 40) / 2 - 2);
	resumePlayBtn.SetImage(&resumePlayImg);
	resumePlayBtn.SetTooltip(&resumePlayTip);
	resumePlayBtn.SetTrigger(trigA);
	resumePlayBtn.SetSelectable(false);
	resumePlayBtn.SetEffectGrow();

	GuiImageData closeSmall(close_small_png);
	GuiImage closeVideoImg(&closeSmall);
	closeVideoImg.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	// pointed at: a larger X drawn at full quality (the generic grow effect
	// was barely visible on a 16px icon)
	GuiImageData closeSmallOver(close_small_over_png);
	GuiImage closeVideoImgOver(&closeSmallOver);
	closeVideoImgOver.SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	GuiTooltip closeVideoTip("Close video");
	closeVideoTip.SetAbove(true);
	GuiButton closeVideoBtn(40, 40);
	closeVideoBtn.SetPosition(VSTRIP_W - 10 - 40, (VSTRIP_H - 40) / 2 - 2);
	closeVideoBtn.SetImage(&closeVideoImg);
	closeVideoBtn.SetImageOver(&closeVideoImgOver);
	closeVideoBtn.SetTooltip(&closeVideoTip);
	closeVideoBtn.SetTrigger(trigA);
	closeVideoBtn.SetSelectable(false);

	resumeBar.Append(&vstripEdge);
	resumeBar.Append(&vstripBg);
	resumeBar.Append(&backBtn); // its lit area goes under picture and title
	resumeBar.Append(&vstripThumb);
	resumeBar.Append(&vstripTitle);
	resumeBar.Append(&vstripTime);
	resumeBar.Append(&vstripLineBg);
	resumeBar.Append(&vstripLineFill);
	resumeBar.Append(&resumePlayBtn);
	resumeBar.Append(&closeVideoBtn);
	bool videoStripShown = false;
	closeVideoRequested = false;
	browseEnterTime = gettime();

	// the Sort icon: top right, before the logo (fix203: an icon with a menu
	// instead of the "Sort: Name" text, user's choice; menu_sortmenu.cpp).
	// Only for folders of files: Videos, Music. The arrow shows the direction,
	// the tooltip the order
	bool showSort = (menu == MENU_BROWSE_VIDEOS || menu == MENU_BROWSE_MUSIC);
	GuiImageData sortAsc(nav_sort_asc_png), sortAscOver(nav_sort_asc_over_png);
	GuiImageData sortDesc(nav_sort_desc_png), sortDescOver(nav_sort_desc_over_png);
	GuiImage sortImg(&sortAsc), sortImgOver(&sortAscOver);
	GuiTooltip sortTip("Sort");
	GuiButton sortBtn(sortImg.GetWidth(), sortImg.GetHeight());
	sortBtn.SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
	sortBtn.SetPosition(-243, 30); // left of the logo, 16 px apart (fix245: logo 180 px wide with the +)
	sortBtn.SetImage(&sortImg);
	sortBtn.SetImageOver(&sortImgOver);
	sortBtn.SetTooltip(&sortTip);
	sortBtn.SetTrigger(trigA);
	sortBtn.SetSelectable(false);
	sortBtn.SetEffectGrow();
	UpdateSortButton(menu, &sortImg, &sortImgOver, &sortTip, &sortAsc, &sortAscOver, &sortDesc, &sortDescOver);

	int play = -1;
	int pagesize = 11;
	char origname[1024]; // store original filename when performing searches

	if(VideoImgVisible() && menu != MENU_BROWSE_MUSIC)
		pagesize = 9; // above the strip of the paused video (fix287; 10 above the old bar)
	else if(menu == MENU_BROWSE_MUSIC || (menu == MENU_BROWSE_ONLINEMEDIA && Player_IsAudioOnly()))
		pagesize = 9; // above the music strip (fix197: 8 above the old bar)

	if(menu == MENU_BROWSE_ONLINEMEDIA || (WiiSettings.artwork && (menu == MENU_BROWSE_VIDEOS || menu == MENU_BROWSE_MUSIC)))
	{
		fileBrowser = new GuiFileBrowser(screenwidth-200, pagesize);
		fileBrowser->SetRightCutoff();
		thumbThreadHalt = 0; // before starting: the thread used to clear it itself and could miss a quick exit
		LWP_CreateThread (&thumbthread, ThumbThread, NULL, thumbstack, THUMB_STACK, 60); // was the 8 KB default stack
	}
	else
	{
		fileBrowser = new GuiFileBrowser(screenwidth, pagesize);
	}

	fileBrowser->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	fileBrowser->SetPosition(0, 90);

	if(menu == MENU_BROWSE_MUSIC)
		StartSongTitles(); // titles from the tags, if Song Names is Song Title

	GuiButton playlistAddBtn(0, 0);
	playlistAddBtn.SetTrigger(&trigPlus);
	playlistAddBtn.SetSelectable(false);

	GuiButton playlistResetBtn(0, 0);
	playlistResetBtn.SetTrigger(&trigMinus);
	playlistResetBtn.SetSelectable(false);

	// "+" pressed and not yet handled (fix172): 0, or when it went down
	u64 plusDownAt = 0;

	BROWSERENTRY *currentIndex = NULL;

	if(menu == MENU_BROWSE_ONLINEMEDIA)
	{
		if(!browserOnlineMedia.first)
		{
			// check if file exists
			struct stat buf;
			char filepath[1024];
			sprintf(filepath, "%s/onlinemedia.xml", appPath);

			if(stat(filepath, &buf) == 0)
				ErrorPrompt("Online media file is invalid.");
			//else
			//	ErrorPrompt("Online media file not found.");

			sprintf(filepath, "%s", onlinePLS);
			strcpy(browser.dir, filepath);
			hide_onlinemediafolder = true;
			
		//	if(menuPrevious == MENU_BROWSE_ONLINEMEDIA)
		//		menuPrevious = MENU_BROWSE_VIDEOS;
		//	UndoChangeMenu();
		//	goto done;
		}

		thumbImg = new GuiImage;
		thumbImg->SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
		thumbImg->SetVisible(false);
		thumbImg->SetPosition(-34, 91);
		mainWindow->Append(thumbImg);
		
		// PLX desc/year
		fileYear = new GuiText(NULL, 16, (GXColor){200, 200, 200, 255});
		fileYear->SetAlignment(ALIGN_RIGHT, ALIGN_BOTTOM);
		fileYear->SetPosition(-26, -107);
		
		fileInfo = new GuiText(NULL, 14, (GXColor){255, 255, 255, 255});
		fileInfo->SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
		fileInfo->SetPosition(CONF_GetAspectRatio() == CONF_ASPECT_16_9 ? 608 : 396, -92);
		fileInfo->SetWrap(true, 230);
		mainWindow->Append(fileInfo);
		mainWindow->Append(fileYear);
	} else if ((menu == MENU_BROWSE_VIDEOS || menu == MENU_BROWSE_MUSIC) && WiiSettings.artwork) {
		thumbImg = new GuiImage;
		thumbImg->SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
		thumbImg->SetVisible(false);
		thumbImg->SetPosition(-34, 91);
		mainWindow->Append(thumbImg);
		
		fileYear = new GuiText(NULL, 16, (GXColor){200, 200, 200, 255});
		fileYear->SetAlignment(ALIGN_RIGHT, ALIGN_BOTTOM);
	//	fileYear->SetVisible(false);
		fileYear->SetPosition(-26, -107);
		// description
		fileInfo = new GuiText(NULL, 14, (GXColor){255, 255, 255, 255});
		fileInfo->SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	//	fileInfo->SetVisible(false);
		fileInfo->SetPosition(CONF_GetAspectRatio() == CONF_ASPECT_16_9 ? 608 : 396, -92);
		fileInfo->SetWrap(true, 230);
		mainWindow->Append(fileInfo);
		mainWindow->Append(fileYear);
	}

	if(VideoImgVisible() && menu != MENU_BROWSE_MUSIC) // a video is loaded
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
		mainWindow->Append(&resumeBar);
		videoStripShown = true;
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
			u64 start = gettime();
			usleep(THREAD_SLEEP);

			while(diff_sec(start, gettime()) < 8 && !guiShutdown)
			{
				if(ChangeInterface(browser.dir, false))
					break;
				usleep(THREAD_SLEEP);
			}
		}
	}

	if(IsWebAddress(browser.dir))
	{
		mainWindow->Append(disabled);
		mainWindow->SetState(STATE_DISABLED);
		ShowAction("Loading...");
	}

	BrowserChangeFolder(false);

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

	SuspendGui();
	mainWindow->Append(fileBrowser);
	mainWindow->Append(&upOneLevelBtn);
	if(showSort)
		mainWindow->Append(&sortBtn);
	ResumeGui();

	if(menu == MENU_BROWSE_MUSIC || menu == MENU_BROWSE_ONLINEMEDIA)
	{
		SuspendGui();
		audiobar->SetState(STATE_DEFAULT);
		HideAudioVolumeLevelBar();

		if(menu == MENU_BROWSE_MUSIC) // add playlist functionality
		{
			audiobarModeBtn->SetVisible(true);
			audiobarBackwardBtn->SetVisible(true);
			audiobarForwardBtn->SetVisible(true);
			audiobarModeBtn->SetState(STATE_DEFAULT);
			audiobarBackwardBtn->SetState(STATE_DEFAULT);
			audiobarForwardBtn->SetState(STATE_DEFAULT);
			mainWindow->Append(&playlistAddBtn);
			mainWindow->Append(&playlistResetBtn);
			UpdateAudiobarModeBtn();
			mainWindow->Append(audiobar);
		}
		else // hide playlist functionality for online media area
		{
			audiobarModeBtn->SetVisible(false);
			audiobarBackwardBtn->SetVisible(false);
			audiobarForwardBtn->SetVisible(false);
			audiobarModeBtn->SetState(STATE_DISABLED);
			audiobarBackwardBtn->SetState(STATE_DISABLED);
			audiobarForwardBtn->SetState(STATE_DISABLED);

			if(Player_IsAudioOnly())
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

	while(menuCurrent == menu && !guiShutdown)
	{
		CheckFontLevel(); // names or titles in Japanese/Chinese/Korean: load the font for them
		UpdateNotice(); // takes the notice of "+" held down when its time is over
		usleep(THREAD_SLEEP);

		// a video was stopped by MPlayer (e.g. too heavy) - tell the user why.
		// Also in Online Media (fix217: a channel stopped as too heavy, or
		// whose stream was lost, closed without a word); 8 = channel lost
		if((wii_error == 1 || wii_error == 2 || wii_error == 8) &&
			(menu == MENU_BROWSE_VIDEOS || menu == MENU_BROWSE_ONLINEMEDIA) && !isLoadingFile)
			ShowVideoError();

		ForgetFinishedVideo();

		if(menu == MENU_BROWSE_ONLINEMEDIA)
			OnlineMediaVolumeKeys();

		// the order of the folder: the Sort menu (fix203)
		if(sortBtn.GetState() == STATE_CLICKED)
		{
			sortBtn.ResetState();
			bool changed = SortMenu(menu, &sortBtn);
			SuspendGui(); // the list is reordered: the GUI must not draw it meanwhile
			UpdateSortButton(menu, &sortImg, &sortImgOver, &sortTip, &sortAsc, &sortAscOver, &sortDesc, &sortDescOver);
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
			ResortBrowserKeepCursor(pagesize);
			fileBrowser->TriggerUpdate();
			ResumeGui();
		}

		// Home while music plays: stop it (pressing Home again exits)
		if(stopAudioRequested)
		{
			stopAudioRequested = false;
			if(Player_IsPlaying() && Player_IsAudioOnly())
			{
				browserMusic.selIndex = NULL; // no next song
				Player_Stop();
				Player_WaitStopped();
				loadedFile[0] = 0;
				loadedFileDisplay[0] = 0;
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
				// Online Media: the player bar goes away and the list gets its space
				// back (in the Music area the bar stays: it holds the playlist)
				if(menu == MENU_BROWSE_ONLINEMEDIA && pagesize == 8)
				{
					pagesize = 11;
					fileBrowser->ChangeSize(pagesize);
					mainWindow->Remove(audiobar);
				}
				ResumeGui();
				fileBrowser->TriggerUpdate();
			}
		}

		// close the paused video: X on the Resume bar or Home
		if(closeVideoBtn.GetState() == STATE_CLICKED || closeVideoRequested)
		{
			closeVideoBtn.ResetState();
			closeVideoRequested = false;

			if(VideoImgVisible()) // also from the Music area (the video stays loaded there)
			{
				CloseLoadedVideo();

				SuspendGui();
				mainWindow->Remove(&resumeBar);
				if(videoStripShown)
				{
					videoStripShown = false;
					pagesize = 11;
					fileBrowser->ChangeSize(pagesize);
				}
				ResumeGui();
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

			// video is no longer loaded - remove back button
			if(videoStripShown && !VideoImgVisible())
			{
				videoStripShown = false;
				pagesize = 11;
				SuspendGui();
				fileBrowser->ChangeSize(pagesize);
				mainWindow->Remove(&resumeBar);
				ResumeGui();
			}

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
		for(int i=0; i<pagesize; i++)
		{
			if(fileBrowser->fileList[i]->GetState() == STATE_CLICKED)
			{
				fileBrowser->fileList[i]->ResetState();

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
					ErrorPrompt("Error loading YouTube file!");
					continue;
				}*/

				// identified as a playlist, or file is an unrecognized audio or video extension or allowed protocol
				// parse as a playlist
				if(!IsAllowedExt(ext) && 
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
						// let's load this one file
						if(numItems == 2 && IsPlaylistExt(ext) && !IsPlaylistExt(ext2))
						{
							singleFile = true;
							snprintf(loadedFile, sizeof(loadedFile), "%s", browser.first->next->file);
							GetDisplay(browser.first->next, loadedFileDisplay, sizeof(loadedFileDisplay));
						}
						// one station on several servers (fix262): it plays at
						// once from the first server, the others are kept in
						// case it does not answer
						else if(IsPlaylistExt(ext) && PlaylistIsOneStation())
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
							InfoPrompt("No Results Found", "Your search did not match any media files.");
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

				browserMusic.selIndex = MusicPlaylistFindIndex(loadedFile);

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

					// a song from the Music area: the player screen opens
					if(menu == MENU_BROWSE_MUSIC)
					{
						ChangeMenu(MENU_PLAYER);
						break;
					}

					// re-adjust for audio bar, if necessary
					if(pagesize != 8)
					{
						pagesize = 8;
						SuspendGui();
						fileBrowser->ChangeSize(pagesize);
						// the strip of the closed video: it stayed behind the music player
						mainWindow->Remove(&resumeBar);
						videoStripShown = false;
						mainWindow->Append(audiobar);
						
				// Trigger a refresh to avoid audiobar clipping some files.
				//ChangeMenuNoHistory(MENU_BROWSE_ONLINEMEDIA);
				//selectLoadedFile = true;
				//FindFile();
				//UpdateBrowser();
						
						ResumeGui();
						break;
					}
				}
				else if(videoStripShown && !VideoImgVisible()) // video is no longer loaded
				{
					// remove the strip of the paused video
					videoStripShown = false;
					pagesize = 11;
					SuspendGui();
					fileBrowser->ChangeSize(pagesize);
					mainWindow->Remove(&resumeBar);
					ResumeGui();
					break;
				}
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
		if(videoStripShown && (!vstripTimeAt || diff_usec(vstripTimeAt, gettime()) > 1000000))
		{
			vstripTimeAt = gettime();
			char t[48] = "";
			int len = (int)Player_GetDuration();
			int pos = (int)Player_GetPosition();
			if(pos < 0) pos = 0;
			if(len > 0 && pos > len) pos = len;
			if(len > 0 && len >= 3600)
				snprintf(t, sizeof(t), "%d:%02d:%02d / %d:%02d:%02d", pos/3600, (pos/60)%60, pos%60, len/3600, (len/60)%60, len%60);
			else if(len > 0)
				snprintf(t, sizeof(t), "%d:%02d / %d:%02d", pos/60, pos%60, len/60, len%60);
			if(strcmp(t, vstripTimeShown) != 0)
			{
				snprintf(vstripTimeShown, sizeof(vstripTimeShown), "%s", t);
				vstripTime.SetText(vstripTimeShown[0] ? vstripTimeShown : NULL);
				// a channel or a web video without a length: no line
				vstripLineBg.SetVisible(len > 0);
				vstripLineFill.SetTile(len > 0 ? (int)((long long)VSTRIP_LINE_TILES * pos / len) : 0);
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
			plusDownAt = gettime();
		}

		if(plusDownAt && PlusHeld())
		{
			if(diff_usec(plusDownAt, gettime()) >= PLUS_HOLD_MS*1000)
			{
				plusDownAt = 0;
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
		else if(plusDownAt) // released before PLUS_HOLD_MS: one song
		{
			plusDownAt = 0;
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

		// the title of the song playing, on the bar: back to the music player
		if(audiobarNowPlayingBtn->GetState() == STATE_CLICKED)
		{
			audiobarNowPlayingBtn->ResetState();
			if(menu == MENU_BROWSE_MUSIC && Player_IsAudioOnly())
				ChangeMenu(MENU_PLAYER);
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
		LWP_JoinThread(thumbthread, NULL);
		if(ExitRequested) ExitLog("browse: cover thread stopped");
		http_cancel = false;
		thumbthread = LWP_THREAD_NULL;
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
	delete fileBrowser;
	fileBrowser = NULL;

	// always: backBtn is a local of this function. It was removed only if a
	// video was still loaded here; when the video had ended meanwhile (a TV
	// channel stopped as too heavy) the button stayed in mainWindow after
	// this function returned, and the GUI thread later drew freed stack
	// memory: Program exception in GuiButton::Draw (fix222, crash video
	// 23:03: B on a channel reopened after it had been stopped)
	mainWindow->Remove(&sortBtn);
	mainWindow->Remove(&resumeBar); // with its buttons (backBtn, Play, X: fix287)
	closeVideoRequested = false;

	if(menu == MENU_BROWSE_MUSIC || menu == MENU_BROWSE_ONLINEMEDIA)
		mainWindow->Remove(audiobar);

	if(menu == MENU_BROWSE_MUSIC) // remove playlist functionality
	{
		mainWindow->Remove(&playlistAddBtn);
		mainWindow->Remove(&playlistResetBtn);
	}

	if(guiShutdown)
		SaveFolder();
}

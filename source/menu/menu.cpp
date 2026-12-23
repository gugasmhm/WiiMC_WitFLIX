/****************************************************************************
 * WiiMC
 * Tantric 2009-2012
 *
 * menu.cpp
 * Menu flow routines - handles all menu logic
 ***************************************************************************/

#include <gccore.h>
#include <ogcsys.h>
#include <stdio.h>
#include <unistd.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <ctype.h>
#include <map>
#include <wiiuse/wpad.h>
#include <di/di.h>
#include <iso9660.h>
#include <ogc/lwp_watchdog.h>
#include <ogc/machine/processor.h>
#include <ogc/lwp_threads.h> // _thr_executing, saved registers (diagnostics)
#include <dirent.h>

#include "libwiigui/gui.h"
#include "bootlog.h"
#include "menu_trackpanel.h"
#include "menu.h"
#include "messages.h" // MessageShow, MessageAskRetry (docs/ERRORS.md)
#include "threads.h"
#include "menu_screenarea.h"
#include "menu_draw.h"
#include "player_state.h"
#include "menu_internal.h"
#include "menu_bootscreen.h" // the start-up screen
#include "versioncheck.h"
#include "menu_userlists.h" // the star of the TV bar: SaveChannelPanel
#include "userlists.h"
#include "menu_topbar.h" // the bar of the areas, new look
#include "look/look.h"
#include "look/look_infopopup.h"
#include "menu_settings.h" // MenuSettings, MenuSettingsSection (fix200)
#include "wiimc.h"
#include "video.h" // Video576pOn
#include "settings.h"
#include "player.h"
#include "fileop.h"
#include "input.h"
#include "networkop.h"
#include "musicplaylist.h"
#include "filebrowser.h"
#include "utils/gettext.h"
#include "utils/http.h"
#include "utils/playlog.h"
#include "filelist.h"

extern "C" {
#include "mplayer/stream/url.h"
}

u32 getipbyname(char *domain)
{
	//Care should be taken when using net_gethostbyname,
	//it returns a static buffer which makes it not threadsafe
	struct hostent *host = net_gethostbyname(domain);

	if(host == NULL) {
		return 0;
	}

	u32 *ip = (u32*)host->h_addr_list[0];
	return *ip;
}

// GUI threads draw text: FreeType's font interpreter needs a lot of stack the
// first time it renders a character (16 KB overflowed)
#define GSTACK 			(32768)
#define GUITH_STACK 	(32768)

static u8 guistack[GSTACK] ATTRIBUTE_ALIGN (32);
static u8 progressstack[GUITH_STACK] ATTRIBUTE_ALIGN (32);
// the screensaver decodes the song's cover (JPEG/PNG) with the music
// screensaver (fix190): more room than the other GUI threads
#define SCREENSAVER_STACK (64*1024) // as THUMB_STACK, which decodes the same pictures
static u8 screensaverstack[SCREENSAVER_STACK] ATTRIBUTE_ALIGN (32);
static u8 creditsstack[GUITH_STACK] ATTRIBUTE_ALIGN (32);

extern char streamtitle[128]; // ICY data (http.c)
extern char streamurl[128]; // ICY data (http.c)
extern char streamname[128]; // ICY data (http.c)
extern int streamtitle_changed;
extern int streamurl_changed;
extern int streamname_changed;
extern int wii_error; // to display a specific error when loading fails

// the station playing renamed in its list (menu_userlists.cpp): its new
// name on the player and the strip now (user 25/11: the old one stayed)
void NowPlayingRenamed(const char *url, const char *name)
{
	if(!url || !name || !name[0] || strcmp(url, loadedFile) != 0)
		return;
	snprintf(loadedFileDisplay, sizeof(loadedFileDisplay), "%s", name);
	loadedNameFromList = true;
	streamname_changed = 1; // the lines of the radio written again (UpdateGUI)
	printf("radio: the station playing is now called \"%s\"\n", name);
}

// frequently used objects

static GuiImageData *pointer[4] = { NULL, NULL, NULL, NULL };
static const u8 *pointerImg[4] = { NULL, NULL, NULL, NULL };
static const u8 *pointerGrabImg[4] = { NULL, NULL, NULL, NULL };
GuiTrigger *trigA = NULL;
static GuiTrigger *trigHeldA = NULL;
GuiTrigger *trigB = NULL;
GuiTrigger *trigLeft = NULL;
GuiTrigger *trigRight = NULL;
GuiTrigger *trigUp = NULL;
GuiTrigger *trigDown = NULL;
static GuiTrigger *trigMinus = NULL;
static GuiTrigger *trigPlus = NULL;

static GuiImage *videoImg = NULL;
static GuiButton *videosBtn = NULL;
static GuiButton *musicBtn = NULL;
GuiButton *dvdBtn = NULL;
// shared with the other menu files: who moves or hides them is listed in
// menu_internal.h
GuiButton *onlineBtn = NULL;
GuiButton *settingsBtn = NULL;

static GuiImage *videosBtnImg = NULL;
static GuiImage *videosBtnOnImg = NULL;
static GuiImage *musicBtnImg = NULL;
static GuiImage *musicBtnOnImg = NULL;
static GuiImage *dvdBtnImg = NULL;
static GuiImage *dvdBtnOnImg = NULL;
static GuiImage *onlineBtnImg = NULL;
static GuiImage *onlineBtnOnImg = NULL;
static GuiImage *settingsBtnImg = NULL;
static GuiImage *settingsBtnOnImg = NULL;

// logoBtn and mainWindow: links listed in menu_internal.h
GuiButton *logoBtn = NULL;
GuiWindow *mainWindow = NULL;
static GuiWindow *menuWindow = NULL;
static GuiWindow *mplayerWindow = NULL;
GuiText *nowPlaying = NULL;

// actionbar

static GuiText *statusText = NULL;

// Home pressed in the file browser while a video is paused in the background:
// close that video instead of exiting (handled by MenuBrowse)
u64 browseEnterTime = 0; // ignore Home right after leaving the video

// debug panel, top left of the video (settings.xml debug = 2..4)
#define DEBUG_LINES 6 // frames, video/audio, memory, cache (two lines), network
static GuiWindow *debugPanel = NULL;
static GuiImage *debugPanelBg = NULL;
static GuiText *debugLine[DEBUG_LINES];

// popup shown over the video (same look as the menu dialogs)
static GuiWindow *statusPopup = NULL;
GuiImageData *dialogBoxData = NULL; // shared: see menu_internal.h
static GuiImage *statusPopupBox = NULL;
static GuiText *statusPopupTitle = NULL;
static GuiText *statusPopupMsg = NULL;
static GuiImage *statusPopupThrobber = NULL;


// the images shared by the screens and bars: menu_images.cpp (SetupImages)

GuiText *fileYear = NULL;
GuiText *fileInfo = NULL;

// the music bar is in menu_audiobar.cpp (shared names in menu_internal.h)
bool nowPlayingSet = false;

static GuiImage *navDividerImg = NULL;
GuiImage *bgImg = NULL;
GuiImage *bgPic = NULL;
static GuiTooltip *logoBtnTip = NULL;
GuiImageData *logo = NULL;
static GuiImage *logoBtnImg = NULL;
static GuiImageData *navHighlight = NULL;
static GuiImageData *videos = NULL;
static GuiImageData *videosOver = NULL;
static GuiImageData *videosOn = NULL;
static GuiImageData *music = NULL;
static GuiImageData *musicOver = NULL;
static GuiImageData *musicOn = NULL;
static GuiImageData *dvd = NULL;
static GuiImageData *dvdOver = NULL;
static GuiImageData *dvdOn = NULL;
static GuiImageData *online = NULL;
static GuiImageData *onlineOver = NULL;
static GuiImageData *onlineOn = NULL;
static GuiImageData *settings = NULL;
static GuiImageData *settingsOver = NULL;
static GuiImageData *settingsOn = NULL;
static GuiTooltip *videosBtnTip = NULL;
static GuiImage *videosBtnOverImg = NULL;
static GuiImage *videosBtnHighlightImg = NULL;
static GuiTooltip *musicBtnTip = NULL;
static GuiImage *musicBtnOverImg = NULL;
static GuiImage *musicBtnHighlightImg = NULL;
static GuiTooltip *dvdBtnTip = NULL;
static GuiImage *dvdBtnOverImg = NULL;
static GuiImage *dvdBtnHighlightImg = NULL;
static GuiTooltip *onlineBtnTip = NULL;
static GuiImage *onlineBtnOverImg = NULL;
static GuiImage *onlineBtnHighlightImg = NULL;
static GuiTooltip *settingsBtnTip = NULL;
static GuiImage *settingsBtnOverImg = NULL;
static GuiImage *settingsBtnHighlightImg = NULL;

int menuCurrent = -1;
int menuPrevious = MENU_BROWSE_ONLINEMEDIA;
// the area the music player was opened from (a file list): its lit tab, its
// path and where B goes back. Not menuPrevious: through the settings that
// became the settings, and B looped player <-> settings (user 28/11, radio)
int menuPlayerFrom = MENU_BROWSE_ONLINEMEDIA;
static int menuUndo = MENU_BROWSE_ONLINEMEDIA;

// threads
static lwp_t guithread = LWP_THREAD_NULL;
extern "C" lwp_t GuiThreadId() { return guithread; } // menu_draw.cpp: DrawCheckThread
lwp_t progressthread = LWP_THREAD_NULL;
lwp_t screensaverthread = LWP_THREAD_NULL;
lwp_t creditsthread = LWP_THREAD_NULL;
lwp_t thumbthread = LWP_THREAD_NULL;
static lwp_t mainthread = LWP_THREAD_NULL;
static volatile u32 guiTurns = 0;

int progressThreadHalt = 0;
int screensaverThreadHalt = 0;
int creditsThreadHalt = 0;
int thumbThreadHalt = 0;

static volatile int guiHalt = 0; // read by the GUI thread, set by the others (volatile: 21/11)
bool guiShutdown = true;
int showProgress = 0;

char progressTitle[100];
char progressMsg[200];
int progressDone = 0;
int progressTotal = 0;

bool menuMode = 0; // 0 - normal GUI, 1 - GUI for MPlayer
static int slideshow = 0; // slideshow mode
u64 ssTimer = 0;
static u64 ssTimer_2 = 0; // banner ss
u16 cnt_tes = 0;
vu32* HW_VIDIM = (vu32*)0xCD80001C;
bool dontdim = false;
// Screen dimming of the screensaver (burn-in reduction). The Wii dims the
// picture with HW_VIDIM only when the Hollywood registers are open (AHBPROT
// off); from the Homebrew Channel 1.1.2 they are closed even with
// <ahb_access/> (fix248 log). Then WiiMC draws a black veil over the menu
// instead (fix249), in GuiThread right after mainWindow->Draw().
static u8 dimVeil = 0;            // alpha of the veil now, 0 = none
#define DIM_VEIL_ALPHA	128       // about half brightness, like HW_VIDIM
#define DIM_VEIL_STEP	4         // fade in over about one second

static bool HollywoodOpen()
{
	return read32(0x0D800064) == 0xFFFFFFFF;
}

// Draws the veil, if any, over what mainWindow has just drawn
static void DrawDimVeil()
{
	if(dimVeil > 0)
		Menu_DrawRectangle(0, 0, screenwidth, screenheight, (GXColor){0, 0, 0, dimVeil}, 1);
}

bool ssUpdateArt = false; // Sigh
bool hide_onlinemediafolder = false;
extern char curTheme[];
extern int cover_fade;
extern int forceArtVal;

static void UpdateMenuImages(int oldBtn, int newBtn)
{	
	// the music player belongs to the Music area
	if(oldBtn == MENU_PLAYER)
		oldBtn = MENU_BROWSE_MUSIC;
	if(newBtn == MENU_PLAYER)
		newBtn = MENU_BROWSE_MUSIC;

	if(oldBtn > MENU_SETTINGS)
		oldBtn = MENU_SETTINGS;
	if(newBtn > MENU_SETTINGS)
		newBtn = MENU_SETTINGS;

	TopBarShowArea(newBtn);
}

void SaveFolder()
{
	if(WiiSettings.lockFolders)
		return;

	// the setting of this area (filebrowser.cpp, docs/NAVIGATION.md)
	char *areaFolder = AreaFolderSetting(browser.menu);
	if(areaFolder)
		strcpy(areaFolder, browser.dir);
}

static void NotePlayerFrom(int menu)
{
	if(menu == MENU_PLAYER && menuCurrent < MENU_PLAYER)
		menuPlayerFrom = menuCurrent; // from settings: the area it had before
}

void ChangeMenuNoHistory(int menu)
{
	if(menu == menuCurrent)
		return;
	NotePlayerFrom(menu);

	SaveFolder();
	UpdateMenuImages(menuCurrent, menu);
	menuCurrent = menu;
}

void ChangeMenu(int menu)
{
	if(menu == menuCurrent)
		return;
	NotePlayerFrom(menu);

	SaveFolder();
	menuUndo = menuPrevious;
	menuPrevious = menuCurrent;
	menuCurrent = menu;
	UpdateMenuImages(menuPrevious, menuCurrent);
}

void UndoChangeMenu()
{
	SaveFolder();
	UpdateMenuImages(menuCurrent, menuPrevious);
	menuCurrent = menuPrevious;
	menuPrevious = menuUndo;
}

void MenuDeviceGone(int device, bool fileDropped)
{
	if(fileDropped && menuCurrent == MENU_DVD && (device == DEVICE_USB || device == DEVICE_DVD))
		UndoChangeMenu();
}

static void ChangeMenu(void *ptr, int menu)
{
	GuiButton *b = (GuiButton *)ptr;
	if(b->GetState() == STATE_CLICKED)
	{
		ChangeMenu(menu);
		b->ResetState();
	}
}

static void ChangeMenuVideos(void *ptr) { ChangeMenu(ptr, MENU_BROWSE_VIDEOS); }
static void ChangeMenuMusic(void *ptr) { ChangeMenu(ptr, MENU_BROWSE_MUSIC); }
static void ChangeMenuDVD(void *ptr) { ChangeMenu(ptr, MENU_DVD); }
static void ChangeMenuOnline(void *ptr) { ChangeMenu(ptr, MENU_BROWSE_ONLINEMEDIA); }
static void ChangeMenuSettings(void *ptr) { ChangeMenu(ptr, MENU_SETTINGS); }

/****************************************************************************
 * ResumeGui
 *
 * Signals the GUI thread to start, and resumes the thread. This is called
 * after finishing the removal/insertion of new elements, and after initial
 * GUI setup.
 ***************************************************************************/
// Who is changing GUI elements right now. Several threads stop the GUI to
// change its elements (main thread, cover thread, screensaver, ...). Before,
// one flag was shared: a thread's ResumeGui() restarted the drawing while
// another thread was still in the middle of its changes, and the GUI drew
// half-changed elements (a big triangle for a frame) or got stuck.
// Now every thread that stops the GUI is noted, and the GUI starts again only
// when the last of them has finished. A thread that calls ResumeGui()
// without having stopped it (a menu starting up) restarts the GUI only if
// nobody else is changing it, as before.
#define GUI_HOLDERS 8
static lwp_t guiHolders[GUI_HOLDERS];
static int guiHolderDepth[GUI_HOLDERS]; // how many SuspendGui of that thread are open
static int guiHolderCount = 0;

// t asks to stop the GUI once more; returns how many times it holds it now
static int GuiHolderAdd(lwp_t t)
{
	u32 level;
	int depth = 1;
	_CPU_ISR_Disable(level);
	bool found = false;
	for(int i = 0; i < guiHolderCount; i++)
		if(guiHolders[i] == t) { depth = guiHolderDepth[i]; found = true; break; }
	// (not counted: the menus rely on a second SuspendGui of the same thread
	// being the same stop, HideScreen in menu_settings.cpp leaves it stopped
	// for the next one; counted, one ResumeGui left the GUI stopped for good:
	// settings, bench 21/11)
	if(!found && guiHolderCount < GUI_HOLDERS)
	{
		guiHolders[guiHolderCount] = t;
		guiHolderDepth[guiHolderCount++] = 1;
	}
	_CPU_ISR_Restore(level);
	return depth;
}

// t gives back one of its stops (all of them: whole); returns how many
// threads still hold the GUI
static int GuiHolderRemove(lwp_t t, bool whole = false)
{
	u32 level;
	_CPU_ISR_Disable(level);
	for(int i = 0; i < guiHolderCount; i++)
	{
		if(guiHolders[i] == t)
		{
			if(whole || --guiHolderDepth[i] <= 0)
			{
				--guiHolderCount;
				guiHolders[i] = guiHolders[guiHolderCount];
				guiHolderDepth[i] = guiHolderDepth[guiHolderCount];
			}
			break;
		}
	}
	int left = guiHolderCount;
	_CPU_ISR_Restore(level);
	return left;
}

static bool GuiHeldBy(lwp_t t)
{
	u32 level;
	bool found = false;
	_CPU_ISR_Disable(level);
	for(int i = 0; i < guiHolderCount; i++)
		if(guiHolders[i] == t) { found = true; break; }
	_CPU_ISR_Restore(level);
	return found;
}

// a SuspendGui inside another of the same thread gives the GUI back at the
// inner ResumeGui (not counted: see GuiHolderAdd); the window changes after
// it are covered anyway, the windows stop the GUI themselves (GuiChangeBegin)
void ResumeGui()
{
	if(LWP_GetSelf() == guithread)
		return; // (as SuspendGui)
	int left = GuiHolderRemove(LWP_GetSelf());

	if(guithread == LWP_THREAD_NULL || guiShutdown)
		return;
	if(left > 0)
		return; // another thread (or this one, further out) is still changing elements

	guiHalt = 0;
	LWP_ResumeThread (guithread);
}

/****************************************************************************
 * SuspendGui
 *
 * Signals the GUI thread to stop, and waits for GUI thread to stop
 * This is necessary whenever removing/inserting new elements into the GUI.
 * This eliminates the possibility that the GUI is in the middle of accessing
 * an element that is being changed.
 * The calling thread must call ResumeGui() when done (see above).
 ***************************************************************************/
void SuspendGui()
{
	if(guithread == LWP_THREAD_NULL || LWP_GetSelf() == guithread)
		return; // the GUI thread cannot wait for itself

	GuiHolderAdd(LWP_GetSelf());
	guiHalt = 1;

	// wait for thread to finish (guiHalt asked again in case an old-style
	// resume cleared it meanwhile)
	while(!LWP_ThreadIsSuspended(guithread))
	{
		if(guiHalt == 0)
			guiHalt = 1;
		usleep(THREAD_SLEEP);
	}
}

// the GUI stays stopped but this thread hands it over: the thread that
// gets the menu back restarts it (MPlayer stops the GUI, the main thread
// restarts it when the video ends)
static void SuspendGuiHandOver()
{
	SuspendGui();
	GuiHolderRemove(LWP_GetSelf(), true); // all of this thread's stops
}

// A window on screen changed from a thread that is not the GUI's
// (gui_window.cpp: Append, Insert, Remove). The list of a window is a vector:
// a change while the GUI thread runs through it in Draw can move it in
// memory, and that frame is drawn from freed memory, an element drawn with
// its old parent: one frame of things in the wrong place (the icon of Online
// Media, the radio's logo big, white shapes opening folders: user's videos,
// 18/11 and 21/11). 32 such changes had no SuspendGui: now the window stops
// the GUI itself for the change. Returns whether it did (GuiChangeEnd then).
bool GuiChangeBegin()
{
	lwp_t self = LWP_GetSelf();
	if(guithread == LWP_THREAD_NULL || guiShutdown || self == guithread)
		return false; // the GUI thread itself: it is not drawing now
	if(GuiHeldBy(self))
		return false; // already stopped by this thread: it restarts it
	if(guiHalt && guiHolderCount == 0 && LWP_ThreadIsSuspended(guithread))
		return false; // handed over (a video): nobody restarts it under us
	// (stopped by another thread: counted too, so its ResumeGui does not
	// restart the GUI in the middle of this change)
	if(BrowserLockHeldByMe())
	{
		// the GUI thread may be waiting for that lock in its Update: stopping
		// it now would never end. Left as before, and written in the log
		printf("gui: a window changed while the browser lock is held (GUI not stopped)\n");
		return false;
	}
	SuspendGui();
	return true;
}

void GuiChangeEnd(bool stopped)
{
	if(stopped)
		ResumeGui();
}

static u64 reloadTimer = 0;
int waitReload = 0;
int getMESS;

//bool testBoolean = true;
extern "C" {
extern unsigned int *xfb[2];
extern u8 whichfb;
extern bool flip_pending;
}

static bool videoPaused;

extern "C" void DoMPlayerGuiDraw()
{
	if(menuMode != 1)
		return;

	extern bool videoGuiVolumeOnly; // input.cpp: + / - with the bar hidden
	if(videoGuiVolumeOnly)
	{
		if(volumePopup) volumePopup->Draw();
		if(infoPopup) infoPopup->Draw(); // Down / Up: the audio track, the subtitles
		return;
	}

	TopBarCheckWidth(); // the tab "Settings" as wide as its text now
	mainWindow->Draw();
	if(volumePopup) volumePopup->Draw(); // look.h
	if(infoPopup) infoPopup->Draw(); // look_infopopup.h
	mainWindow->DrawTooltip(); // the video bar's tooltips (fix287; WiiMC had taken them off)

	if(userInput[0].wpad->ir.valid)
		Menu_DrawImg(userInput[0].wpad->ir.x-48, userInput[0].wpad->ir.y-48,
			96, 96, pointer[0]->GetImage(), userInput[0].wpad->ir.angle, 1, 1, 255, GX_TF_RGBA8);

	DoRumble(0);
	mainWindow->Update(&userInput[3]);
	mainWindow->Update(&userInput[2]);
	mainWindow->Update(&userInput[1]);
	mainWindow->Update(&userInput[0]);

	if(mainWindow->IsVisible() && Player_InDVDMenu())
	{
		mainWindow->SetVisible(false);
		mainWindow->SetState(STATE_DISABLED);
	}
	else if(!mainWindow->IsVisible() && !Player_InDVDMenu())
	{
		mainWindow->SetVisible(true);
		mainWindow->SetState(STATE_DEFAULT);
		statusText->SetVisible(false);
		// SetVisible(true) above made every child visible, the popup too;
		// it must only show while MPlayer is actively updating it
		statusPopup->SetVisible(false);
		debugPanel->SetVisible(WiiSettings.debug >= 2 && WiiSettings.debug <= 4);
		VideobarShown(); // what the bar's layout hides (menu_videobar.cpp)
	}

	if(videoPaused != Player_IsPaused())
	{
		videoPaused = !videoPaused;
		SetVideobarPaused(videoPaused);
	}
}

bool thumbLoad = false;
int banner_pic = 0;
char banner_path[1024] = { 0 };
extern char onlineBNR[];

//Try to avoid crash when loading files and suddenly starting the SS

// 1 / 2 (R / L on the GameCube pad and on the Classic Controller; fix184:
// on the Classic they were X / Y, R / L are handier, user's choice): the
// next / previous area of the menu at the top, in the order of its buttons;
// DVD is skipped when it is disabled. From a settings page the area is
// Settings. fix175: the order came from the MENU_ numbers, and the music
// player (MENU_PLAYER, between the online media and the settings) came up as
// an area of its own, with no button at the top. In the player 1 and 2
// change song (menu_player.cpp). GUI thread.
//
// fix287 (user's choice): 1 (R) held for ONE_HOLD_MS opens the music player
// when there is music: a song loaded or a playlist. So 1 now changes area
// when it goes up, not down (a hold must not change area first); with no
// music a hold just changes area when it goes up. 2 is unchanged.
#define ONE_HOLD_MS 500

static bool MusicToOpen()
{
	if(Player_IsAudioOnly())
		return true;
	BrowserLock();
	bool any = browserMusic.numEntries > 0;
	BrowserUnlock();
	return any;
}

static void AreaKeys()
{
	// 1 (R): a short press or held (the keys manager, keys.h)
	static KeyHold one = KEY_HOLD(ONE_HOLD_MS, "1 (the music player)");

	if(mainWindow->GetState() == STATE_DISABLED || menuCurrent == MENU_PLAYER)
	{
		KeyHoldReset(&one); // a press seen here is not ours (in the player 1 changes song)
		return;
	}

	int dir = 0;
	u32 oneW = WPAD_BUTTON_1 | WPAD_CLASSIC_BUTTON_FULL_R;
	if(userInput[0].wpad->btns_d & oneW || userInput[0].pad.btns_d & PAD_TRIGGER_R)
	{
		KeyHoldDown(&one);
	}
	else if(KeyHoldIsDown(&one) && (userInput[0].wpad->btns_u & oneW || userInput[0].pad.btns_u & PAD_TRIGGER_R))
	{
		if(KeyHoldUp(&one))
			dir = 1; // a short press: next area, as before
	}
	else if(KeyHoldDue(&one) && MusicToOpen())
	{
		KeyHoldTaken(&one);
		if(screensaverThreadHalt != 0) // as below
			ChangeMenu(MENU_PLAYER);
		return;
	}

	if(dir == 1)
		;
	else if(userInput[0].cpad.data.down & CTR_BUTTON_R)
		dir = 1;
	else if(userInput[0].wpad->btns_d & (WPAD_BUTTON_2 | WPAD_CLASSIC_BUTTON_FULL_L) ||
		userInput[0].pad.btns_d & PAD_TRIGGER_L || userInput[0].cpad.data.down & CTR_BUTTON_L)
		dir = -1;
	if(dir == 0)
		return;

	static const int areas[] = { MENU_BROWSE_ONLINEMEDIA, MENU_SETTINGS };
	const int count = sizeof(areas) / sizeof(areas[0]);

	int here = menuCurrent >= MENU_SETTINGS ? MENU_SETTINGS : menuCurrent;
	int cur = -1;
	for(int i = 0; i < count; i++)
		if(areas[i] == here)
			cur = i;
	if(cur < 0)
		return;

	int next = cur;
	do
		next = (next + dir + count) % count;
	while(0);

	// GC controller can crash if screensaver is active.
	if(screensaverThreadHalt != 0)
		ChangeMenu(areas[next]);
}

/****************************************************************************
 * GuiThread
 *
 * Primary GUI thread to allow GUI to respond to state changes, and draws GUI
 ***************************************************************************/
static void *GuiThread (void *arg)
{
	int i;
	ssTimer = 0;
	ssTimer_2 = 0;
	u32 bannerTimer = 16;
	if(CONF_GetAspectRatio() == CONF_ASPECT_16_9)
		bannerTimer = 14;

	while(1)
	{
		{ static int n = 0; if(++n % 60 == 0) HeapCheck("gui thread"); } // diagnostics (debug 4)
		{ static int m = 0; if(++m % 30 == 0) HeapLogBadFrees(); } // refused free() calls (fix147)

		DrawSafePoint(); // the last frame is finished: things can change now (docs/DRAWING.md)

		// 576p During Videos Only: nothing plays any more, the usual picture
		if(WiiSettings.force576p == 2 && Video576pOn() && !Player_IsPlaying() && Player_HasGuiControl())
			Video576pApply(false);

		if(guiHalt == 1)
			LWP_SuspendThread(guithread);

		if(guiHalt == 2)
			break;

		guiTurns++; // the watchdog checks that this keeps moving
		ScreenAreaApplyIfChanged(); // the visible area changed (calibration): drawn with it from now on

		//Tiled rendering might be out of the question pero que tal para el screensaver??
		//if(!screensaverThreadHalt) {
		//if(ssIsActive && menuCurrent == MENU_BROWSE_VIDEOS) { //works well to avoid rare crash in music tab.
		if(CONF_GetAspectRatio() == CONF_ASPECT_16_9 && ssIsActive) {
		if(vmode->fbWidth == 640) {
			vmode->fbWidth = 720;
			vmode->viWidth = 720;
			for(int j=0;j < 2;++j)
				VIDEO_ClearFrameBuffer (vmode, xfb[j], COLOR_BLACK);
			GX_SetViewport(1.0f/24.0f,1.0f/24.0f,vmode->fbWidth,vmode->efbHeight,0,1);
			f32 yscale = GX_GetYScaleFactor(vmode->efbHeight,vmode->xfbHeight);
			u32 xfbHeight = GX_SetDispCopyYScale(yscale);
			GX_SetScissor(0,0,vmode->fbWidth,vmode->efbHeight);
			GX_SetDispCopySrc(0,0,vmode->fbWidth,vmode->efbHeight);
			//GX_SetDispCopySrc(0, 0, ((640) + 15) & ~15, vmode->efbHeight);
			GX_SetDispCopyDst(vmode->fbWidth,xfbHeight);
			GX_SetFieldMode(GX_DISABLE,((vmode->viHeight==2*vmode->xfbHeight)?GX_ENABLE:GX_DISABLE));
			GX_Flush();
			SetVIscale();
		}
		UpdatePads();
		mainWindow->Update(&userInput[3]);
		mainWindow->Update(&userInput[2]);
		mainWindow->Update(&userInput[1]);
		mainWindow->Update(&userInput[0]);
		AreaKeys(); // 1 / 2: next / previous area
		
		DrawSetup2D(); // no depth test (menu_draw.cpp)
		GX_DrawDone();
		DrawFlip(); // the only swap of the screen buffers (menu_draw.cpp)
		int half_ht = vmode->efbHeight; // >> 2 causes trouble, but let's not do height.
		int half_wh = vmode->fbWidth / 2;
		bool pad_wh = (half_wh / 8) % 2;
		int corr_wh = half_wh + (8 * pad_wh);
		int y = 0;
		for (int x = 0; x < 2; x++)
		{
			int hor_offset = (half_wh - (8 * pad_wh)) * x;

			GX_SetScissor(hor_offset, half_ht * y, corr_wh + ((8 * pad_wh) * x), half_ht);
			GX_SetScissorBoxOffset(hor_offset, half_ht * y);
			GX_SetDispCopySrc(0, 0, corr_wh, half_ht);

			//! render everything
			mainWindow->Draw();
			DrawDimVeil();

            u32 xfb_offset = (((vmode->fbWidth * VI_DISPLAY_PIX_SZ) * (vmode->xfbHeight / 2)) * y) + ((half_wh * VI_DISPLAY_PIX_SZ) * x);
			GX_CopyDisp((void *)((u32)xfb[whichfb] + xfb_offset), GX_TRUE);
		}
		//VIDEO_SetNextFramebuffer(xfb[whichfb]);
		//VIDEO_Flush();
	}
	else
	{
		//Switch back if needed
		if(vmode->fbWidth == 720) {
			vmode->fbWidth = 640;
		//	vmode->viWidth = Settings.viWidth;
			GX_SetScissorBoxOffset(0, 0);
			GX_SetViewport(1.0f/24.0f,1.0f/24.0f,vmode->fbWidth,vmode->efbHeight,0,1);
			f32 yscale = GX_GetYScaleFactor(vmode->efbHeight,vmode->xfbHeight);
			u32 xfbHeight = GX_SetDispCopyYScale(yscale);
			GX_SetScissor(0,0,vmode->fbWidth,vmode->efbHeight);
			GX_SetDispCopySrc(0,0,vmode->fbWidth,vmode->efbHeight);
			//GX_SetDispCopySrc(0, 0, ((640) + 15) & ~15, vmode->efbHeight);
			GX_SetDispCopyDst(vmode->fbWidth,xfbHeight);
			GX_SetFieldMode(GX_DISABLE,((vmode->viHeight==2*vmode->xfbHeight)?GX_ENABLE:GX_DISABLE));
			GX_Flush();
			if(WiiSettings.viWidth == 1)
				SetVIscale();
			else
				SetVIscaleback();
		}
		
		// keys and their actions first, then the drawing: nothing changes
		// while the chip draws (docs/DRAWING.md)
		UpdatePads();
		DoRumble(0);
		mainWindow->Update(&userInput[3]);
		mainWindow->Update(&userInput[2]);
		mainWindow->Update(&userInput[1]);
		mainWindow->Update(&userInput[0]);

		AreaKeys(); // 1 / 2: next / previous area

		mainWindow->Draw();
		if(volumePopup) volumePopup->Draw(); // on top of everything (look.h)
		DrawDimVeil();

		if (mainWindow->GetState() != STATE_DISABLED)
			mainWindow->DrawTooltip();

		if(userInput[0].wpad->ir.valid)
			Menu_DrawImg(userInput[0].wpad->ir.x-48, userInput[0].wpad->ir.y-48,
				96, 96, pointer[0]->GetImage(), userInput[0].wpad->ir.angle, 1, 1, 255, GX_TF_RGBA8);

		//! render to screen
		Menu_Render();
	}

		//banner ss
		if(ssTimer_2 == 0)
			ssTimer_2 = gettime();

		if((ssFirst && !screensaverThreadHalt && menuCurrent == MENU_BROWSE_VIDEOS && WiiSettings.bannerLimit != 0) ||
		  (!screensaverThreadHalt && menuCurrent == MENU_BROWSE_VIDEOS && WiiSettings.bannerLimit != 0 &&
		     diff_sec(ssTimer_2, gettime()) > bannerTimer)) {
			//cnt_tes++;
			//printf("disIs: %d", cnt_tes);

			//fade-out effect
			for(i = ssFirst ? 255 : 0; i <= 255; i += 15)
			{
				//Avoid the distortion caused in 4:3 mode, the extra resolution
				//isn't useful if the texture has to be scaled.
				
				//don't bother triggering the first fade
				if(ssFirst) {
					doneSafe = true;
					break;
				}
				
				if(CONF_GetAspectRatio() != CONF_ASPECT_16_9) {
					for(i = ssFirst ? 255 : 0; i <= 255; i += 15)
					{
						doneSafe = false;
						mainWindow->Draw();
						Menu_DrawRectangle(0,0,screenwidth,screenheight,(GXColor){0, 0, 0, i},1);
						Menu_Render();
					}
					doneSafe = true;
					break;
				}
				
				DrawSetup2D(); // no depth test (menu_draw.cpp)
				GX_DrawDone();
				DrawFlip(); // the only swap of the screen buffers (menu_draw.cpp)
				
				int half_ht = vmode->efbHeight; // >> 2 causes trouble, but let's not do height.
				int half_wh = vmode->fbWidth / 2;
				bool pad_wh = (half_wh / 8) % 2;
				int corr_wh = half_wh + (8 * pad_wh);
				int y = 0;
				for (int x = 0; x < 2; x++)
				{
					int hor_offset = (half_wh - (8 * pad_wh)) * x;

					GX_SetScissor(hor_offset, half_ht * y, corr_wh + ((8 * pad_wh) * x), half_ht);
					GX_SetScissorBoxOffset(hor_offset, half_ht * y);
					GX_SetDispCopySrc(0, 0, corr_wh, half_ht);

					doneSafe = false;
					mainWindow->Draw();
					Menu_DrawRectangle(0,0,screenwidth,screenheight,(GXColor){0, 0, 0, i},1);

					u32 xfb_offset = (((vmode->fbWidth * VI_DISPLAY_PIX_SZ) * (vmode->xfbHeight / 2)) * y) + ((half_wh * VI_DISPLAY_PIX_SZ) * x);
					GX_CopyDisp((void *)((u32)xfb[whichfb] + xfb_offset), GX_TRUE);
				}
			}
			doneSafe = true;
			
			//old fade-out effect
		/*	for(i = ssFirst ? 255 : 0; i <= 255; i += 15)
			{
				doneSafe = false;
				mainWindow->Draw();
				Menu_DrawRectangle(0,0,screenwidth,screenheight,(GXColor){0, 0, 0, i},1);
				Menu_Render();
			}
			doneSafe = true; */
			// Avoid burn-in reduction to work in video tab ss.
			dontdim = true;
			
			ssFirst = false;
			thumbLoad = true;
			banner_pic = 1;
			bannerSSactive = true;
			// account for drift
			if(changeDirection)
				lessPos = 0;
			changeDirection ^= 1;
			
			thumbImg->SetVisible(false);
			ssTimer_2 = 0;
		}

		if(userInput[0].wpad->data_present > 0 || (userInput[0].pad.btns_d > 0 &&
											userInput[0].pad.btns_d != 0x1000) ||
											userInput[0].pad.stickX < -36 ||
											userInput[0].pad.stickY < -36 ||
											userInput[0].pad.stickX > 36 ||
											userInput[0].pad.stickY > 36 ||
											//3DS Controller
											userInput[0].cpad.data.down > 0)
		{
			if(ssTimer != 0)
			{
				ssTimer = 0;
				screensaverThreadHalt = 1;
			}
			dimVeil = 0;
		}
		else if(!slideshow)
		{
			if(ssTimer == 0)
				ssTimer = gettime();

			// after the delay chosen in the settings (fix191: it started 60 s
			// earlier, "5 min" was 4)
			if(diff_sec(ssTimer, gettime()) >= (u32)WiiSettings.screensaverDelay)
				ResumeScreensaverThread();
			bool dimTime = diff_sec(ssTimer, gettime()) > (u32)(WiiSettings.screensaverDelay+4);
			if(WiiSettings.screenDim == 1 && !dontdim && dimTime) {
				if(HollywoodOpen()) {
					*HW_VIDIM |= 1 << 7; // Enable dimming
					//*HW_VIDIM |= 1 << 5; //luma = 2
					*HW_VIDIM |= 1 << 4;
					//*HW_VIDIM |= 1 << 3;
					//*HW_VIDIM |= 1 << 2; //chroma = 2
					*HW_VIDIM |= 1 << 1;
					//*HW_VIDIM |= 1 << 0;
				}
				else if(dimVeil < DIM_VEIL_ALPHA) {
					if(dimVeil == 0)
						printf("dimming: Hollywood registers closed, black veil instead\n");
					dimVeil = (dimVeil + DIM_VEIL_STEP > DIM_VEIL_ALPHA) ? DIM_VEIL_ALPHA : dimVeil + DIM_VEIL_STEP;
				}
			}
			else if(dontdim)
				dimVeil = 0; // a screen that must not be dimmed (video banners, covers)
		}
		
		// Hack to reconnect radio streams
		if(waitReload && reloadTimer == 0)
			reloadTimer = gettime();
		if(waitReload && loadedFile[0] != 0 && diff_sec(reloadTimer, gettime()) > 72) {
			waitReload = 0;
			reloadTimer = 0;
			
			//if(add_time != 0)
			//	++test_if_work;
			
			//60 doesn't work...
			//65...doesn't work...
			//68...doesn't work...
			//69...works
			//99 secs works but can be better
			
			//LoadNewFile();
			//it keeps crashing but works sometimes.

			//if()
			//	wiiLoadFile("http://shirayuki.org:9200/", NULL);
			//else
			getMESS = 0;
			Player_LoadFile(loadedFile, NULL);
		}

		CheckSleepTimer();

		static HomeState menuHome; // Home only when really pressed (input.cpp)
		if(RemoteHomePressed(&menuHome) ||
				userInput[0].pad.btns_d & PAD_BUTTON_START || userInput[0].cpad.data.down & CTR_BUTTON_START)
		{
			// Home closes what is playing first, then the app: the player
			// manager decides (player_state.cpp, docs/PLAYER-STATE.md)
			bool inBrowser = (menuCurrent == MENU_BROWSE_VIDEOS || menuCurrent == MENU_BROWSE_MUSIC ||
				menuCurrent == MENU_BROWSE_ONLINEMEDIA || menuCurrent == MENU_PLAYER);
			bool justEntered = diff_usec(browseEnterTime, gettime()) <= 800000;

			if(PlayerOnHome(inBrowser, justEntered) == PLAYER_HOME_EXIT)
				ExitRequested = true; // exit program
		}
			//ResumeScreensaverThread(); // for quicker testing

		if(ExitRequested)
		{
			if(screensaverThreadHalt) {
				for(i = 0; i <= 255; i += 15)
				{
					mainWindow->Draw();
					Menu_DrawRectangle(0,0,screenwidth,screenheight,(GXColor){0, 0, 0, i},1);
					Menu_Render();
				}
			} else {
				for(i = 0; i <= 255; i += 15)
				{
					DrawSetup2D(); // no depth test (menu_draw.cpp)
					GX_DrawDone();
					DrawFlip(); // the only swap of the screen buffers (menu_draw.cpp)
					int half_ht = vmode->efbHeight; // >> 2 causes trouble, but let's not do height.
					int half_wh = vmode->fbWidth / 2;
					bool pad_wh = (half_wh / 8) % 2;
					int corr_wh = half_wh + (8 * pad_wh);
					int y = 0;
					for (int x = 0; x < 2; x++)
					{
						int hor_offset = (half_wh - (8 * pad_wh)) * x;
						GX_SetScissor(hor_offset, half_ht * y, corr_wh + ((8 * pad_wh) * x), half_ht);
						GX_SetScissorBoxOffset(hor_offset, half_ht * y);
						GX_SetDispCopySrc(0, 0, corr_wh, half_ht);

						mainWindow->Draw();
						Menu_DrawRectangle(0,0,screenwidth,screenheight,(GXColor){0, 0, 0, i},1);
						u32 xfb_offset = (((vmode->fbWidth * VI_DISPLAY_PIX_SZ) * (vmode->xfbHeight / 2)) * y) + ((half_wh * VI_DISPLAY_PIX_SZ) * x);
						GX_CopyDisp((void *)((u32)xfb[whichfb] + xfb_offset), GX_TRUE);
					}
				}
			}
			// Turn off dimming on exit
			if(WiiSettings.screenDim == 1)
				*HW_VIDIM &= ~1 << 7;
			// Clean fallback server
			if(hide_onlinemediafolder)
				WiiSettings.onlinemediaFolder[0] = 0;
			
			// Update message board time
			Playlog_Exit();
			
			ExitLog("----- exit requested (Home) -----");
			guiShutdown = true;
			guiHalt = 1;
			ActivateExitThread();
			SaveFolder();
		}
		usleep(THREAD_SLEEP);
	}
	return NULL;
}

extern "C" void ShutdownGui()
{
	if(menuMode == 1) // prevent MPlayer from shutting down OSD
		return;

	guiShutdown = true;
	CancelAction();
	SuspendGuiHandOver(); // MPlayer thread: the main thread restarts the GUI

	while(menuMode != 1)
		usleep(100); // wait for GUI mode to switch

	// the menu has stopped drawing: from now on MPlayer's frames are shown
	DrawSwapOwnerSet(DRAW_OWNER_PLAYER, "a video takes the screen");
}




/****************************************************************************
 * CreditsWindow
 * Display credits, legal copyright and licence
 *
 * THIS MUST NOT BE REMOVED OR DISABLED IN ANY DERIVATIVE WORK
 ***************************************************************************/

//int debug_mem = 0;

//static vu32* SIPOLL = (vu32*)0xCC006430;

/*int lp0 = 0;
int lp1 = 0;
int lp2 = 0;
int lp3 = 0;
*/

// these are used in cache2.c, move 'em, and name them better geez
int getWeird = 0;
//int getMESS = 0;
int cntReconnect = 0;


// returns bool because mplayer.c declares it so (player_events.h); true if
// there was a picture to hide. Nobody uses the value yet.
bool DisableVideoImg()
{
	if(!videoImg)
		return false;

	videoImg->SetVisible(false);
	return true;
}

void EnableVideoImg()
{
	if(!videoImg)
		return;

	// Tiled rendering messes up screenshot
	//bgImg->SetAlpha(WiiSettings.tiledRender ? 255 : 200);

	videoImg->SetScaleY(screenheight/(float)vmode->efbHeight);
	videoImg->SetVisible(true);
}

bool VideoImgVisible()
{
	if(!videoImg)
		return false;

	return videoImg->IsVisible();
}
// the debug panel, top left (Settings > Debug 2-4); called by the video bar
// every frame with the values it has already read
void UpdateDebugPanel(const char *frames, const char *fps, const char *mem)
{
	// debug data goes to its own panel (top left), not into the bar
	// (only while a file plays: between two videos the lines are empty and
	// the panel showed just its empty box)
	if(WiiSettings.debug >= 2 && WiiSettings.debug <= 4 && Player_IsPlaying())
	{
		char cache[128] = { 0 };
		char net[128] = { 0 };
		Player_GetCacheDebug(cache, sizeof(cache));
		Player_GetNetDebug(net, sizeof(net));

		debugLine[0]->SetText(frames);
		debugLine[1]->SetText(fps); // resolution, fps, audio (was only at 4)
		debugLine[2]->SetText(WiiSettings.debug >= 3 ? mem : NULL);
		// the cache line is long: cut in two before " eof:" (it ran off the screen)
		char *cache2 = strstr(cache, " eof:");
		if(cache2)
			*cache2++ = 0;
		debugLine[3]->SetText(WiiSettings.debug >= 3 ? cache : NULL);
		debugLine[4]->SetText(WiiSettings.debug >= 3 && cache2 ? cache2 : NULL);
		debugLine[5]->SetText(WiiSettings.debug >= 3 && net[0] ? net : NULL);
		debugPanel->SetVisible(true);
	}
	else if(debugPanel->IsVisible())
	{
		debugPanel->SetVisible(false);
	}
}

// "now playing" texts of the music bar (stays here with the cover art code
// it depends on; the bar itself is in menu_audiobar.cpp)
void AudioNowPlayingCallback(void *ptr)
{
	if(nowPlayingSet)
		return;

	if(!Player_IsAudioOnly())
	{
		if(audiobarNowPlayingBtn->IsVisible())
			audiobarNowPlayingBtn->SetVisible(false);
		return;
	}
	else
	{
		// (Videos used to hide them too: it had no music strip before fix363)
		if((!audiobarNowPlayingBtn->IsVisible() && WiiSettings.screensaverArt >= ART_FULL && !screensaverThreadHalt) ||
				(menuCurrent == MENU_PLAYER && !ssIsActive)) // the player shows them bigger
			audiobarNowPlayingBtn->SetVisible(false);
		else
			audiobarNowPlayingBtn->SetVisible(true);
	}

	double total = Player_GetDuration();

	
/*	ShowAreaInfo(MEM2_OTHER); // Check gui and other
							char debug_txtmem[32];
							sprintf(debug_txtmem, "m1(%.4f) m2(%.4f) oth(%d)",
							((float)((char*)SYS_GetArena1Hi()-(char*)SYS_GetArena1Lo()))/0x100000,
							((float)((char*)SYS_GetArena2Hi()-(char*)SYS_GetArena2Lo()))/0x100000, debug_space);
							audiobarNowPlaying[0]->SetText(debug_txtmem);
	*/
	
	// display ICY data
	if(total <= 0.01)
	{
		if(IsWebAddress(loadedFile))
		{
			if(streamtitle_changed || streamname_changed)
			{
				// song title of the radio: line 1 the title, 2 the artist, 3 the
				// station, like the tags of a song (fix259; before the artist
				// went on line 1 and a station without a title showed "Internet
				// Stream"). Copies: the cache thread writes them (http.c)
				char title[128], station[128];
				snprintf(title, sizeof(title), "%s", streamtitle);
				snprintf(station, sizeof(station), "%s", streamname);
				// no icy-name from the server: the name of the entry in the list;
				// from one of the user's lists that name always (user 24/11:
				// the name of the list wins, as in VLC and the radio apps)
				if((station[0] == 0 || loadedNameFromList) && loadedFileDisplay[0] && !IsWebAddress(loadedFileDisplay))
					snprintf(station, sizeof(station), "%s", loadedFileDisplay);

				if(title[0] != 0)
				{
					char *artist = NULL, *song = title;
					char *sep = strstr(title, " - "); // "A-ha - Take On Me": not the first '-'
					if(sep)
					{
						*sep = 0;
						artist = title;
						song = sep + 3;
					}
					SetNowPlayingLine(1, song);
					SetNowPlayingLine(2, artist ? artist : (station[0] ? station : NULL));
					SetNowPlayingLine(3, artist && station[0] ? station : NULL);
				}
				else
				{
					SetNowPlayingLine(1, station[0] ? station : "Internet Stream");
					SetNowPlayingLine(2, station[0] ? "Internet Stream" : NULL);
					SetNowPlayingLine(3, NULL);
				}
				streamtitle_changed = 0;
				streamname_changed = 0;
			}
		}
		return;
	}

	if(!nowPlayingSet && total > 0)
	{
		nowPlayingSet = true;
		char *title = NULL;
		char *artist = NULL;
		char *album = NULL;
		char *year = NULL;
		int i;

		SetNowPlayingLine(2, NULL);
		SetNowPlayingLine(3, NULL);

		title=Player_GetTitle();
		if(title != NULL)
		{
			for(i=strlen(title)-1; i >= 0; i--)	if(title[i] == ' ') title[i] = '\0'; else break;

			if(strlen(title) > 0)
				SetNowPlayingLine(1, title);
			
			/*if(strlen(title) > 0)
				adjustSS = strlen(title);
			else
				adjustSS = 0;*/
		}
		if(!title || title[0] == 0)
		{
			char tmp[1024]; // a file name in UTF-8 (Japanese: 3 bytes a letter) can pass 255 bytes
			char *start = strrchr(loadedFile,'/');
			snprintf(tmp, sizeof(tmp), "%s", start ? &start[1] : loadedFile);
			StripExt(tmp);
			SetNowPlayingLine(1, tmp);
		}

		artist = Player_GetArtist();
		if(artist != NULL)
		{
			for(i=strlen(artist)-1; i >= 0; i--) if(artist[i] == ' ') artist[i] = '\0'; else break;
			
			if(strlen(artist) > 0)
				SetNowPlayingLine(2, artist);
			
			//show mem
		/*	char debug_txtmem[64] = {0};
			sprintf(debug_txtmem, "m1(%.4f) m2(%.4f)",
			((float)((char*)SYS_GetArena1Hi()-(char*)SYS_GetArena1Lo()))/0x100000,
			((float)((char*)SYS_GetArena2Hi()-(char*)SYS_GetArena2Lo()))/0x100000);
			audiobarNowPlaying[2]->SetText(debug_txtmem); */
		}

		album = Player_GetAlbum();
		if(album != NULL)
		{
			for(i=strlen(album)-1; i >= 0; i--) if(album[i] == ' ') album[i] = '\0'; else break;
		}

		year = Player_GetYear();
		if(year != NULL)
		{
			for(i=strlen(year)-1; i >= 0; i--) if(year[i] == ' ') year[i] = '\0'; else break;
		}

		if(album && strlen(album) > 0 && year && strlen(year) > 0)
		{
			char *txt=(char*)mem2_malloc(sizeof(char)*1024, MEM2_GUI);

			if(txt)
			{
				snprintf(txt, 1024, "%s (%s)", album, year);
				SetNowPlayingLine(3, txt);
				mem2_free(txt, MEM2_GUI);
			}
		}
		else if(album && strlen(album) > 0)
		{
			SetNowPlayingLine(3, album);
		}
		else if(year && strlen(year) > 0)
		{
			SetNowPlayingLine(3, year);
		}

		if(year) free(year);
		if(album) free(album);
		if(artist) free(artist);
		if(title) free(title);
	}
}

// SetupGui(): the pointer images of the four remotes
static void SetupPointers()
{
	// pointers

	pointerImg[0] = player1_point_png;
	pointerImg[1] = player2_point_png;
	pointerImg[2] = player3_point_png;
	pointerImg[3] = player4_point_png;
	pointerGrabImg[0] = grab_png;
	pointerGrabImg[1] = grab_png;
	pointerGrabImg[2] = grab_png;
	pointerGrabImg[3] = grab_png;
	pointer[0] = new GuiImageData(pointerImg[0]);
	pointer[1] = new GuiImageData(pointerImg[1]);
	pointer[2] = new GuiImageData(pointerImg[2]);
	pointer[3] = new GuiImageData(pointerImg[3]);
}

// SetupGui(): the button triggers shared by all screens
static void SetupTriggers()
{
	// triggers

	trigA = new GuiTrigger;
	trigA->SetSimpleTrigger(-1, WPAD_BUTTON_A | WPAD_CLASSIC_BUTTON_A, PAD_BUTTON_A, CTR_BUTTON_A);

	trigHeldA = new GuiTrigger;
	trigHeldA->SetHeldTrigger(-1, WPAD_BUTTON_A | WPAD_CLASSIC_BUTTON_A, PAD_BUTTON_A, CTR_BUTTON_A);

	trigB = new GuiTrigger;
	trigB->SetButtonOnlyTrigger(-1, WPAD_BUTTON_B | WPAD_CLASSIC_BUTTON_B, PAD_BUTTON_B, CTR_BUTTON_B);
	
	trigLeft = new GuiTrigger;
	trigLeft->SetButtonOnlyTrigger(-1, WPAD_BUTTON_LEFT | WPAD_CLASSIC_BUTTON_LEFT, PAD_BUTTON_LEFT, CTR_BUTTON_LEFT);
		
	trigRight = new GuiTrigger;
	trigRight->SetButtonOnlyTrigger(-1, WPAD_BUTTON_RIGHT | WPAD_CLASSIC_BUTTON_RIGHT, PAD_BUTTON_RIGHT, CTR_BUTTON_RIGHT);
	
	trigUp = new GuiTrigger;
	trigUp->SetButtonOnlyTrigger(-1, WPAD_BUTTON_UP | WPAD_CLASSIC_BUTTON_UP, PAD_BUTTON_UP, CTR_BUTTON_UP);

	trigDown = new GuiTrigger;
	trigDown->SetButtonOnlyTrigger(-1, WPAD_BUTTON_DOWN | WPAD_CLASSIC_BUTTON_DOWN, PAD_BUTTON_DOWN, CTR_BUTTON_DOWN);

	trigPlus = new GuiTrigger;
	trigPlus->SetButtonOnlyTrigger(-1, WPAD_BUTTON_PLUS | WPAD_CLASSIC_BUTTON_PLUS, PAD_BUTTON_Y, CTR_BUTTON_Y);

	trigMinus = new GuiTrigger;
	trigMinus->SetButtonOnlyTrigger(-1, WPAD_BUTTON_MINUS | WPAD_CLASSIC_BUTTON_MINUS, PAD_BUTTON_X, CTR_BUTTON_X);
}

// SetupGui(): status text, diagnostics panel and status popup (shown over videos)
static void SetupStatusWindows()
{
	statusText = new GuiText(NULL, 24, look.text);
	statusText->SetVisible(false);

	// under the pills of the video bar (y 26-60: they were written over,
	// photo of the user 21/11), inside the margins; a box of the theme's
	// panel colour; every line kept inside it (the cache line ran off the
	// screen: now on two lines, see UpdateDebugPanel)
	debugPanel = new GuiWindow(screenwidth - 2 * LOOK_MARGIN, 16 + DEBUG_LINES*20);
	debugPanel->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	debugPanel->SetPosition(LOOK_MARGIN, 70);
	LookBox *dbgBox = new LookBox(screenwidth - 2 * LOOK_MARGIN, 16 + DEBUG_LINES*20, look.strip, 10);
	dbgBox->SetAlpha(215);
	debugPanelBg = dbgBox;
	debugPanel->Append(debugPanelBg);
	for(int i=0; i < DEBUG_LINES; i++)
	{
		debugLine[i] = new GuiText(NULL, 16, look.text);
		debugLine[i]->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
		debugLine[i]->SetPosition(12, 8 + i*20);
		debugLine[i]->SetMaxWidth(screenwidth - 2 * LOOK_MARGIN - 24);
		debugPanel->Append(debugLine[i]);
	}

	// new look (docs/LOOK.md): the box drawn, no picture (~540 KB less);
	// as the messages of the drafts (tema-Messaggio): 500 wide, the wifi on
	// top (these waits are the network's), the title, the text, the throbber
	LookBox *popupBox = new LookBox(500, 236, look.popup, 14);
	popupBox->SetRing(look.popupLine, 3);
	statusPopupBox = popupBox;
	statusPopupBox->SetAlpha(245);
	GuiImage *popupIcon = new GuiImage(new GuiImageData(look_msg_wifi_png));
	popupIcon->SetTint(look.accent);
	popupIcon->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	popupIcon->SetPosition(0, 17);
	statusPopupTitle = new GuiText(NULL, 24, look.text);
	statusPopupTitle->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	statusPopupTitle->SetPosition(0, 18 + 46 + 10 - 1);
	statusPopupMsg = new GuiText(NULL, 18, look.text2);
	statusPopupMsg->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	statusPopupMsg->SetPosition(0, 18 + 46 + 10 + 30 + 9);
	// the throbber: a quarter in the accent colour turning on a ring of the
	// track's colour (the drafts' pills)
	GuiImage *throbRing = new GuiImage(throbberRing);
	throbRing->SetTint(look.track);
	throbRing->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	throbRing->SetPosition(0, 176 - 236 / 2);
	statusPopupThrobber = new GuiImage(throbber);
	statusPopupThrobber->SetTint(look.accent);
	statusPopupThrobber->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	statusPopupThrobber->SetPosition(0, 176 - 236 / 2);
	statusPopup = new GuiWindow(500, 236);
	statusPopup->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	statusPopup->SetPosition(0, 8);
	statusPopup->Append(statusPopupBox);
	statusPopup->Append(popupIcon);
	statusPopup->Append(statusPopupTitle);
	statusPopup->Append(statusPopupMsg);
	statusPopup->Append(throbRing);
	statusPopup->Append(statusPopupThrobber);
	statusPopup->SetVisible(false);
}

// SetupGui(): the menu window: video still, background, divider, theme and logo
static void SetupMenuWindow()
{
	// setup menu window
	menuWindow = new GuiWindow(screenwidth, screenheight);

	videoImg = new GuiImageWholePicture(); // not moved into the visible area again (menu_screenarea.h)
	videoImg->Watch("video picture"); // the flashes seen on the Wii (21/11): the white blur behind?
	videoImg->SetImage(videoScreenshot, vmode->fbWidth, vmode->viHeight);
	videoImg->SetScaleX(screenwidth/(float)vmode->fbWidth);
	videoImg->SetVisible(false);
	menuWindow->Append(videoImg);

	// new look (docs/LOOK.md): the background and the bar of the areas are
	// drawn in the colours of the theme, no pictures
	// 32 points past every edge (27/11, photo of the user: with the visible
	// area set a little smaller than the screen, a line of the paused video
	// showed under the menu)
	bgImg = new LookBox(screenwidth + 2 * LOOK_BG_OVER, screenheight + 2 * LOOK_BG_OVER, look.bg, 0);
	bgImg->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	bgImg->SetPosition(-LOOK_BG_OVER, -LOOK_BG_OVER);
	menuWindow->Append(bgImg);
	// a theme of the SD may have a picture over the colour (ThemeBackgroundShow)
	bgPic = new GuiImage();
	bgPic->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	bgPic->SetVisible(false);
	menuWindow->Append(bgPic);
	TopBarSetupBackground(menuWindow);

	logoBtnTip = new GuiTooltip ("Credits");
	logo = new GuiImageData (ThemeLogo());
	logoBtnImg = new GuiImage (logo); // the picture (themes, screensaver); not on the bar
	logoBtn = TopBarLogo(); // the logo written (menu_topbar.cpp, shared with the simulator)
	logoBtn->SetTrigger(trigA);
	logoBtn->SetSelectable(false);
//	logoBtn->SetTooltip(logoBtnTip);
	logoBtn->SetUpdateCallback(DisplayCredits);
	// WitFLIX: the little logo of the corner is gone (the logo is the first tab)
	ApplyTheme(); // background, buttons and logo of the theme (meta.xml for now: settings not loaded yet)
}

// SetupGui(): the area buttons on the top line and the title of what plays
// the area icons from the left (DVD only when enabled), a faint line, then
// the settings icon (fix203: on the left for good, user's choice; before it
// was on the right and the music player moved it). Called at startup and
// when "DVD Support" changes (DvdLeave, menu_settings_items.cpp)
void PlaceTopIcons()
{
	TopBarPlace();
}

// the areas, new look (menu_topbar.cpp): white icons on the bar, the name
// only on the area shown. The tooltips stay
static void SetupTopLine()
{
	videosBtnTip = new GuiTooltip ("Videos");
	musicBtnTip = new GuiTooltip ("Music");
	dvdBtnTip = new GuiTooltip ("DVD");
	onlineBtnTip = new GuiTooltip ("Online Media");
	settingsBtnTip = new GuiTooltip ("Settings");

	videosBtn = TopBarAddTab(look_area_video_png, "Videos", MENU_BROWSE_VIDEOS, ChangeMenuVideos, trigA, videosBtnTip);
	musicBtn = TopBarAddTab(look_area_music_png, "Music", MENU_BROWSE_MUSIC, ChangeMenuMusic, trigA, musicBtnTip);
	dvdBtn = TopBarAddTab(look_area_dvd_png, "DVD", MENU_DVD, ChangeMenuDVD, trigA, dvdBtnTip);
	onlineBtn = TopBarAddTab(look_area_online_png, "Online Media", MENU_BROWSE_ONLINEMEDIA, ChangeMenuOnline, trigA, onlineBtnTip);
	settingsBtn = TopBarAddTab(look_area_settings_png, "Settings", MENU_SETTINGS, ChangeMenuSettings, trigA, settingsBtnTip);

	menuWindow->Append(videosBtn);
	menuWindow->Append(musicBtn);
	menuWindow->Append(dvdBtn);
	menuWindow->Append(onlineBtn);
	menuWindow->Append(settingsBtn);
	// WitFLIX: only Online Media and Settings
	GuiButton *hidden[] = { videosBtn, musicBtn, dvdBtn };
	for(int i = 0; i < 3; i++)
	{
		hidden[i]->SetVisible(false);
		hidden[i]->SetState(STATE_DISABLED);
	}
	TopBarWitflix(onlineBtn, settingsBtn);
	PlaceTopIcons();

	nowPlaying = new GuiText(NULL, 18, look.text);
	nowPlaying->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	nowPlaying->SetPosition(45, 10);
	nowPlaying->SetMaxWidth(screenwidth-180-4); // -4 to get it away from Resume text.
	nowPlaying->SetVisible(false);
}

// SetupGui(): the window drawn over a video
static void SetupMPlayerWindow()
{
	// setup MPlayer window
	mplayerWindow = new GuiWindow(screenwidth, screenheight);
	mplayerWindow->Append(videobar);
	mplayerWindow->Append(trackPanel); // over the bar (menu_trackpanel.cpp)
	mplayerWindow->Append(statusText);
	mplayerWindow->Append(statusPopup);
	mplayerWindow->Append(debugPanel);
}

static void SetupGui()
{	
	static bool guiSetup = false;
	
	if(guiSetup)
		return;

	SetupPointers();

	SetupTriggers();

	SetupImages();

	SetupVideobar(); // menu_videobar.cpp
	SetupAudiobar(); // menu_audiobar.cpp

	SetupStatusWindows();

	SetupMenuWindow();

	volumePopup = new LookVolumePopup(); // + / - anywhere (look.h)
	infoPopup = new LookInfoPopup(); // Down / Up during a video (look_infopopup.h)

	SetupTopLine();

	SetupMPlayerWindow();

	guiSetup = true;
}

static void GuiHolderNames(char *buf, int len); // below

// diagnostics: the GUI thread stopped for more than 5 s while the menu is
// on screen (black or frozen screen, rumble that never stops). Writes who
// is keeping it stopped to wiimc_error_log.txt, once per stop.
// a task of the watch (main/threads.cpp), every second, while the GUI
// threads exist: the GUI thread that stops turning gets into the log
static volatile bool guiWatchOn = false;
static bool WatchdogTask()
{
	static u32 lastTurns = 0;
	static int still = 0;
	static bool logged = false;

	if(!guiWatchOn || guiShutdown || guiTurns != lastTurns)
	{
		lastTurns = guiTurns;
		still = 0;
		logged = false;
		return true;
	}
	if(++still >= 5 && !logged)
	{
		char who[160], why[300];
		GuiHolderNames(who, sizeof(who));
		snprintf(why, sizeof(why), "GUI stopped for 5 s (diagnostics): halt %d, suspended %d, held by %s, menu %d, screensaver %d, credits %d",
			guiHalt, LWP_ThreadIsSuspended(guithread) ? 1 : 0, who, menuCurrent,
			ssIsActive ? 1 : 0, creditsThreadHalt == 0 ? 1 : 0);
		printf("%s\n", why);
		if(WiiSettings.debug >= 1)
			SaveDebugLog(why, loadedFile);
		WPAD_Rumble(0, 0); // the GUI thread stops the rumble, and it is stuck
		logged = true;
	}
	return true;
}

static void StartGuiThreads()
{
	mainthread = LWP_GetSelf();
	showProgress = 0;
	guiHalt = 1;
	progressThreadHalt = 1;
	screensaverThreadHalt = 1;
	creditsThreadHalt = 1;

	// the size given must be the real one: 24 KB on a 16 KB array ran into the
	// next stack (network thread)
	ThreadStart(&guithread, "GuiThread", GuiThread, NULL, guistack, GSTACK, 60);
	ThreadStart(&progressthread, "ProgressThread", ProgressThread, NULL, progressstack, GUITH_STACK, 60);
	ThreadStart(&screensaverthread, "ScreensaverThread", ScreensaverThread, NULL, screensaverstack, SCREENSAVER_STACK, 60);
	ThreadStart(&creditsthread, "CreditsThread", CreditsThread, NULL, creditsstack, GUITH_STACK, 60);
	static bool watchAdded = false; // the watchdog: a task of the shared watch thread
	if(!watchAdded)
		WatchAdd("menu", WatchdogTask, 1000);
	watchAdded = true;
	guiWatchOn = true;
}

// names of the threads keeping the GUI stopped (diagnostics)
static void GuiHolderNames(char *buf, int len)
{
	buf[0] = 0;
	for(int i = 0; i < guiHolderCount && i < GUI_HOLDERS; i++)
	{
		lwp_t t = guiHolders[i];
		const char *n = t == mainthread ? "main" : t == screensaverthread ? "screensaver" :
			t == thumbthread ? "covers" : t == creditsthread ? "credits" :
			t == progressthread ? "progress" : t == guithread ? "gui" : "other";
		int used = strlen(buf);
		snprintf(buf + used, len - used, "%s%s", used ? "," : "", n);
	}
	if(buf[0] == 0)
		snprintf(buf, len, "nobody");
}

static void StopGuiThreads()
{
	showProgress = 0;
	progressThreadHalt = 2;

	if(progressthread != LWP_THREAD_NULL)
	{
		if(LWP_ThreadIsSuspended(progressthread))
			LWP_ResumeThread (progressthread);
		
		// wait for thread to finish
		ThreadJoin(&progressthread);
	}

	screensaverThreadHalt = 2;

	if(screensaverthread != LWP_THREAD_NULL)
	{
		while(!LWP_ThreadIsSuspended(screensaverthread))
			usleep(THREAD_SLEEP);

		LWP_ResumeThread (screensaverthread);

		// wait for thread to finish
		ThreadJoin(&screensaverthread);
	}

	creditsThreadHalt = 2;

	if(creditsthread != LWP_THREAD_NULL)
	{
		while(!LWP_ThreadIsSuspended(creditsthread))
			usleep(THREAD_SLEEP);

		LWP_ResumeThread (creditsthread);

		// wait for thread to finish
		ThreadJoin(&creditsthread);
	}

	guiHalt = 2;

	if(guithread != LWP_THREAD_NULL)
	{
		if(LWP_ThreadIsSuspended(guithread))
			LWP_ResumeThread (guithread);
		
		// wait for thread to finish
		ThreadJoin(&guithread);
	}

	guiWatchOn = false; // the watchdog task (threads.cpp) stops looking
}

/****************************************************************************
 * Menu
 ***************************************************************************/

void WiiMenu()
{
	static bool firstboot = true;
	// the menu takes the screen back: it swaps the buffers itself (fix370)
	if(DrawSwapOwner() != DRAW_OWNER_MENU)
		DrawSwapOwnerSet(DRAW_OWNER_MENU, "the menu takes the screen");
	menuMode = 0; // switch to normal GUI mode
	guiShutdown = false;
	FrameTimer = 1;

	SetupGui(); // only once

	// Blacken the screen if we autoboot a file
	if(firstboot)
	{
		if(loadedFile[0] != 0)
		{
			VIDEO_SetBlack(TRUE);
		}
	}

	mainWindow = menuWindow;
	mainWindow->Remove(disabled);
	mainWindow->SetState(STATE_DEFAULT);

	selectLoadedFile = videoImg->IsVisible();

	// the start-up screen (menu_bootscreen.cpp, bozza cal-Avvio): the first
	// time, unless a file is started by itself (the screen stays black then)
	bool bootScreen = firstboot && loadedFile[0] == 0;
	if(bootScreen)
		BootScreenStart();

	StartGuiThreads();
	EnableRumble();
	BootStep("menu threads started, loading the settings");
	if(bootScreen)
		BootScreenProgress(0.25f);

	usleep(2000);
	// Load settings (only happens once)
	if(!LoadSettings())
	{
		if(!SaveSettings(NOTSILENT))
		{
			ExitRequested = true;
			return;
		}
	}
	if(bootScreen)
	{
		BootScreenProgress(0.45f);
		// a moment to hold B (user 28/11): a theme that makes the screen
		// unreadable or a 576p the TV does not accept. The default theme and
		// the usual picture, saved in the settings
		if(BootScreenWantsBase())
		{
			WiiSettings.theme = THEME_BLACK_GOLD;
			WiiSettings.themeSd[0] = 0;
			if(WiiSettings.force576p != 0)
			{
				WiiSettings.force576p = 0;
				if(Video576pOn())
				{
					Set576pOff();
					if(WiiSettings.viWidth == 1)
						SetVIscale();
					else
						SetVIscaleback();
				}
			}
			SaveSettings(SILENT);
			ThemeBaseThisTime(); // also over a theme of meta.xml, until one is chosen
		}
	}
	ApplyTheme(); // the theme chosen in the settings (fix245)

	if(menuCurrent == -1)
	{
		menuCurrent = WiiSettings.startArea;
		menuPrevious = WiiSettings.startArea;
		menuUndo = WiiSettings.startArea;
	}
	
	UpdateMenuImages(-1, menuCurrent);

	if(WiiSettings.dvdDisabled)
	{
		dvdBtn->SetVisible(false);
		dvdBtn->SetState(STATE_DISABLED);
	}
	PlaceTopIcons();

	BootStep("settings loaded");
	if(bootScreen)
		BootScreenProgress(0.8f);
	// Init MPlayer path and vars (only happens once)
	if(!InitMPlayer())
	{
		ExitRequested = true;
		return;
	}
	Player_StartWatchdog(); // a video that stops drawing gets into the log
	PlayerStateStartWatch(); // every change of the player's state in the log (player_state.cpp)
	BootStep("player ready");
	
	// Try to autoboot the file sent by the plugin
	if(firstboot)
	{
		firstboot = false;

		if(loadedFile[0] != 0)
		{
			guiShutdown = true;
			sleep(2); // USB mount delay

			LoadNewFile();

			PlayerHelpersPause(HELPER_PARSE, "file from the plugin");
			SuspendGui();
		}
		VIDEO_SetBlack(FALSE);
	}
	
	usleep(500);
	if(bootScreen)
		BootScreenEnd();
	ResumeGui();

	PlayerHelpersResume(HELPER_ALL, "the menu is shown");
	BootLogEnd(); // the start-up diary is complete (fix318; only the first time counts)
	NetStartupOver(); // the network manager: now, or when a network source is opened
	VersionCheckStart(); // WitFLIX: the notice of a newer version

	usleep(500);

	static bool checkIOS = true;

	if(checkIOS)
	{
		u32 ios = IOS_GetVersion();

		if(!SupportedIOS(ios))
			MessageShow(MSG_IOS_UNSUPPORTED);

		//else if(!SaneIOS(ios))
			//ErrorPrompt("The current IOS has been altered (fake-signed). Functionality and/or stability may be adversely affected.");
	}

	checkIOS = false;

	while(!guiShutdown)
	{
		switch (menuCurrent)
		{
			case MENU_BROWSE_VIDEOS:
			case MENU_BROWSE_MUSIC:
			case MENU_BROWSE_ONLINEMEDIA:				
				MenuBrowse(menuCurrent);
				break;
			case MENU_DVD:
				MenuDVD();
				break;
			case MENU_SETTINGS:
				MenuSettings();
				break;
			case MENU_SETTINGS_GLOBAL:
			case MENU_SETTINGS_SCREEN:
			case MENU_SETTINGS_VIDEOS:
			case MENU_SETTINGS_MUSIC:
			case MENU_SETTINGS_SUBTITLES:
			case MENU_SETTINGS_ARTWORK:
			case MENU_SETTINGS_POINTER:
			case MENU_SETTINGS_LOOK:
			case MENU_SETTINGS_FOLDERS:
			case MENU_SETTINGS_ONLINEMEDIA:
			case MENU_SETTINGS_DVD:
				MenuSettingsSection(menuCurrent); // menu_settings.cpp (fix200)
				break;
			case MENU_SETTINGS_NETWORK:
				MenuSettingsNetwork();
				break;
			case MENU_SETTINGS_NETWORK_SMB:
				MenuSettingsNetworkSMB();
				break;
			case MENU_SETTINGS_NETWORK_FTP:
				MenuSettingsNetworkFTP();
				break;
			case MENU_PLAYER:
				MenuPlayer(); // menu_player.cpp
				break;
			default: // unrecognized menu
				MenuBrowse(MENU_BROWSE_ONLINEMEDIA);
				break;
		}

		// leaving settings area
		if(menuPrevious >= MENU_SETTINGS && menuCurrent < MENU_SETTINGS)
		{
			ResumeGui();
			if(WiiSettings.saveExit == 0)
				SaveSettings(NOTSILENT);
			SuspendGui();
		}

		usleep(THREAD_SLEEP);
	}

	// save first: if a thread below is slow to stop (network), the exit
	// watchdog may end the program before the save at the end ran
	if(ExitRequested)
	{
		SaveSettings(SILENT);
		ExitLog("menu: settings saved");
		// from here on nothing important is written: if closing the threads,
		// the network or the disks hangs (a USB device without enough power
		// stops answering: black screen after Home), the exit watchdog ends the
		// program after 6 s anyway, as for the power and reset buttons (fix319)
		ActivateExitThread();
	}

	if(ExitRequested) ExitLog("menu: stopping GUI threads");
	StopGuiThreads();
	if(ExitRequested) ExitLog("menu: GUI threads stopped");
	DisableRumble();
	mainWindow = NULL;
	nowPlaying->SetVisible(false);
	StopDeviceThread();
	if(ExitRequested) ExitLog("menu: device thread stopped");
	StopParseThread();
	if(ExitRequested) ExitLog("menu: parse thread stopped");

}

bool BufferingStatusSet()
{
	return statusText->IsVisible() || statusPopup->IsVisible();
}

// Show a popup over the video: title (NULL hides it) and optional message.
// Called from the MPlayer thread; the throbber spins on every call.
void ShowStatusPopup(const char *title, const char *msg)
{
	static float angle = 0;

	if(!title)
	{
		statusPopup->SetVisible(false);
		return;
	}

	statusPopupTitle->SetText(gettext(title));
	statusPopupMsg->SetText(msg ? gettext(msg) : ""); // a percentage is not in the catalogue: shown as it is
	angle += 15.0f;
	if(angle >= 360.0f) angle = 0;
	statusPopupThrobber->SetAngle(angle);
	statusPopup->SetVisible(true);
}

void SetBufferingStatus(int s)
{
	if(s == 0)
	{
		statusPopup->SetVisible(false);
		return;
	}

	char txt[16];
	snprintf(txt, sizeof(txt), "%d%%", s);
	ShowStatusPopup("Buffering", txt);
}

/****************************************************************************
 * MPlayer Menu
 ***************************************************************************/
void MPlayerMenu()
{
	guiShutdown = false;
	mainWindow = mplayerWindow;

	mainWindow->SetVisible(false);
	mainWindow->SetState(STATE_DISABLED);

	TrackPanelClose(); // a new video: the panel "Audio and subtitles" starts closed
	
	PrepareVideobar(); // menu_videobar.cpp: buttons for this file
	
	menuMode = 1; // switch to MPlayer GUI mode
	EnableRumble();

	SetVideobarPaused(false);
	unsigned barFile = PlayerFilesLoaded(); // the file the bar is prepared for

	while(Player_HasPlayerControl())
	{
		CheckSleepTimer();
		// half a second, looking at the star of the TV bar every 50 ms: its
		// panel is modal and runs here, in the menu thread (25/11)
		for(int t = 0; t < 10 && Player_HasPlayerControl(); t++)
		{
			usleep(50000);
			if(VideobarStarAsked())
			{
				SaveChannelPanel();
				VideobarStarSet(UserListsHaveAny(loadedFile));
			}
		}

		// the player went on to another file (next / previous episode, auto-play)
		// without leaving: the bar gets its title, buttons and layout again
		// (24/11: the title stayed the old one until going out and back)
		if(PlayerFilesLoaded() != barFile)
		{
			barFile = PlayerFilesLoaded();
			PrepareVideobar();
		}

		if(isInserted[DEVICE_DVD] && dvdLastUsed && Player_IsPaused() && 
			diff_sec(dvdLastUsed, gettime()) > 60)
		{
			DI_StopMotor();
			dvdLastUsed = 0;
			ISO9660_Unmount("dvd:");
		}
	}

	DisableRumble();
	mainWindow = NULL;
}

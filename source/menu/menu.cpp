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
#include "menu.h"
#include "menu_internal.h" // names shared with the other menu files
#include "menu_settings.h" // MenuSettings, MenuSettingsSection (fix200)
#include "wiimc.h"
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

// frequently used objects

GuiImageData *bg = NULL;
GuiImageData *navDivider = NULL;
GuiImageData *btnBottom = NULL;
GuiImageData *btnBottomOver = NULL;
GuiImageData *arrowRightSmall = NULL;
static GuiImageData *pointer[4] = { NULL, NULL, NULL, NULL };
static const u8 *pointerImg[4] = { NULL, NULL, NULL, NULL };
static const u8 *pointerGrabImg[4] = { NULL, NULL, NULL, NULL };
GuiImageData *throbber = NULL;
GuiImageData *progressLeft = NULL;
GuiImageData *progressMid = NULL;
GuiImageData *progressRight = NULL;
GuiImageData *progressEmpty = NULL;
static GuiImageData *progressShortEmpty = NULL;
GuiImageData *progressLongEmpty = NULL;
GuiImageData *progressLine = NULL;
GuiImageData *volumeTop = NULL;
GuiImageData *volumeMid = NULL;
GuiImageData *volumeBottom = NULL;
GuiImageData *volumeEmpty = NULL;
GuiImageData *volumeLine = NULL;
GuiImage *disabled = NULL;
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
// shared with the other menu files: who moves or hides them is listed in
// menu_internal.h
GuiButton *onlineBtn = NULL;
GuiButton *settingsBtn = NULL;

static GuiImage *videosBtnImg = NULL;
static GuiImage *videosBtnOnImg = NULL;
static GuiImage *musicBtnImg = NULL;
static GuiImage *musicBtnOnImg = NULL;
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
volatile bool closeVideoRequested = false;
volatile bool stopAudioRequested = false; // Home while music plays: stop it (handled in MenuBrowse)
u64 browseEnterTime = 0; // ignore Home right after leaving the video

// debug panel, top left of the video (settings.xml debug = 2..4)
#define DEBUG_LINES 5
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


GuiImageData *actionbarLeft = NULL;
GuiImageData *actionbarMid = NULL;
GuiImageData *actionbarRight = NULL;
GuiImageData *actionbarBackward = NULL;
GuiImageData *actionbarPause = NULL;
GuiImageData *actionbarPlay = NULL;
GuiImageData *actionbarForward = NULL;
GuiImageData *actionbarPrev = NULL;
GuiImageData *actionbarNext = NULL;
static GuiImageData *actionbarRotate = NULL;
GuiImageData *actionbarSingle = NULL;
GuiImageData *actionbarContinuous = NULL;
GuiImageData *actionbarShuffle = NULL;
GuiImageData *actionbarLoop = NULL;
GuiImageData *actionbarPlaylist = NULL;
static GuiImageData *actionbarClose = NULL;
GuiImageData *actionbarVolume = NULL;
GuiImageData *actionbarThrough = NULL;

GuiText *fileYear = NULL;
GuiText *fileInfo = NULL;

// the music bar is in menu_audiobar.cpp (shared names in menu_internal.h)
bool nowPlayingSet = false;

static GuiImage *navDividerImg = NULL;
GuiImage *bgImg = NULL;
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
static GuiTooltip *onlineBtnTip = NULL;
static GuiImage *onlineBtnOverImg = NULL;
static GuiImage *onlineBtnHighlightImg = NULL;
static GuiTooltip *settingsBtnTip = NULL;
static GuiImage *settingsBtnOverImg = NULL;
static GuiImage *settingsBtnHighlightImg = NULL;

int menuCurrent = -1;
int menuPrevious = MENU_BROWSE_ONLINEMEDIA;
static int menuUndo = MENU_BROWSE_ONLINEMEDIA;

// threads
static lwp_t guithread = LWP_THREAD_NULL;
lwp_t progressthread = LWP_THREAD_NULL;
lwp_t screensaverthread = LWP_THREAD_NULL;
lwp_t creditsthread = LWP_THREAD_NULL;
lwp_t thumbthread = LWP_THREAD_NULL;
static lwp_t watchdogthread = LWP_THREAD_NULL;
static lwp_t mainthread = LWP_THREAD_NULL;
static volatile u32 guiTurns = 0;
static u8 watchdogstack[GUITH_STACK] ATTRIBUTE_ALIGN (32);

int progressThreadHalt = 0;
int screensaverThreadHalt = 0;
int creditsThreadHalt = 0;
int thumbThreadHalt = 0;

static int guiHalt = 0;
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

	if(oldBtn == newBtn)
		return; // do nothing

	switch(oldBtn)
	{
		case MENU_BROWSE_VIDEOS:
			videosBtn->SetImage(videosBtnImg); break;
		case MENU_BROWSE_MUSIC:
			musicBtn->SetImage(musicBtnImg); break;
		case MENU_BROWSE_ONLINEMEDIA:
			onlineBtn->SetImage(onlineBtnImg); break;
		case MENU_SETTINGS:
			settingsBtn->SetImage(settingsBtnImg); break;
	}

	switch(newBtn)
	{
		case MENU_BROWSE_VIDEOS:
			videosBtn->SetImage(videosBtnOnImg); break;
		case MENU_BROWSE_MUSIC:
			musicBtn->SetImage(musicBtnOnImg); break;
		case MENU_BROWSE_ONLINEMEDIA:
			onlineBtn->SetImage(onlineBtnOnImg); break;
		case MENU_SETTINGS:
			settingsBtn->SetImage(settingsBtnOnImg); break;
	}
}

void SaveFolder()
{
	if(WiiSettings.lockFolders)
		return;

	switch(browser.menu)
	{
		case MENU_BROWSE_VIDEOS:
			strcpy(WiiSettings.videosFolder, browser.dir);
			break;
		case MENU_BROWSE_MUSIC:
			strcpy(WiiSettings.musicFolder, browser.dir);
			break;
		case MENU_BROWSE_ONLINEMEDIA:
			strcpy(WiiSettings.onlinemediaFolder, browser.dir);
			break;
	}
}

void ChangeMenuNoHistory(int menu)
{
	if(menu == menuCurrent)
		return;

	SaveFolder();
	UpdateMenuImages(menuCurrent, menu);
	menuCurrent = menu;
}

void ChangeMenu(int menu)
{
	if(menu == menuCurrent)
		return;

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
static int guiHolderCount = 0;

static void GuiHolderAdd(lwp_t t)
{
	u32 level;
	_CPU_ISR_Disable(level);
	bool found = false;
	for(int i = 0; i < guiHolderCount; i++)
		if(guiHolders[i] == t) { found = true; break; }
	if(!found && guiHolderCount < GUI_HOLDERS)
		guiHolders[guiHolderCount++] = t;
	_CPU_ISR_Restore(level);
}

// forgets t; returns how many threads are still changing the GUI
static int GuiHolderRemove(lwp_t t)
{
	u32 level;
	_CPU_ISR_Disable(level);
	for(int i = 0; i < guiHolderCount; i++)
	{
		if(guiHolders[i] == t)
		{
			guiHolders[i] = guiHolders[--guiHolderCount];
			break;
		}
	}
	int left = guiHolderCount;
	_CPU_ISR_Restore(level);
	return left;
}

void ResumeGui()
{
	int left = GuiHolderRemove(LWP_GetSelf());

	if(guithread == LWP_THREAD_NULL || guiShutdown)
		return;
	if(left > 0)
		return; // another thread is still changing elements: it restarts the GUI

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
	if(guithread == LWP_THREAD_NULL)
		return;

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
	GuiHolderRemove(LWP_GetSelf());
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

	mainWindow->Draw();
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
		HideVideoVolumeLevelBar();
		statusText->SetVisible(false);
		// SetVisible(true) above made every child visible, the popup too;
		// it must only show while MPlayer is actively updating it
		statusPopup->SetVisible(false);
		debugPanel->SetVisible(WiiSettings.debug >= 2 && WiiSettings.debug <= 4);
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
//static bool isLoadingFile = false;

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
	static u64 oneDownAt = 0;  // 1 (R) went down, not yet up: when
	static bool oneHoldDone = false; // the hold opened the player

	if(mainWindow->GetState() == STATE_DISABLED || menuCurrent == MENU_PLAYER)
	{
		oneDownAt = 0; // a press seen here is not ours (in the player 1 changes song)
		return;
	}

	int dir = 0;
	u32 oneW = WPAD_BUTTON_1 | WPAD_CLASSIC_BUTTON_FULL_R;
	if(userInput[0].wpad->btns_d & oneW || userInput[0].pad.btns_d & PAD_TRIGGER_R)
	{
		oneDownAt = gettime();
		oneHoldDone = false;
	}
	else if(oneDownAt && (userInput[0].wpad->btns_u & oneW || userInput[0].pad.btns_u & PAD_TRIGGER_R))
	{
		if(!oneHoldDone)
			dir = 1; // a short press: next area, as before
		oneDownAt = 0;
	}
	else if(oneDownAt && !oneHoldDone && diff_usec(oneDownAt, gettime()) >= ONE_HOLD_MS * 1000 &&
		MusicToOpen())
	{
		oneHoldDone = true;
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
	next = (next + dir + count) % count;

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

		if(guiHalt == 1)
			LWP_SuspendThread(guithread);

		if(guiHalt == 2)
			break;

		guiTurns++; // the watchdog checks that this keeps moving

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
		
		GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
		GX_SetColorUpdate(GX_TRUE);
		GX_DrawDone();
		if (flip_pending) {
			VIDEO_SetNextFramebuffer(xfb[whichfb]);
			VIDEO_Flush();
			whichfb ^= 1;
			flip_pending = false;
			VIDEO_WaitVSync();
		}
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

		AreaKeys(); // 1 / 2: next / previous area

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
		
		UpdatePads();
		mainWindow->Draw();
		DrawDimVeil();

		if (mainWindow->GetState() != STATE_DISABLED)
			mainWindow->DrawTooltip();

		if(userInput[0].wpad->ir.valid)
			Menu_DrawImg(userInput[0].wpad->ir.x-48, userInput[0].wpad->ir.y-48,
				96, 96, pointer[0]->GetImage(), userInput[0].wpad->ir.angle, 1, 1, 255, GX_TF_RGBA8);
		
		DoRumble(0);
		mainWindow->Update(&userInput[3]);
		mainWindow->Update(&userInput[2]);
		mainWindow->Update(&userInput[1]);
		mainWindow->Update(&userInput[0]);

		AreaKeys(); // 1 / 2: next / previous area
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
				
				GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
				GX_SetColorUpdate(GX_TRUE);
				GX_DrawDone();
				if (flip_pending) {
					VIDEO_SetNextFramebuffer(xfb[whichfb]);
					VIDEO_Flush();
					whichfb ^= 1;
					flip_pending = false;
					VIDEO_WaitVSync();
				}
				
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
			// Home closes what is playing first, then the app:
			// a video paused behind the browser -> close it; music playing ->
			// stop it; nothing left -> exit as before
			bool inBrowser = (menuCurrent == MENU_BROWSE_VIDEOS || menuCurrent == MENU_BROWSE_MUSIC ||
				menuCurrent == MENU_BROWSE_ONLINEMEDIA || menuCurrent == MENU_PLAYER);

			if(closeVideoRequested || stopAudioRequested)
				; // still being handled
			else if(inBrowser && VideoImgVisible())
			{
				if(diff_usec(browseEnterTime, gettime()) > 800000)
					closeVideoRequested = true;
			}
			else if(inBrowser && Player_IsPlaying() && Player_IsAudioOnly())
				stopAudioRequested = true;
			else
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
					GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
					GX_SetColorUpdate(GX_TRUE);
					GX_DrawDone();
					if (flip_pending) {
						VIDEO_SetNextFramebuffer(xfb[whichfb]);
						VIDEO_Flush();
						whichfb ^= 1;
						flip_pending = false;
						VIDEO_WaitVSync();
					}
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
}


/****************************************************************************
 * OnScreenKeyboard
 *
 * Opens an on-screen keyboard window, with the data entered being stored
 * into the specified variable.
 ***************************************************************************/
bool OnScreenKeyboard(char *var, u32 maxlen)
{
	int save = -1;

	GuiKeyboard keyboard(var, maxlen);

	GuiImageData btnOutline(button_png);
	GuiImageData btnOutlineOver(button_over_png);

	GuiText okBtnTxt("OK", 20, (GXColor){255, 255, 255, 255});
	GuiImage okBtnImg(&btnOutline);
	GuiImage okBtnImgOver(&btnOutlineOver);
	GuiButton okBtn(btnOutline.GetWidth(), btnOutline.GetHeight());

	okBtn.SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	okBtn.SetPosition(25, -25);

	okBtn.SetLabel(&okBtnTxt);
	okBtn.SetImage(&okBtnImg);
	okBtn.SetImageOver(&okBtnImgOver);
	okBtn.SetTrigger(trigA);
	okBtn.SetEffectGrow();

	GuiText cancelBtnTxt("Cancel", 20, (GXColor){255, 255, 255, 255});
	GuiImage cancelBtnImg(&btnOutline);
	GuiImage cancelBtnImgOver(&btnOutlineOver);
	GuiButton cancelBtn(btnOutline.GetWidth(), btnOutline.GetHeight());
	cancelBtn.SetAlignment(ALIGN_RIGHT, ALIGN_BOTTOM);
	cancelBtn.SetPosition(-25, -25);
	cancelBtn.SetLabel(&cancelBtnTxt);
	cancelBtn.SetImage(&cancelBtnImg);
	cancelBtn.SetImageOver(&cancelBtnImgOver);
	cancelBtn.SetTrigger(trigA);
	cancelBtn.SetEffectGrow();

	keyboard.Append(&okBtn);
	keyboard.Append(&cancelBtn);

	SuspendGui();
	mainWindow->SetState(STATE_DISABLED);
	mainWindow->Append(disabled);
	mainWindow->Append(&keyboard);
	ResumeGui();

	while(save == -1)
	{
		usleep(THREAD_SLEEP);

		if(okBtn.GetState() == STATE_CLICKED)
			save = 1;
		else if(cancelBtn.GetState() == STATE_CLICKED || userInput[0].pad.btns_d == PAD_BUTTON_B ||
				userInput[0].cpad.data.down & CTR_BUTTON_B ||
				userInput[0].wpad->btns_d & WPAD_CLASSIC_BUTTON_B) // Wii U Pro Controller
			save = 0;
	}

	if(save)
		snprintf(var, maxlen+1, "%s", keyboard.kbtextstr);

	SuspendGui();
	mainWindow->Remove(&keyboard);
	mainWindow->Remove(disabled);
	mainWindow->SetState(STATE_DEFAULT);
	ResumeGui();

	return save;
}

bool OnScreenKeypad(char *var, u32 maxlen, bool enableNegative)
{
	int save = -1;

	GuiKeypad keypad(var, maxlen);
	
	if(enableNegative)
		keypad.EnableNegative();

	GuiImageData btnOutline(button_png);
	GuiImageData btnOutlineOver(button_over_png);

	GuiText okBtnTxt("OK", 20, (GXColor){255, 255, 255, 255});
	GuiImage okBtnImg(&btnOutline);
	GuiImage okBtnImgOver(&btnOutlineOver);
	GuiButton okBtn(btnOutline.GetWidth(), btnOutline.GetHeight());

	okBtn.SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	okBtn.SetPosition(25, -25);

	okBtn.SetLabel(&okBtnTxt);
	okBtn.SetImage(&okBtnImg);
	okBtn.SetImageOver(&okBtnImgOver);
	okBtn.SetTrigger(trigA);
	okBtn.SetEffectGrow();

	GuiText cancelBtnTxt("Cancel", 20, (GXColor){255, 255, 255, 255});
	GuiImage cancelBtnImg(&btnOutline);
	GuiImage cancelBtnImgOver(&btnOutlineOver);
	GuiButton cancelBtn(btnOutline.GetWidth(), btnOutline.GetHeight());
	cancelBtn.SetAlignment(ALIGN_RIGHT, ALIGN_BOTTOM);
	cancelBtn.SetPosition(-25, -25);
	cancelBtn.SetLabel(&cancelBtnTxt);
	cancelBtn.SetImage(&cancelBtnImg);
	cancelBtn.SetImageOver(&cancelBtnImgOver);
	cancelBtn.SetTrigger(trigA);
	cancelBtn.SetEffectGrow();

	keypad.Append(&okBtn);
	keypad.Append(&cancelBtn);

	SuspendGui();
	mainWindow->SetState(STATE_DISABLED);
	mainWindow->Append(disabled);
	mainWindow->Append(&keypad);
	ResumeGui();

	while(save == -1)
	{
		usleep(THREAD_SLEEP);

		if(okBtn.GetState() == STATE_CLICKED)
			save = 1;
		else if(cancelBtn.GetState() == STATE_CLICKED)
			save = 0;
	}

	if(save)
		snprintf(var, maxlen+1, "%s", keypad.kptextstr);

	SuspendGui();
	mainWindow->Remove(&keypad);
	mainWindow->Remove(disabled);
	mainWindow->SetState(STATE_DEFAULT);
	ResumeGui();

	return save;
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
		debugLine[3]->SetText(WiiSettings.debug >= 3 ? cache : NULL);
		debugLine[4]->SetText(WiiSettings.debug >= 3 && net[0] ? net : NULL);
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
		if((!audiobarNowPlayingBtn->IsVisible() && WiiSettings.screensaverArt >= ART_FULL && !screensaverThreadHalt) ||
				menuCurrent == MENU_BROWSE_VIDEOS ||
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
				// no icy-name from the server: the name of the entry in the list
				if(station[0] == 0 && loadedFileDisplay[0] && !IsWebAddress(loadedFileDisplay))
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

// SetupGui(): images shared by the screens and bars (progress, volume, buttons, action bar)
static void SetupImages()
{
	// images
	throbber = new GuiImageData(throbber_png);
	progressLeft = new GuiImageData(progressbar_left_png);
	progressMid = new GuiImageData(progressbar_mid_png);
	progressRight = new GuiImageData(progressbar_right_png);
	progressEmpty = new GuiImageData(progressbar_empty_png);
	progressShortEmpty = new GuiImageData(progressbar_short_empty_png);
	progressLongEmpty = new GuiImageData(progressbar_long_empty_png);
	progressLine = new GuiImageData(progressbar_line_png);
	volumeTop = new GuiImageData(volume_top_png);
	volumeMid = new GuiImageData(volume_mid_png);
	volumeBottom = new GuiImageData(volume_bottom_png);
	volumeEmpty = new GuiImageData(volume_empty_png);
	volumeLine = new GuiImageData(volume_line_png);
	
	bg = new GuiImageData(bg_jpg, GX_TF_RGBA8);
	bg->SetImage(bg_jpg, bg_jpg_size);
	navDivider = new GuiImageData(nav_divider_png);
	btnBottom = new GuiImageData(button_bottom_png);
	btnBottomOver = new GuiImageData(button_bottom_over_png);
	arrowRightSmall = new GuiImageData(arrow_right_small_png);
	
	// When using 854x screenwidth, this becomes garbled.
	disabled = new GuiImage(768,screenheight,(GXColor){0, 0, 0, 100});
	if(screenwidth > 640)
		disabled->SetScaleX(1.112f);
	actionbarLeft = new GuiImageData(actionbar_left_png);	
	actionbarMid = new GuiImageData(actionbar_mid_png);
	actionbarRight = new GuiImageData(actionbar_right_png);
	actionbarBackward = new GuiImageData(actionbar_backward_png);
	actionbarPause = new GuiImageData(actionbar_pause_png);
	actionbarPlay = new GuiImageData(actionbar_play_png);
	actionbarForward = new GuiImageData(actionbar_forward_png);
	actionbarPrev = new GuiImageData(actionbar_prev_png);
	actionbarNext = new GuiImageData(actionbar_next_png);
	actionbarRotate = new  GuiImageData(actionbar_continuous_png);
	actionbarSingle = new GuiImageData(actionbar_single_png);
	actionbarContinuous = new GuiImageData(actionbar_continuous_png);
	actionbarShuffle = new GuiImageData(actionbar_shuffle_png);
	actionbarLoop = new GuiImageData(actionbar_loop_png);	
	actionbarClose = new GuiImageData(actionbar_close_png);
	actionbarPlaylist = new GuiImageData(actionbar_playlist_png);
	actionbarVolume = new GuiImageData(actionbar_volume_png);
	actionbarThrough = new GuiImageData(actionbar_through_png);
}

// SetupGui(): status text, diagnostics panel and status popup (shown over videos)
static void SetupStatusWindows()
{
	statusText = new GuiText(NULL, 24, (GXColor){255, 255, 255, 255});
	statusText->SetVisible(false);

	debugPanel = new GuiWindow(screenwidth - 60, 20 + DEBUG_LINES*20);
	debugPanel->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	debugPanel->SetPosition(30, 24);
	debugPanelBg = new GuiImage(screenwidth - 60, 20 + DEBUG_LINES*20, (GXColor){0, 0, 0, 170});
	debugPanel->Append(debugPanelBg);
	for(int i=0; i < DEBUG_LINES; i++)
	{
		debugLine[i] = new GuiText(NULL, 16, (GXColor){255, 255, 255, 255});
		debugLine[i]->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
		debugLine[i]->SetPosition(10, 10 + i*20);
		debugPanel->Append(debugLine[i]);
	}

	dialogBoxData = new GuiImageData(dialogue_box_png);
	statusPopupBox = new GuiImage(dialogBoxData);
	statusPopupBox->SetAlpha(220);
	statusPopupTitle = new GuiText(NULL, 28, (GXColor){255, 255, 255, 255});
	statusPopupTitle->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	statusPopupTitle->SetPosition(0, 18);
	statusPopupMsg = new GuiText(NULL, 20, (GXColor){255, 255, 255, 255});
	statusPopupMsg->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	statusPopupMsg->SetPosition(0, 80);
	statusPopupThrobber = new GuiImage(throbber);
	statusPopupThrobber->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	statusPopupThrobber->SetPosition(0, 40);
	statusPopup = new GuiWindow(556, 244);
	statusPopup->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	statusPopup->SetPosition(0, -10);
	statusPopup->Append(statusPopupBox);
	statusPopup->Append(statusPopupTitle);
	statusPopup->Append(statusPopupMsg);
	statusPopup->Append(statusPopupThrobber);
	statusPopup->SetVisible(false);
}

// SetupGui(): the menu window: video still, background, divider, theme and logo
static void SetupMenuWindow()
{
	// setup menu window
	menuWindow = new GuiWindow(screenwidth, screenheight);

	videoImg = new GuiImage();
	videoImg->SetImage(videoScreenshot, vmode->fbWidth, vmode->viHeight);
	videoImg->SetScaleX(screenwidth/(float)vmode->fbWidth);
	videoImg->SetVisible(false);
	menuWindow->Append(videoImg);

	bgImg = new GuiImage(bg);
	bgImg->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	if(screenwidth > 640)
		bgImg->SetScaleX(1.112f);
	bgImg->SetAlpha(200);
	
	navDividerImg = new GuiImage (navDivider);
	navDividerImg->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	if(screenwidth > 640)
		navDividerImg->SetScaleX(1.112f);
	navDividerImg->SetPosition(0, 85);

	menuWindow->Append(bgImg);
	menuWindow->Append(navDividerImg);

	logoBtnTip = new GuiTooltip ("Credits");
	logo = new GuiImageData (ThemeLogo());
	logoBtnImg = new GuiImage (logo);
	logoBtn = new GuiButton(logo->GetWidth(), logo->GetHeight());
	logoBtn->SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
	logoBtn->SetPosition(-47, 40);
//	logoBtnTip->SetPosition(-8, -28);
	logoBtn->SetImage(logoBtnImg);
	logoBtn->SetTrigger(trigA);
	logoBtn->SetSelectable(false);
//	logoBtn->SetTooltip(logoBtnTip);
	logoBtn->SetUpdateCallback(DisplayCredits);
	menuWindow->Append(logoBtn);
	ApplyTheme(); // background, buttons and logo of the theme (meta.xml for now: settings not loaded yet)
}

// SetupGui(): the area buttons on the top line and the title of what plays
// the area icons from the left (DVD only when enabled), a faint line, then
// the settings icon (fix203: on the left for good, user's choice; before it
// was on the right and the music player moved it). Called at startup and
// when "DVD Support" changes (DvdLeave, menu_settings_items.cpp)
static GuiImage *navSeparator = NULL;

void PlaceTopIcons()
{
	int x = 45; // Online Media primeiro: as areas de arquivos sairam
	onlineBtn->SetPosition(x, 30);
	navSeparator->SetPosition(x + 54, 34);
	settingsBtn->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	settingsBtn->SetPosition(x + 66, 30);
}

static void SetupTopLine()
{
	navHighlight = new GuiImageData (nav_highlight_png);
	videos = new GuiImageData (nav_videos_png);
	videosOver = new GuiImageData (nav_videos_over_png);
	videosOn = new GuiImageData (nav_videos_on_png);
	music = new GuiImageData (nav_music_png);
	musicOver = new GuiImageData (nav_music_over_png);
	musicOn = new GuiImageData (nav_music_on_png);
	dvd = new GuiImageData (nav_dvd_png);
	dvdOver = new GuiImageData (nav_dvd_over_png);
	dvdOn = new GuiImageData (nav_dvd_on_png);
	online = new GuiImageData (nav_onlinemedia_png);
	onlineOver = new GuiImageData (nav_onlinemedia_over_png);
	onlineOn = new GuiImageData (nav_onlinemedia_on_png);
	settings = new GuiImageData (nav_settings_png);
	settingsOver = new GuiImageData (nav_settings_over_png);
	settingsOn = new GuiImageData (nav_settings_on_png);

	videosBtnTip = new GuiTooltip ("Videos");
	videosBtnImg = new GuiImage(videos);
	videosBtnOnImg = new GuiImage(videosOn);
	videosBtnOverImg = new GuiImage (videosOver);
	videosBtnHighlightImg = new GuiImage (navHighlight);
	videosBtnHighlightImg->SetPosition(-20, 30);
	videosBtnHighlightImg->SetAlpha(128);
	videosBtn = new GuiButton(videosBtnImg->GetWidth(), videosBtnImg->GetHeight());
	videosBtn->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	videosBtn->SetPosition(45, 30);
	videosBtnTip->SetPosition(2, 0); //fixes misalignment in anamorphic mode
	videosBtn->SetTooltip(videosBtnTip);
	videosBtn->SetImage(videosBtnImg);
	videosBtn->SetImageOver(videosBtnOverImg);
	videosBtn->SetIconOver(videosBtnHighlightImg);
	videosBtn->SetTrigger(trigA);
	videosBtn->SetSelectable(false);
	videosBtn->SetEffectGrow();
	videosBtn->SetUpdateCallback(ChangeMenuVideos);

	musicBtnTip = new GuiTooltip ("Music");
	musicBtnImg = new GuiImage(music);
	musicBtnOnImg = new GuiImage(musicOn);
	musicBtnOverImg = new GuiImage (musicOver);
	musicBtnHighlightImg = new GuiImage (navHighlight);
	musicBtnHighlightImg->SetPosition(-20, 30);
	musicBtnHighlightImg->SetAlpha(128);
	musicBtn = new GuiButton(musicBtnImg->GetWidth(), musicBtnImg->GetHeight());
	musicBtn->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	musicBtn->SetPosition(100, 30);
	musicBtn->SetTooltip(musicBtnTip);
	musicBtn->SetImage(musicBtnImg);
	musicBtn->SetImageOver(musicBtnOverImg);
	musicBtn->SetIconOver(musicBtnHighlightImg);
	musicBtn->SetTrigger(trigA);
	musicBtn->SetSelectable(false);
	musicBtn->SetEffectGrow();
	musicBtn->SetUpdateCallback(ChangeMenuMusic);

	onlineBtnTip = new GuiTooltip ("Online Media");
	onlineBtnImg = new GuiImage(online);
	onlineBtnOnImg = new GuiImage(onlineOn);
	onlineBtnOverImg = new GuiImage (onlineOver);
	onlineBtnHighlightImg = new GuiImage (navHighlight);
	onlineBtnHighlightImg->SetPosition(-20, 30);
	onlineBtnHighlightImg->SetAlpha(128);
	onlineBtn = new GuiButton(onlineBtnImg->GetWidth(), onlineBtnImg->GetHeight());
	onlineBtn->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	onlineBtn->SetPosition(210, 30);
	onlineBtnTip->SetPosition(1, 0); //fixes misalignment in anamorphic mode
	if(screenwidth > 640)
		onlineBtnTip->SetPosition(4, 0); //same
	onlineBtn->SetTooltip(onlineBtnTip);
	onlineBtn->SetImage(onlineBtnImg);
	onlineBtn->SetImageOver(onlineBtnOverImg);
	onlineBtn->SetIconOver(onlineBtnHighlightImg);
	onlineBtn->SetTrigger(trigA);
	onlineBtn->SetSelectable(false);
	onlineBtn->SetEffectGrow();
	onlineBtn->SetUpdateCallback(ChangeMenuOnline);

	settingsBtnTip = new GuiTooltip ("Settings");
	settingsBtnImg = new GuiImage(settings);
	settingsBtnOnImg = new GuiImage(settingsOn);
	settingsBtnOverImg = new GuiImage (settingsOver);
	settingsBtnHighlightImg = new GuiImage (navHighlight);
	settingsBtnHighlightImg->SetPosition(-20, 30);
	settingsBtnHighlightImg->SetAlpha(128);
	settingsBtn = new GuiButton(settingsBtnImg->GetWidth(), settingsBtnImg->GetHeight());
	// placed by PlaceTopIcons(): after the areas, for good (fix203)
	settingsBtnTip->SetPosition(-17, 0); //fixes misalignment in anamorphic mode
	settingsBtn->SetImage(settingsBtnImg);
	settingsBtn->SetImageOver(settingsBtnOverImg);
	settingsBtn->SetIconOver(settingsBtnHighlightImg);
	settingsBtn->SetTooltip(settingsBtnTip);
	settingsBtn->SetTrigger(trigA);
	settingsBtn->SetSelectable(false);
	settingsBtn->SetEffectGrow();
	settingsBtn->SetUpdateCallback(ChangeMenuSettings);

	menuWindow->Append(onlineBtn);
	// a faint line between the areas and the settings icon (user's choices:
	// fix203 dark, almost invisible on the CRT; fix204 light and see-through;
	// 4x40: GuiImage colour blocks)
	navSeparator = new GuiImage(4, 40, (GXColor){255, 255, 255, 50});
	menuWindow->Append(navSeparator);
	menuWindow->Append(settingsBtn);
	PlaceTopIcons();

	nowPlaying = new GuiText(NULL, 18, (GXColor){255, 255, 255, 255});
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

	SetupTopLine();

	SetupMPlayerWindow();

	guiSetup = true;
}

static void GuiHolderNames(char *buf, int len); // below

// diagnostics: the GUI thread stopped for more than 5 s while the menu is
// on screen (black or frozen screen, rumble that never stops). Writes who
// is keeping it stopped to wiimc_error_log.txt, once per stop.
static void *WatchdogThread(void *arg)
{
	u32 lastTurns = guiTurns;
	int still = 0;
	bool logged = false;

	while(guiHalt != 2)
	{
		// a second in small steps: StopGuiThreads() now waits for this
		// thread (fix208), so it must notice guiHalt quickly
		for(int i = 0; i < 10 && guiHalt != 2; i++)
			usleep(100000);
		if(guiHalt == 2)
			break;
		if(guiShutdown || guiTurns != lastTurns)
		{
			lastTurns = guiTurns;
			still = 0;
			logged = false;
			continue;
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
	}
	return NULL;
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
	LWP_CreateThread (&guithread, GuiThread, NULL, guistack, GSTACK, 60);
	LWP_CreateThread (&progressthread, ProgressThread, NULL, progressstack, GUITH_STACK, 60);
	LWP_CreateThread (&screensaverthread, ScreensaverThread, NULL, screensaverstack, SCREENSAVER_STACK, 60);
	LWP_CreateThread (&creditsthread, CreditsThread, NULL, creditsstack, GUITH_STACK, 60);
	LWP_CreateThread (&watchdogthread, WatchdogThread, NULL, watchdogstack, GUITH_STACK, 50);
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
		LWP_JoinThread(progressthread, NULL);
		progressthread = LWP_THREAD_NULL;
	}

	screensaverThreadHalt = 2;

	if(screensaverthread != LWP_THREAD_NULL)
	{
		while(!LWP_ThreadIsSuspended(screensaverthread))
			usleep(THREAD_SLEEP);

		LWP_ResumeThread (screensaverthread);

		// wait for thread to finish
		LWP_JoinThread(screensaverthread, NULL);
		screensaverthread = LWP_THREAD_NULL;
	}

	creditsThreadHalt = 2;

	if(creditsthread != LWP_THREAD_NULL)
	{
		while(!LWP_ThreadIsSuspended(creditsthread))
			usleep(THREAD_SLEEP);

		LWP_ResumeThread (creditsthread);

		// wait for thread to finish
		LWP_JoinThread(creditsthread, NULL);
		creditsthread = LWP_THREAD_NULL;
	}

	guiHalt = 2;

	if(guithread != LWP_THREAD_NULL)
	{
		if(LWP_ThreadIsSuspended(guithread))
			LWP_ResumeThread (guithread);
		
		// wait for thread to finish
		LWP_JoinThread(guithread, NULL);
		guithread = LWP_THREAD_NULL;
	}

	// the watchdog too (fix208, crash video 17:58: DSI in __lwp_thread_close
	// with the stack pointer in watchdogstack). It was never waited for: when
	// the menu came back within a second (a TV channel that opened and
	// closed at once), StartGuiThreads() made a new watchdog on the same
	// stack while the old one was still asleep in it; both then ran on one
	// stack and the old one's exit crashed
	if(watchdogthread != LWP_THREAD_NULL)
	{
		LWP_JoinThread(watchdogthread, NULL);
		watchdogthread = LWP_THREAD_NULL;
	}
}

/****************************************************************************
 * Menu
 ***************************************************************************/

void WiiMenu()
{
	static bool firstboot = true;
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

	StartGuiThreads();
	EnableRumble();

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
	ApplyTheme(); // the theme chosen in the settings (fix245)

	if(menuCurrent == -1)
	{
		menuCurrent = WiiSettings.startArea;
		menuPrevious = WiiSettings.startArea;
		menuUndo = WiiSettings.startArea;
	}
	
	UpdateMenuImages(-1, menuCurrent);


	// Init MPlayer path and vars (only happens once)
	if(!InitMPlayer())
	{
		ExitRequested = true;
		return;
	}
	
	// Try to autoboot the file sent by the plugin
	if(firstboot)
	{
		firstboot = false;

		if(loadedFile[0] != 0)
		{
			guiShutdown = true;
			sleep(2); // USB mount delay

			LoadNewFile();

			SuspendParseThread();
			SuspendGui();
		}
		VIDEO_SetBlack(FALSE);
	}
	
	usleep(500);
	ResumeGui();

	ResumeDeviceThread();
	ResumeParseThread();

	usleep(500);

	static bool checkIOS = true;

	if(checkIOS)
	{
		u32 ios = IOS_GetVersion();

		if(!SupportedIOS(ios))
			ErrorPrompt("The current IOS is unsupported. Functionality and/or stability may be adversely affected.");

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
			case MENU_SETTINGS:
				MenuSettings();
				break;
			case MENU_SETTINGS_GLOBAL:
			case MENU_SETTINGS_SCREEN:
			case MENU_SETTINGS_VIDEOS:
			case MENU_SETTINGS_MUSIC:
			case MENU_SETTINGS_SUBTITLES:
			case MENU_SETTINGS_ARTWORK:
			case MENU_SETTINGS_ONLINEMEDIA:
				MenuSettingsSection(menuCurrent); // menu_settings.cpp (fix200)
				break;
			case MENU_PLAYER:
				MenuPlayer(); // menu_player.cpp
				break;
			default: // unrecognized menu
				ChangeMenuNoHistory(MENU_BROWSE_ONLINEMEDIA);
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
	statusPopupMsg->SetText(msg ? msg : "");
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

	HideVideoVolumeLevelBar();
	
	PrepareVideobar(); // menu_videobar.cpp: buttons for this file
	
	menuMode = 1; // switch to MPlayer GUI mode
	EnableRumble();

	SetVideobarPaused(false);

	while(Player_HasPlayerControl())
	{
		CheckSleepTimer();
		usleep(500000);

	}

	DisableRumble();
	mainWindow = NULL;
}

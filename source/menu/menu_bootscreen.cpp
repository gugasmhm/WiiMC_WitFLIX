/****************************************************************************
 * WiiMC+ menu_bootscreen.cpp
 * The start-up screen (menu_bootscreen.h, bozza cal-Avvio)
 ***************************************************************************/

#include <gccore.h>
#include <stdio.h>
#include <unistd.h>
#include <wiiuse/wpad.h>
#include <ogc/lwp_watchdog.h>

#include "libwiigui/gui.h"
#include "look/look.h"
#include "menu.h"
#include "menu_bootscreen.h"
#include "menu_internal.h" // mainWindow, SuspendGui, ResumeGui
#include "video.h"
#include "input.h"
#include "utils/gettext.h"
#include "look_logo_wii_png.h"
#include "look_logo_mcplus_png.h"

extern "C" lwp_t GuiThreadId(); // menu.cpp

// the GUI thread was started a moment ago (less than 100 ms)
static u64 guiSeenAt = 0;
static bool GuiJustMade()
{
	if(guiSeenAt == 0)
		guiSeenAt = gettime();
	return diff_msec(guiSeenAt, gettime()) < 100;
}
extern int screenwidth, screenheight;

#define BOOT_HOLD_MS 2000 // B can be held this long (always: a theme or the 576p that leave the screen black)
#define BAR_W 240
#define BAR_H 6
#define LOGO_Y 200        // the middle of the logo (the drafts; the channel's logo in the same place)

static const GXColor WHITE = {255, 255, 255, 255};
static const GXColor GREY = {0xbb, 0xbb, 0xbb, 255};
static const GXColor TRACK = {0x33, 0x33, 0x33, 255};

static GuiWindow *win = NULL;
static GuiWindow *savedMain = NULL; // the menu's window, given back at the end
static LookBox *black = NULL;
static GuiImageData *wiiData = NULL, *restData = NULL;
static GuiImage *wiiImg = NULL, *restImg = NULL;
static LookBox *track = NULL, *barFill = NULL;
static GuiText *themeTxt = NULL, *hint1 = NULL, *hint2 = NULL;
static u64 startedAt = 0;
static float shown = 0;

// The screen is mainWindow while the start goes on: the GUI thread draws it
// whenever it runs (ApplyTheme and the loading of the settings let it run
// for a moment: it drew the menu over this screen, the first test). While
// it is stopped this thread draws the frames itself; only this thread
// starts and stops it now, so the two never draw at once
static bool GuiStopped()
{
	lwp_t gui = GuiThreadId();
	if(gui == LWP_THREAD_NULL)
		return true;
	// just made, it stops before its first frame: a moment to get there
	for(int i = 0; i < 20 && !LWP_ThreadIsSuspended(gui) && GuiJustMade(); i++)
		usleep(1000);
	return LWP_ThreadIsSuspended(gui);
}

static void Draw()
{
	if(!win)
		return;
	int w = (int)(BAR_W * shown);
	barFill->SetSize(w < BAR_H ? BAR_H : w, BAR_H);
	barFill->SetVisible(shown > 0.01f);
	if(!GuiStopped())
		return; // the GUI thread draws it
	win->Draw();
	Menu_Render();
}

void BootScreenStart()
{
	if(win)
		return;
	startedAt = gettime();
	shown = 0;
	win = new GuiWindow(screenwidth, screenheight);
	// black past the edges of the menu's area (a calibrated area is smaller than the picture)
	black = new LookBox(screenwidth * 3, screenheight * 3, (GXColor){0, 0, 0, 255}, 0);
	black->SetPosition(-screenwidth, -screenheight);
	win->Append(black);

	// the built-in logo in its two parts, WII white: the same on every theme
	wiiData = new GuiImageData(look_logo_wii_png);
	restData = new GuiImageData(look_logo_mcplus_png);
	wiiImg = new GuiImage(wiiData);
	restImg = new GuiImage(restData);
	int lx = screenwidth / 2 - wiiData->GetWidth() / 2, ly = LOGO_Y - wiiData->GetHeight() / 2;
	wiiImg->SetPosition(lx, ly);
	restImg->SetPosition(lx, ly);
	win->Append(wiiImg);
	win->Append(restImg);

	int bx = screenwidth / 2 - BAR_W / 2, by = LOGO_Y + 50;
	track = new LookBox(BAR_W, BAR_H, TRACK, BAR_H / 2);
	track->SetPosition(bx, by);
	barFill = new LookBox(BAR_H, BAR_H, WHITE, BAR_H / 2);
	barFill->SetPosition(bx, by);
	barFill->SetVisible(false);
	win->Append(track);
	win->Append(barFill);

	themeTxt = new GuiText(NULL, 18, GREY);
	themeTxt->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	themeTxt->SetPosition(0, LOGO_Y + 78);
	win->Append(themeTxt);

	// user 28/11: B puts back the default theme and the usual picture (no 576p)
	hint1 = new GuiText(gettext("FREE. DO NOT PAY, DO NOT RENT."), 22, (GXColor){0xe8, 0xb8, 0x30, 0xff});
	hint1->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	hint1->SetPosition(0, 384);
	hint2 = new GuiText(NULL, 18, WHITE); // WitFLIX: no hint; holding B still puts back the picture
	hint2->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	hint2->SetPosition(0, 402);
	win->Append(hint1);
	win->Append(hint2);

	savedMain = mainWindow;
	mainWindow = win;
	Draw();
	VIDEO_SetBlack(FALSE); // black since InitVideo: the start-up screen is the first picture
	printf("boot: the start-up screen is shown\n");
}

void BootScreenProgress(float done)
{
	if(done < 0) done = 0;
	if(done > 1) done = 1;
	shown = done;
	Draw();
}

void BootScreenTheme(const char *name)
{
	if(!win || !name)
		return;
	char t[96];
	snprintf(t, sizeof(t), "%s: %s", gettext("Theme"), name);
	themeTxt->SetText(t);
	Draw();
}

static bool BHeld()
{
	if(GuiStopped())
		UpdatePads(); // else the GUI thread reads them
	return (userInput[0].wpad && (userInput[0].wpad->btns_h & (WPAD_BUTTON_B | WPAD_CLASSIC_BUTTON_B))) ||
		(userInput[0].pad.btns_h & PAD_BUTTON_B);
}

bool BootScreenWantsBase()
{
	if(!win)
		return false;
	float from = shown, to = shown + (1 - shown) * 0.5f;
	while(diff_msec(startedAt, gettime()) < BOOT_HOLD_MS)
	{
		if(BHeld())
		{
			printf("boot: B held, the default theme and picture\n");
			return true;
		}
		float k = diff_msec(startedAt, gettime()) / (float)BOOT_HOLD_MS;
		shown = from + (to - from) * k;
		Draw();
		usleep(16000);
	}
	if(BHeld())
	{
		printf("boot: B held, the default theme and picture\n");
		return true;
	}
	return false;
}

void BootScreenEnd()
{
	if(!win)
		return;
	shown = 1;
	Draw();
	SuspendGui();
	mainWindow = savedMain;
	// the language of the settings came while this screen was mainWindow:
	// the menu's texts were not translated again then (menu_fonts.cpp, ResetText)
	if(mainWindow)
		mainWindow->ResetText();
	ResumeGui();
	delete win; win = NULL;
	delete black; black = NULL;
	delete wiiImg; delete restImg; wiiImg = restImg = NULL;
	delete wiiData; delete restData; wiiData = restData = NULL;
	delete track; delete barFill; track = barFill = NULL;
	delete themeTxt; delete hint1; delete hint2; themeTxt = hint1 = hint2 = NULL;
	printf("boot: the start-up screen is over after %u ms\n", (unsigned)diff_msec(startedAt, gettime()));
}

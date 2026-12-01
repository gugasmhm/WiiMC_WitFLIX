/****************************************************************************
 * WiiMC
 * Tantric 2009-2012
 *
 * menu_credits.cpp
 * Split from menu.cpp: the credits window and its thread
 ***************************************************************************/

#include <gccore.h>
#include <ogcsys.h>
#include <stdio.h>
#include <unistd.h>
#include <string.h>

#include "libwiigui/gui.h"
#include "menu.h"
#include "look/look.h" // new look (docs/LOOK.md)
#include "look/look_logo.h"
#include "menu_internal.h"
#include "wiimc.h"
#include "utils/gettext.h"

extern bool isDynamic;
extern char curTheme[];

static char name[] = "Diego A."; // a credit line (was a global in menu.cpp, used only here)

// the drafts (sec-Crediti-A): the written logo with the version, then one
// row per role (the role on the left in the accent colour, the names on the
// right), the lines about the program under them
#define CR_X     LOOK_MARGIN
#define CR_W     (screenwidth - 2 * LOOK_MARGIN)
#define CR_NAMES 186 // the names, from the row's left side

static void CreditsWindow()
{
	GuiWindow *oldWindow = mainWindow;
	GuiWindow creditsWindow(screenwidth, screenheight);

	creditsWindow.Append(bgImg);
	creditsWindow.Append(bgPic); // the theme's picture, if any

	const int maxTexts = 32, maxBoxes = 8;
	GuiText *txt[maxTexts];
	LookBox *box[maxBoxes];
	int nt = 0, nb = 0;

	// the logo as on the bar (one picture, look_logo.h), as big as a text of
	// 30 px; the version in a pill, the IOS
	int x = CR_X;
	LookLogo logo(30);
	logo.SetPosition(x, 44 - logo.Height() / 2);
	creditsWindow.Append(&logo);
	x += logo.Width();
	x += 14;
	txt[nt] = new GuiText(APPVERSION, 15, look.text);
	int pw = txt[nt]->GetTextWidth() + 24;
	box[nb] = new LookBox(pw, 26, look.track, 13);
	box[nb]->SetPosition(x, 31);
	creditsWindow.Append(box[nb]); nb++;
	txt[nt]->SetAlignment(ALIGN_LEFT, ALIGN_MIDDLE);
	txt[nt]->SetPosition(x + 12, 44 - screenheight / 2); nt++;
	x += pw + 12;
	char iosVersion[30];
	snprintf(iosVersion, sizeof(iosVersion), "IOS %d", IOS_GetVersion());
	txt[nt] = new GuiText(iosVersion, 15, look.text2);
	txt[nt]->SetAlignment(ALIGN_LEFT, ALIGN_MIDDLE);
	txt[nt]->SetPosition(x, 44 - screenheight / 2); nt++;

	// the roles: the names one per line
	struct { const char *role; const char *names[4]; } credits[] = {
		{ "Programming",  { name, "Tantric \xc2\xb7 rodries", "Extrems \xc2\xb7 FFmpeg", "Passha64" } },
		{ "Original artwork", { "Sam Mularczyk", NULL, NULL, NULL } },
		{ "Original logo", { "Psyche & drmr", NULL, NULL, NULL } },
		{ "SMB2/3",       { "libsmb2 (Ronnie Sahlberg)", NULL, NULL, NULL } },
	};
	int y = 70; // (was 76: room for the dedication)
	for(int r = 0; r < 4; r++)
	{
		int lines = 0;
		while(lines < 4 && credits[r].names[lines]) lines++;
		int h = lines * 25 + 13;
		box[nb] = new LookBox(CR_W, h, (r % 2) ? look.rowAlt : look.row, 10);
		box[nb]->SetPosition(CR_X, y);
		creditsWindow.Append(box[nb]); nb++;
		txt[nt] = new GuiText(credits[r].role, 17, look.accent);
		txt[nt]->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
		txt[nt]->SetPosition(CR_X + 16, y + 8); nt++;
		for(int l = 0; l < lines; l++)
		{
			txt[nt] = new GuiText(credits[r].names[l], 19, look.text);
			txt[nt]->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
			txt[nt]->SetPosition(CR_X + CR_NAMES, y + 6 + l * 25); nt++;
		}
		y += h + 3;
	}

	// about the program, small and lighter, in the middle
	char creditLine[200];
	snprintf(creditLine, sizeof(creditLine), gettext("WitFLIX %s, based on WiiMC+ by Passha64."), APPVERSION);
	const char *foot[3] = { "Based on WiiMC 3.1.0", creditLine, "Free software under the GNU GPL v3 (libsmb2: LGPL 2.1)." };
	y += 8; // (was 14: room for the dedication under them)
	for(int k = 0; k < 3; k++)
	{
		txt[nt] = new GuiText(foot[k], 14, look.text2);
		txt[nt]->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
		txt[nt]->SetPosition(0, y);
		txt[nt]->SetMaxWidth(CR_W);
		nt++; y += 18;
	}

	// the author's dedication (user 28/11), as written: not translated
	const char *ded[2] = { "Dedicato al mio dolce cioccolatino:", "senza di te questo software sarebbe amaro." };
	for(int k = 0; k < 2; k++)
	{
		txt[nt] = new GuiText(ded[k], 15, look.accent);
		txt[nt]->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
		txt[nt]->SetPosition(0, y + 6 + k * 18);
		txt[nt]->SetMaxWidth(CR_W);
		nt++;
	}

	for(int k = 0; k < nt; k++)
		creditsWindow.Append(txt[k]);

	LookBackBar backBtn("Go back"); // drawn, new look (docs/LOOK.md)
	backBtn.SetTrigger(trigA);
	backBtn.SetTrigger(trigB);

	creditsWindow.Append(&backBtn);

	SuspendGui();
	mainWindow = &creditsWindow;
	ResumeGui();

	while(creditsThreadHalt == 0)
	{
		usleep(THREAD_SLEEP);
		SIM_FRAME();

		if(backBtn.GetState() == STATE_CLICKED)
			break;
	}

	SuspendGui();
	mainWindow = oldWindow;
	ResumeGui();

	if(isDynamic) {
		ApplyTheme(); // theme=dynamic: another theme
	}

	for(int k = 0; k < nt; k++)
		delete txt[k];
	for(int k = 0; k < nb; k++)
		delete box[k];

/*	FILE* fp = fopen("sd1:/REGS_VI.bin", "wb");
	fwrite((void*)0xCC002000, 1, 0x40, fp);
	fclose(fp); */
}

#ifdef WIIMC_SIM
void SimCreditsWindow() { CreditsWindow(); } // tools/sim: the screen "crediti"
#else
void *CreditsThread(void *arg)
{
	while(1)
	{
		LWP_SuspendThread (creditsthread);

		if(creditsThreadHalt == 2)
			break;

		CreditsWindow();
		usleep(THREAD_SLEEP);
	}
	return NULL;
}

static void ResumeCreditsThread()
{
	if(creditsthread == LWP_THREAD_NULL || guiShutdown)
		return;

	creditsThreadHalt = 0;
	LWP_ResumeThread(creditsthread);
}

void DisplayCredits(void *ptr)
{
	if(logoBtn->GetState() != STATE_CLICKED)
		return;

	logoBtn->ResetState();
	ResumeCreditsThread();
}
#endif

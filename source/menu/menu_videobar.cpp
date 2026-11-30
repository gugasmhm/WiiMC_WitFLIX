/****************************************************************************
 * WiiMC
 * menu_videobar.cpp - the bar shown over a video: progress, time, volume,
 * skip back/forward, pause, previous/next video of the folder.
 * Split out of menu.cpp: the code is unchanged.
 *
 * LINKS: the bar lives in mplayerWindow (menu.cpp, SetupGui) and is drawn
 * only while MPlayerMenu() shows the menu over a video. MPlayerMenu() calls
 * PrepareVideobar() for every file and SetVideobarPaused() when the pause
 * state changes. input.cpp shows/hides the volume level with +/-
 * (ShowVideoVolumeLevelBar, menu.h). The debug panel it fills each frame
 * belongs to menu.cpp (UpdateDebugPanel).
 ***************************************************************************/
#include <gccore.h>
#include <ogcsys.h>
#include <stdio.h>
#include <string.h>
#include <wiiuse/wpad.h>
#include <ogc/lwp_watchdog.h> // gettime (fix287)

#include "libwiigui/gui.h"
#include "menu.h"
#include "menu_internal.h"
#include "wiimc.h"
#include "player.h"
#include "settings.h"
#include "fileop.h"
#include "input.h"
#include "mplayer/input/input.h" // MP_CMD_* (WitFLIX)
#include "filebrowser.h"

extern unsigned guiDelay;

GuiWindow *videobar = NULL;

static GuiImage *videobarLeftImg = NULL;
static GuiImage *videobarMidImg = NULL;
static GuiImage *videobarRightImg = NULL;
static GuiImage *videobarProgressImg = NULL;
static GuiImage *videobarProgressLeftImg = NULL;
static GuiImage *videobarProgressMidImg = NULL;
static GuiImage *videobarProgressLineImg = NULL;
static GuiImage *videobarProgressRightImg = NULL;
static GuiImage *videobarVolumeImg = NULL;
static GuiImage *videobarVolumeLevelImg = NULL;
static GuiImage *videobarVolumeLevelTopImg = NULL;
static GuiImage *videobarVolumeLevelMidImg = NULL;
static GuiImage *videobarVolumeLevelLineImg = NULL;
static GuiImage *videobarVolumeLevelBottomImg = NULL;
static GuiImage *videobarBackwardImg = NULL;
static GuiImage *videobarPauseImg = NULL;
static GuiImage *videobarForwardImg = NULL;
static GuiImage *videobarPrevImg = NULL;
static GuiImage *videobarNextImg = NULL;

static GuiTooltip *videobarVolumeTip = NULL;
static GuiTooltip *videobarBackwardTip = NULL;
static GuiTooltip *videobarPauseTip = NULL;
static GuiTooltip *videobarForwardTip = NULL;
static GuiTooltip *videobarPrevTip = NULL;
static GuiTooltip *videobarNextTip = NULL;

static GuiButton *videobarProgressBtn = NULL;
static GuiButton *videobarVolumeBtn = NULL;
static GuiButton *videobarVolumeLevelBtn = NULL;
static GuiButton *videobarBackwardBtn = NULL;
static GuiButton *videobarPauseBtn = NULL;
static GuiButton *videobarForwardBtn = NULL;
static GuiButton *videobarPrevBtn = NULL;
static GuiButton *videobarNextBtn = NULL;

// WitFLIX: audio and subtitle track
static GuiButton *videobarAudioBtn = NULL;
static GuiButton *videobarSubBtn = NULL;
static GuiText *videobarAudioTxt = NULL;
static GuiText *videobarSubTxt = NULL;
static GuiTooltip *videobarAudioTip = NULL;
static GuiTooltip *videobarSubTip = NULL;

static GuiText *videobarTime = NULL;
static GuiText *videobarDropped = NULL;
static GuiText *videobarMemory = NULL;
static GuiText *videobarFPS = NULL;

// ---------------------------------------------------------------------------
// what the buttons do (update callbacks, run by the GUI thread)
// ---------------------------------------------------------------------------

static void VideoProgressCallback(void *ptr)
{
	GuiButton *b = (GuiButton *)ptr;

	double total = Player_GetDuration();
	double done = Player_GetPosition();
	double preview = seekPreview; // an arrow held: where the video will go (fix178)
	if(preview >= 0)
		done = preview;
	double percent = 0;
	double percent_2 = 0; // This fixes the seekbar delay when tiled rendering.
	
	if(total > 0)
		percent = done/total;
	
	if(b->GetState() == STATE_CLICKED)
	{
		if(b->GetStateChan() >= 0)
		{
			guiDelay = 4;
			percent_2 = (userInput[b->GetStateChan()].wpad->ir.x - b->GetLeft())/560.0;
			if(percent_2 > 1.0) percent_2 = 1.0;
			else if(percent_2 < 0) percent_2 = 0;
			done = total*percent_2;
			ShutoffRumble();
			Player_SeekTo((int)done);
		}
		b->ResetState();
	}
	
	if(percent <= 0.02)
	{
		videobarProgressLeftImg->SetVisible(false);
		videobarProgressMidImg->SetTile(0);
		videobarProgressLineImg->SetVisible(false);
		videobarProgressRightImg->SetVisible(false);
	}
	else if(percent >= 0.99)
	{
		videobarProgressLeftImg->SetVisible(true);
		videobarProgressMidImg->SetTile(136);
		videobarProgressLineImg->SetVisible(false);
		videobarProgressRightImg->SetVisible(true);
	}
	else
	{
		int tile = 136*percent;
		videobarProgressLeftImg->SetVisible(true);
		videobarProgressMidImg->SetTile(tile);
		videobarProgressLineImg->SetPosition(8 + tile*4, 60);
		videobarProgressLineImg->SetVisible(true);
		videobarProgressRightImg->SetVisible(false);
	}
	char time[50] = { 0 };
	char frames[32] = { 0 };
	char mem[128] = { 0 };
	char fps[32] = { 0 };
	if(preview >= 0 && total > 0)
	{
		int p = (int)preview, l = (int)total;
		snprintf(time, sizeof(time), "%02d:%02d:%02d / %02d:%02d:%02d",
			p/3600, (p/60)%60, p%60, l/3600, (l/60)%60, l%60);
	}
	else
		Player_GetTimeDisplay(time);
	Player_GetDroppedFrames(frames);
	Player_GetMemory(mem);
	Player_GetFPS(fps);

	if(time[0] == 0)
		videobarTime->SetText(NULL);
	else
		videobarTime->SetText(time);

	// debug data goes to its own panel (menu.cpp)
	UpdateDebugPanel(frames, fps, mem);
}

static void VideoVolumeLevelCallback(void *ptr)
{
	GuiButton *b = (GuiButton *)ptr;

	if(PressedOutside(b, videobarVolumeBtn)) // a click elsewhere closes it (fix260)
	{
		HideVideoVolumeLevelBar();
		return;
	}

	if(b->GetState() == STATE_CLICKED)
	{
		if(b->GetStateChan() >= 0)
		{
			WiiSettings.volume = 100 - 100*((userInput[b->GetStateChan()].wpad->ir.y-5 - b->GetTop())/140.0);

			if(WiiSettings.volume > 94)
				WiiSettings.volume = 100;
			else if(WiiSettings.volume < 8)
				WiiSettings.volume = 0;

			Player_SetVolume(WiiSettings.volume);
		}
		b->ResetState();
	}

	float percent = WiiSettings.volume/100.0;
	int tile = 32*percent;

	// fix265: the bar follows every step; before it looked full from 95
	// and empty below 5, so "-" from the top seemed to do nothing
	if(WiiSettings.volume <= 0)
	{
		videobarVolumeLevelBottomImg->SetVisible(false);
		videobarVolumeLevelLineImg->SetVisible(false);
		videobarVolumeLevelTopImg->SetVisible(false);
	}
	else if(WiiSettings.volume >= 100)
	{
		videobarVolumeLevelBottomImg->SetVisible(true);
		videobarVolumeLevelLineImg->SetVisible(false);
		videobarVolumeLevelTopImg->SetVisible(true);
		tile = 32;
	}
	else
	{
		videobarVolumeLevelBottomImg->SetVisible(true);
		videobarVolumeLevelLineImg->SetPosition(20, -90-tile*4);
		videobarVolumeLevelLineImg->SetVisible(true);
		videobarVolumeLevelTopImg->SetVisible(false);
	}
	videobarVolumeLevelMidImg->SetTileVertical(tile);
	videobarVolumeLevelMidImg->SetPosition(20, -90-tile*4);
}

bool VideoVolumeLevelBarVisible()
{
	return videobarVolumeLevelBtn->IsVisible();
}

void ShowVideoVolumeLevelBar()
{
	videobarVolumeLevelBtn->SetVisible(true);
	videobarVolumeLevelBtn->SetState(STATE_DEFAULT);
}

void HideVideoVolumeLevelBar()
{
	videobarVolumeLevelBtn->SetVisible(false);
	videobarVolumeLevelBtn->SetState(STATE_DISABLED);
	videobarVolumeLevelTopImg->SetVisible(false);
	videobarVolumeLevelMidImg->SetTileVertical(0);
	videobarVolumeLevelLineImg->SetVisible(false);
	videobarVolumeLevelBottomImg->SetVisible(false);
}

static void VideoVolumeCallback(void *ptr)
{
	GuiButton *b = (GuiButton *)ptr;
	if(b->GetState() == STATE_CLICKED)
	{
		b->ResetState();

		// show/hide volume level bar
		if(videobarVolumeLevelBtn->IsVisible())
			HideVideoVolumeLevelBar();
		else
			ShowVideoVolumeLevelBar();
	}
}

// Previous/next playable file of the folder (in the order chosen with Sort),
// starting from the video being played. NULL if there is none.
// Call with the browser lock held, and use the entry before releasing it.
static BROWSERENTRY *FindAdjacentVideo(int dir)
{
	char path[MAXPATHLEN];
	char ext[7];
	BROWSERENTRY *cur = NULL;

	for(BROWSERENTRY *i = browser.first; i; i = i->next)
	{
		if(i->type != TYPE_FILE || !i->file)
			continue;
		GetFullPath(i, path);
		if(strcmp(path, loadedFile) == 0) { cur = i; break; }
	}
	if(!cur)
		return NULL;

	for(BROWSERENTRY *i = (dir > 0) ? cur->next : cur->prior; i; i = (dir > 0) ? i->next : i->prior)
	{
		if(i->type != TYPE_FILE || !i->file)
			continue;
		if(menuCurrent == MENU_BROWSE_ONLINEMEDIA)
			return i; // web links often have no extension (e.g. "...?v=id")
		GetExt(i->file, ext);
		if(IsAllowedExt(ext)) // skip playlists, subtitles, other files
			return i;
	}
	return NULL;
}

// Runs in the MPlayer thread (the video bar is drawn by DrawMPlayerGui),
// while the folder list may still be filled by the parse thread.
// Used by the previous/next buttons of the bar and by the 1 / 2 keys during
// a video (MPlayerInput, input.cpp; fix177).
void PlayAdjacentVideo(int dir)
{
	char path[MAXPATHLEN];
	char display[128];

	BrowserLock();
	BROWSERENTRY *e = FindAdjacentVideo(dir);

	if(!e)
	{
		BrowserUnlock();
		return; // first/last video of the folder: nothing to do
	}
	GetFullPath(e, path);
	GetDisplay(e, display, sizeof(display));
	browser.selIndex = e; // highlighted in the list when we come back
	BrowserUnlock();

	PlayVideoNext(path, display);
}

// previous / next look disabled (half transparent, no click) at the first /
// last video of the folder (fix287: they stayed active and did nothing).
// The folder list may still be filling (parse thread): checked again every
// half second. MPlayer thread, from the update of the Pause button (a
// disabled button gets no update of its own)
static u64 prevNextChecked = 0; // 0: check now (new file, PrepareVideobar)

static void SetButtonUsable(GuiButton *b, bool usable)
{
	if(usable && b->GetState() == STATE_DISABLED)
	{
		b->SetState(STATE_DEFAULT);
		b->SetAlpha(255);
	}
	else if(!usable && b->GetState() != STATE_DISABLED)
	{
		b->SetState(STATE_DISABLED);
		b->SetAlpha(128);
	}
}

static void UpdatePrevNextButtons()
{
	u64 now = gettime();
	if(prevNextChecked && ticks_to_millisecs(now - prevNextChecked) < 500)
		return;
	prevNextChecked = now;

	BrowserLock();
	bool prev = FindAdjacentVideo(-1) != NULL;
	bool next = FindAdjacentVideo(1) != NULL;
	BrowserUnlock();
	SetButtonUsable(videobarPrevBtn, prev);
	SetButtonUsable(videobarNextBtn, next);
}

static void VideoPrevCallback(void *ptr)
{
	GuiButton *b = (GuiButton *)ptr;
	if(b->GetState() == STATE_CLICKED)
	{
		b->ResetState();
		ShutoffRumble();
		PlayAdjacentVideo(-1);
	}
}

static void VideoNextCallback(void *ptr)
{
	GuiButton *b = (GuiButton *)ptr;
	if(b->GetState() == STATE_CLICKED)
	{
		b->ResetState();
		ShutoffRumble();
		PlayAdjacentVideo(1);
	}
}

static void VideoBackwardCallback(void *ptr)
{
	GuiButton *b = (GuiButton *)ptr;
	if(b->GetState() == STATE_CLICKED)
	{
		b->ResetState();
		ShutoffRumble();
		Player_Rewind();
	}
}

static void VideoPauseCallback(void *ptr)
{
	GuiButton *b = (GuiButton *)ptr;
	UpdatePrevNextButtons(); // fix287
	if(b->GetState() == STATE_CLICKED)
	{
		b->ResetState();
		ShutoffRumble();
		Player_TogglePause();
	}
}

static void VideoForwardCallback(void *ptr)
{
	GuiButton *b = (GuiButton *)ptr;
	if(b->GetState() == STATE_CLICKED)
	{
		b->ResetState();
		ShutoffRumble();
		Player_FastForward();
	}
}

// WitFLIX: next audio track / next subtitle (the last one is "off").
// MPlayer writes the chosen track on the screen.
static void VideoAudioTrackCallback(void *ptr)
{
	GuiButton *b = (GuiButton *)ptr;
	if(b->GetState() == STATE_CLICKED)
	{
		b->ResetState();
		ShutoffRumble();
		if(!Player_IsPaused())
		{
			Player_SetProperty(MP_CMD_SWITCH_AUDIO, 0);
			if(!IsWebAddress(loadedFile))
				Player_Sync(); // switching leaves a small A-V offset
		}
	}
}

static void VideoSubtitleCallback(void *ptr)
{
	GuiButton *b = (GuiButton *)ptr;
	if(b->GetState() == STATE_CLICKED)
	{
		b->ResetState();
		ShutoffRumble();
		if(!Player_IsPaused())
			Player_SetProperty(MP_CMD_SUB_SELECT, 0);
	}
}

// ---------------------------------------------------------------------------
// called by menu.cpp
// ---------------------------------------------------------------------------

// pause button icon: "play" while the video is paused
void SetVideobarPaused(bool paused)
{
	if(paused)
	{
		videobarPauseImg->SetImage(actionbarPlay);
		videobarPauseTip->SetText("Play");
	}
	else
	{
		videobarPauseImg->SetImage(actionbarPause);
		videobarPauseTip->SetText("Pause");
	}
}

// buttons for the file about to play: web streams can't seek
void PrepareVideobar()
{
	prevNextChecked = 0; // previous/next for the new file at the next frame (fix287)
	if(IsWebAddress(loadedFile))
	{
		videobar->Remove(videobarBackwardBtn);
		videobar->Remove(videobarForwardBtn);
		// no seek buttons: previous/next move in next to Pause
		videobarPrevBtn->SetPosition(-44, 4);
		videobarNextBtn->SetPosition(44, 4);
	}
	else
	{
		videobar->Append(videobarBackwardBtn);
		videobar->Append(videobarForwardBtn);
		videobarPrevBtn->SetPosition(-88, 4);
		videobarNextBtn->SetPosition(88, 4);
	}
}

// builds the bar (called once by SetupGui)
void SetupVideobar()
{
	videobarLeftImg = new GuiImage(actionbarLeft);
	videobarMidImg = new GuiImage(actionbarMid);
	videobarMidImg->SetPosition(40, 0);
	videobarMidImg->SetTile(24); // 20x24 = 480
	videobarRightImg = new GuiImage(actionbarRight);
	videobarRightImg->SetPosition(520, 0);

	videobarProgressImg = new GuiImage(progressLongEmpty);
	videobarProgressLeftImg = new GuiImage(progressLeft);
	videobarProgressLeftImg->SetPosition(0, 60);
	videobarProgressLeftImg->SetVisible(false);
	videobarProgressMidImg = new GuiImage(progressMid);
	videobarProgressMidImg->SetPosition(8, 60);
	videobarProgressMidImg->SetTile(0);
	videobarProgressLineImg = new GuiImage(progressLine);
	videobarProgressLineImg->SetPosition(8, 60);
	videobarProgressRightImg = new GuiImage(progressRight);
	videobarProgressRightImg->SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
	videobarProgressRightImg->SetPosition(0, 60);
	videobarProgressRightImg->SetVisible(false);
	videobarVolumeImg = new GuiImage(actionbarVolume);
	videobarVolumeImg->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	videobarBackwardImg = new GuiImage(actionbarBackward);
	videobarBackwardImg->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	videobarPauseImg = new GuiImage(actionbarPause);
	videobarPauseImg->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	videobarForwardImg = new GuiImage(actionbarForward);
	videobarForwardImg->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	videobarPrevImg = new GuiImage(actionbarPrev);
	videobarPrevImg->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	videobarNextImg = new GuiImage(actionbarNext);
	videobarNextImg->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	
	videobarVolumeLevelImg = new GuiImage(volumeEmpty);
	videobarVolumeLevelImg->SetAlignment(ALIGN_LEFT, ALIGN_MIDDLE);
	videobarVolumeLevelTopImg = new GuiImage(volumeTop);
	videobarVolumeLevelTopImg->SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	videobarVolumeLevelTopImg->SetPosition(20, -220);
	videobarVolumeLevelTopImg->SetVisible(false);
	videobarVolumeLevelMidImg = new GuiImage(volumeMid);
	videobarVolumeLevelMidImg->SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	videobarVolumeLevelMidImg->SetTileVertical(0);
	videobarVolumeLevelLineImg = new GuiImage(volumeLine);
	videobarVolumeLevelLineImg->SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	videobarVolumeLevelLineImg->SetPosition(20, 0);
	videobarVolumeLevelLineImg->SetVisible(false);
	videobarVolumeLevelBottomImg = new GuiImage(volumeBottom);
	videobarVolumeLevelBottomImg->SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	videobarVolumeLevelBottomImg->SetPosition(20, -90);
	videobarVolumeLevelBottomImg->SetVisible(false);
	
	videobarVolumeTip = new GuiTooltip("Volume");
	videobarBackwardTip = new GuiTooltip("Skip Backward");
	videobarPauseTip = new GuiTooltip("Pause");
	videobarForwardTip = new GuiTooltip("Skip Forward");
	videobarVolumeTip->SetAbove(true);
	videobarBackwardTip->SetAbove(true);
	videobarPauseTip->SetAbove(true);
	videobarForwardTip->SetAbove(true);
	videobarPrevTip = new GuiTooltip("Previous");
	videobarNextTip = new GuiTooltip("Next");
	videobarPrevTip->SetAbove(true);
	videobarNextTip->SetAbove(true);
	
	videobarProgressBtn = new GuiButton(videobarProgressImg->GetWidth(), videobarProgressImg->GetHeight());
	videobarProgressBtn->SetImage(videobarProgressImg);
	videobarProgressBtn->SetPosition(0, 60);
	videobarProgressBtn->SetTrigger(trigA);
	videobarProgressBtn->SetSelectable(false);
	videobarProgressBtn->SetUpdateCallback(VideoProgressCallback);
	
	videobarVolumeLevelBtn = new GuiButton(videobarVolumeLevelImg->GetWidth(), videobarVolumeLevelImg->GetHeight());
	videobarVolumeLevelBtn->SetImage(videobarVolumeLevelImg);
	videobarVolumeLevelBtn->SetPosition(20, -90);
	videobarVolumeLevelBtn->SetAlignment(ALIGN_LEFT, ALIGN_BOTTOM);
	videobarVolumeLevelBtn->SetTrigger(trigA);
	videobarVolumeLevelBtn->SetSelectable(false);
	videobarVolumeLevelBtn->SetVisible(false);
	videobarVolumeLevelBtn->SetState(STATE_DISABLED);
	videobarVolumeLevelBtn->SetUpdateCallback(VideoVolumeLevelCallback);

	videobarVolumeBtn = new GuiButton(40, 40);
	videobarVolumeBtn->SetPosition(10, 4);
	videobarVolumeBtn->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	videobarVolumeBtn->SetImage(videobarVolumeImg);
	videobarVolumeBtn->SetTooltip(videobarVolumeTip); // back on (fix287; WiiMC had taken them off)
	videobarVolumeBtn->SetTrigger(trigA);
	videobarVolumeBtn->SetSelectable(false);
	videobarVolumeBtn->SetUpdateCallback(VideoVolumeCallback);
	videobarVolumeBtn->SetEffectGrow();

	// previous / next video (left and right of the seek buttons)
	videobarPrevBtn = new GuiButton(40, 40);
	videobarPrevBtn->SetPosition(-88, 4);
	videobarPrevBtn->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	videobarPrevBtn->SetImage(videobarPrevImg);
	videobarPrevBtn->SetTooltip(videobarPrevTip);
	videobarPrevBtn->SetTrigger(trigA);
	videobarPrevBtn->SetSelectable(false);
	videobarPrevBtn->SetUpdateCallback(VideoPrevCallback);
	videobarPrevBtn->SetEffectGrow();

	videobarNextBtn = new GuiButton(40, 40);
	videobarNextBtn->SetPosition(88, 4);
	videobarNextBtn->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	videobarNextBtn->SetImage(videobarNextImg);
	videobarNextBtn->SetTooltip(videobarNextTip);
	videobarNextBtn->SetTrigger(trigA);
	videobarNextBtn->SetSelectable(false);
	videobarNextBtn->SetUpdateCallback(VideoNextCallback);
	videobarNextBtn->SetEffectGrow();

	videobarBackwardBtn = new GuiButton(40, 40);
	videobarBackwardBtn->SetPosition(-44, 4); // tighter: room for previous/next before the time text (4:3)
	videobarBackwardBtn->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	videobarBackwardBtn->SetImage(videobarBackwardImg);
	videobarBackwardBtn->SetTooltip(videobarBackwardTip); // back on (fix287; WiiMC had taken them off)
	videobarBackwardBtn->SetTrigger(trigA);
	videobarBackwardBtn->SetSelectable(false);
	videobarBackwardBtn->SetUpdateCallback(VideoBackwardCallback);
	videobarBackwardBtn->SetEffectGrow();

	videobarPauseBtn = new GuiButton(40, 40);
	videobarPauseBtn->SetPosition(0, 4);
	videobarPauseBtn->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	videobarPauseBtn->SetImage(videobarPauseImg);
	videobarPauseBtn->SetTooltip(videobarPauseTip); // back on (fix287; WiiMC had taken them off)
	videobarPauseBtn->SetTrigger(trigA);
	videobarPauseBtn->SetSelectable(false);
	videobarPauseBtn->SetUpdateCallback(VideoPauseCallback);
	videobarPauseBtn->SetEffectGrow();
	
	videobarForwardBtn = new GuiButton(40, 40);
	videobarForwardBtn->SetPosition(44, 4);
	videobarForwardBtn->SetAlignment(ALIGN_CENTRE, ALIGN_TOP);
	videobarForwardBtn->SetImage(videobarForwardImg);
	videobarForwardBtn->SetTooltip(videobarForwardTip); // back on (fix287; WiiMC had taken them off)
	videobarForwardBtn->SetTrigger(trigA);
	videobarForwardBtn->SetSelectable(false);
	videobarForwardBtn->SetUpdateCallback(VideoForwardCallback);
	videobarForwardBtn->SetEffectGrow();
	
	videobarAudioTxt = new GuiText("AUDIO", 14, (GXColor){255, 200, 70, 255});
	videobarAudioTxt->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	videobarAudioTip = new GuiTooltip("Audio Track");
	videobarAudioTip->SetAbove(true);
	videobarAudioBtn = new GuiButton(52, 40);
	videobarAudioBtn->SetPosition(54, 4);
	videobarAudioBtn->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	videobarAudioBtn->SetLabel(videobarAudioTxt);
	videobarAudioBtn->SetTooltip(videobarAudioTip);
	videobarAudioBtn->SetTrigger(trigA);
	videobarAudioBtn->SetSelectable(false);
	videobarAudioBtn->SetUpdateCallback(VideoAudioTrackCallback);
	videobarAudioBtn->SetEffectGrow();

	videobarSubTxt = new GuiText("SUBS", 14, (GXColor){255, 200, 70, 255});
	videobarSubTxt->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
	videobarSubTip = new GuiTooltip("Subtitle Track");
	videobarSubTip->SetAbove(true);
	videobarSubBtn = new GuiButton(52, 40);
	videobarSubBtn->SetPosition(110, 4);
	videobarSubBtn->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	videobarSubBtn->SetLabel(videobarSubTxt);
	videobarSubBtn->SetTooltip(videobarSubTip);
	videobarSubBtn->SetTrigger(trigA);
	videobarSubBtn->SetSelectable(false);
	videobarSubBtn->SetUpdateCallback(VideoSubtitleCallback);
	videobarSubBtn->SetEffectGrow();

	videobarTime = new GuiText(NULL, 16, (GXColor){255, 255, 255, 255});
	videobarTime->SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
	videobarTime->SetPosition(-20, 14);
	
	videobarDropped = new GuiText(NULL, 16, (GXColor){255, 255, 255, 255});
	videobarDropped->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	videobarDropped->SetPosition(50, -36);
	
	videobarMemory = new GuiText(NULL, 14, (GXColor){255, 255, 255, 255});
	videobarMemory->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	videobarMemory->SetPosition(50, -52);
	
	videobarFPS = new GuiText(NULL, 14, (GXColor){255, 255, 255, 255});
	videobarFPS->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	videobarFPS->SetPosition(50, -20);

	videobar = new GuiWindow(560, 80);

	videobar->Append(videobarLeftImg);
	videobar->Append(videobarMidImg);
	videobar->Append(videobarRightImg);
	videobar->Append(videobarProgressBtn);
	videobar->Append(videobarProgressLeftImg);
	videobar->Append(videobarProgressMidImg);
	videobar->Append(videobarProgressLineImg);
	videobar->Append(videobarProgressRightImg);
	videobar->Append(videobarVolumeBtn);
	videobar->Append(videobarVolumeLevelBtn);
	videobar->Append(videobarVolumeLevelTopImg);
	videobar->Append(videobarVolumeLevelMidImg);
	videobar->Append(videobarVolumeLevelLineImg);
	videobar->Append(videobarVolumeLevelBottomImg);
	videobar->Append(videobarBackwardBtn);
	videobar->Append(videobarPauseBtn);
	videobar->Append(videobarForwardBtn);
	videobar->Append(videobarPrevBtn);
	videobar->Append(videobarNextBtn);
	videobar->Append(videobarAudioBtn);
	videobar->Append(videobarSubBtn);
	videobar->Append(videobarTime);
	videobar->Append(videobarDropped);
	videobar->Append(videobarMemory);
	videobar->Append(videobarFPS);

	videobar->SetAlignment(ALIGN_CENTRE, ALIGN_BOTTOM);
	videobar->SetPosition(0, -30);
}

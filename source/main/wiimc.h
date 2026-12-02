/****************************************************************************
 * WiiMC
 * Tantric 2009-2012
 *
 * wiimc.h
 ***************************************************************************/

#ifndef _WIIMC_H_
#define _WIIMC_H_

#include "external/FreeTypeGX.h"
#include "network.h"
#include "player_events.h" // what MPlayer calls in WiiMC

#define APPNAME			"WitFLIX"
#define APPVERSION		"2.4.0"
#define APPFOLDER		"wiimc" // the Channel of everyone who has WiiMC keeps working

// HTTP User-Agent ("WiiMC/3.1.0 (IOSxx)"). It is kept as the one of WiiMC 3.1.0
// on purpose: some services (e.g. RiiTube) may recognise it, so it must not
// follow APPNAME/APPVERSION. Change it only knowing this.
#define UA_NAME			"WiiMC"
#define UA_VERSION		"3.1.0"

enum {
	DEVICE_SD,
	DEVICE_USB,
	DEVICE_DVD,
	DEVICE_SMB,
	DEVICE_FTP,
	DEVICE_INTERNET,
	DEVICE_DLNA
};

#define NOTSILENT 0
#define SILENT 1

bool SupportedIOS(u32 ios);
bool SaneIOS(u32 ios);
void SetSleepTimer();
void ResetSleepTimer();
void CheckSleepTimer();
bool InitMPlayer();
void LoadMPlayerFile();
void ResumeMPlayerFile();
void StopMPlayerFile();
void ActivateExitThread();

extern bool ExitRequested;
extern bool ShutdownRequested;
extern bool AutobootExit;
extern FreeTypeGX *fontSystem[];
extern int subtitleFontFound;
extern char loadedFile[1024];       // sizes given so that sizeof() works in every file
extern char loadedDevice[16];
extern char loadedFileDisplay[128];
extern char appPath[];
extern bool hide240p;   // the "Double Strike" (240p) line is hidden in the global settings (set at startup, wiimc.cpp)
extern bool hide576p;   // the "Force 576p" line is hidden in the global settings (set at startup, wiimc.cpp)

extern "C" {
	
int mplayer_main(); // in mplayer.c

void wiiLoadFile(char *filename, char *partitionlabel);
void wiiSetExtraSub(const char *url, const char *name); // fix501: DLNA subtitles
void wiiGotoGui();
void wiiDash();
void wiiElse();
void wiiPause();
bool wiiIsPaused();
bool wiiIsPlaying();
void wiiMute();
void wiiSetSeekBackward(int sec);
void wiiSetSeekForward(int sec);
void wiiSeekPos(int sec);
void wiiSeekRel(int sec); // fix195: relative, for the jumps back
void wiiFastForward();
void wiiRewind();
void wiiSync();
void wiiSkipFile(); // end the current file as if finished (next/previous video)
double wiiGetTimeLength();
double wiiGetDownloadedEnd(); // seconds a file the server cannot seek can reach, -1: all (mplayer.c)
int wiiStreamHasEnd();        // a web file in a container with an end, its length known or not (mplayer.c)
double wiiGetTimePos();
void wiiGetTimeDisplay(char *buf);
void wiiGetDroppedFrames(char *buf);
void wiiGetMemory(char *buf);
int wiiGetAudioTrack(int *count, char *lang, int len); // the track's place (0..), -1: none
void wiiGetSubText(char *buf, int len);
// the tracks of a kind (0 audio, 1 subtitles), their names (a language code
// or a file name) and the one in use; a track chosen (player_tracks.cpp)
int wiiListTracks(int kind, char names[][48], int *isLang, int max, int *cur);
void wiiSelectTrack(int kind, int index);
void wiiGetCacheDebug(char *buf, int len);
void wiiGetNetDebug(char *buf, int len);
void wiiGetFPS(char *buf);
void wiiSetDVDDevice(char *dev);
bool wiiAudioOnly();
char * wiiGetMetaTitle();
char * wiiGetMetaArtist();
char * wiiGetMetaAlbum();
char * wiiGetMetaYear();
void wiiDVDNav(int cmd);
void wiiUpdatePointer(int x, int y);
bool wiiPlayingDVD();
bool wiiInDVDMenu();
void wiiSetCacheFill(int fill);
void wiiSetReserves(int video, int online, int radio); // seconds (docs/NETWORK.md)
void wiiSetVolNorm();
void wiiSetVolNorm0();
void wiiSetVolNorm1();
void wiiSetVolNorm2();
void wiiSetVidFull();
void wiiSetScreenNorm();
void wiiSetFullScreen();
void wiiSetDf();
void SetDf();
void SetDfOff();
void wiiSet576p();
void Set576p();
void Set576pOff();
void Video576pApply(bool on); // During Videos Only (force576p 2): playback.cpp
void wiiSetVIscale();
void SetVIscale();
void SetVIscaleback();
void wiiSetDoubleStrike();
void SetDoubleStrike();
void SetDoubleStrikeOff();
void wiiSetAssOff();
void wiiAssOff();
void wiiBStyleOverride();
void wiiForceStyle(int borderstyle);
void wiiShadowOverride();
void wiiForceShadow(float shadow);
void wiiOutlineOverride();
void wiiForceOutline(float outline);
void wiiBoldFont();
void wiiForceBold();
void wiiUseAltFont();
void wiiMainFont();
void wiiTHP();
void wiiSFD();
void wiiSetLoopOn();
void wiiSpecialLoops(int val);
void nightfade_cb();
void nofade_cb();
void fadein_copyfilter();
void fadeout_copyfilter();
void wiiSetTiledVar();
void wiiSetTiledAuto();
void wiiSetTiledOFF();
void wiiSetOnlineCacheFill(int fill);
void wiiSetAutoResume(int enable);
void wiiSetVolume(int vol);
void wiiSetProperty(int cmd, float val);
void wiiSetCodepage(char *cp);
void wiiSetAudioLanguage(char *lang);
void wiiSetSubtitleLanguage(char *lang);
void wiiSetSubtitleColor(char *color);
void wiiSetSubtitleSize(float size);
bool wiiFindRestorePoint(char *filename, char *partitionlabel);
void wiiLoadRestorePoints(char *buffer, int size);
char * wiiSaveRestorePoints(char *path);

void ExitLog(const char *step);
void HeapCheckInit(void);
int HeapCheck(const char *phase); // diagnostics: logs the first heap damage found
void HeapCheckSummary(void);
void HeapLogBadFrees(void); // diagnostics: refused free() calls and static memory from malloc (heapcheck.c)
}

void PlayVideoNext(const char *file, const char *display); // next/previous video button (playback.cpp)
// files the player went on to by itself (next/previous button, auto-play):
// the video bar compares it to prepare itself for the new one (playback.cpp)
unsigned PlayerFilesLoaded();
#endif

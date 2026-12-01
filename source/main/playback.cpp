/****************************************************************************
 * WiiMC
 * Tantric 2009-2012
 *
 * playback.cpp
 * Split from wiimc.cpp: the MPlayer glue
 ***************************************************************************/

#include <gccore.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ogcsys.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#include <wchar.h>
#include <ogc/conf.h>
#include <wiiuse/wpad.h>

#include <ogc/lwp_watchdog.h>

#include "wiimc.h" // first: it brings <malloc.h>, which must come before mem2_manager.h
#include "utils/gettext.h"
#include "utils/mem2_manager.h"
#include "menu.h"
#include "messages.h" // MessageShow, MessageAskRetry (docs/ERRORS.md)
#include "fileop.h"
#include "filebrowser.h"   // the lists, the selection, FindFile
#include "musicplaylist.h" // MusicPlaylistAdvance
extern "C" char wii_subfonts_dir[256]; // libass/ass_font.c: the folder of the subtitle fonts (fix495)
#include "menu/menu_nonstop.h" // NonStopQueueOver
#include "player_internal.h"
#include "video.h"         // VIDEO_SetBlack
#include "settings.h"
#include "devices/dlna.h"
#include "input.h"
#include "mplayer/input/input.h"
#include "mplayer/osdep/gx_supp.h"
#include "playback.h"
#include "player_state.h"
#include "threads.h" // ThreadStart, ThreadJoin (docs/THREADS.md)
#include "menu/menu_screenarea.h"
#include "utils/safedir.h" // SafeMkdir: mkdir crashes on a device not mounted
#include "appfiles.h" // AppFilePath: the files in the app folder

// Online Media videos (TV channels, web series): the Wii is at its limit
// with H.264 at 480p (user's report: picture and pointer jerky, sound
// regular). They have their own settings (fix216; fix209 made them fixed):
// Settings - Online Media and Radio - Channel Frame Dropping (default
// Always: late frames are not decoded), Channel Skip Deblocking Filter
// (default On), Channel Quality (stream_hls.c), Stop Channels Too Heavy
static bool IsOnlineVideo(const char *file)
{
	// the area the file came from (the player keeps it), not the menu shown
	// now: the next video of the list is chosen while any menu may be up
	return PlayerFileArea() == MENU_BROWSE_ONLINEMEDIA &&
		(strncmp(file, "http:", 5) == 0 || strncmp(file, "https:", 6) == 0 ||
		 strncmp(file, "mms:", 4) == 0);
}

// the options of MPlayer that depend on Online Media settings (fix216):
// HLS quality (stream_hls.c) and the stop of a video the Wii cannot play
// in time (mplayer.c; files always stop: they can be converted)
extern "C" int wii_hls_max_height;
extern "C" int wii_stop_if_slow;
static void SetOnlineStreamOptions(const char *file)
{
	static const int heights[ONLINE_QUALITY_MODES] = { 0, 360, 480, 720, 100000 };
	int q = WiiSettings.onlineQuality;
	if(q < 0 || q >= ONLINE_QUALITY_MODES) q = ONLINE_QUALITY_360;
	wii_hls_max_height = heights[q];
	wii_stop_if_slow = IsOnlineVideo(file) ? WiiSettings.onlineStopSlow : 1;
	if(!WiiSettings.heavyWarning) // WitFLIX: keep playing, even dropping frames
		wii_stop_if_slow = 0;
}

// network_useragent is MPlayer's (stream/network.c); the declaration is the
// one wiimc.cpp had, kept here instead of including mplayer/stream/network.h
// (which pulls MPlayer's config.h into this file).
extern "C" {
extern char *network_useragent;
}

char MPLAYER_DATADIR[512];
char MPLAYER_CONFDIR[512];
char MPLAYER_LIBDIR[512];
char MPLAYER_CSSDIR[512];

static bool settingsSet = false;

int sync_interlace = 0;
int use_lavf = 0;

// MPlayer buffer
#define MPLAYER_BUFFER_SIZE (16*1024*1024) // 16 MB: http videos use all of it (YouTube-like buffering); other sources 8 MB
unsigned char *global_buffer=NULL;

// MPlayer threads
#define MPLAYER_STACKSIZE (512*1024)
#define CACHE_STACKSIZE (64*1024) // reads through SMB2 (libsmb2, signing) and DLNA too
static lwp_t mthread = LWP_THREAD_NULL;
static lwp_t cthread = LWP_THREAD_NULL;
static u8 cachestack[CACHE_STACKSIZE] ATTRIBUTE_ALIGN (32);

static void *
mplayerthread (void *arg)
{
	mplayer_main();
	return NULL;
}

extern "C" {
extern void *mplayercachethread(void *arg);

void SuspendCacheThread()
{
	LWP_SuspendThread(cthread);
}
void ResumeCacheThread()
{
	LWP_ResumeThread(cthread);
}
bool CacheThreadSuspended()
{
	if(LWP_ThreadIsSuspended(cthread))
		return true;
	return false;
}
}
/*
void show_mem()
{
	printf("m1(%.4f) m2(%.4f)\n",
								((float)((char*)SYS_GetArena1Hi()-(char*)SYS_GetArena1Lo()))/0x100000,
								 ((float)((char*)SYS_GetArena2Hi()-(char*)SYS_GetArena2Lo()))/0x100000);
}*/

u8 *font_mem = NULL;
u8 *mono_mem = NULL;
unsigned font_mem_size = 0;
unsigned mono_mem_size = 0;
int have_mono = 0;

bool InitMPlayer()
{
	u8 *mplayerstack;

	static bool init = false;
	if(init) return true;

	if(!AppFolderKnown())
	{
		MessageShow(MSG_MPLAYER_NO_PATH);
		return false;
	}

	if(chdir(appPath) != 0)
	{
		MessageShow(MSG_MPLAYER_CHDIR, appPath);
		return false;
	}

	// check if subtitle font file exists
	struct stat st;
	char filepath[1024];
	char monopath[1024];
	AppFilePath(APPFILE_SUBFONT, filepath, sizeof(filepath));
	AppFilePath(APPFILE_MONOFONT, monopath, sizeof(monopath));

	if(stat(filepath, &st) == 0)
		subtitleFontFound = 1;
	if(stat(monopath, &st) == 0)
		have_mono = 1;

	// the subtitle fonts, one per language (fix495, docs/SUBTITLES.md): only
	// the folder, the files are read by FreeType while the video plays
	{
		char dir[1024];
		wii_subfonts_dir[0] = 0;
		AppFileIn(APPFILE_FONTS, "subtitles/latin.ttf", dir, sizeof(dir));
		if(stat(dir, &st) == 0)
		{
			char *e = strrchr(dir, '/');
			if(e && (size_t)(e - dir + 1) < sizeof(wii_subfonts_dir))
			{
				e[1] = 0;
				strcpy(wii_subfonts_dir, dir);
			}
		}
		printf("subs: subtitle fonts %s\n", wii_subfonts_dir[0] ? wii_subfonts_dir : "not found (the menu's font)");
	}
	
	// Memory font
	if(subtitleFontFound) {
		FILE *fp;
		fp = fopen(filepath, "rb");
		
		fseeko(fp,0,SEEK_END);
		font_mem_size = ftello(fp);
		font_mem = (u8 *)mem2_memalign(32, font_mem_size, MEM2_OTHER);
		
		fseeko(fp,0,SEEK_SET);
		fread (font_mem, 1, font_mem_size, fp);
		fclose(fp);
	}
	if(have_mono) {
		FILE *fp;
		fp = fopen(monopath, "rb");
		
		fseeko(fp,0,SEEK_END);
		mono_mem_size = ftello(fp);
		mono_mem = (u8 *)mem2_memalign(32, mono_mem_size, MEM2_OTHER);
		
		fseeko(fp,0,SEEK_SET);
		fread (mono_mem, 1, mono_mem_size, fp);
		fclose(fp);
	}
	
	//TEST, MEM WASTE MEM1
/*	u8 *binar_mem = NULL;
	u32 binar_mem_size = 0;
	FILE *fp;
		fp = fopen("sd1:/apps/WiiMC/dat.bin", "rb");
		
		fseeko(fp,0,SEEK_END);
		binar_mem_size = ftello(fp);
		binar_mem = (u8 *)memalign(32, binar_mem_size);
		
		fseeko(fp,0,SEEK_SET);
		fread (binar_mem, 1, binar_mem_size, fp);
		fclose(fp);
	//END */

	snprintf(MPLAYER_DATADIR, sizeof(MPLAYER_DATADIR), "%s", appPath);
	snprintf(MPLAYER_CONFDIR, sizeof(MPLAYER_CONFDIR), "%s", appPath);
	snprintf(MPLAYER_LIBDIR, sizeof(MPLAYER_LIBDIR), "%s", appPath);
	AppFilePath(APPFILE_CSS, MPLAYER_CSSDIR, sizeof(MPLAYER_CSSDIR));
	DIR *dir = opendir(MPLAYER_CSSDIR);

	if(!dir && SafeMkdir(MPLAYER_CSSDIR, 0777) != 0)
		snprintf(MPLAYER_CSSDIR, sizeof(MPLAYER_CSSDIR), "off");
	else
		closedir(dir);

	setenv("HOME", MPLAYER_DATADIR, 1);
	setenv("DVDCSS_CACHE", MPLAYER_CSSDIR, 1);
	setenv("DVDCSS_METHOD", "key", 1);
	setenv("DVDCSS_VERBOSE", "0", 1);
	setenv("DVDREAD_VERBOSE", "0", 1);
	setenv("DVDCSS_RAW_DEVICE", "/dev/di", 1);
	
	char agent[30];
	snprintf(agent, sizeof(agent), "%s/%s (IOS%d)", UA_NAME, UA_VERSION, IOS_GetVersion());
	network_useragent = mem2_strdup(agent, MEM2_OTHER);

	// create mplayer thread
	mplayerstack=(u8*)(memalign(32,MPLAYER_STACKSIZE*sizeof(u8)));
	memset(mplayerstack,0,MPLAYER_STACKSIZE*sizeof(u8));
	ThreadStart(&mthread, "mplayerthread", mplayerthread, NULL, mplayerstack, MPLAYER_STACKSIZE, 68);

	init = true;
	return true;
}


// the subtitles a DLNA server gives with this video (fix501), else none: MPlayer
// does not look for subtitle files beside an http address
static void SetExtraSubtitles(const char *file)
{
	char url[1024], ext[8], name[256];
	if(DLNAGetSubUrl(file, url, sizeof(url), ext, sizeof(ext)))
	{
		const char *b = strrchr(file, '/');
		snprintf(name, sizeof(name), "%s", b ? b + 1 : file);
		char *dot = strrchr(name, '.');
		if(dot) *dot = 0;
		snprintf(name + strlen(name), sizeof(name) - strlen(name), ".%s", ext);
		printf("subs: from the DLNA server: %s (%s)\n", name, url);
		wiiSetExtraSub(url, name);
	}
	else
		wiiSetExtraSub(NULL, NULL);
}

// the folder being read may hold the subtitles of the file: up to 5 s for it
static void WaitParseForSubtitles()
{
	u64 start = gettime();
	while(WiiSettings.subtitleVisibility && !ParseDone())
	{
		if(diff_msec(start, gettime()) >= 5000)
		{
			printf("player: the folder is still being read after 5 s: the file starts without waiting (subtitles found later are not used)\n");
			return;
		}
		usleep(100);
	}
}

extern "C" int wii_default_fit; // gx_supp.c
// the length the web list gave for loadedFile (fix522), 0 = none: MPlayer
// uses it only when the file tells none (RiiTube's fragmented MP4s). Set for
// every file that opens, once the previous one has ended (its bar would show
// it for a moment), so it never stays from another file
extern "C" double wii_list_length; // libmpdemux/demuxer.c
static void ListLengthForLoadedFile()
{
	wii_list_length = BrowserListSeconds(loadedFile);
	if(wii_list_length > 0)
		printf("player: the list gives the length: %d s (used if the file tells none)\n", (int)wii_list_length);
}

void LoadMPlayerFile()
{
	// the folder reading goes on when subtitles may be looked for in it
	PlayerHelpersPause(WiiSettings.subtitleVisibility ? HELPER_DEVICE : HELPER_ALL, "a file opens"); // player_state.cpp

	settingsSet = false;
	nowPlayingSet = false;
	controlledbygui = CONTROL_STOP; // signal any previous file to end
	sync_interlace = 0; // reset interlace-handling flag

	// wait for previous file to end
	while(controlledbygui == CONTROL_STOP)
		usleep(100);

	ListLengthForLoadedFile();

	char *partitionlabel;
	char ext[7];
	GetExt(loadedFile, ext);

	wiiSetDVDDevice(NULL);

	if(strlen(ext) > 0 && 
		(strcasecmp(ext, "iso") == 0 || strcasecmp(ext, "ifo") == 0))
	{
		//handled in MPEG demuxer
	/*	if(WiiSettings.dvdSyncType == 1)
			sync_interlace = 1;
		else if(WiiSettings.dvdSyncType == 2)
			sync_interlace = 2; */
		if(strcasecmp(ext, "ifo") == 0)
		{
			char *end = strrchr(loadedFile, '/');
			*end = 0; // strip filename
		}
		wiiSetDVDDevice(loadedFile);
		if(WiiSettings.dvdMenu == 0)
			snprintf(loadedFile, sizeof(loadedFile), "dvdnav://");
		else
			snprintf(loadedFile, sizeof(loadedFile), "dvdnav://%d", WiiSettings.dvdMenu);
		partitionlabel = NULL;
	}
/*	else if(strlen(ext) > 0 && (strcasecmp(ext, "iso") == 0 || strcasecmp(ext, "ifo") == 0))
	{
		// After title selecting, this code has become useless.
		if(WiiSettings.dvdSyncType == 1)
			sync_interlace = 1;
		else if(WiiSettings.dvdSyncType == 2)
			sync_interlace = 2;
		partitionlabel = GetPartitionLabel(loadedFile);
	} */
	else
	{
		if (strncmp(loadedFile, "dvd://", 6) == 0 || strncmp(loadedFile, "dvdnav://", 9) == 0) {
			//this is now set automatically in the MPEG demuxer
		/*	if(WiiSettings.dvdSyncType == 1)
				sync_interlace = 1;
			else if(WiiSettings.dvdSyncType == 2)
				sync_interlace = 2;*/
			
		    wiiSetDVDDevice(loadedDevice);
		}
		partitionlabel = GetPartitionLabel(loadedFile);
	}

	SetOnlineStreamOptions(loadedFile);
	if(IsOnlineVideo(loadedFile) ? WiiSettings.onlineSkipLoop == 1 : (WiiSettings.skipLoop == 1 || strcasecmp(ext, "dash") == 0))
		wiiDash();
	else
		wiiElse();

	// THP doesn't support seek, yet the demuxer enables it
	if(strcasecmp(ext, "thp") == 0)
		wiiTHP();
	
	if(strcasecmp(ext, "sfd") == 0) {
		use_lavf = 1;
		wiiSFD();
	} else if(use_lavf == 1) {
		use_lavf = 0;
		wiiSFD();
	}
	
	//if(WiiSettings.nativeLoops > 0)
		wiiSpecialLoops(WiiSettings.nativeLoops);

	// wait for directory parsing to finish (to find subtitles), at most 5 s
	// (docs/WAITS.md): a huge or slow folder kept the file from starting
	WaitParseForSubtitles();
	
	// set new file to load
	{
		// a file of a DLNA server: MPlayer streams its http address
		char dlnaurl[1024];
		// "Narrow Videos on 4:3 TV: Fill": every new file without side bands
		{
			wii_default_fit = (CONF_GetAspectRatio() != CONF_ASPECT_16_9 && WiiSettings.fillNarrow43) ? 1 : 0;
		}
		if(WiiSettings.force576p == 2 && !WiiSettings.doubleStrike)
		{
			int area = PlayerFileArea();
			Video576pApply(area == MENU_BROWSE_VIDEOS || area == MENU_DVD);
		}
		SetExtraSubtitles(loadedFile);
		if(DLNAGetUrl(loadedFile, dlnaurl, sizeof(dlnaurl)))
			wiiLoadFile(dlnaurl, NULL);
		else
			wiiLoadFile(loadedFile, partitionlabel);
	}

	while(controlledbygui != CONTROL_PLAYER)
		usleep(100);
}

void ResumeMPlayerFile()
{
	DisableRumble();
	PlayerHelpersPause(HELPER_ALL, "back to the player");
	settingsSet = false;
	nowPlayingSet = false;
	controlledbygui = CONTROL_PLAYER;
}

void StopMPlayerFile()
{
	printf("gui: stop (from %p, controlledbygui %d)\n", __builtin_return_address(0), controlledbygui);
	controlledbygui = CONTROL_STOP; // signal any previous file to end
}

/**** play order: what plays when a file ends ****/
/* Pick a random video on the current list */
static int *shuffleList_vid = NULL;
static int shuffleIndex_vid = -1;
//extern int find_prob;

BROWSERENTRY *VideoPlaylistGetNextShuffle()
{
	BrowserLock(); // the list is walked below
	if(shuffleIndex_vid == -1 || shuffleIndex_vid >= browserVideos.numEntries)
	{
		// populate new list
		int i, n, t;
		int num = browserVideos.numEntries;

		mem2_free(shuffleList_vid, MEM2_BROWSER);
		shuffleList_vid = (int *)mem2_malloc(num*sizeof(int), MEM2_BROWSER);

		for(i=0; i < num; i++)
			shuffleList_vid[i] = i;

		// shuffle the list
		for(i = 0; i < num-1; i++)
		{
			n = rand() / (RAND_MAX/(num-i) + 1);

			// swap
			t = shuffleList_vid[i];
			shuffleList_vid[i] = shuffleList_vid[i+n];
			shuffleList_vid[i+n] = t;
		}
		shuffleIndex_vid = 0;
	}

	BROWSERENTRY *s = browserVideos.first;
	for(int i=0; i < shuffleList_vid[shuffleIndex_vid]; i++)
		s = s->next;
	shuffleIndex_vid++;
	BrowserUnlock();

	return s;
}
/****************************************************************************
 * MPlayer interface
 ***************************************************************************/
// next/previous video chosen on the video bar: played by FindNextFile() when
// the current file ends (see wiiSkipFile)
static char skipFile[MAXPATHLEN] = { 0 };
static char skipDisplay[128] = { 0 };

void PlayVideoNext(const char *file, const char *display)
{
	snprintf(skipFile, sizeof(skipFile), "%s", file);
	snprintf(skipDisplay, sizeof(skipDisplay), "%s", display);
	wiiSkipFile();
}

volatile bool musicSkipRequested = false; // set by ">>" on the music bar

// The part of FindNextFile() that reads and changes the browser lists:
// chooses the next file and writes it in loadedFile. Called with the
// browser lock held. False if nothing is to be played.
static bool PickNextFile(bool load)
{
	// the Music list on the screen now: highlight the next song in it (what
	// the screen shows, not a choice of the player)
	if(menuMode == 0 && menuCurrent == MENU_BROWSE_MUSIC)
	{
		// go and highlight the file
		selectLoadedFile = true;
		// clear any play icons
		BROWSERENTRY *i = browser.first;
		while(i)
		{
			if(i->icon == ICON_PLAY)
			{
				if(MusicPlaylistFind(i))
					i->icon = ICON_FILE_CHECKED;
				else
					i->icon = ICON_FILE;
			}
			i = i->next;
		}
		findLoadedFile = 2; // trigger file browser update
	}

	if(controlledbygui == CONTROL_STOP) // file termination requested, do not load another file
		return false;

	if(controlledbygui == CONTROL_PLAYER && load && skipFile[0]) // next/previous video button
	{
		strcpy(loadedFile, skipFile);
		strcpy(loadedFileDisplay, skipDisplay);
		skipFile[0] = 0;

		// keep auto-play going on from the chosen file
		browserVideos.selIndex = NULL;
		for(BROWSERENTRY *v = browserVideos.first; v; v = v->next)
			if(v->file && strcmp(v->file, loadedFile) == 0) { browserVideos.selIndex = v->next; break; }

		char ext[7];
		GetExt(loadedFile, ext);
		SetOnlineStreamOptions(loadedFile);
		if(IsOnlineVideo(loadedFile) ? WiiSettings.onlineSkipLoop == 1 : (WiiSettings.skipLoop == 1 || strcasecmp(ext, "dash") == 0))
			wiiDash();
		else
			wiiElse();
		if(strcasecmp(ext, "thp") == 0)
			wiiTHP();
		if(strcasecmp(ext, "sfd") == 0) {
			use_lavf = 1;
			wiiSFD();
		} else if(use_lavf == 1) {
			use_lavf = 0;
			wiiSFD();
		}
		wiiSpecialLoops(WiiSettings.nativeLoops);
	}
	else if(controlledbygui == CONTROL_PLAYER) // playing a video
	{
		if(!load)
			return false;

		if(!WiiSettings.autoPlayNextVideo || (!browserVideos.selIndex && WiiSettings.autoPlayNextVideo <= AUTOPLAY_ON))
		{
			loadedFile[0] = 0;
			loadedFileDisplay[0] = 0;
			ResetVideos();
			// Exit after loading autobooted file
			if(AutobootExit) {
				VIDEO_SetBlack (TRUE);
				ExitRequested = true;
			}
			// IF THERE IS ONLY ONE VIDEO IT WILL END UP GOING HERE AND SHUFFLE WILL FAIL!
			// Shuffle, Loop, and Continuous are included, but only Shuffle needs this.
			return false;
		}
		else
		{
			// Continuous: If the last video is over, start from the first video
			if(WiiSettings.autoPlayNextVideo == AUTOPLAY_CONTINUOUS && browserVideos.selIndex == NULL)
				browserVideos.selIndex = browserVideos.first;

			BROWSERENTRY *chosen = NULL; // the list's row: its name (below)
			if(WiiSettings.autoPlayNextVideo != AUTOPLAY_SHUFFLE)
			{
				strcpy(loadedFile, browserVideos.selIndex->file);
				chosen = browserVideos.selIndex;
			}
			browserVideos.selIndex = WiiSettings.autoPlayNextVideo == AUTOPLAY_SHUFFLE ?
						VideoPlaylistGetNextShuffle() : browserVideos.selIndex->next;

			// Lower this to get the second video shuffled, instead of the third
			if(WiiSettings.autoPlayNextVideo == AUTOPLAY_SHUFFLE)
			{
				strcpy(loadedFile, browserVideos.selIndex->file);
				chosen = browserVideos.selIndex;
			}

			char *start = strrchr(loadedFile,'/');
			char ext[7];
			GetExt(loadedFile, ext);

			SetOnlineStreamOptions(loadedFile);
			if(IsOnlineVideo(loadedFile) ? WiiSettings.onlineSkipLoop == 1 : (WiiSettings.skipLoop == 1 || strcasecmp(ext, "dash") == 0))
				wiiDash();
			else
				wiiElse();

			// THP doesn't support seek, yet the demuxer enables it
			if(strcasecmp(ext, "thp") == 0)
				wiiTHP();
			
			if(strcasecmp(ext, "sfd") == 0) {
				use_lavf = 1;
				wiiSFD();
			} else if(use_lavf == 1) {
				use_lavf = 0;
				wiiSFD();
			}
			
			//if(WiiSettings.nativeLoops > 0)
				wiiSpecialLoops(WiiSettings.nativeLoops);

			// the name of the list's row, as the next button gives it (an episode
			// of Online Media: before, the end of its address; user 29/11)
			if(chosen && chosen->display && chosen->display[0])
				snprintf(loadedFileDisplay, 127, "%s", chosen->display);
			// use part after last / for display name, if it's not already the end of the string
			else if(start != NULL && start[1] != 0)
			{
				start++;
				snprintf(loadedFileDisplay, 127, "%s", start);
			}
			else
			{
				snprintf(loadedFileDisplay, 127, "%s", loadedFile);
			}
		}
	}
	else
	{
		// ">>" on the music bar: the next song even in "single" mode (it
		// stopped the song and then did nothing)
		bool skip = musicSkipRequested;
		musicSkipRequested = false;
		// Shuffle and Repeat, and "Stop after this song" (musicplaylist.cpp)
		int order = MusicPlayOrder(skip);

		// the next song by the play order (musicplaylist.cpp)
		BROWSERENTRY *was = MusicPlaylistCurrent();
		BROWSERENTRY *next = MusicPlaylistAdvance(order);
		if(!next)
		{
			// the queue played to its end (a song of it ended, Repeat off):
			// Non-stop music, if it is on (menu_nonstop.cpp, user 25/11)
			if(was && (order == PLAY_THROUGH || order == PLAY_SHUFFLE_THROUGH))
				NonStopQueueOver();
			return false;
		}
		snprintf(loadedFile, sizeof(loadedFile), "%s", next->file);
	}
	return true;
}

// FindNextFile(false) is the next song after the one played: with nothing
// loaded it found none in "single" (a song had played) and "play through"
// (no song yet, or the last one had played), and the callers then loaded
// the old file again: Play and >> started nothing with a full playlist
// (fix286). Starting the playlist is its own case.
bool StartMusicPlaylist()
{
	BROWSERENTRY *e = NULL;

	BrowserLock(); // recursive: MusicPlaylistGetNextShuffle takes it too
	musicSkipRequested = false;
	if(browserMusic.numEntries > 0 && browserMusic.first)
	{
		if(WiiSettings.musicShuffle)
		{
			MusicPlaylistForget("starting the playlist"); // none playing: any song can be first
			e = MusicPlaylistGetNextShuffle();
		}
		if(!e)
			e = browserMusic.first;
		MusicPlaylistSetCurrent(e, "the playlist starts");
		snprintf(loadedFile, sizeof(loadedFile), "%s", e->file);
		GetDisplay(e, loadedFileDisplay, sizeof(loadedFileDisplay));
	}
	BrowserUnlock();

	if(!e)
		return false;
	nowPlayingSet = false;
	return true;
}

static volatile unsigned filesLoaded = 0; // FindNextFile(true) that found one

unsigned PlayerFilesLoaded()
{
	return filesLoaded;
}

// Called when a file ends (MPlayer thread), by ">>"/"<<" on the music bar
// (GUI thread) and by the screensaver thread.
extern "C" bool FindNextFile(bool load)
{
	nowPlayingSet = false;

	// Hold the lock while the lists are used, but not while waiting for the
	// folder reading below: the parse thread takes it to add entries.
	BrowserLock();
	bool found = PickNextFile(load);
	BrowserUnlock();

	if(!found)
		return false;

	if(load)
	{
		ListLengthForLoadedFile(); // the previous file has ended here
		filesLoaded++; // loadedFile and loadedFileDisplay are the new file's now
		// wait for directory parsing to finish (to find subtitles), at most 5 s
		WaitParseForSubtitles();
		
	    char *partitionlabel = GetPartitionLabel(loadedFile);
		char dlnaurl[1024];

		// a file of a DLNA server (next/previous/auto-play): MPlayer streams
		// its http address, like the first one (LoadMPlayerFile)
		SetExtraSubtitles(loadedFile);
		if(DLNAGetUrl(loadedFile, dlnaurl, sizeof(dlnaurl)))
			wiiLoadFile(dlnaurl, NULL);
		else
			wiiLoadFile(loadedFile, partitionlabel);
	}

	if(controlledbygui == CONTROL_GUI)
		FindFile(); // try to find this file

	return true;
}

void wiiSetVolNorm()
{
	if (WiiSettings.audioNorm == 1)
		wiiSetVolNorm1();
	else if (WiiSettings.audioNorm == 2)
		wiiSetVolNorm2();
}

void wiiSetVidFull()
{
	if (WiiSettings.videoFull == 1)
		wiiSetFullScreen();
	else
		wiiSetScreenNorm();

	ScreenAreaVideo(); // the visible area, then Screen Zoom / Position (menu_screenarea.cpp)
}

void wiiSetDf()
{
	if (WiiSettings.videoDf == 1)
		SetDf();
}

void wiiSetVIscale()
{
	if (WiiSettings.viWidth == 1)
		SetVIscale();
}

void wiiSetDoubleStrike()
{
	if (WiiSettings.doubleStrike == 1) {
		SetDoubleStrike(); // the deflicker is kept for when 240p is off (no deflicker in 240p)
		if(WiiSettings.viWidth == 1)
			SetVIscale();
		else
			SetVIscaleback();
	}
}

void wiiSet576p()
{
	if (WiiSettings.force576p == 1) {
		Set576p();
		//WiiSettings.videoDf = 0;
		if(WiiSettings.viWidth == 1)
			SetVIscale();
		else
			SetVIscaleback();
	}
}

// "European Videos at 576p: During Videos Only" (force576p 2, user 28/11):
// a video of the Videos area or a DVD at 576p; the menu goes back to the
// usual picture when nothing plays (menu.cpp, GuiThread)
void Video576pApply(bool on)
{
	if(on == Video576pOn())
		return;
	if(on) Set576p(); else Set576pOff();
	if(WiiSettings.viWidth == 1)
		SetVIscale();
	else
		SetVIscaleback();
	printf("video: 576p %s\n", on ? "on for the video" : "off, nothing plays");
}

void wiiSetAssOff()
{
	if (WiiSettings.libass == 0)
		wiiAssOff();
}

void wiiBStyleOverride()
{
	if (WiiSettings.borderstyle > 0)
		wiiForceStyle(WiiSettings.borderstyle);
}

void wiiOutlineOverride()
{
	if (WiiSettings.outline > -1)
		wiiForceOutline(WiiSettings.outline);
}

void wiiShadowOverride()
{
	if (WiiSettings.shadow > -1)
		wiiForceShadow(WiiSettings.shadow);
}

void wiiBoldFont()
{
	if (WiiSettings.bold == 1)
		wiiForceBold();
}

// the monospaced font: chosen by the subtitles now (closed captions,
// select_subtitle in mplayer.c; user 27/11: it was the setting Monospaced)
void wiiExtraFont()
{
	wiiMainFont();
}

extern "C" {
extern float movie_aspect; // MPlayer (libmpcodecs/vd.c): forced aspect, or <= -1 for the file's own

// "Show subtitles" of the settings, read by MPlayer when a file opens
int wiiSubsShow(void)
{
	return WiiSettings.subtitleVisibility;
}

void SetMPlayerSettings()
{
	if(settingsSet)
		return;

	settingsSet = true;

	char ext[7];
	GetExt(loadedFile, ext);

	wiiSetVidFull();
	wiiSetAutoResume(WiiSettings.autoResume);
	wiiSetVolume(WiiSettings.volume);
	wiiSetSeekBackward(WiiSettings.skipBackward);
	wiiSetSeekForward(WiiSettings.skipForward);
	//wiiSetVideoDelay(WiiSettings.videoDelay);
	wiiSetAssOff();
	wiiBStyleOverride();
	wiiOutlineOverride();
	wiiShadowOverride();
	wiiBoldFont();
	wiiExtraFont();
	wiiSetCacheFill(WiiSettings.cacheFill);
	wiiSetReserves(WiiSettings.videoReserve, WiiSettings.onlineReserve, WiiSettings.radioReserve);
	wiiSetVolNorm();
	wiiSetOnlineCacheFill(WiiSettings.onlineCacheFill);

	if(WiiSettings.autoPlayNextVideo == AUTOPLAY_LOOP) // Loop video setting from mplayer
		wiiSetLoopOn();

	if(strncmp(loadedFile, "dvd", 3) == 0) // always use framedropping for DVD
		wiiSetProperty(MP_CMD_FRAMEDROPPING, FRAMEDROPPING_AUTO);
	else if(IsOnlineVideo(loadedFile))
		wiiSetProperty(MP_CMD_FRAMEDROPPING, WiiSettings.onlineFrameDrop); // see IsOnlineVideo
	else
		wiiSetProperty(MP_CMD_FRAMEDROPPING, WiiSettings.frameDropping);

	// compare with what MPlayer actually uses (not with the last value sent:
	// a command lost at the end of a file left the old aspect in place)
	{
		float want = WiiSettings.aspectRatio > 0 ? WiiSettings.aspectRatio : -2;
		float have = movie_aspect > -1.0 ? movie_aspect : -2;
		if(want != have)
			wiiSetProperty(MP_CMD_SWITCH_RATIO, want);
	}

	wiiSetProperty(MP_CMD_AUDIO_DELAY, WiiSettings.audioDelay);

	/* Now using internal font as backup. */
	//if(!subtitleFontFound)
		//wiiSetProperty(MP_CMD_SUB_VISIBILITY, 0);
	//else
		// always visible: "Show subtitles" decides which track starts, and a
		// forced track starts even when it is off (select_subtitle, mplayer.c)
		wiiSetProperty(MP_CMD_SUB_VISIBILITY, 1);

	wiiSetProperty(MP_CMD_SUB_DELAY, WiiSettings.subtitleDelay);
	
	wiiSetCodepage(WiiSettings.subtitleCodepage);

	char audioLang[14] = { 0 };
	char subtitleLang[14] = { 0 };

	if(WiiSettings.audioLanguage[0] != 0)
		snprintf(audioLang, sizeof(audioLang), "%s,%s,en,eng", 
			WiiSettings.audioLanguage, languages[GetLangIndex(WiiSettings.audioLanguage)].abbrev2);
	if(WiiSettings.subtitleLanguage[0] != 0)
		snprintf(subtitleLang, sizeof(subtitleLang), "%s,%s,en,eng", 
			WiiSettings.subtitleLanguage, languages[GetLangIndex(WiiSettings.subtitleLanguage)].abbrev2);

	wiiSetAudioLanguage(audioLang);
	wiiSetSubtitleLanguage(subtitleLang);
	wiiSetSubtitleColor(WiiSettings.subtitleColor);
	wiiSetSubtitleSize(0.6+(WiiSettings.subtitleSize-1)*0.6); // 1.0-5.0 --> 0.6-3.0
}
}

/****************************************************************************
 * MEM2 area for MPlayer's read cache
 ***************************************************************************/
void AllocMPlayerBuffer()
{
	// The heap keeps its own headers inside the area: an area of exactly
	// MPLAYER_BUFFER_SIZE can never hold a block of MPLAYER_BUFFER_SIZE, so
	// the allocation failed and MPlayer silently ran without its read cache
	// (network video read by the player thread itself -> stutter).
	AddMem2Area (MPLAYER_BUFFER_SIZE + 64*1024, MEM2_MPLAYER_BUFFER);
	global_buffer = (unsigned char *)mem2_malloc(MPLAYER_BUFFER_SIZE, MEM2_MPLAYER_BUFFER);
}

/****************************************************************************
 * Stream cache thread
 ***************************************************************************/
void StartCacheThread()
{
	// mplayer cache thread
	memset(cachestack,0,CACHE_STACKSIZE*sizeof(u8));
	ThreadStart(&cthread, "mplayercachethread", mplayercachethread, NULL, cachestack, CACHE_STACKSIZE, 70);
}

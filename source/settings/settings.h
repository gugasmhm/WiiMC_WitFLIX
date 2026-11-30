/****************************************************************************
 * WiiMC
 * Tantric 2009-2012
 *
 * settings.h
 * Settings save/load to XML file
 ***************************************************************************/

#include <sys/param.h>
#include "networkop.h"
#include "thumbs.h"

enum {
	PLAY_SINGLE,
	PLAY_CONTINUOUS,
	PLAY_SHUFFLE,
	PLAY_LOOP,
	PLAY_THROUGH
};

enum { // what the Music list shows for a song (songNames)
	SONG_NAMES_FILE,	// the file name, as before
	SONG_NAMES_TITLE	// the title in the song's tags, when it has one (browser/songtitles.cpp)
};

enum { // the look of the menu (theme), fix245: see menu/menu_themes.cpp
	THEME_DEFAULT, THEME_BLUE, THEME_GREEN, THEME_RED, THEME_ORANGE, THEME_GREY,
	THEME_COUNT,              // the themes above; the setting may also be:
	THEME_RANDOM = THEME_COUNT // another theme at every start
};

enum { // the power button of the Wii Remote (remotePower), fix188
	REMOTE_POWER_EXIT,	// closes WiiMC, as before
	REMOTE_POWER_REMOTE	// turns off only the remote (WiiMC goes on, e.g. the music)
};

enum {
	ART_NONE = 0,
	ART_TOP,
	ART_SIDE,
	ART_FULL,
	ART_FULL_ALT
};

enum {
	LANG_JAPANESE = 0,
	LANG_ENGLISH,
	LANG_GERMAN,
	LANG_FRENCH,
	LANG_SPANISH,
	LANG_ITALIAN,
	LANG_DUTCH,
	LANG_SIMP_CHINESE,
	LANG_TRAD_CHINESE,
	LANG_KOREAN,
	LANG_ROMANIAN,
	LANG_ESTONIAN,
	LANG_BRAZILIAN_PORTUGUESE,
	LANG_HUNGARIAN,
	LANG_POLISH,
	LANG_RUSSIAN,
	LANG_PORTUGUESE,
	LANG_SLOVAK,
	LANG_TAMIL,
	LANG_SWEDISH,
	LANG_DANISH,
	LANG_BULGARIAN,
	LANG_UKRAINIAN,
	LANG_LENGTH
};

enum {
	FONT_DEFAULT,
	FONT_GENERIC,
	FONT_SIMP_CHINESE,
	FONT_TRAD_CHINESE,
	FONT_JAPANESE,
	FONT_KOREAN,
	FONT_TAMIL
};

typedef struct _cp {
	const char *cpname;
	const char *language;
} CP;

typedef struct _lang {
	const char *language;
	const char *abbrev;
	const char *abbrev2;
} LANG;

//#define LANGUAGE_SIZE 139
#define LANGUAGE_SIZE 9
#define CODEPAGE_SIZE 28
#define MAX_SHARES 9

extern LANG languages[LANGUAGE_SIZE];
extern CP codepages[CODEPAGE_SIZE];

enum {
	EXIT_AUTO,
	EXIT_WIIMENU,
	EXIT_POWEROFF,
	EXIT_LOADER
};

enum { // order of the files in a folder (folders always come first)
	SORT_NAME,
	SORT_DATE, // newest first
	SORT_TYPE, // by extension, then name
	SORT_TRACK, // track number in the song's tags, then name (only Music, fix189)
	SORT_MODES
};

enum {
	FRAMEDROPPING_DISABLED,
	FRAMEDROPPING_AUTO,
	FRAMEDROPPING_ALWAYS
};

// quality of a TV channel that offers several (HLS master list, fix216):
// the highest picture up to this many lines; LOWEST/HIGHEST the extremes
enum {
	ONLINE_QUALITY_LOWEST,
	ONLINE_QUALITY_360,  // default: what the Wii plays best
	ONLINE_QUALITY_480,
	ONLINE_QUALITY_720,
	ONLINE_QUALITY_HIGHEST,
	ONLINE_QUALITY_MODES
};

enum {
	AUTOPLAY_OFF,
	AUTOPLAY_ON, // Through
	AUTOPLAY_SHUFFLE,
	AUTOPLAY_LOOP,
	AUTOPLAY_CONTINUOUS
};

enum {
	SUBTITLE_ALIGN_TOP,
	SUBTITLE_ALIGN_CENTER,
	SUBTITLE_ALIGN_BOTTOM
};

struct SWiiSettings {
	// Global
	int 	hideExtensions;
	int 	language;
	int		volume;
	int		exitAction;
	int		rumble;
	int		sleepTimer;
	int		screensaverDelay;
	int		inactivityShutdown;
	int		lockFolders;
	int		startArea;
	int		theme; // THEME_DEFAULT ... THEME_RANDOM (fix245)
	int		debug;
	int		remotePower; // REMOTE_POWER_EXIT, REMOTE_POWER_REMOTE
	int		sortMode; // SORT_NAME, SORT_DATE, SORT_TYPE: order of the files in Videos
	int		musicSortMode; // SORT_TRACK, SORT_NAME, SORT_DATE: order of the songs in Music
	int		sortDescending; // 1: Videos in the other direction (Z-A, newest first) (fix203)
	int		musicSortDescending; // the same for Music
	int		advancedSettings; // 1: the settings screens show the advanced settings too (fix200)
	int 	artwork;
	char 	artworkFolder[MAXPATHLEN];
	int 	bannerLimit;
	char 	bannerFolder[MAXPATHLEN];
	int 	jpegQuality;
	int 	night;
	int		screenDim;
	int 	doubleStrike;
	int 	libass;
	int 	saveExit;
	int 	numThumb;
	char* 	yearNum;
	char* 	descTxt;
	int 	force576p;
	int 	tiledRender;
	// Videos
	float	videoZoomHor; // horizontal zoom amount
	float	videoZoomVert; // vertical zoom amount
	int 	videoXshift;
	int 	videoYshift;
	int 	frameDropping; // FRAMEDROPPING_DISABLED, FRAMEDROPPING_AUTO, FRAMEDROPPING_ALWAYS
	float 	aspectRatio;
	int 	cacheFill;
	char	audioLanguage[3];
	float 	audioDelay; // in secs
	int 	autoResume;
	int 	autoPlayNextVideo;
	int		skipBackward;
	int		skipForward;
	char 	videosFolder[MAXPATHLEN];
	int 	videoFull;
	int 	audioNorm;
	int		videoDf;
	int		viWidth;
	int		skipLoop;
	int		interlaceHandle;
	//int		duplicateFrame;
	//int 	videoDelay;
	// Music
	int 	playOrder; // PLAY_SINGLE, PLAY_CONTINUOUS, PLAY_SHUFFLE, PLAY_LOOP, PLAY_THROUGH
	int 	songNames; // SONG_NAMES_FILE, SONG_NAMES_TITLE
	int 	screensaverArt;
	int 	nativeLoops; //adx/brstm/ogg
	char	musicFolder[MAXPATHLEN];
	// DVD
	int		dvdMenu;
	int		dvdDisabled;
	// Online Media
	int 	onlineCacheFill;
	// TV channels and web videos of Online Media (fix216)
	int 	onlineQuality;    // ONLINE_QUALITY_*: quality picked in an HLS master list
	int 	onlineFrameDrop;  // FRAMEDROPPING_* for Online Media videos (default Always)
	int 	onlineSkipLoop;   // 1 = skip the deblocking filter (faster)
	int 	onlineStopSlow;   // 1 = stop a channel the Wii cannot play in time
	int 	heavyWarning;     // 0 = never show "video too heavy" (WitFLIX)
	int 	onlineCheckCerts; // https: 1 = refuse a site whose certificate is not valid (tls_check_certs)
	char	onlinemediaFolder[MAXPATHLEN];
	char	listsFolder[MAXPATHLEN]; // "My Lists": "" = <WiiMC folder>/lists
	int 	onlineBanners;
	// Network
	SMBSettings smbConf[MAX_SHARES];
	FTPSettings ftpConf[MAX_SHARES];
	// Subtitles
	int		subtitleVisibility; // 0 - off, 1 - on
	float 	subtitleDelay; // in secs
	char	subtitleLanguage[3];
	char	subtitleCodepage[13];
	char	subtitleColor[9];
	float	subtitleSize;
	int		borderstyle;
	float	outline;
	float	shadow;
	int 	bold;
	int 	monofont;
};

int GetLangIndex(char *lang);
void DefaultSettings ();
bool SaveSettings (bool silent);
bool LoadSettings ();

extern struct SWiiSettings WiiSettings;

const char validVideoExtensions[][7] =
{
	"3gp", "asf", "avi", "bik", "dash", "divx", "dpg", "dv", "dvr-ms", "evo", "f4v", 
	"flc", "fli", "flv", "ifo", "iso", "ivf", "m1v", "m2t", "m2ts", "m2v", 
	"m4v", "mkv", "mov", "mp4", "mp4v", "mpe", "mpeg", "mpg", "mqv", "nsv", 
	"nuv", "ogm", "qt", "rm", "rmvb", "sfd", "swf", "thp", "trp", "ts", "vdr", "vfw",
	"viv", "vob", "vro", "webm", "wmv", "y4m", ""
};

const char validAudioExtensions[][6] = 
{
	"aac", "ac3", "adx", "aif", "aiff", "amr", "ape", "apl", "asf", "bcstm", "bfstm", "brstm",
	"flac", "m4a", "m4b", "m4p", "mka", "mp2", "mp3", "mpc", "oga", "ogg", "opus", "ra", "ram", "rm",
	"shn", "wav", "wma", "wv", ""
};

const char validImageExtensions[][5] = 
{
	"bmp", "gif", "jpeg", "jpg", "png", ""
};

const char validPlaylistExtensions[][5] =
{
	"asx", "m3u", "pls", "plx", "ram", "smil", ""
};

const char validSubtitleExtensions[][6] = 
{
	"utf", "utf8", "utf-8", "sub", "srt", "smi", "rt", "txt", "ssa", "aqt", 
	"jss", "js", "ass", ""
};

// [6]: "https" and its end (fix224)
const char validInternetProtocols[][6] =
{
	"http", "https", "mms", ""
};

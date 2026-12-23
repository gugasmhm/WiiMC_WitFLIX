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

// the orders MusicPlaylistAdvance knows (musicplaylist.cpp); since 25/11
// the user sets two switches (musicShuffle, musicRepeat) and MusicPlayOrder
// gives one of these. playOrder is only read once, to convert an older file
enum {
	PLAY_SINGLE,
	PLAY_CONTINUOUS,
	PLAY_SHUFFLE,
	PLAY_LOOP,
	PLAY_THROUGH,
	PLAY_SHUFFLE_THROUGH // shuffled, once: over when every song has played
};

enum { // Repeat (musicRepeat), the second switch of the music player
	REPEAT_OFF,  // the queue once, then it stops
	REPEAT_ALL,  // the queue again from the start
	REPEAT_ONE   // the same song again and again
};

enum { // what the Music list shows for a song (songNames)
	SONG_NAMES_FILE,	// the file name, as before
	SONG_NAMES_TITLE	// the title in the song's tags, when it has one (browser/songtitles.cpp)
};

enum { // the look of the menu (theme), fix245: see menu/menu_themes.cpp
	THEME_DEFAULT, THEME_PURPLE, THEME_GREEN, THEME_RED, THEME_ORANGE, THEME_GREY,
	// 26/11: themes with colours of their own (look.cpp, lookPalettes), not
	// turned from Viola
	THEME_GRAPHITE_CORAL, THEME_GRAPHITE_BLUE, THEME_GRAPHITE_GOLD, THEME_NIGHT, THEME_WII,
	// 26/11: the Black Wii (THEME_DEFAULT) and the Wii (THEME_WII), each with
	// three variants: the same greys, another colour
	THEME_BLACK_RED, THEME_BLACK_PURPLE, THEME_BLACK_GOLD,
	THEME_WII_RED, THEME_WII_PURPLE, THEME_WII_GOLD,
	THEME_PAPER,              // 27/11: "Carta", the warm light theme of the SD tests (user: "molto bello")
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

enum {
	POINTER_STEADY_OFF,
	POINTER_STEADY_LIGHT,
	POINTER_STEADY_STRONG
};

struct SWiiSettings {
	// Global
	int 	hideExtensions;
	int 	language;
	int		volume;
	int		exitAction;
	int		rumble;
	int		pointerStableClick; // 1: A counts where the pointer was just before (pointer.cpp)
	int		pointerStickyRows;  // 1: the selected row of a list keeps the pointer near its edge
	int		guiAreaLeft, guiAreaTop;     // the visible area of the menu, 640x480 units (menu_screenarea.cpp)
	int		guiAreaWidth, guiAreaHeight; // 640 x 480: the whole picture, as before
	int		guiZoom;                     // % of the menu over the visible area (videos: not), 100 = as calibrated
	int		scrollStyle;                 // the scroll bar: 0 dots dark, 1 dots light, 2 dots soft, 3 equaliser, 4 glass, 5 equaliser with track, 6 glass with track (gui_scrollbar.cpp)
	int		scrollClick;                 // A on its track: 0 the list goes to the spot, 1 one page towards it
	int		scrollShow;                  // 0 always, 1 while scrolling, 2 while scrolling or pointed at
	int		scrollRepeat;                // held up/down: 0 progressive (faster and faster), 1 constant
	int		dlnaFolderMemory;   // 1: DLNA folders open from memory, read again in the background (fix322)
	int		listRowSize;        // 0 Small, 1 Normal (default), 2 Large, 3 Extra Large: height of the rows of the lists (fix322, names fix327)
	int		listRowSizeV;       // 2 once listRowSize has the names of fix327: an older settings.xml is set to Normal once
	int		pointerSteady;      // POINTER_STEADY_OFF, _LIGHT, _STRONG: shaking filtered out
	int		sleepTimer;
	int		screensaverDelay;
	int		inactivityShutdown;
	int		lockFolders;
	int		startArea;
	int		theme; // THEME_DEFAULT ... THEME_RANDOM (fix245)
	char	themeSd[64]; // a theme of the SD: its folder in <app>/temi ("": a built-in one; new look)
	int		networkStart; // 0: the network starts with WiiMC+, 1: only when a network source is opened (offline use, 18/11; the default since 19/11)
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
	int 	force576p;  // 0 off, 1 always, 2 during videos only (user 28/11)
	int 	calWii;     // Calibrate the TV: 0 never done, else what the Wii said then (CalibrationWiiNow)
	int 	calTv;      // 1 a CRT, 2 flat or projector
	int 	calAudio;   // 1 from the TV, 2 a sound system
	int 	fillNarrow43; // a 4:3 TV: narrow videos fill the width (the Format "No side bands" at every file; user 28/11)
	int 	tiledRender;
	// Videos
	float	videoZoomHor; // horizontal zoom amount
	float	videoZoomVert; // vertical zoom amount
	int 	videoXshift;
	int 	videoYshift;
	int 	frameDropping; // FRAMEDROPPING_DISABLED, FRAMEDROPPING_AUTO, FRAMEDROPPING_ALWAYS
	float 	aspectRatio;
	int 	cacheFill;          // fixed at 30 since the reserves are in seconds (videoReserve)
	int		videoReserve;       // s of video before playing (home network, devices): 2 5 10 20 30
	int		onlineReserve;      // s of a web video: 5 10 20 30 60
	int		radioReserve;       // s of a live radio: 4 8 15 30
	int		reserveV;           // 1 once the reserves are in seconds: older files are converted once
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
	int 	playOrder; // the old single choice (PLAY_*): converted once into the two below
	int		musicShuffle; // 1: the queue in a random order (the Shuffle switch, user 25/11)
	int		musicRepeat;  // REPEAT_OFF, REPEAT_ALL, REPEAT_ONE (the Repeat switch)
	int		scrollV;      // 1 once the old default scroll bar (3) became the new one (5), 26/11
	int		themeV;       // 1 once a theme of the old kind was converted (Blue became the default, 26/11)
	int		settingsV;    // 1 once the settings of the new pages were converted (user 27/11: options removed)
	int		subsV;        // 1 once Show subtitles was set to Off (the new default, user 27/11)
	int		musicOrderV;  // 1 once playOrder was converted into the two switches
	int		nonStop;      // "Non-stop music" (user 25/11): at the end of the queue (Repeat off) a radio starts
	char	nonStopUrl[512];  // its radio, chosen among the favourite radios
	char	nonStopName[128]; // and its name
	int 	songNames; // SONG_NAMES_FILE, SONG_NAMES_TITLE
	int		playerQueue; // music player: 1 shows the queue under the song, 0 only the song (new look, the "Queue" pill)
	int 	screensaverArt;
	int 	nativeLoops; //adx/brstm/ogg
	char	musicFolder[MAXPATHLEN];
	// DVD
	int		dvdMenu;
	int		dvdDisabled;
	// Online Media
	int 	onlineCacheFill;    // fixed at 20 (onlineReserve)
	// TV channels and web videos of Online Media (fix216)
	int 	onlineQuality;    // ONLINE_QUALITY_*: quality picked in an HLS master list
	int 	onlineFrameDrop;  // FRAMEDROPPING_* for Online Media videos (default Always)
	int 	onlineSkipLoop;   // 1 = skip the deblocking filter (faster)
	int 	bgPicture;        // 1 = the picture fundo.jpg/png of the app folder behind the menus (WitFLIX)
	int 	updateCheck;      // 1 = look for a newer version on GitHub and tell (WitFLIX)
	int 	heavyWarning;     // 0 = never show "video too heavy" (WitFLIX)
	int 	onlineStopSlow;   // 1 = stop a channel the Wii cannot play in time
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
	"jss", "js", "ass", "vtt", "" // vtt: WebVTT (fix498)
};

// [6]: "https" and its end (fix224)
const char validInternetProtocols[][6] =
{
	"http", "https", "mms", ""
};

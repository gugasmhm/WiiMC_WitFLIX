/****************************************************************************
 * WiiMC
 * Tantric 2009-2012
 *
 * fileop.cpp
 * File operations: folder reading, sorting, file load and save
 * Split from fileop.cpp
 ***************************************************************************/

#include <gccore.h>
#include <stdio.h>
#include <string.h>
#include <ogcsys.h>
#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <ogc/machine/processor.h>
#include <ogc/lwp_watchdog.h> // gettime, diff_msec

#include "wiimc.h"
#include "browse_area.h" // what each area shows
#include "fileop.h"
#include "networkop.h"
#include "menu.h"
#include "messages.h" // MessageShow, MessageAskRetry (docs/ERRORS.md)
#include "filebrowser.h"
#include "musicplaylist.h"
#include "settings.h"
#include "libwiigui/gui.h"
#include "utils/natsort.h"
#include "utils/gettext.h"
#include "player.h"
#include "player_state.h" // PlayerStripFor
#include "devices/dlna.h" // DLNAGetTrack
#include "pointer.h" // fileBrowserRows
#include "songtitles.h"     // SongTagsLookup, SongTagsNeeded
#include "utils/safesave.h" // SafeWriteFile, SafeLoadFile
#include "threads.h" // ThreadStart, ThreadJoin (docs/THREADS.md)

#define PARSESTACK (32*1024)

static u8 parsestack[PARSESTACK] ATTRIBUTE_ALIGN (32);

#define THREAD_SLEEP 100

// folder parsing thread
static lwp_t parsethread = LWP_THREAD_NULL;
static int parseHalt = 0;
static DIR *dirHandle = NULL;
static bool ParseDirEntries();
int findLoadedFile = 0;
bool selectLoadedFile = false;
bool foundArt = false;

static void * parsecallback (void *arg)
{
	while (1)
	{
		LWP_SuspendThread(parsethread);

		if(parseHalt == 2)
			break;

		while(ParseDirEntries())
			usleep(THREAD_SLEEP);
	}
	return NULL;
}

/****************************************************************************
 * ResumeParseThread
 *
 * Signals the parse thread to start
 ***************************************************************************/
void ResumeParseThread()
{
	parseHalt = 0;

	if(parsethread == LWP_THREAD_NULL)
		ThreadStart(&parsethread, "parsecallback", parsecallback, NULL, parsestack, PARSESTACK, 40);
	else
		LWP_ResumeThread(parsethread);
}

/****************************************************************************
 * SuspendParseThread
 *
 * Signals the parse thread to stop
 ***************************************************************************/
void SuspendParseThread()
{
	parseHalt = 1;

	if(parsethread == LWP_THREAD_NULL)
		return;

	// at most 5 s (docs/WAITS.md): the thread stops at its next check, but
	// reading a folder of a slow or vanished server can keep it in one read
	// for long, and the menu waited with it (frozen). The devices lock their
	// own use (SMB, FTP), so going on is safe; the thread stops afterwards
	u64 start = gettime();
	while(!LWP_ThreadIsSuspended(parsethread))
	{
		if(diff_msec(start, gettime()) >= 5000)
		{
			printf("browser: the folder reading is still busy after 5 s (slow server?): going on without waiting\n");
			break;
		}
		usleep(THREAD_SLEEP);
	}
}

/****************************************************************************
 * StopParseThread
 *
 * Signals the parse thread to stop
 ***************************************************************************/
void StopParseThread()
{
	parseHalt = 2;

	if(parsethread == LWP_THREAD_NULL)
		return;

	if(LWP_ThreadIsSuspended(parsethread))
		LWP_ResumeThread(parsethread);

	// wait for thread to finish
	ThreadJoin(&parsethread);
}

/****************************************************************************
 * FileSortCallback
 *
 * Quick sort callback to sort file entries with the following order:
 *   .
 *   ..
 *   <dirs>
 *   <files>
 ***************************************************************************/
int CurrentSortMode()
{
	return browser.menu == MENU_BROWSE_MUSIC ? WiiSettings.musicSortMode : WiiSettings.sortMode;
}

bool CurrentSortDescending()
{
	int d = browser.menu == MENU_BROWSE_MUSIC ? WiiSettings.musicSortDescending : WiiSettings.sortDescending;
	if(d != 0 && d != 1) // not decided yet (no settings saved): as before fix203
		return CurrentSortMode() == SORT_DATE;
	return d == 1;
}

// name a song is sorted by in Music: its title from the tags when the list
// shows titles and it has one, otherwise the file name (as GetDisplay)
static const char *SortName(const BROWSERENTRY *e)
{
	if(WiiSettings.songNames == SONG_NAMES_TITLE && e->title && e->title[0])
		return e->title;
	return e->file;
}

static int CompareEntries(const void *f1, const void *f2); // below

int FileSortCallback(const void *f1, const void *f2)
{
	if(!((BROWSERENTRY *)f1)->file || !((BROWSERENTRY *)f2)->file)
		return -1;

	// Special case for implicit directories 
	if(((BROWSERENTRY *)f1)->file[0] == '.' || ((BROWSERENTRY *)f2)->file[0] == '.')
	{
		if(strcmp(((BROWSERENTRY *)f1)->file, ".") == 0) { return -1; }
		if(strcmp(((BROWSERENTRY *)f2)->file, ".") == 0) { return 1; }
		if(strcmp(((BROWSERENTRY *)f1)->file, "..") == 0) { return -1; }
		if(strcmp(((BROWSERENTRY *)f2)->file, "..") == 0) { return 1; }
	}

	// If one is a file and one is a directory the directory is first.
	if(((BROWSERENTRY *)f1)->type == TYPE_FOLDER && !(((BROWSERENTRY *)f2)->type == TYPE_FOLDER)) return -1;
	if(!(((BROWSERENTRY *)f1)->type == TYPE_FOLDER) && ((BROWSERENTRY *)f2)->type == TYPE_FOLDER) return 1;

	// the favourites of My Lists (ICON_STAR, ICON_STAR_TV, mylists.cpp) on top
	// of the lists, radios then channels, in any order and direction (bozze
	// r3, t1)
	int s1 = ((BROWSERENTRY *)f1)->icon == ICON_STAR ? 1 : ((BROWSERENTRY *)f1)->icon == ICON_STAR_TV ? 2 : 3;
	int s2 = ((BROWSERENTRY *)f2)->icon == ICON_STAR ? 1 : ((BROWSERENTRY *)f2)->icon == ICON_STAR_TV ? 2 : 3;
	if(s1 != s2)
		return s1 - s2;

	// the direction (fix203) turns the order of the folders among themselves
	// and of the files among themselves; ".." and folders before files stay
	return CurrentSortDescending() ? -CompareEntries(f1, f2) : CompareEntries(f1, f2);
}

// the order of two entries of the same kind (two folders or two files),
// ascending: A-Z, 1-9, oldest first
static int CompareEntries(const void *f1, const void *f2)
{
	const BROWSERENTRY *a = (const BROWSERENTRY *)f1, *b = (const BROWSERENTRY *)f2;
	bool music = (browser.menu == MENU_BROWSE_MUSIC);

	switch(CurrentSortMode())
	{
		case SORT_DATE: // oldest first (folders too); same date: by track, then name.
			            // Descending shows the newest first (before fix203 the only way)
			if(a->mtime != b->mtime)
				return a->mtime < b->mtime ? -1 : 1;
			break;
		case SORT_TYPE: // files by extension; folders stay by name
			if(a->type != TYPE_FOLDER)
			{
				const char *ea = strrchr(a->file, '.'), *eb = strrchr(b->file, '.');
				int c = strcasecmp(ea ? ea : "", eb ? eb : "");
				if(c != 0)
					return c;
			}
			break;
		case SORT_TRACK: // songs with a track number first, in album order; then by name
			if((a->track > 0) != (b->track > 0))
				return a->track > 0 ? -1 : 1;
			break;
		case SORT_NAME: // Music: by the name shown, the title when the list shows titles
			if(music)
				return strnatcasecmp(SortName(a), SortName(b));
			break;
	}
	// by track number when both have one: songs of a DLNA server (the titles
	// seldom start with the number) or with the number in the tags (fix189)
	if(a->track > 0 && b->track > 0 && a->track != b->track)
		return a->track < b->track ? -1 : 1;
	return strnatcasecmp(music ? SortName(a) : a->file, music ? SortName(b) : b->file); // "2. Song" before "10. Song"
}

/****************************************************************************
 * ResortBrowser
 * Sorts the current folder again (the sort mode was changed)
 ***************************************************************************/
void ResortBrowser()
{
	// while the folder is still being read, every batch of entries sorts the
	// whole list again with the current mode: nothing to do here. (Suspending
	// the parse thread would end the listing early.)
	if(!ParseDone())
		return;
	if(browser.first && browser.menu != MENU_BROWSE_ONLINEMEDIA)
	{
		SortBrowser(&browser, FileSortCallback);
		browser.selIndex = browser.first;
		browser.pageIndex = 0;
	}
}

/****************************************************************************
 * ResortBrowserKeepCursor (fix189)
 * Sorts the current folder again (its song tags have been read) without
 * moving the cursor: the selected entry stays selected and, when possible,
 * on the same row of the page. rows = lines shown by the list
 ***************************************************************************/
void ResortBrowserKeepCursor(int rows)
{
	if(!ParseDone() || browser.menu == MENU_BROWSE_ONLINEMEDIA)
		return;
	BrowserLock(); // recursive: SortBrowser takes it too
	if(browser.first)
	{
		BROWSERENTRY *sel = browser.selIndex;
		int row = sel ? sel->pos - browser.pageIndex : 0;
		SortBrowser(&browser, FileSortCallback); // pos follows the new order
		if(sel)
		{
			int maxPage = browser.numEntries - rows;
			int page = sel->pos - row;
			if(page > maxPage) page = maxPage;
			if(page < 0) page = 0;
			browser.pageIndex = page;
		}
	}
	BrowserUnlock();
}

// the rows the list really shows (path line, strips, Row Size)
static int ShownRows()
{
	if(fileBrowserRows > 0)
		return fileBrowserRows; // the rows really shown (path line, Row Size: fix322)
	switch(PlayerStripFor(menuCurrent)) // the strip under the list (player_state.cpp)
	{
		case STRIP_VIDEO: return 10;
		case STRIP_MUSIC: return 8;
		default:          return 11;
	}
}

void FindDirectory()
{
	int indexFound = -1;

	BrowserLock(); // the entry found is kept in browser.selIndex
	// back in a folder seen before: the same rows on the screen, the folder
	// we came from chosen (it is the entry remembered when we went in)
	if(BrowserRestoreView(ShownRows(), browser.lastdir))
	{
		findLoadedFile = 2;
		BrowserUnlock();
		browser.lastdir[0] = 0;
		return;
	}
	BROWSERENTRY *i;
	i=browser.first;
	while(i!=NULL)
	{
		if(i->file && strcmp(i->file, browser.lastdir) == 0)
		{
			indexFound = i->pos;
			break;
		}
		i=i->next;
	}	

	// move to this file
	if(indexFound > 0)
	{
		int pagesize = ShownRows();

		if(indexFound >= pagesize)
		{
			int newIndex = (floor(indexFound/(float)pagesize)) * pagesize;

			if(newIndex + pagesize > browser.numEntries)
				newIndex = browser.numEntries - pagesize;

			if(newIndex < 0)
				newIndex = 0;
			
			browser.pageIndex = newIndex;
		}
		browser.selIndex = i;
		findLoadedFile = 2;
	}
	BrowserUnlock();
	browser.lastdir[0] = 0; // only try to select the directory once

}

void FindFile()
{
	// browser.dir[0] == 0 is causing a glitch preventing the selector to update correctly,
	// only affects online media section. So, I'm adding an exception here.
	if(loadedFile[0] == 0 || (browser.dir[0] == 0 && menuCurrent != MENU_BROWSE_ONLINEMEDIA) || (menuCurrent != MENU_BROWSE_VIDEOS && menuCurrent != MENU_BROWSE_MUSIC && menuCurrent != MENU_BROWSE_ONLINEMEDIA))
	{
		findLoadedFile = 0;
		return;
	}

	int indexFound = -1;
	char file[MAXPATHLEN];

	// also called from the MPlayer thread (FindNextFile): the list may be
	// changed meanwhile, and the entry found is kept in browser.selIndex
	BrowserLock();
	BROWSERENTRY *entry;
	entry = browser.first;
	while(entry != NULL)
	{
		GetFullPath(entry, file);
		if(strcmp(file, loadedFile) == 0)
		{
			indexFound = entry->pos;
			break;
		}
		entry = entry->next;
	}	

	// move to this file
	if(indexFound > 0)
	{
		entry->icon = ICON_PLAY;
		foundArt = true;

		// back from the video: the folder as the user left it (the video is
		// the entry remembered when it was started)
		if(BrowserRestoreView(ShownRows(), entry->file))
		{
			findLoadedFile = 2;
			BrowserUnlock();
			selectLoadedFile = false;
			return;
		}

		if(!selectLoadedFile) // only move to the file when first returning from the video
		{
			BrowserUnlock();
			return;
		}
		//else if(selectLoadedFile && findLoadedFile != 3 && menuCurrent == MENU_BROWSE_ONLINEMEDIA)
			//return;

		int pagesize = ShownRows();

		if(indexFound >= pagesize)
		{
			int newIndex = (floor(indexFound/(float)pagesize)) * pagesize;

			if(newIndex + pagesize > browser.numEntries)
				newIndex = browser.numEntries - pagesize;

			if(newIndex < 0)
				newIndex = 0;

			browser.pageIndex = newIndex;
		} else
			browser.pageIndex = 0; // fixes music going back.
		browser.selIndex = entry;
		findLoadedFile = 2;
		foundArt = true;
	}
	BrowserUnlock();
	selectLoadedFile = false; // only try to select loaded file once
}

bool ParseDone()
{
	if(parsethread == LWP_THREAD_NULL || LWP_ThreadIsSuspended(parsethread))
		return true;

	return false;
}

int ParseJPEG()
{
	// Count how many JPEG files are found in the banner folder
	u32 count = 0;
	DIR *dir;
	struct dirent *entry = NULL;
	dir = opendir(WiiSettings.bannerFolder);
	if (dir != NULL) {
		while ((entry = readdir(dir)))
		{
			size_t length = strlen(entry->d_name);
			if (length > 4 && (strcasecmp(entry->d_name+length-4, ".JPG") == 0 ||
								strcasecmp(entry->d_name+length-5, ".JPEG") == 0 ||
								strcasecmp(entry->d_name+length-4, ".PNG") == 0))
			{
				count++;
				if(count > 9000)
					break;
			}
		}
	}
	return count;
}

//int tesy_num = 0;
//char tesy_cha[50] = { 0 };

static bool ParseDirEntries()
{
	if(!dirHandle)
		return false;

	char ext[7];
	char tmp[MAXJOLIET+1];
	struct dirent *entry = NULL;
	struct stat filestat;
	memset(&filestat, 0, sizeof(filestat)); // st_size was read uninitialised

	int i = 0;
	bool folderEnd = false;
	// what this area shows: the navigation's rule (browse_area.cpp), looked
	// up once per batch of entries
	const AreaShows *shows = AreaWhatItShows(menuCurrent);
	while(i < 20 && !parseHalt)
	{
		entry = readdir(dirHandle);

		if(entry == NULL)
		{
			folderEnd = true;
			break;
		}

		if(strcmp(entry->d_name, "..") == 0 || entry->d_name[0] == '.' || entry->d_name[0] == '$')
		{
			continue;
		}
		
		#ifdef _DIRENT_HAVE_D_TYPE
		if(entry->d_type==DT_DIR)
			filestat.st_mode = S_IFDIR;
		else
			filestat.st_mode = S_IFREG;

		#endif

		// skip this file if it's not an allowed extension 
		if(!S_ISDIR(filestat.st_mode))
		{
			GetExt(entry->d_name, ext);

			if(shows->subtitles && IsSubtitleExt(ext))
			{
				BROWSERENTRY *s_entry = AddEntrySubs();
				if(s_entry)
					s_entry->file = mem2_strdup(entry->d_name, MEM2_BROWSER);
				if(!s_entry || !s_entry->file) // no mem (s_entry was dereferenced while NULL)
				{
					DeleteEntrySubs(s_entry);						
					MessageShow(MSG_FOLDER_TOO_MANY);
					entry = NULL;
					break;						
				}	
			}

			if(!IsAllowedExt(ext) && (!IsPlaylistExt(ext)))
				continue;
		}

		// add the entry
		BROWSERENTRY *f_entry = AddEntryFiles();
		if(f_entry)
		{
			f_entry->file = mem2_strdup(entry->d_name, MEM2_BROWSER);
			if(!f_entry->file) // no mem
			{
				DeleteEntryFiles(f_entry);
				goto nomemParseDirEntries;
			}
			f_entry->length = filestat.st_size;
#ifdef _DIRENT_HAVE_D_STAT
			// readdir already fills in the stat of the entry (size, date)
			f_entry->length = entry->d_stat.st_size;
			f_entry->mtime = entry->d_stat.st_mtime;
#endif
			if(!S_ISDIR(filestat.st_mode) && strncmp(browser.dir, "dlna:", 5) == 0)
			{
				char trackpath[MAXPATHLEN];
				GetFullPath(f_entry, trackpath);
				f_entry->track = DLNAGetTrack(trackpath); // the folder is known: no request
			}
			// Music with "Song Names: Song Title" or sorted by track: tags
			// read before are used at once, also for the sorting of this
			// batch (the title thread reads the others)
			if(!S_ISDIR(filestat.st_mode) && shows->songTags &&
			   SongTagsNeeded() && IsAudioExt(ext) && f_entry->track == 0)
			{
				char titlepath[MAXPATHLEN], title[256];
				int track;
				GetFullPath(f_entry, titlepath);
				if(SongTagsLookup(titlepath, title, sizeof(title), &track))
				{
					f_entry->title = mem2_strdup(title, MEM2_BROWSER);
					f_entry->track = track;
				}
			}

			/* Video mode thumbnails */
			if(f_entry && WiiSettings.artwork && shows->artwork) {
				GetFullPath(f_entry, entry->d_name);
			//	sprintf(art_disp, entry->d_name); // Copy display name
			//	GetDisplay(f_entry, art_disp, 256);
				/* Remove the extension. */
				StripExt(entry->d_name);
				//NOTE: A folder will be assumed to have an extension if a period is detected.
				//An exception could be made, but more stuff in menu.cpp would need to be changed
				//so for now it's best to adjust folder names to avoid this issue.

				/* Add .thumb extension */
				strcat(entry->d_name, ".jpg");

				f_entry->xml = mem2_strdup(entry->d_name, MEM2_BROWSER);
				f_entry->image = mem2_strdup(entry->d_name, MEM2_BROWSER);
				//memset(locate_paths,0,strlen(locate_paths));
				//memset(actual_path,0,strlen(actual_path));
				//memset(art_disp,0,strlen(art_disp));
			}

			if(S_ISDIR(filestat.st_mode)) 
			{
				f_entry->type = TYPE_FOLDER;

				if(strcmp(entry->d_name, "..") == 0)
					snprintf(tmp, sizeof(tmp), "%s (%s)", gettext(" .."), GetParentDir());
				else
					snprintf(tmp, MAXJOLIET, "%s", f_entry->file);

				f_entry->display = mem2_strdup(tmp, MEM2_BROWSER);
				if(!f_entry->display) //no mem
				{
					DeleteEntryFiles(f_entry);
					goto nomemParseDirEntries;
				}
				f_entry->icon = ICON_FOLDER;
			}
			else
			{
				if(IsPlaylistExt(ext))
					f_entry->type = TYPE_PLAYLIST;

				f_entry->icon = ICON_NONE;

				if(shows->watchedMark)
				{
					f_entry->icon = f_entry->type == TYPE_FILE ? ICON_VIDEO : ICON_NONE; // new look
					// check if this file was watched
					GetFullPath(f_entry, entry->d_name);
					char *partitionlabel = GetPartitionLabel(entry->d_name);
					if(Player_FindRestorePoint(entry->d_name, partitionlabel))
						f_entry->icon = ICON_CHECK;
				}
				else if(shows->playlistMark)
				{
					// check if this file is in the playlist
					if(MusicPlaylistFind(f_entry))
						f_entry->icon = ICON_FILE_CHECKED;
					else
						f_entry->icon = ICON_FILE;
				}
			}
			i++;
		}
		else
		{
nomemParseDirEntries:		
			MessageShow(MSG_FOLDER_TOO_MANY);
			entry = NULL;
			break;
		}
	}

	// Sort the file list (WitFLIX: not in Online Media: the order of the list)
	if(i > 0 && browser.menu != MENU_BROWSE_ONLINEMEDIA)
		SortBrowser(&browser, FileSortCallback);

	// paused (SuspendParseThread): keep the folder open and the position, so
	// ResumeParseThread() goes on. Before, a pause closed the folder and the
	// list stayed cut (e.g. a cover loaded with LoadFile() while an SMB or FTP
	// folder was still being read, coming back from a video).
	if(parseHalt == 1 && !folderEnd)
	{
		UpdateBrowser();
		return false;
	}

	if(folderEnd || parseHalt)
	{
		if(parseHalt == 0)
		{
			if(browser.lastdir[0] != 0)
				FindDirectory(); // try to find and select the last directory
	
			if(findLoadedFile == 1)
				FindFile(); // try to find and select the last loaded file
			
			UpdateBrowser();
		}

		closedir(dirHandle); // close directory
		dirHandle = NULL;
		return false; // no more entries
	}
	UpdateBrowser();
	return true; // more entries
}

/***************************************************************************
 * ParseDirectory
 * 
 * Browse subdirectories
 **************************************************************************/
/****************************************************************************
 * CancelParse
 * Stops the parse thread and closes the folder it was reading. A pause
 * (SuspendParseThread) keeps the folder open to go on later: call this before
 * the file list is filled with something else.
 ***************************************************************************/
void CancelParse()
{
	SuspendParseThread();
	if(dirHandle)
	{
		closedir(dirHandle);
		dirHandle = NULL;
	}
}

int
ParseDirectory(bool waitParse)
{
	int retry = 1;
	int device = -1, devnum = -1;
	bool netRestarted = false; // fix301: the network is started again once

	CancelParse(); // a paused folder must not be read on into the new list
	ResetFiles(); // reset browser

	// a network folder can take long (a slow or vanished server): B stops it
	// and goes back to the list of sources, without the error (fix299)
	FindDevice(browser.dir, &device, &devnum);
	bool netFolder = (device == DEVICE_SMB || device == DEVICE_FTP || device == DEVICE_DLNA);

	// open the directory
	while(dirHandle == NULL && retry == 1)
	{
		if(netFolder)
			ShowNetWait();
		dirHandle = opendir(browser.dir);
		int openErr = errno;
		if(netFolder && EndNetWait())
		{
			if(dirHandle) // the server answered just after B: a part of the list only
			{
				closedir(dirHandle);
				dirHandle = NULL;
			}
			printf("browser: reading of %s stopped with B\n", browser.dir);
			return -1;
		}

		// the Wii itself lost the network (cable out): the network manager
		// starts it again and opens the source again; one more try before
		// saying anything (fix301)
		if(dirHandle == NULL && netFolder && !netRestarted && NetworkLost())
		{
			netRestarted = true;
			if(NetRecoverSource(device, devnum, false))
				continue;
		}

		if(dirHandle == NULL)
		{
			if(device == DEVICE_DLNA && openErr == ETIMEDOUT) // dlna.c: no answer (fix299)
				retry = MessageAskRetry(MSG_SERVER_NO_ANSWER);
			else
				retry = MessageAskRetry(MSG_FOLDER_OPEN, browser.dir);

			if(retry)
			{
				FindDevice(browser.dir, &device, &devnum);
				if(device == DEVICE_SD || device == DEVICE_USB)
					Remount(device, NOTSILENT);
				else if(netFolder) // the network manager decides what to open again
					NetRecoverSource(device, devnum, true);
			}
		}
	}

	// if we can't open the dir, try higher levels
	if (dirHandle == NULL)
	{
		char * devEnd = strrchr(browser.dir, '/');

		while(!IsDeviceRoot(browser.dir))
		{
			devEnd[0] = 0; // strip slash
			devEnd = strrchr(browser.dir, '/');

			if(devEnd == NULL)
				break;

			devEnd[1] = 0; // strip remaining file listing
			if(netFolder)
				ShowNetWait(); // a dead server: every level waits again (fix299)
			dirHandle = opendir(browser.dir);
			if(netFolder && EndNetWait())
			{
				if(dirHandle)
				{
					closedir(dirHandle);
					dirHandle = NULL;
				}
				return -1;
			}
			if (dirHandle)
				break;
		}
	}
	
	if(dirHandle == NULL)
		return -1;

	// add Up One Level
	BROWSERENTRY *f_entry = AddEntryFiles();
	
	if(!f_entry)
		return 0;

	f_entry->file = mem2_strdup("..", MEM2_BROWSER);
	if(!f_entry->file) // no mem
	{
		DeleteEntryFiles(f_entry);
		return 0;
	}
	f_entry->display = mem2_strdup(gettext(" .."), MEM2_BROWSER);
	if(!f_entry->display) // no mem
	{
		DeleteEntryFiles(f_entry);
		return 0;
	}
	f_entry->length = 0;
	f_entry->type = TYPE_FOLDER; // flag this as a dir
	f_entry->icon = ICON_FOLDER;
	
	// start parsing
	parseHalt = 0;
	findLoadedFile = 1;
	ParseDirEntries(); // index first 20 entries
	ResumeParseThread(); // index remaining entries

	if(waitParse) // wait for complete parsing
	{
		ShowAction("Loading...");
		while(!LWP_ThreadIsSuspended(parsethread)) usleep(THREAD_SLEEP);
		CancelAction();
	}

	printf("browser: %s open, %d entries so far\n", browser.dir, browser.numEntries); // the tests wait for it
	return browser.numEntries;
}

static bool cancelFileLoad = false;

void CancelFileOp()
{
	cancelFileLoad = true;
}

/****************************************************************************
 * LoadFile
 * 
 * Loads the file specified into the provided buffer
 ***************************************************************************/
size_t loadOffset = 0, loadSize = 0;

size_t LoadFile (char * buffer, size_t buffersize, char *filepath, bool silent)
{
	size_t readsize = 0;
	int retry = 1;
	FILE * file;
	cancelFileLoad = false;

	// stop checking if devices were removed/inserted
	// since we're loading a file
	SuspendDeviceThread();

	// halt parsing (a pause: it goes on at the end if a folder was being read)
	SuspendParseThread();
	bool resumeParse = (dirHandle != NULL);
	
	loadOffset = 0;

	// open the file
	while(retry)
	{
		if(!ChangeInterface(filepath, silent))
			break;

		file = fopen (filepath, "rb");

		if(!file)
		{
			if(silent)
				break;

			retry = MessageAskRetry(MSG_FILE_OPEN);
			continue;
		}

		fseeko(file,0,SEEK_END);
		loadSize = ftello(file);
		fseeko(file,0,SEEK_SET);
		
		if(loadSize < buffersize)
		{
			while(!feof(file))
			{
				if(!silent)
					ShowProgress ("Loading...", loadOffset, loadSize);
				readsize = fread (buffer + loadOffset, 1, 4096, file); // read in next chunk
	
				if(readsize <= 0)
					break; // reading finished (or failed)
	
				loadOffset += readsize;
	
				if(cancelFileLoad)
				{
					cancelFileLoad = false;
					loadOffset = 0;
					break;
				}
			}
		}
		fclose (file);
		loadSize = loadOffset;
		retry = 0;

		if(!silent)
			CancelAction();
	}

	// go back to checking if devices were inserted/removed
	ResumeDeviceThread();
	if(!silent)
		CancelAction();

	size_t res = loadSize;
	loadSize = 0;
	loadOffset = 0;
	if(resumeParse && dirHandle)
		ResumeParseThread(); // finish reading the folder
	return res;
}

/****************************************************************************
 * IsLocalPath: the path is on the SD card or a USB device (sd1:, usb1:...),
 * where SaveFile writes safely (docs/SAFE-SAVING.md)
 ***************************************************************************/
static bool IsLocalPath(const char *path)
{
	return strncmp(path, "sd", 2) == 0 || strncmp(path, "usb", 3) == 0;
}

/****************************************************************************
 * LoadSavedFile
 *
 * A file WiiMC+ saves itself (settings.xml, restore_points): the best copy
 * there is, the file or, after a power cut, its .tmp or .bak
 * (docs/SAFE-SAVING.md). No messages. A 0 follows the data in buffer.
 ***************************************************************************/
size_t LoadSavedFile(char *buffer, size_t buffersize, char *filepath, SafeFrom *from)
{
	size_t size = 0;
	if(from)
		*from = SAFE_FROM_NONE;

	SuspendDeviceThread();
	SuspendParseThread();
	bool resumeParse = (dirHandle != NULL);

	bool reached = ChangeInterface(filepath, SILENT);
	DeviceUSBUse(filepath, true); // the network does not start meanwhile
	if(reached)
		size = SafeLoadFile(buffer, buffersize, filepath, from);
	DeviceUSBUse(filepath, false);
	if(!size && IsLocalPath(filepath))
		NoteLocalFile(reached ? "not loaded:" : "not loaded (device not reachable):", filepath);

	ResumeDeviceThread();
	if(resumeParse && dirHandle)
		ResumeParseThread();
	return size;
}

/****************************************************************************
 * SaveFile
 * 
 * Writes the provided buffer to the specified filepath. On the SD card and
 * USB devices safely: see SafeWriteFile (docs/SAFE-SAVING.md)
 ***************************************************************************/
size_t SaveFile (char * buffer, char *filepath, size_t datasize, bool silent)
{
	size_t written = 0;
	size_t writesize, nextwrite;
	int retry = 1;
	FILE * file;

	if(datasize == 0)
	{
		// nothing to write: only an empty restore_points (the last restore
		// point was removed). On SD/USB the file is emptied, safely, so the
		// old points do not come back at the next start; elsewhere nothing
		// is done. Still 0: no data written
		if(IsLocalPath(filepath))
		{
			SuspendDeviceThread();
			SuspendParseThread();
			bool resumeEmpty = (dirHandle != NULL);
			if(ChangeInterface(filepath, SILENT))
			{
				DeviceUSBUse(filepath, true);
				SafeWriteFile(filepath, "", 0);
				DeviceUSBUse(filepath, false);
			}
			if(!ExitRequested)
				ResumeDeviceThread();
			if(resumeEmpty && dirHandle && !ExitRequested)
				ResumeParseThread();
		}
		return 0;
	}

	ShowAction("Saving...");

	// stop checking if devices were removed/inserted
	// since we're saving a file
	SuspendDeviceThread();

	// halt parsing (a pause: it goes on at the end if a folder was being read)
	SuspendParseThread();
	bool resumeParse = (dirHandle != NULL);

	while(!written && retry)
	{
		if(!ChangeInterface(filepath, silent))
		{
			if(IsLocalPath(filepath))
				NoteLocalFile("not saved (device not reachable):", filepath);
			break;
		}

		if(IsLocalPath(filepath))
		{
			// SD and USB: through file.tmp, the old file kept until the new
			// one is complete (a power cut cannot leave half a file)
			DeviceUSBUse(filepath, true); // the network does not start meanwhile
			if(SafeWriteFile(filepath, buffer, datasize))
				written = datasize;
			DeviceUSBUse(filepath, false);
		}
		else
		{
			file = fopen (filepath, "wb");

			if(!file)
			{
				if(silent)
					break;

				retry = MessageAskRetry(MSG_FILE_CREATE);
				continue;
			}
			while(written < datasize)
			{
				if(datasize - written > 4096) nextwrite=4096;
				else nextwrite = datasize-written;
				writesize = fwrite (buffer+written, 1, nextwrite, file);
				if(writesize != nextwrite) break; // write failure
				written += writesize;
			}
			fclose (file);
		}

		if(written != datasize) written = 0;

		if(silent)
			break;

		if(!written)
		{
			NoteLocalFile("not saved:", filepath);
			retry = MessageAskRetry(MSG_FILE_SAVE);
		}
	}

	// go back to checking if devices were inserted/removed
	if(!ExitRequested)
		ResumeDeviceThread();

	CancelAction();
	if(resumeParse && dirHandle && !ExitRequested)
		ResumeParseThread(); // finish reading the folder
    return written;
}

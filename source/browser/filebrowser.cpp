/****************************************************************************
 * WiiMC
 * Tantric 2009-2012
 *
 * filebrowser.cpp
 *
 * Generic file routines - reading, writing, browsing
 ***************************************************************************/

#include <gccore.h>
#include <ogc/mutex.h>
#include <ogc/machine/processor.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <wiiuse/wpad.h>
#include <sys/dir.h>
#include <dirent.h>
#include <string>
#include <vector>
using namespace std;

#include "filebrowser.h"
#include "userlists.h"
#include "wiimc.h"
#include "menu.h"
#include "messages.h" // MessageShow, MessageAskRetry (docs/ERRORS.md)
#include "fileop.h"
#include "utils/gettext.h"
#include "devices/netmanager.h" // NetCheckPath: why a network source is empty
#include "networkop.h"
#include "settings.h"
#include "utils/mem2_manager.h"
#include "devices/dlna.h"
#include "mylists.h"

BROWSER browser;
BROWSER browserSubs;
BROWSER browserVideos;
BROWSER browserMusic;
BROWSER browserOnlineMedia;

static std::vector<std::string> browserHistory; // browser.dir history - for nested playlists

/****************************************************************************
 * BrowserLock / BrowserUnlock
 * One lock for all the browser lists (see filebrowser.h). Before it the GUI
 * thread could draw the file list while the main thread freed it: crash in
 * GetDisplay() with an entry pointer of 0x10.
 ***************************************************************************/
static mutex_t browserMutex = LWP_MUTEX_NULL;
static volatile lwp_t browserOwner = LWP_THREAD_NULL; // who holds it (recursive: browserDepth)
static volatile int browserDepth = 0;

void BrowserLock()
{
	if(browserMutex == LWP_MUTEX_NULL) // first use (threads are running by then)
	{
		u32 level;
		_CPU_ISR_Disable(level);
		if(browserMutex == LWP_MUTEX_NULL)
			LWP_MutexInit(&browserMutex, true);
		_CPU_ISR_Restore(level);
	}
	LWP_MutexLock(browserMutex);
	if(browserDepth++ == 0)
		browserOwner = LWP_GetSelf();
}

void BrowserUnlock()
{
	if(--browserDepth == 0)
		browserOwner = LWP_THREAD_NULL;
	LWP_MutexUnlock(browserMutex);
}

// whether this thread holds the lock (gui_window: a window changed by a
// thread holding it cannot stop the GUI, which may be waiting for it)
bool BrowserLockHeldByMe()
{
	return browserDepth > 0 && browserOwner == LWP_GetSelf();
}

// For code that kept an entry pointer while the lock was free: true if the
// entry is still in the list. Hold the lock until the entry is used.
bool BrowserHasEntry(BROWSER *info, BROWSERENTRY *entry)
{
	bool found = false;
	BrowserLock();
	for(BROWSERENTRY *e = info->first; e && entry; e = e->next)
		if(e == entry) { found = true; break; }
	BrowserUnlock();
	return found;
}

void BrowserInit(BROWSER *info)
{
	info->first=info->last=info->selIndex=NULL;
	info->numEntries=0;
	info->pageIndex=0;
	info->dir[0]='\0';
	info->lastdir[0]='\0';
}


/****************************************************************************
 * Reset()
 * Clears the browser memory
 ***************************************************************************/
static void Reset(BROWSER *info)
{
	BROWSERENTRY *i,*n;
	BrowserLock();
	i=info->first;

	// empty the list before freeing its entries: the GUI thread (music bar)
	// reads browser.selIndex and must find NULL, not an entry being freed
	info->numEntries = 0;
	info->selIndex = NULL;
	info->pageIndex = 0;
	info->first = NULL;
	info->last = NULL;

	while(i!=NULL)
	{
		mem2_free(i->file, MEM2_BROWSER);
		mem2_free(i->url, MEM2_BROWSER);
		mem2_free(i->display, MEM2_BROWSER);
		mem2_free(i->xml, MEM2_BROWSER);
		mem2_free(i->year, MEM2_BROWSER);
		mem2_free(i->desc, MEM2_BROWSER);
		mem2_free(i->image, MEM2_BROWSER);
		mem2_free(i->title, MEM2_BROWSER);
		n=i->next;
		mem2_free(i, MEM2_BROWSER);
		i=n;
	}

	info->numEntries = 0;
	info->selIndex = NULL;
	info->pageIndex = 0;
	info->first = NULL;
	info->last = NULL;
	BrowserUnlock();
}

void SortBrowser(BROWSER *_browser, int ( * comparator ) ( const void *, const void * ) )
{
	/* preform a bubble sort on the list */
	BROWSERENTRY *a = NULL;
	BROWSERENTRY *b = NULL; 
	BROWSERENTRY *e = NULL; 
	BROWSERENTRY *tmp = NULL; 
	BROWSERENTRY *tmp2 = NULL; 
	BrowserLock();
	BROWSERENTRY *head = _browser->first;
	BROWSERENTRY *tail = _browser->last;
	int pos;
	if(!head)
	{
		BrowserUnlock();
		return;
	}
	/*  tmp2 <-> a <-> b <-> tmp */
	while(e != head->next) 
	{
		a = head;
		b = a->next;
		while(a != e) 
		{
			if(comparator(a,b)>0)
			{	   
				pos=a->pos;
				tmp = b->next;
				tmp2 = a->prior;
				b->next = a;
				b->prior = tmp2;
				if(tmp2) tmp2->next = b;
				a->next = tmp;
				a->prior = b;
				if(tmp) tmp->prior = a;
				if(!tmp2) head = b;
				if(!tmp) tail = a;
				a->pos=b->pos;
				b->pos=pos;
			} 
			else 
			{
				a = a->next;
			}
			b = a->next;
			if(b == e) e = a;
		}
	}
	_browser->first = head;
	_browser->last = tail;
	BrowserUnlock();
}

static void ResetSubs() { Reset(&browserSubs); }
void ResetFiles() {	ResetSubs(); Reset(&browser); }
void ResetVideos() { Reset(&browserVideos); }
void ResetMusic() { Reset(&browserMusic); }
void ResetOnlineMedia() { Reset(&browserOnlineMedia); }

static BROWSERENTRY *AddEntry(BROWSER *info)
{
	if(mem2_size(MEM2_BROWSER) < 8192)
		return NULL;

	BROWSERENTRY *last_entry, *new_entry;

	new_entry = (BROWSERENTRY *)mem2_calloc(1, sizeof(BROWSERENTRY), MEM2_BROWSER);
	
	if(!new_entry)
		return NULL;

	BrowserLock();
	last_entry = info->last;
	if(last_entry==NULL)
		info->first = new_entry;
	else
		last_entry->next = new_entry;

	new_entry->prior = last_entry;
	info->last = new_entry;
	new_entry->pos=info->numEntries;
	info->numEntries++;
	BrowserUnlock();
	return new_entry;
}

BROWSERENTRY * AddEntryFiles() { return AddEntry(&browser); }
BROWSERENTRY * AddEntrySubs() { return AddEntry(&browserSubs); }
BROWSERENTRY * AddEntryVideos() { return AddEntry(&browserVideos); }
BROWSERENTRY * AddEntryMusic() { return AddEntry(&browserMusic); }
BROWSERENTRY * AddEntryOnlineMedia() { return AddEntry(&browserOnlineMedia); }

bool DeleteEntry(BROWSER *info, BROWSERENTRY *entry)
{
	BROWSERENTRY *i,*p,*n;
	if(!entry) return false;
	BrowserLock();
	i = info->first;
	while(i)
	{
		if (i == entry)
		{
			p=i->prior;
			n=i->next;
			if(!p) //first
				info->first = n;
			else 
				p->next=n;
			if(!n) //last	
				info->last =p;
			else
				n->prior=p;
			
			mem2_free(i->file, MEM2_BROWSER);
			mem2_free(i->url, MEM2_BROWSER);
			mem2_free(i->display, MEM2_BROWSER);
			mem2_free(i->xml, MEM2_BROWSER);
			mem2_free(i->year, MEM2_BROWSER);
			mem2_free(i->desc, MEM2_BROWSER);
			mem2_free(i->image, MEM2_BROWSER);
			mem2_free(i->title, MEM2_BROWSER);
			mem2_free(i, MEM2_BROWSER);
			BrowserUnlock();
			return true;
		}
		i=i->next;
	}	
	BrowserUnlock();
	return false;
}

bool DeleteEntryFiles(BROWSERENTRY *entry) { return DeleteEntry(&browser, entry); }
bool DeleteEntrySubs(BROWSERENTRY *entry) { return DeleteEntry(&browserSubs, entry); }
bool DeleteEntryVideos(BROWSERENTRY *entry) { return DeleteEntry(&browserVideos, entry); }
bool DeleteEntryMusic(BROWSERENTRY *entry) { return DeleteEntry(&browserMusic, entry); }
bool DeleteEntryOnlineMedia(BROWSERENTRY *entry) { return DeleteEntry(&browserOnlineMedia, entry); }

int EntryDistance(BROWSERENTRY * p1,BROWSERENTRY * p2)
{
	int pos;
	if(!p1 || !p2) return 0;
	pos= p1->pos - p2->pos;
	if(pos<0) return -pos;
	return pos;
}

int EntryPosition(BROWSER *info, BROWSERENTRY * i)
{
	if(!i)
		return -1;
	return i->pos;
}

BROWSERENTRY * PositionToEntry(BROWSER *info, int pos)
{
	BROWSERENTRY *entry;
	if(!info) return NULL;
	entry=info->first;
	for(int j=0;entry && j<pos;j++)
	{
		entry = entry->next;
	}
	return entry;
}

// Subtitle files of the folder, read by MPlayer (subreader.c, MPlayer thread)
// while the main thread may empty the list. The next one is found again by
// position, under the lock, at every call: keeping a pointer to it between
// calls could leave a pointer to a freed entry.
static int sub_next = 0;

extern "C" {

void BrowserGetSubInit()
{
	sub_next = 0;
}

// filename is the d_name of a struct dirent
char * BrowserGetSub(char *filename)
{
	char *found = NULL;

	BrowserLock();
	BROWSERENTRY *i = browserSubs.first;
	for(int j = 0; i && j < sub_next; j++)
		i = i->next;
	if(i && i->file)
	{
		snprintf(filename, sizeof(((struct dirent *)0)->d_name), "%s", i->file);
		sub_next++;
		found = filename;
	}
	BrowserUnlock();
	return found;
}

int BrowserFindSub(char *path)
{
	if(!path || path[0] == 0)
		return 0;

	int found = 0;
	BrowserLock();
	BROWSERENTRY *i;
	i = browserSubs.first;
	while(i)
	{
		if (i->file && strcasecmp(i->file, path) == 0)
		{
			found = 1;
			break;
		}
		i=i->next;
	}	
	BrowserUnlock();

	return found;
}

}

void BrowserHistoryStore(char *path)
{
	string newStr(path);
	browserHistory.push_back(newStr);
}

const char * BrowserHistoryRetrieve()
{
	if(browserHistory.empty())
		return "";

	return browserHistory.back().c_str();
}

void BrowserHistoryDiscard()
{
	if(browserHistory.empty())
		return;

	browserHistory.pop_back();
}

void BrowserHistoryClear()
{
	if(browserHistory.empty())
		return;

	browserHistory.clear();
}

void PopulateVideoPlaylist()
{
	if(!WiiSettings.autoPlayNextVideo)
		return;

	char tmp[MAXPATHLEN];

	BrowserLock(); // the folder list may still be filled by the parse thread
	BROWSERENTRY *i;
	i=browser.first;
	while(i!=NULL)
	{
		if(!i->file || i->type != TYPE_FILE) //|| strncmp(i->file, "http://www.youtube.com", 22) == 0)
		{
			i=i->next;
			continue;
		}

		BROWSERENTRY *entry = AddEntryVideos();
		if(!entry)
			break;

		GetFullPath(i, tmp);
		entry->file = mem2_strdup(tmp, MEM2_BROWSER);
		if(!entry->file) // no mem
		{
			DeleteEntryVideos(entry);
			break;
		}	
		entry->seconds = i->seconds; // the next video keeps the length its list gave
		// ...and its name: played one after the other, an episode of Online
		// Media showed the end of its address (user 29/11)
		if(i->display && i->display[0])
			entry->display = mem2_strdup(i->display, MEM2_BROWSER);
		if(browser.selIndex == i) browserVideos.selIndex = entry;
		i=i->next;
	}
	if(browserVideos.selIndex) browserVideos.selIndex = browserVideos.selIndex->next;
	BrowserUnlock();
}

/****************************************************************************
 * The length a web list gave for a file (RiiTube: a fragmented MP4 tells
 * none, user 28/11): looked for among the rows shown, then among the videos
 * played one after the other. 0: no row of a list for this file
 ***************************************************************************/
static int SecondsIn(BROWSER *info, const char *file)
{
	for(BROWSERENTRY *e = info->first; e; e = e->next)
		if(e->seconds > 0 && e->file && strcmp(e->file, file) == 0)
			return e->seconds;
	return 0;
}

int BrowserListSeconds(const char *file)
{
	if(!file || !file[0])
		return 0;
	BrowserLock();
	int s = SecondsIn(&browser, file);
	if(s == 0)
		s = SecondsIn(&browserVideos, file);
	BrowserUnlock();
	return s;
}

/****************************************************************************
 * Where the user was in a folder: the row chosen and its place on the screen,
 * for the last folders seen. Coming back to one (B out of a video, ".." from a
 * folder inside it) the list shows the same rows with the same row chosen.
 * Before, the page was worked out again (whole pages from the top: the chosen
 * row moved up or down) or, when that was not done, the list started from
 * the top
 ***************************************************************************/
#define VIEW_MEMORY 24

typedef struct
{
	char dir[MAXPATHLEN];
	char sel[MAXPATHLEN]; // file of the entry chosen
	int row;              // its row on the screen (0 = first shown)
	u32 used;             // for the least recently used
} FolderView;

static FolderView views[VIEW_MEMORY];
static u32 viewClock = 0;

// the key of a folder: the area and the path. The top of a list has an empty
// path in every area (the sources; in Online Media the top of the list), so
// the area keeps them apart
static void ViewKey(char *key, int len)
{
	snprintf(key, len, "%d|%s", menuCurrent, browser.dir);
}

void BrowserRememberView()
{
	BrowserLock();
	BROWSERENTRY *sel = browser.selIndex;
	char key[MAXPATHLEN];
	ViewKey(key, sizeof(key));
	if(sel && sel->file)
	{
		int slot = -1, oldest = 0;
		for(int i = 0; i < VIEW_MEMORY; i++)
		{
			if(views[i].dir[0] && strcmp(views[i].dir, key) == 0) { slot = i; break; }
			if(views[i].used < views[oldest].used) oldest = i;
		}
		if(slot < 0)
			slot = oldest;
		snprintf(views[slot].dir, MAXPATHLEN, "%s", key);
		snprintf(views[slot].sel, MAXPATHLEN, "%s", sel->file);
		views[slot].row = sel->pos - browser.pageIndex;
		views[slot].used = ++viewClock;
	}
	BrowserUnlock();
}

// the folder now in the list was seen before, and the entry remembered there
// is "chosen" (the folder we come back from, the video we come back from):
// back to that view. Called with BrowserLock held, once the folder is read;
// true if done
bool browserBackFromList = false; // set when leaving a list (a link of onlinemedia.xml, a list from the web)

bool BrowserRestoreView(int pagesize, const char *chosen)
{
	// back from a list: the address we left may not be the one of the entry
	// (the server redirected it), so the entry remembered is taken as it is
	bool any = browserBackFromList;
	browserBackFromList = false;
	if(!any && (!chosen || !chosen[0]))
		return false;
	char key[MAXPATHLEN];
	ViewKey(key, sizeof(key));
	for(int i = 0; i < VIEW_MEMORY; i++)
	{
		if(!views[i].dir[0] || strcmp(views[i].dir, key) != 0)
			continue;
		if(!any && strcmp(views[i].sel, chosen) != 0)
			return false; // another entry: as before
		for(BROWSERENTRY *e = browser.first; e; e = e->next)
		{
			if(!e->file || strcmp(e->file, views[i].sel) != 0)
				continue;
			int top = e->pos - views[i].row;
			if(top + pagesize > browser.numEntries)
				top = browser.numEntries - pagesize;
			if(top < 0)
				top = 0;
			browser.pageIndex = top;
			browser.selIndex = e;
			views[i].used = ++viewClock;
			return true;
		}
		return false; // that entry is gone: as before
	}
	return false;
}

/****************************************************************************
 * UpdateDirName()
 * Update curent directory name for file browser
 ***************************************************************************/
static int UpdateDirName()
{
	// the entry chosen when A was pressed, kept for the whole function.
	// Connecting to a share shows a progress window, and closing it enables
	// the list again while we are still here: the pointer moving down meant
	// the row below became browser.selIndex, and the path was then built from
	// it (fix308: Samba pressed, the FTP site under it was opened too)
	BROWSERENTRY *sel = browser.selIndex;
	if(!browser.first || !sel)
		return 1;
	BrowserRememberView(); // where we are, for coming back

	// we are in a playlist, and have nowhere to go back to but the device listing
	if(sel == browser.first && (!sel->file || strlen(sel->file) == 0))
	{
		browser.dir[0] = 0;
		BrowserHistoryClear();
		return 1;
	}

	// exiting a playlist - return to specified location
	if(sel == browser.first && sel->file[0] != '.' && browser.dir[0] != 0)
	{
		strcpy(browser.lastdir, browser.dir);
		strcpy(browser.dir, sel->file);
		BrowserHistoryDiscard();
		browserBackFromList = true; // the list we came from chosen again, as it was
		return 1;
	}
	
	// something went wrong, let's reset everything
	if(!sel->file)
	{
		browser.dir[0] = 0;
		BrowserHistoryClear();
		return 1;
	}

	// entering a playlist - this is handled when the playlist is parsed
	if(sel->type == TYPE_PLAYLIST || 
		IsWebAddress(sel->file))
	{
		BrowserHistoryStore(browser.dir);
		GetFullPath(sel, browser.dir);
		return 1;
	}

	// current directory doesn't change
	if (strcmp(sel->file,".") == 0)
	{
		return 0;
	}
	// go up to parent directory
	else if (strcmp(sel->file,"..") == 0)
	{
		// already at the top level
		if(IsDeviceRoot(browser.dir))
		{
			strcpy(browser.lastdir, browser.dir);
			browser.lastdir[strlen(browser.lastdir)-1] = 0; // strip trailing slash
			browser.dir[0] = 0; // remove device - we are going to the device listing screen
		}
		else
		{
			// determine last subdirectory namelength
			int size = strlen(browser.dir);
			browser.dir[--size] = 0; // remove trailing slash
			char *test = strrchr(browser.dir,'/');

			if(test == NULL)
			{
				strcpy(browser.lastdir, browser.dir);
				browser.dir[0] = 0;
			}
			else
			{
				strcpy(browser.lastdir, ++test); // record last folder
				*test = 0; // remove last subdirectory name
			}
		}
		return 1;
	}

	if(menuCurrent != MENU_BROWSE_ONLINEMEDIA && browser.dir[0] == 0)
	{
		// try to switch to device
		if(!ChangeInterface(sel->file, NOTSILENT))
			return -1;
	}

	// Open directory

	// test new directory namelength
	if ((strlen(browser.dir)+1+strlen(sel->file)) < MAXPATHLEN)
	{
		if(sel->type != TYPE_PLAYLIST)
		{
			// update current directory name
			// appending in place: sprintf with the destination also as source is undefined
			strcat(browser.dir, sel->file);
			strcat(browser.dir, "/");
		}
		return 1;
	}
	else
	{
		MessageShow(MSG_FOLDER_NAME_LONG);
		return -1;
	}
}

static char parentdir[1024];

char *GetParentDir()
{
	int size = strlen(browser.dir);
	strcpy(parentdir, browser.dir);
	parentdir[--size] = 0;
	char *test = strrchr(parentdir,'/');

	if(test == NULL)
		return (char *)"";

	*test = 0; // remove last subdirectory name
	return parentdir;
}

/****************************************************************************
 * BrowserChangeFolder
 *
 * Update current directory and set new entry list if directory has changed
 ***************************************************************************/
int BrowserChangeFolder(bool updateDir, bool waitParse)
{
	// one "Please wait" window for every step (network, connection, reading),
	// the list disabled until the end (fix311)
	ActionSession session;

	if(updateDir && !UpdateDirName())
		return -1;

	if(!(menuCurrent == MENU_BROWSE_ONLINEMEDIA && IsOnlineMediaPath(browser.dir)))
		CleanupPath(browser.dir);

	CancelParse(); // halt parsing; the list is about to be filled again

	bool isPlaylist = false;

	if(browser.dir[0] != 0)
	{
		bool mounted = ChangeInterface(browser.dir, NOTSILENT);
		if(mounted)
		{
			char ext[7];
			GetExt(browser.dir, ext);
			isPlaylist = IsPlaylistExt(ext);
		}
		else if(menuCurrent != MENU_BROWSE_ONLINEMEDIA)
		{
			browser.dir[0] = 0;
		}
	}

	if(isPlaylist || (strlen(browser.dir) > 10 && IsWebAddress(browser.dir)))
	{
		int res = ParsePlaylistFile();

		if(res > 0)
		{
			UpdateBrowser();
			return browser.numEntries;
		}

		// parsing failed - setup last browser dir
		strcpy(browser.dir, BrowserHistoryRetrieve());
		BrowserHistoryDiscard();

		if(browser.numEntries > 0) // parsing failed, but we held onto the last listing
		{
			UpdateBrowser();
			return res; // so we can return without any more work required
		}
	}

	ResetFiles();

	if(menuCurrent == MENU_BROWSE_ONLINEMEDIA)
	{
		RefreshMyLists(); // a list added from the PC appears at once
		return ParseOnlineMedia();
	}

	if(browser.dir[0] != 0)
	{
		bool dlnaRoot = (strcmp(browser.dir, "dlna:/") == 0);

		if(dlnaRoot)
			ShowAction("Searching for media servers...");
		ParseDirectory(waitParse);
		if(dlnaRoot)
		{
			CancelAction();
			if(DLNAServerCount() == 0)
			{
				SaveDebugLog("No DLNA server found", browser.dir);
				// why: the network manager says (the servers are in the home
				// network: only the Wii's own network counts; fix305)
				if(NetCheckPath("dlna") == NET_PATH_WII_DOWN)
					MessageShow(MSG_NET_NOT_CONNECTED, NULL, "DLNA / UPnP");
				else
					MessageShow(MSG_DLNA_NO_SERVER);
				// nothing to show: back to the list of sources instead of an
				// empty folder with only ".." (fix305)
				ResetFiles();
				browser.dir[0] = 0;
			}
		}
	}

	if(browser.numEntries > 0)
	{
		UpdateBrowser();
		return browser.numEntries;
	}

	browser.dir[0] = 0;

	int i;
	char tmp[200];

	if(isInserted[DEVICE_SD])
	{
		for(i=0; i < MAX_DEVICES; i++)
		{
			if(part[DEVICE_SD][i].type > 0)
			{
				BROWSERENTRY *entry;
				entry=AddEntryFiles();
				
				snprintf(tmp, sizeof(tmp), "%s:", part[DEVICE_SD][i].mount);
				entry->file = mem2_strdup(tmp, MEM2_BROWSER);

				if(strlen(part[DEVICE_SD][i].name) > 0)
					snprintf(tmp, sizeof(tmp), "%s - %s", gettext("SD"), part[DEVICE_SD][i].name);
				else if(i == 0 && part[DEVICE_SD][1].type == 0) // only one SD partition
					snprintf(tmp, sizeof(tmp), "SD Card");
				else
					snprintf(tmp, sizeof(tmp), "%s (%d)", gettext("SD Card"), i+1);

				entry->display = mem2_strdup(tmp, MEM2_BROWSER);
				entry->length = 0;
				entry->type = TYPE_FOLDER; // flag this as a dir
				entry->icon = ICON_SD;
			}
		}
	}

	if(isInserted[DEVICE_USB])
	{
		for(i=0; i < MAX_DEVICES; i++)
		{
			if(part[DEVICE_USB][i].type > 0)
			{
				BROWSERENTRY *entry;
				entry=AddEntryFiles();

				snprintf(tmp, sizeof(tmp), "%s:", part[DEVICE_USB][i].mount);
				entry->file = mem2_strdup(tmp, MEM2_BROWSER);

				if(strlen(part[DEVICE_USB][i].name) > 0)
					snprintf(tmp, sizeof(tmp), "%s - %s", gettext("USB"), part[DEVICE_USB][i].name);
				else if(i == 0 && part[DEVICE_USB][1].type == 0) // only one USB partition
					snprintf(tmp, sizeof(tmp), "USB Mass Storage");
				else
					snprintf(tmp, sizeof(tmp), "%s (%d)", gettext("USB Mass Storage"), i+1);

				entry->display = mem2_strdup(tmp, MEM2_BROWSER);
				entry->length = 0;
				entry->type = TYPE_FOLDER; // flag this as a dir
				entry->icon = ICON_USB;
			}
		}
	}

	if(!WiiSettings.dvdDisabled && isInserted[DEVICE_DVD])
	{		
		BROWSERENTRY *entry;
		entry=AddEntryFiles();
		
		entry->file = mem2_strdup("dvd:", MEM2_BROWSER);
		entry->display = mem2_strdup("Data DVD", MEM2_BROWSER);
		entry->length = 0;
		entry->type = TYPE_FOLDER;
		entry->icon = ICON_DVD;
	}

	for(i=0; i < MAX_SHARES; i++)
	{
		if(WiiSettings.smbConf[i].share[0] != 0)
		{
			BROWSERENTRY *entry;
			entry=AddEntryFiles();

			snprintf(tmp, sizeof(tmp), "smb%d:", i+1);
			entry->file = mem2_strdup(tmp, MEM2_BROWSER);
			
			if(WiiSettings.smbConf[i].displayname[0] != 0)
				snprintf(tmp, sizeof(tmp), "%s", WiiSettings.smbConf[i].displayname);
			else
				snprintf(tmp, sizeof(tmp), "%s", WiiSettings.smbConf[i].share);
			
			entry->display = mem2_strdup(tmp, MEM2_BROWSER);
			entry->length = 0;
			entry->type = TYPE_FOLDER; // flag this as a dir
			entry->icon = ICON_SMB;
		}
	}

	for(i=0; i < MAX_SHARES; i++)
	{
		if(WiiSettings.ftpConf[i].ip[0] != 0)
		{
			BROWSERENTRY *entry;
			entry=AddEntryFiles();

			snprintf(tmp, sizeof(tmp), "ftp%d:", i+1);
			entry->file = mem2_strdup(tmp, MEM2_BROWSER);
			
			if(WiiSettings.ftpConf[i].displayname[0] != 0)
				snprintf(tmp, sizeof(tmp), "%s", WiiSettings.ftpConf[i].displayname);
			else
				snprintf(tmp, sizeof(tmp), "%s@%s/%s", WiiSettings.ftpConf[i].user[0] ? WiiSettings.ftpConf[i].user : "anonymous", WiiSettings.ftpConf[i].ip, WiiSettings.ftpConf[i].folder);
			
			entry->display = mem2_strdup(tmp, MEM2_BROWSER);
			entry->length = 0;
			entry->type = TYPE_FOLDER; // flag this as a dir
			entry->icon = ICON_FTP;
		}
	}
	// media servers on the network (found when the folder is opened)
	if(0) // WitFLIX: DLNA hidden
	{
		BROWSERENTRY *entry;
		entry=AddEntryFiles();
		if(entry)
		{
			entry->file = mem2_strdup("dlna:", MEM2_BROWSER);
			entry->display = mem2_strdup("DLNA / UPnP", MEM2_BROWSER);
			entry->length = 0;
			entry->type = TYPE_FOLDER;
			entry->icon = ICON_SMB;
		}
	}

	if(browser.lastdir[0] != 0)
		FindDirectory(); // try to find and select the last directory

	UpdateBrowser();
	return browser.numEntries;
}

/****************************************************************************
 * BrowserPathLabel (fix321): where the list is, for the line above it:
 * "SMB: Casa > Serie > Casa Keaton". The source by its name in the list of
 * sources; a long path loses its middle, the source and the last folders
 * stay. Empty on the list of sources
 ***************************************************************************/
// new look (the drafts): "SMB prova \u203a Anime \u203a Golden Boy", the source by its name only
#define PATH_SEP "\xe2\x80\xba"
#define PATH_LABEL_MAX 50 // characters that fit beside the Sources button

static void PathLabelJoin(char *out, int len, const char *source, const char *folders);

void BrowserPathLabel(char *out, int len)
{
	out[0] = 0;
	const char *dir = browser.dir;
	const char *colon = strchr(dir, ':');
	if(dir[0] == 0 || !colon)
		return;

	char source[120];
	int dev = colon - dir;
	int n = atoi(dir + 3);
	if(strncmp(dir, "smb", 3) == 0 && n >= 1 && n <= MAX_SHARES)
		snprintf(source, sizeof(source), "%s", WiiSettings.smbConf[n-1].displayname[0] ?
			WiiSettings.smbConf[n-1].displayname : WiiSettings.smbConf[n-1].share);
	else if(strncmp(dir, "ftp", 3) == 0 && n >= 1 && n <= MAX_SHARES)
		snprintf(source, sizeof(source), "%s", WiiSettings.ftpConf[n-1].displayname[0] ?
			WiiSettings.ftpConf[n-1].displayname : WiiSettings.ftpConf[n-1].ip);
	else if(strncmp(dir, "dlna", 4) == 0)
		snprintf(source, sizeof(source), "DLNA");
	else if(strncmp(dir, "sd", 2) == 0)
		snprintf(source, sizeof(source), "SD");
	else if(strncmp(dir, "usb", 3) == 0)
		snprintf(source, sizeof(source), "USB");
	else if(strncmp(dir, "dvd", 3) == 0)
		snprintf(source, sizeof(source), "DVD");
	else
		snprintf(source, sizeof(source), "%.*s", dev, dir);

	// the folders, " > " between them
	char folders[1024] = "";
	const char *p = colon + 1;
	while(*p)
	{
		while(*p == '/')
			p++;
		const char *end = strchr(p, '/');
		int l = end ? end - p : (int)strlen(p);
		if(l > 0)
		{
			int used = strlen(folders);
			snprintf(folders + used, sizeof(folders) - used, " " PATH_SEP " %.*s", l, p);
		}
		p += l;
	}

	PathLabelJoin(out, len, source, folders);
}

// source + " > folder > folder", the middle cut if too long
static void PathLabelJoin(char *out, int len, const char *source, const char *folders)
{
	int room = PATH_LABEL_MAX - (int)strlen(source);
	const char *tail = folders;
	if((int)strlen(folders) > room && room > 10)
	{
		// from the end, whole folder names that fit after " > ..."
		tail = folders + strlen(folders) - (room - 6);
		const char *cut = strstr(tail, " " PATH_SEP " ");
		if(cut)
			tail = cut;
		snprintf(out, len, "%s " PATH_SEP " ...%s", source, tail);
		return;
	}
	snprintf(out, len, "%s%s", source, tail);
}

/****************************************************************************
 * BrowserPathLabelOnline: the same line in Online Media, "Online Media >
 * Radio > Italia". There browser.dir holds the folders of onlinemedia.xml
 * ("Radio/Italia/"), or the address of a list read from the web: then only
 * its name. Empty at the top of the list
 ***************************************************************************/
// "%20" and the like of a web address back to the characters (the names in
// the path line read "SLAM%20DUNK" otherwise)
static void UnescapeName(char *s)
{
	char *w = s;
	for(char *p = s; *p; p++)
	{
		if(p[0] == '%' && isxdigit((unsigned char)p[1]) && isxdigit((unsigned char)p[2]))
		{
			char hex[3] = { p[1], p[2], 0 };
			*w++ = (char)strtol(hex, NULL, 16);
			p += 2;
		}
		else
			*w++ = *p;
	}
	*w = 0;
}

void BrowserPathLabelOnline(char *out, int len)
{
	out[0] = 0;
	const char *dir = browser.dir;
	if(dir[0] == 0)
		return;

	char folders[1024] = "";
	char lists[MAXPATHLEN];
	MyListsFolder(lists, sizeof(lists));
	int ln = strlen(lists);
	while(ln > 0 && lists[ln-1] == '/') ln--;
	if(ln > 0 && strncasecmp(dir, lists, ln) == 0 && dir[ln] == '/' && dir[ln+1] && !strchr(dir + ln + 1, '/'))
	{
		// a list of My Lists (24/11, bozza r4): "My Lists > its name", not
		// the folder on the card; Favourites translated
		char name[256];
		snprintf(name, sizeof(name), "%s", dir + ln + 1);
		StripExt(name);
		snprintf(folders, sizeof(folders), " " PATH_SEP " %s " PATH_SEP " %s", gettext("My Lists"),
			UserListShownName(name));
		PathLabelJoin(out, len, gettext("Online Media"), folders);
		return;
	}
	if(strstr(dir, "://"))
	{
		// a list from the web: its file name, without the extension
		const char *name = strrchr(dir, '/');
		name = (name && name[1]) ? name + 1 : dir;
		const char *dot = strrchr(name, '.');
		int l = dot && dot > name ? (int)(dot - name) : (int)strlen(name);
		snprintf(folders, sizeof(folders), " " PATH_SEP " %.*s", l, name);
	}
	else
	{
		const char *p = dir;
		while(*p)
		{
			while(*p == '/')
				p++;
			const char *end = strchr(p, '/');
			int l = end ? end - p : (int)strlen(p);
			if(l > 0)
			{
				int used = strlen(folders);
				snprintf(folders + used, sizeof(folders) - used, " " PATH_SEP " %.*s", l, p);
			}
			p += l;
		}
	}
	UnescapeName(folders);
	PathLabelJoin(out, len, gettext("Online Media"), folders);
}

void GetDisplay(BROWSERENTRY *entry, char *buf, int buflen)
{
	buf[0] = 0;

	// Music, "Song Names: Song Title": the title from the tags, if it has one
	const char *title = entry->title;
	if(WiiSettings.songNames == SONG_NAMES_TITLE && title && title[0])
	{
		snprintf(buf, buflen, "%s", title);
		return;
	}

	if(entry->display)
	{
		snprintf(buf, buflen, "%s", entry->display);
		return;
	}
	snprintf(buf, buflen, "%s", entry->file);

	if(WiiSettings.hideExtensions)
		StripExt(buf);
}

// --- navigation (docs/NAVIGATION.md) ---

char *AreaFolderSetting(int menu)
{
	switch(menu)
	{
		case MENU_BROWSE_VIDEOS:      return WiiSettings.videosFolder;
		case MENU_BROWSE_MUSIC:       return WiiSettings.musicFolder;
		case MENU_BROWSE_ONLINEMEDIA: return WiiSettings.onlinemediaFolder;
		default:                      return NULL;
	}
}

// the folder an area opens with (docs/NAVIGATION.md): where it was left,
// unless that needs the network and the network is not there. The network
// manager does not start the network for a folder reopened by itself (the
// user, 18/11: without network it started again for the last radio list)
const char *AreaFolderToOpen(int menu)
{
	const char *f = AreaFolderSetting(menu);
	if(!f)
		return NULL;
	if(f[0] && NetPathNeedsNetwork(f) && !NetReadyForReopen())
	{
		printf("browser: %s not opened again: no network (the area from its start)\n", f);
		return "";
	}
	return f;
}

void BrowserBackToSources(int menu)
{
	printf("browser: back to the sources from %s\n", browser.dir);
	// the source we were in is selected in the list
	const char *colon = strchr(browser.dir, ':');
	if(menu == MENU_BROWSE_ONLINEMEDIA)
	{
		// the first folder of onlinemedia.xml we were in (a list from the
		// web: none, the top of the list)
		const char *slash = strchr(browser.dir, '/');
		if(!strstr(browser.dir, "://") && slash)
			snprintf(browser.lastdir, sizeof(browser.lastdir), "%.*s", (int)(slash - browser.dir), browser.dir);
	}
	else if(colon)
		snprintf(browser.lastdir, sizeof(browser.lastdir), "%.*s", (int)(colon - browser.dir + 1), browser.dir);
	browser.dir[0] = 0;
	BrowserHistoryClear();
	BrowserChangeFolder(false);
}

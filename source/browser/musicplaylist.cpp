/****************************************************************************
 * WiiMC
 * Tantric 2009-2012
 *
 * musicplaylist.cpp
 * Music playlist
 ***************************************************************************/

#include <gccore.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>

#include "wiimc.h"
#include "filebrowser.h"
#include "menu.h"
#include "settings.h"
#include "fileop.h"
#include "utils/mem2_manager.h"
#include "utils/gettext.h"
#include "songtitles.h"     // SongTagsLookup

extern "C" {
#include "mplayer/playtree.h"
#include "utils/natsort.h"
}

static int *shuffleList = NULL;
static int shuffleIndex = -1;

// The playlist is walked and changed from more threads (MPlayer and GUI
// choose the next song, the main thread adds and removes songs): every walk
// and change here holds the browser lock (BrowserLock, filebrowser.h).

// A new shuffled round: every song once, in random order. The song playing
// now counts as already heard in it: it is put first and skipped, so it does
// not come again at once (the round restarts at the end, and every time a
// song joins the playlist, which happens for each song started from Music).
static void NewShuffleRound(int num, int cur)
{
	int i, n, t;

	mem2_free(shuffleList, MEM2_BROWSER);
	shuffleList = (int *)mem2_malloc(num*sizeof(int), MEM2_BROWSER);
	if(!shuffleList)
	{
		shuffleIndex = -1;
		return;
	}

	for(i=0; i < num; i++)
		shuffleList[i] = i;

	// shuffle the list
	for(i = 0; i < num-1; i++)
	{
		n = rand() / (RAND_MAX/(num-i) + 1);

		// swap
		t = shuffleList[i];
		shuffleList[i] = shuffleList[i+n];
		shuffleList[i+n] = t;
	}
	shuffleIndex = 0;

	if(cur >= 0 && num > 1)
	{
		for(i = 0; i < num; i++)
			if(shuffleList[i] == cur)
			{
				shuffleList[i] = shuffleList[0];
				shuffleList[0] = cur;
				break;
			}
		shuffleIndex = 1;
	}
}

BROWSERENTRY *MusicPlaylistGetNextShuffle()
{
	BrowserLock();
	int num = browserMusic.numEntries;
	if(num <= 0 || !browserMusic.first)
	{
		BrowserUnlock();
		return NULL;
	}

	// position of the song playing now (-1: none)
	int cur = -1, k = 0;
	for(BROWSERENTRY *e = browserMusic.first; e; e = e->next, k++)
		if(e == browserMusic.selIndex) { cur = k; break; }

	if(shuffleIndex == -1 || shuffleIndex >= num || !shuffleList)
		NewShuffleRound(num, cur);

	// never the same song twice in a row (a song started by hand may still
	// be ahead in the round): take the next one instead, or start a new round
	// if it was the last
	if(shuffleList && num > 1 && shuffleList[shuffleIndex] == cur)
	{
		if(shuffleIndex + 1 < num)
		{
			shuffleList[shuffleIndex] = shuffleList[shuffleIndex + 1];
			shuffleList[shuffleIndex + 1] = cur;
		}
		else
			NewShuffleRound(num, cur);
	}

	if(!shuffleList)
	{
		BrowserUnlock();
		return browserMusic.first; // no memory for the round: just go on
	}

	BROWSERENTRY *s = browserMusic.first;
	for(int i=0; s && i < shuffleList[shuffleIndex]; i++)
		s = s->next;
	shuffleIndex++;
	BrowserUnlock();

	return s;
}

/****************************************************************************
 * ParsePlaylist
 * 
 * Loads the files inside the current playlist into the filebrowser
 ***************************************************************************/

int MusicPlaylistLoad()
{
	if(browserMusic.numEntries == 0)
	{
		InfoPrompt("Playlist is Empty", "Hover over items and push the + button to add them to your playlist.");
		return 0;
	}

	BrowserHistoryStore(browser.dir);
	ResetFiles();

	BROWSERENTRY *f_entry = AddEntryFiles();
	if(!f_entry) return 0;
	f_entry->file = mem2_strdup(BrowserHistoryRetrieve(), MEM2_BROWSER);
	if(!f_entry->file) // no mem
	{
		DeleteEntryFiles(f_entry);
		return 0;
	}
	f_entry->display = mem2_strdup("Exit Playlist", MEM2_BROWSER);
	if(!f_entry->display) // no mem
	{
		DeleteEntryFiles(f_entry);
		return 0;
	}
	f_entry->length = 0;
	f_entry->icon = ICON_FOLDER;

	char ext[7];
	GetExt(browser.dir, ext);

	if(IsPlaylistExt(ext) || IsWebAddress(browser.dir))
		f_entry->type = TYPE_PLAYLIST;
	else
		f_entry->type = TYPE_FOLDER;

	BrowserLock();
	BROWSERENTRY *i = browserMusic.first;
	while(i)
	{
		f_entry = AddEntryFiles();
		if(!f_entry)
			break;

		f_entry->file = mem2_strdup(i->file, MEM2_BROWSER);
		if(!f_entry->file) // no mem
		{
			DeleteEntryFiles(f_entry);
			break;
		}
		if(i->display)
		{
			f_entry->display = mem2_strdup(i->display, MEM2_BROWSER);
			if(!f_entry->display) // no mem
			{
				DeleteEntryFiles(f_entry);
				break;
			}
		}
		f_entry->length = 0;
		f_entry->type = TYPE_FILE;
		f_entry->icon = ICON_FILE_CHECKED;
		if(i->title) // already read (Song Names: Song Title)
			f_entry->title = mem2_strdup(i->title, MEM2_BROWSER);
		i = i->next; 
	}
	BrowserUnlock();
	browser.selIndex = browser.first;
	return browser.numEntries;
}

BROWSERENTRY * MusicPlaylistFindIndex(char * fullpath)
{
	BrowserLock();
	BROWSERENTRY *i = browserMusic.first;

	while(i)
	{
		if(i->file && strcmp(fullpath, i->file) == 0)
			break;
		i=i->next;
	}	
	BrowserUnlock();
	return i; // NULL if not found
}

bool MusicPlaylistFind(BROWSERENTRY *index)
{
	if(!index)
		return false;

	char fullpath[MAXPATHLEN];
	GetFullPath(index, fullpath);

	if(MusicPlaylistFindIndex(fullpath))
		return true;

	return false;
}

/****************************************************************************
 * EnqueueFile
 * 
 * Adds the specified file (with full path) to the playlist
 *  0 - not enqueued
 *  1 - enqueued
 * -1 - error
 ***************************************************************************/
static int EnqueueFile(char * path)
{
	if(path == NULL || MusicPlaylistFindIndex(path))
		return 0;

	char ext[7];
	GetExt(path, ext);


	// check if this is a valid audio file
	if((!IsAudioExt(ext) && !IsPlaylistExt(ext)) || strcmp(ext, "plx") == 0)
		return 0;

	if(IsPlaylistExt(ext))
	{
		// use MPlayer to try parsing the file
		play_tree_t * list = parse_playlist_file(path);

		if(!list)
			return 0;

		play_tree_iter_t *pt_iter = pt_iter_create(&list, NULL);

		if(!pt_iter)
		{
			play_tree_free(list, 1);
			return 0;
		}

		char file[MAXPATHLEN];
		play_tree_t* i;

		for(i = pt_iter->tree; i != NULL; i = i->next)
		{
			if(!i->files || strlen(i->files[0]) >= MAXPATHLEN)
				continue;

			if(!FindDevice(i->files[0], NULL, NULL))
				continue;

			GetExt(i->files[0], ext);

			if(!IsAllowedExt(ext))
				continue;

			strcpy(file, i->files[0]);
			CleanupPath(file);

			if(file[0] == 0)
				continue;

			if(MusicPlaylistFindIndex(file))
				continue;

			BROWSERENTRY *m_entry = AddEntryMusic();
			if(!m_entry) // add failed
			{
				pt_iter_destroy(&pt_iter);
				play_tree_free(list, 1);
				return -1;
			}

			m_entry->file = mem2_strdup(file, MEM2_BROWSER);
			if(!m_entry->file) // no mem
			{
				pt_iter_destroy(&pt_iter);
				play_tree_free(list, 1);
				DeleteEntryMusic(m_entry);
				return -1;
			}

			// use parameter pt_prettyformat_title for display if it exists
			if(i->params) 
			{
				for (int n = 0; i->params[n].name != NULL; n++) 
				{
					if(strcasecmp(i->params[n].name,PLAY_TREE_PARAM_PRETTYFORMAT_TITLE) != 0)
						continue;
					if(i->params[n].value == NULL)
						break;
					m_entry->display = mem2_strdup(i->params[n].value, MEM2_BROWSER);
					if(!m_entry->display) // no mem
					{
						pt_iter_destroy(&pt_iter);
						play_tree_free(list, 1);
						DeleteEntryMusic(m_entry);
						return -1;
					}
					break;
				}
			}

			if(!m_entry->display)
			{
				char *start = strrchr(i->files[0],'/');

				// use part after last / for display name, if it's not already the end of the string
				if(start != NULL && start[1] != 0)
				{
					start++;
					m_entry->display = mem2_strdup(start, MEM2_BROWSER);
				}
				else
				{
					m_entry->display = mem2_strdup(i->files[0], MEM2_BROWSER);
				}
				if(!m_entry->display) // no mem
				{
					pt_iter_destroy(&pt_iter);
					play_tree_free(list, 1);
					DeleteEntryMusic(m_entry);
					return -1;
				}

				// hide the file's extension
				if(WiiSettings.hideExtensions)
					StripExt(m_entry->display);
			}
		}

		pt_iter_destroy(&pt_iter);
		play_tree_free(list, 1);
	}
	else
	{
		BROWSERENTRY *m_entry = AddEntryMusic();
		if(!m_entry) // add failed
			return -1;

		m_entry->file = mem2_strdup(path, MEM2_BROWSER);
		if(!m_entry->file) // no mem
		{
			DeleteEntryMusic(m_entry);
			return -1;
		}

		char *start = strrchr(path,'/');

		// use part after last / for display name, if it's not already the end of the string
		if(start != NULL && start[1] != 0)
		{
			start++;
			m_entry->display = mem2_strdup(start, MEM2_BROWSER);
		}
		else
		{
			m_entry->display = mem2_strdup(path, MEM2_BROWSER);
		}
		if(!m_entry->display) // no mem
		{
			DeleteEntryMusic(m_entry);
			return -1;
		}

		// hide the file's extension
		if(WiiSettings.hideExtensions)
			StripExt(m_entry->display);

		m_entry->track = 0;

		// tags read before (Song Names: Song Title); the title thread reads the others.
		// The track number keeps a folder added with "+" held in album order
		char title[256];
		int track;
		if(SongTagsLookup(path, title, sizeof(title), &track))
		{
			if(WiiSettings.songNames == SONG_NAMES_TITLE)
				m_entry->title = mem2_strdup(title, MEM2_BROWSER);
			if(m_entry->track == 0)
				m_entry->track = track;
		}
	}

	shuffleIndex = -1; // reset shuffle
	return 1;
}

static int MusicSortStart;
static int MusicSortEnd;

static int MusicSortCallback(const void *f1, const void *f2)
{
	if ((((BROWSERENTRY *)f1)->pos < MusicSortStart) || (((BROWSERENTRY *)f1)->pos > MusicSortEnd)
		|| (((BROWSERENTRY *)f2)->pos < MusicSortStart) || (((BROWSERENTRY *)f2)->pos > MusicSortEnd))
	{
		return 0;
	}
	int t1 = ((BROWSERENTRY *)f1)->track, t2 = ((BROWSERENTRY *)f2)->track;
	if(t1 > 0 && t2 > 0 && t1 != t2) // DLNA songs: album order
		return t1 < t2 ? -1 : 1;
	return strnatcasecmp(((BROWSERENTRY *)f1)->display, ((BROWSERENTRY *)f2)->display); // "2" before "10"
}

/****************************************************************************
 * EnqueueFolder
 * 
 * Adds all music files in the specified folder to the playlist
 ***************************************************************************/
static bool EnqueueFolder(char * path, int silent)
{
	char *filepath;
	struct stat filestat;
	struct dirent *entry;
	DIR *dir = opendir(path);

	if(dir == NULL)
	{
		if(!silent)
		{
			wchar_t msg[512];
			swprintf(msg, 512, L"%s %s", gettext("Error opening"), path);
			ErrorPrompt(msg);
		}
		return false;
	}
	
	filepath = (char*)mem2_malloc((MAXPATHLEN+1)*sizeof(char), MEM2_BROWSER);
	if(!filepath) return false;

	while ((entry=readdir(dir))!=NULL)
	{
		if(entry->d_name[0] == '.')
			continue;

		if(strlen(path)+strlen(entry->d_name)>MAXPATHLEN) continue;
		snprintf(filepath, MAXPATHLEN, "%s/%s", path, entry->d_name);

#ifdef _DIRENT_HAVE_D_TYPE
		if(entry->d_type==DT_DIR)
			filestat.st_mode = S_IFDIR;
		else
			filestat.st_mode = S_IFREG;
#else
		if(stat(filepath, &filestat) < 0)
			continue;
#endif
		if(S_ISDIR(filestat.st_mode))
		{
			if(!EnqueueFolder(filepath, SILENT))
				break;
		}
	}

	// rewinddir seems to be broken
	closedir(dir);
	dir = opendir(path);

	int start = browserMusic.numEntries;
	while ((entry=readdir(dir))!=NULL)
	{
		if(entry->d_name[0] == '.')
			continue;

		if(strlen(path)+strlen(entry->d_name)>MAXPATHLEN) continue;
		snprintf(filepath, MAXPATHLEN, "%s/%s", path, entry->d_name);

#ifdef _DIRENT_HAVE_D_TYPE
		if(entry->d_type==DT_DIR)
			filestat.st_mode = S_IFDIR;
		else
			filestat.st_mode = S_IFREG;
#else
		if(stat(filepath, &filestat) < 0)
			continue;
#endif
		if(S_ISREG(filestat.st_mode))
		{
			if(EnqueueFile(filepath) < 0)
				break;
		}
	}
	if(browserMusic.numEntries-start > 1)
	{
		MusicSortStart = start;
		MusicSortEnd = browserMusic.numEntries - 1;
		SortBrowser(&browserMusic, MusicSortCallback);
	}

	mem2_free(filepath, MEM2_BROWSER);
	closedir(dir);

	return true;
}

bool MusicPlaylistEnqueue(BROWSERENTRY *index)
{
	char fullpath[MAXPATHLEN+1];
	GetFullPath(index, fullpath);
	
	if(index->type == TYPE_FOLDER)
		index->icon = ICON_FOLDER_CHECKED;
	else
		index->icon = ICON_FILE_CHECKED;
	
	if(index->type == TYPE_FOLDER)
		return EnqueueFolder(fullpath, NOTSILENT);

	if(EnqueueFile(fullpath) == 1)
		return true;

	return false;
}

// "+" held in the Music list (fix172, user's request): every song of the
// folder shown goes in the playlist, in the order of the list, as if "+" had
// been pressed on each one. Songs already in the playlist stay where they are;
// subfolders and playlist files are left out: an album is the songs of one
// folder. Nothing here reads the device, so it can all run under the lock
// (the folder thread may still be adding entries to the list).
int MusicPlaylistEnqueueAll(BROWSER *list, int *songs)
{
	char fullpath[MAXPATHLEN+1];
	char ext[7];
	int added = 0, found = 0;

	BrowserLock();
	for(BROWSERENTRY *e = list->first; e; e = e->next)
	{
		if(e == list->first || e->type != TYPE_FILE)
			continue; // the first entry is ".." (back to the folder above)

		GetFullPath(e, fullpath);
		GetExt(fullpath, ext);
		if(!IsAudioExt(ext))
			continue;

		found++;
		int res = EnqueueFile(fullpath);
		if(res < 0)
			break; // out of memory
		if(res == 1)
			added++;
		// the song playing keeps its play icon
		if(e->icon == ICON_FILE && (res == 1 || MusicPlaylistFindIndex(fullpath)))
			e->icon = ICON_FILE_CHECKED;
	}
	BrowserUnlock();
	if(songs)
		*songs = found;
	return added;
}

static void Remove(BROWSERENTRY *i)
{
	if(!i)
		return;

	BrowserLock();
	BROWSERENTRY *n = i->next;
	BROWSERENTRY *p = i->prior;

	if(browserMusic.first == i) browserMusic.first = n;
	if(browserMusic.last == i) browserMusic.last = p;

	if(n) n->prior = p;
	if(p) p->next = n;

	if(browserMusic.selIndex == i) 
		browserMusic.selIndex = NULL;

	shuffleIndex = -1; // reset shuffle

	if(browserMusic.numEntries > 0)
		browserMusic.numEntries--;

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
}

// "-" in the Music list (fix170, user's choice): the song playing stays, as
// the only song of the playlist, so the music goes on after it with the songs
// added next; with nothing playing the playlist is emptied
void MusicPlaylistClearExcept(const char *playing)
{
	BrowserLock();
	BROWSERENTRY *keep = NULL;
	if(playing && playing[0])
		for(BROWSERENTRY *e = browserMusic.first; e; e = e->next)
			if(e->file && strcmp(e->file, playing) == 0) { keep = e; break; }

	BROWSERENTRY *e = browserMusic.first;
	while(e)
	{
		BROWSERENTRY *next = e->next;
		if(e != keep)
			Remove(e); // also clears selIndex if it pointed there, resets shuffle
		e = next;
	}
	if(keep)
	{
		keep->pos = 0; // AddEntry numbers the next songs from 1 (folder sort ranges)
		browserMusic.selIndex = keep;
	}
	BrowserUnlock();
}

// the numbers of the playlist entries follow their order again (pos: the
// folder sort ranges of EnqueueFolder, AddEntry numbers the next one)
static void Renumber()
{
	int n = 0;
	for(BROWSERENTRY *e = browserMusic.first; e; e = e->next)
		e->pos = n++;
}

// "Remove" in the music player (fix194): one song out of the playlist. If it
// is the song playing, the music goes on with the song after it: the play
// position goes to the one before (FindNextFile takes the next of it, or
// the first one when there is none before)
void MusicPlaylistRemoveEntry(BROWSERENTRY *e)
{
	BrowserLock();
	if(BrowserHasEntry(&browserMusic, e))
	{
		BROWSERENTRY *before = e->prior;
		bool playing = (browserMusic.selIndex == e);
		Remove(e); // also resets the shuffle
		if(playing)
			browserMusic.selIndex = before;
		Renumber();
	}
	BrowserUnlock();
}

// "Move" in the music player (fix194): song e changes place with the one
// before it (dir < 0) or after it (dir > 0). false if it can't move further
bool MusicPlaylistMove(BROWSERENTRY *e, int dir)
{
	bool moved = false;
	BrowserLock();
	if(BrowserHasEntry(&browserMusic, e))
	{
		BROWSERENTRY *o = (dir < 0) ? e->prior : e->next;
		if(o)
		{
			// a then b in the list become b then a
			BROWSERENTRY *a = (dir < 0) ? o : e, *b = (dir < 0) ? e : o;
			BROWSERENTRY *p = a->prior, *n = b->next;
			if(p) p->next = b; else browserMusic.first = b;
			if(n) n->prior = a; else browserMusic.last = a;
			b->prior = p;
			b->next = a;
			a->prior = b;
			a->next = n;
			Renumber();
			shuffleIndex = -1; // the shuffle round is made of positions
			moved = true;
		}
	}
	BrowserUnlock();
	return moved;
}

void MusicPlaylistDequeue(BROWSERENTRY *index)
{
	char fullpath[MAXPATHLEN];
	GetFullPath(index, fullpath);

	int len = strlen(fullpath);

	if(index->type == TYPE_FOLDER)
		index->icon = ICON_FOLDER;
	else
		index->icon = ICON_FILE;

	if(index->type == TYPE_PLAYLIST)
	{
		// use MPlayer to try parsing the file
		play_tree_t * list = parse_playlist_file(fullpath);

		if(!list)
			return;

		play_tree_iter_t *pt_iter = pt_iter_create(&list, NULL);

		if(!pt_iter)
		{
			play_tree_free(list, 1);
			return;
		}

		char file[MAXPATHLEN];
		char ext[7];
		play_tree_t* i;

		for(i = pt_iter->tree; i != NULL; i = i->next)
		{
			if(!i->files || strlen(i->files[0]) >= MAXPATHLEN)
				continue;

			if(!FindDevice(i->files[0], NULL, NULL))
				continue;

			GetExt(i->files[0], ext);

			if(!IsAllowedExt(ext))
				continue;

			strcpy(file, i->files[0]);
			CleanupPath(file);

			if(file[0] == 0)
				continue;

			BrowserLock();
			BROWSERENTRY *m_entry = browserMusic.first;
			while(m_entry)
			{
				if(strcmp(file, m_entry->file) == 0)
				{
					Remove(m_entry);
					break;
				}
				m_entry = m_entry->next; 
			}
			BrowserUnlock();
		}
		pt_iter_destroy(&pt_iter);
		play_tree_free(list, 1);
		return;
	}

	BrowserLock();
	BROWSERENTRY *m_entry = browserMusic.first;
	BROWSERENTRY *aux;
	while(m_entry)
	{
		if(m_entry->file && strncmp(fullpath, m_entry->file, len) == 0)
		{
			aux = m_entry;
			m_entry = m_entry->next; 
			Remove(aux);			
		}
		else 
			m_entry = m_entry->next; 
	}
	BrowserUnlock();
}

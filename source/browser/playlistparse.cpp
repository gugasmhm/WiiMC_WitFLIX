/****************************************************************************
 * WiiMC
 * Tantric 2009-2012
 *
 * playlistparse.cpp
 * Playlists and online media lists
 * Split from fileop.cpp
 ***************************************************************************/

#include <gccore.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ogcsys.h>
#include <ogc/machine/processor.h>

extern "C" {
#include "mplayer/playtree.h"
#include "mplayer/stream/url.h"
}

#include "wiimc.h"
#include "utils/mem2_manager.h" // mem2_malloc, MEM2_BROWSER, MEM2_OTHER
#include "fileop.h"
#include "menu.h"
#include "messages.h" // MessageShow, MessageAskRetry (docs/ERRORS.md)
#include "filebrowser.h"
#include "musicplaylist.h"
#include "settings.h"
#include "utils/http.h"
#include "utils/gettext.h"

typedef struct
{
	int type; // 0 - unsupported, 1 - video, 2 - playlist, 3 - search
	char name[MAXJOLIET + 1];
	char url[MAXPATHLEN + 1];
	char thumb[MAXJOLIET + 1];
	char xml[MAXJOLIET + 1];
	char processor[MAXPATHLEN + 1];
	int seconds; // "duration=": the length (RiiTube's searches, 28/11)
} PLXENTRY;

#define MAX_PLX_SIZE (512*1024)

int find_iss = 0;

// a web list downloaded by ParsePLXPlaylist that was not a PLX: kept for
// MPlayer's list reader, which asked the server for it again (an online
// list was downloaded three times: RiiTube's searches, user's log 28/11)
static char *keptList = NULL;
static int keptListSize = 0;
static char keptListUrl[MAXPATHLEN];

static void FreeKeptList()
{
	if(keptList)
		mem2_free(keptList, MEM2_OTHER);
	keptList = NULL;
	keptListSize = 0;
	keptListUrl[0] = 0;
}

static int ParsePLXPlaylist()
{
	char *buffer = (char*)mem2_malloc(MAX_PLX_SIZE, MEM2_OTHER);

	if(!buffer)
		return 0;

	memset(buffer, 0, MAX_PLX_SIZE);
	int size = 0;

	if(IsWebAddress(browser.dir))
		size = http_request(browser.dir, NULL, buffer, MAX_PLX_SIZE, SILENT);
	else
		size = LoadFile(buffer, MAX_PLX_SIZE, browser.dir, SILENT);
	
	if(size == 0)
	{
		mem2_free(buffer, MEM2_OTHER);
		if(browser.numEntries > 0 && browser.selIndex->type == TYPE_SEARCH)
			return -4;
		return 0;
	}

	// attempt to parse buffer
	bool plxFile = false;
	int numEntries = 0;
	int c, lineptr = 0;
	char line[4096];

	PLXENTRY *list = (PLXENTRY *)malloc(sizeof(PLXENTRY));
	char attribute[1024], value[1024];
	PLXENTRY newEntry;
	memset(&newEntry, 0, sizeof(PLXENTRY));

	while(lineptr < size)
	{	
		// setup next line
		line[0] = 0;
		c = 0;
		while(c < 4096 && lineptr+c < size)
		{
			if(buffer[lineptr+c] == '\n')
			{
				snprintf(line, c+1, "%s", &buffer[lineptr]);
				if(c > 0 && line[c-1] == '\r') line[c-1] = 0; // (empty line: line[-1])
				break;
			}
			c++;
		}
		// line too long or we've run out of new lines
		if(c == 4096 || lineptr+c > size) 
			break; // discard anything remaining

		lineptr += c+1;

		if(c <= 2)
			continue;

		// widths: a line is up to 4096, the two parts 1024. A longer one (an
		// address of a Passion Streaming episode) wrote past them on the stack:
		// crash in sscanf (DSI, user 29/11 watching an anime). As in WiiMC 3.1.0
		if(sscanf(line, "%1023[^=]=%1023[^\n]", attribute, value) == 2)
		{
			if(strncmp(attribute, "version", 7) == 0)
			{
				plxFile = true;
			}
			else if(strncmp(attribute, "type", 4) == 0)
			{
				// we're on a new entry - add previous entry to list, if complete
				if(newEntry.type > 0 && strlen(newEntry.name) > 0 &&
					strlen(newEntry.url) > 0 && newEntry.processor[0] == 0 && 
					IsAllowedProtocol(newEntry.url))
				{
					memcpy(&list[numEntries], &newEntry, sizeof(PLXENTRY));
					numEntries++;
					PLXENTRY * newList = (PLXENTRY *)realloc(list, (numEntries+1) * sizeof(PLXENTRY));
					if(!newList) // failed to allocate required memory
					{
						free(list);
						mem2_free(buffer, MEM2_OTHER);
						return -1; // too many files
					}
					else
					{
						list = newList;
					}
				}

				// blank values
				memset(&newEntry, 0, sizeof(PLXENTRY));

				if(strncmp(value, "video", 5) == 0 || strncmp(value, "audio", 5) == 0)
					newEntry.type = 1;
				else if(strncmp(value, "playlist", 8) == 0)
					newEntry.type = 2;
				else if(strncmp(value, "search", 6) == 0)
					newEntry.type = 3;
			}
			else if(strncmp(attribute, "name", 4) == 0)
			{
				snprintf(newEntry.name, MAXJOLIET, "%s", value);
			}
			else if(strncmp(attribute, "URL", 3) == 0)
			{
				snprintf(newEntry.url, MAXPATHLEN, "%s", value);
			}
			else if(strncmp(attribute, "thumb", 5) == 0)
			{
				snprintf(newEntry.thumb, MAXJOLIET, "%s", value);
			}
			else if(strncmp(attribute, "xml", 3) == 0)
			{
				snprintf(newEntry.xml, MAXJOLIET, "%s", value);
			}
			else if(strncmp(attribute, "duration", 8) == 0)
			{
				newEntry.seconds = atoi(value);
			}
			else if(strncmp(attribute, "processor", 9) == 0)
			{
				snprintf(newEntry.processor, MAXPATHLEN, "%s", value);
			}
		}
	}

	// add the final entry
	if(newEntry.type > 0 && strlen(newEntry.name) > 0 && 
		strlen(newEntry.url) > 0 && newEntry.processor[0] == 0 && 
		IsAllowedProtocol(newEntry.url))
	{
		memcpy(&list[numEntries], &newEntry, sizeof(PLXENTRY));
		numEntries++;
	}

	if(numEntries == 0)
	{
		free(list);
		// whole (shorter than the room) and from the web: MPlayer reads it
		// from here (ParsePlaylistFile)
		FreeKeptList();
		if(!plxFile && IsWebAddress(browser.dir) && size < MAX_PLX_SIZE)
		{
			keptList = buffer;
			keptListSize = size;
			snprintf(keptListUrl, sizeof(keptListUrl), "%s", browser.dir);
		}
		else
			mem2_free(buffer, MEM2_OTHER);

		if(plxFile && browser.selIndex->type == TYPE_SEARCH)
			return -5;
		else
			return -2;
	}

	char *root = (char*)BrowserHistoryRetrieve();
	char ext[7];
	GetExt(root, ext);
	
	ResetFiles();

	BROWSERENTRY *f_entry = AddEntryFiles();

	if(!f_entry)
	{
		free(list);
		mem2_free(buffer, MEM2_OTHER);
		return -1;
	}

	f_entry->file = mem2_strdup(BrowserHistoryRetrieve(), MEM2_BROWSER);
	if(!f_entry->file) // no mem
	{
		DeleteEntryFiles(f_entry);
		free(list);
		mem2_free(buffer, MEM2_OTHER);
		return -1;
	}	
	f_entry->display = mem2_strdup(gettext(" .."), MEM2_BROWSER);
	if(!f_entry->display) // no mem
	{
		DeleteEntryFiles(f_entry);
		free(list);
		mem2_free(buffer, MEM2_OTHER);
		return -1;
	}	
	f_entry->length = 0;
	f_entry->icon = ICON_FOLDER;

	if(IsPlaylistExt(ext) || IsWebAddress(root))
		f_entry->type = TYPE_PLAYLIST;
	else
		f_entry->type = TYPE_FOLDER;

	for(int i=0; i < numEntries; i++)
	{
		f_entry = AddEntryFiles();
		if(!f_entry) // add failed
		{
			free(list);
			mem2_free(buffer, MEM2_OTHER);
			return -1;
		}

		// always: url is an array, never NULL (was "if(list[i].url)")
		{
			f_entry->file = mem2_strdup(list[i].url, MEM2_BROWSER);
			if(!f_entry->file) // no mem
			{
				DeleteEntryFiles(f_entry);
				free(list);
				mem2_free(buffer, MEM2_OTHER);
				return -1;
			}	
		}

		// always: name is an array, never NULL (was "if(list[i].name)")
		{
			f_entry->display = mem2_strdup(list[i].name, MEM2_BROWSER);
			if(!f_entry->display) // no mem
			{
				DeleteEntryFiles(f_entry);
				free(list);
				mem2_free(buffer, MEM2_OTHER);
				return -1;
			}	
		}

		// always: thumb is an array, never NULL (was "if(list[i].thumb)")
		{
			f_entry->image = mem2_strdup(list[i].thumb, MEM2_BROWSER);
			if(!f_entry->image) // no mem
			{
				DeleteEntryFiles(f_entry);
				free(list);
				mem2_free(buffer, MEM2_OTHER);
				return -1;
			}
		}	

		// always: xml is an array, never NULL (was "if(list[i].xml)")
		{
			f_entry->xml = mem2_strdup(list[i].xml, MEM2_BROWSER);
			if(!f_entry->xml) // no mem
			{
				DeleteEntryFiles(f_entry);
				free(list);
				mem2_free(buffer, MEM2_OTHER);
				return -1;
			}
		}
		

		if(list[i].type == 2)
			f_entry->type = TYPE_PLAYLIST;
		else if(list[i].type == 3)
			f_entry->type = TYPE_SEARCH;
		else if(list[i].type == 1)
		{
			f_entry->seconds = list[i].seconds > 0 ? list[i].seconds : 0;
			f_entry->media = true; // "type=video" or "audio": played at once
			                       // (RiiTube's searches: each video asked twice)
		}
	}
	free(list);
	mem2_free(buffer, MEM2_OTHER);

	// back from a list inside this one: that list chosen, the rows as they
	// were (FindDirectory); otherwise the last loaded file
	if(browser.lastdir[0] != 0)
		FindDirectory();
	else
		FindFile();
	UpdateBrowser();
	return browser.numEntries;
}

/****************************************************************************
 * One station, several servers (fix262)
 *
 * A .pls or .m3u can hold the same radio on several servers (the second one
 * is there in case the first does not answer). Shown as a folder, the user
 * had to pick a server by hand; now it plays at once (menu_browse.cpp).
 * Told apart from a list of different stations by the titles: every entry
 * is a web address and either none has a title or all have the same one,
 * once the "(#2 - 15/500) " that SHOUTcast puts in front is taken away.
 ***************************************************************************/
static bool oneStation = false;
static char oneStationTitle[128] = "";

bool PlaylistIsOneStation()
{
	return oneStation;
}

const char *PlaylistStationTitle()
{
	return oneStationTitle;
}

// the title without the server number "(#n ...)", wherever it is: at the
// start for SHOUTcast ("(#2 - 15/500) Name"), in the middle for SomaFM
// ("SomaFM: Groove Salad (#2): ..."); spaces collapsed, none before ':'
static void StationTitle(const char *in, char *out, int size)
{
	int o = 0;
	while(*in && o < size - 1)
	{
		if(in[0] == '(' && in[1] == '#')
		{
			const char *close = strchr(in, ')');
			if(close)
			{
				in = close + 1;
				continue;
			}
		}
		char c = *in++;
		if(c == ' ' && (o == 0 || out[o-1] == ' '))
			continue;
		if(c == ':' && o > 0 && out[o-1] == ' ')
			o--;
		out[o++] = c;
	}
	while(o > 0 && out[o-1] == ' ')
		o--;
	out[o] = 0;
}

// called on every entry of the list, in order; first = the first entry
static void CheckOneStation(bool first, const char *file, const char *title)
{
	char ext[7];
	GetExt((char *)file, ext);
	bool server = IsWebAddress((char *)file) && !IsPlaylistExt(ext);

	char t[128] = "";
	if(title)
		StationTitle(title, t, sizeof(t));

	if(first)
	{
		oneStation = server;
		snprintf(oneStationTitle, sizeof(oneStationTitle), "%s", t);
		return;
	}
	if(!oneStation)
		return;
	if(!server || strcasecmp(t, oneStationTitle) != 0)
		oneStation = false;
}

/****************************************************************************
 * ParsePlaylistFile
 * 
 * Loads a playlist selected from the filebrowser into the filebrowser
 ***************************************************************************/
int ParsePlaylistFile()
{
	int res;
	char ext[7];
	GetExt(browser.dir, ext);

	// a TV channel (.m3u8, HTTP Live Streaming): played as one stream by
	// MPlayer (stream_hls.c, fix211). Read here as a playlist, its pieces
	// were played once and the video closed with 404 as they were deleted
	if(IsWebAddress(browser.dir) && strcasecmp(ext, "m3u8") == 0)
		return 0;

	// a web address that is not a playlist file: ask the server first. A
	// radio stream was downloaded here for half a minute as a possible list
	// (fix207); 0 = not a list, the caller plays it as a file
	if(IsWebAddress(browser.dir) && !IsPlaylistExt(ext) && http_is_media(browser.dir))
		return 0;
	if(IsWebAddress(browser.dir) && http_cancel)
		return 0; // B in the "Please wait" window (fix207)

	// if this file has no extension, try parsing it as a plx anyway
	if(ext[0] == 0 || strcmp(ext, "plx") == 0)
	{
		res = ParsePLXPlaylist();

		switch(res)
		{
			case 0:
			case -4:
				if(ext[0] != 0)
					MessageShow(MSG_LIST_LOAD);
				break;
			case -1:
				MessageShow(MSG_LIST_OUT_OF_MEMORY);
				break;
			case -2:
				if(ext[0] != 0)
					MessageShow(MSG_LIST_NO_ENTRIES);
				break;
			case -3: // blank search query
			case -5: // search query - no results
				break;
		}

		// we parsed the list, or we failed and it was a .plx
		if(res > 0 || res <= -3 || ext[0] != 0)
		{
			FreeKeptList();
			return res;
		}
	}

	// allow MPlayer to try parsing the file
	if(IsWebAddress(browser.dir) && http_cancel)
	{
		FreeKeptList();
		return 0; // B while the plx was downloaded (fix207)
	}
	play_tree_t * list;
	if(keptList && strcmp(keptListUrl, browser.dir) == 0)
	{
		printf("playlist: %s read from the copy already downloaded (%d bytes)\n", browser.dir, keptListSize);
		// how the list gives the durations (a row with one is played at once):
		// its first "Length" line as it is
		{
			char *l = NULL;
			for(int n = 0; n + 6 < keptListSize && !l; n++)
				if((n == 0 || keptList[n-1] == '\n') && strncasecmp(keptList + n, "Length", 6) == 0)
					l = keptList + n;
			if(l)
			{
				int k = 0;
				while(k < 40 && l + k < keptList + keptListSize && l[k] != '\n' && l[k] != '\r')
					k++;
				printf("playlist: first duration line: '%.*s'\n", k, l);
			}
			else
				printf("playlist: no \"Length\" lines in it (%.20s...)\n", keptList);
		}
		list = parse_playlist_buffer(keptList, keptListSize, browser.dir);
	}
	else
		list = parse_playlist_file(browser.dir);
	FreeKeptList();

	if(!list)
	{
		if(ext[0] != 0 && IsPlaylistExt(ext))
			MessageShow(MSG_LIST_LOAD);
		return 0;
	}

	// MPlayer thinks it can parse anything. We should check if this list is sane
	play_tree_iter_t *pt_iter = pt_iter_create(&list, NULL);

	if(!pt_iter)
	{
		play_tree_free(list, 1);
		MessageShow(MSG_LIST_LOAD);
		return 0;
	}

	bool browserReset = false;
	int entries = 0; // fix262: the servers of one station
	int withLength = 0; // rows with a duration: played at once (fix512)
	oneStation = false;
	oneStationTitle[0] = 0;
	char *start;
	char file[MAXPATHLEN];
	play_tree_t* i;
	BROWSERENTRY *f_entry;

	for(i = pt_iter->tree; i != NULL; i = i->next)
	{
		if(!i->files || strlen(i->files[0]) >= MAXPATHLEN)
			continue;

		if(!FindDevice(i->files[0], NULL, NULL))
			continue;

		GetExt(i->files[0], ext);

		if(!IsAllowedProtocol(i->files[0]) && !IsAllowedExt(ext) && !IsPlaylistExt(ext))
			continue;

		snprintf(file, sizeof(file), "%s", i->files[0]); // (strcpy: a longer address wrote past it)
		CleanupPath(file);

		if(file[0] == 0)
			continue;

		if(!browserReset)
		{
			browserReset = true;

			ResetFiles();
			f_entry = AddEntryFiles();
			
			if(!f_entry) // add failed
				break;

			char *root = (char*)BrowserHistoryRetrieve();

			if(root[0] != 0)
			{
				GetExt(root, ext);
				f_entry->file = mem2_strdup(root, MEM2_BROWSER);
				if(!f_entry->file) //no mem
				{
					DeleteEntryFiles(f_entry);
					break;
				}		
				
				if(IsPlaylistExt(ext) || IsWebAddress(root))
					f_entry->type = TYPE_PLAYLIST;
				else
					f_entry->type = TYPE_FOLDER;
			}
			else if(!IsAllowedProtocol(file))
			{
				f_entry->file = mem2_strdup("..", MEM2_BROWSER);
				if(!f_entry->file) // no mem
				{
					DeleteEntryFiles(f_entry);
					break;
				}	
				f_entry->type = TYPE_FOLDER;
			}

			f_entry->display = mem2_strdup(gettext(" .."), MEM2_BROWSER);
			if(!f_entry->display) // no mem
			{
				DeleteEntryFiles(f_entry);
				break;
			}	
			f_entry->length = 0;
			f_entry->icon = ICON_FOLDER;

		}

		f_entry = AddEntryFiles();
		if(!f_entry) // add failed
		{
nomemParsePlaylistFile:		
			MessageShow(MSG_LIST_TOO_MANY);
			break;
		}

		f_entry->file = mem2_strdup(file, MEM2_BROWSER);
		if(!f_entry->file) // no mem
		{
			DeleteEntryFiles(f_entry);
			goto nomemParsePlaylistFile;
		}	

		// use parameter pt_prettyformat_title for displayname if it exists
		if(i->params) 
		{
			for (int n = 0; i->params[n].name != NULL; n++) 
			{
				if(strcasecmp(i->params[n].name,PLAY_TREE_PARAM_PRETTYFORMAT_TITLE) != 0)
					continue;
				if(i->params[n].value == NULL)
					break;
				f_entry->display = mem2_strdup(i->params[n].value, MEM2_BROWSER);
				if(!f_entry->display) // no mem
				{
					DeleteEntryFiles(f_entry);
					goto nomemParsePlaylistFile;
				}
				/* M3U thumbnails */
				//printf("thumb title: %s", i->params[n].image);
				f_entry->image = mem2_strdup(i->params[n].image, MEM2_BROWSER);
			//	f_entry->xml = mem2_strdup("sd1:/apps/wiimcplus/The Road to El Dorado.xml", MEM2_BROWSER);
				break;
			}
		}

		if(!f_entry->display)
		{
			start = strrchr(i->files[0],'/');

			// use part after last / for display name, if it's not already the end of the string
			if(start != NULL && start[1] != 0)
			{
				start++;
				f_entry->display = mem2_strdup(start, MEM2_BROWSER);
			}
			else
			{
				f_entry->display = mem2_strdup(i->files[0], MEM2_BROWSER);
			}
			if(!f_entry->display) // no mem
			{
				DeleteEntryFiles(f_entry);
				goto nomemParsePlaylistFile;
			}

			// hide the file's extension
			if(WiiSettings.hideExtensions)
				StripExt(f_entry->display);
		}

		// the title written in the list (not the end of the address)
		const char *listTitle = NULL;
		if(i->params)
			for(int n = 0; i->params[n].name != NULL; n++)
				if(strcasecmp(i->params[n].name, PLAY_TREE_PARAM_PRETTYFORMAT_TITLE) == 0)
				{
					listTitle = i->params[n].value;
					break;
				}
		// a duration in the list (PLS "LengthN" > 0; a live radio has -1):
		// a file to play, not a list (RiiTube: each video asked for four
		// times before playing, ~20 s each, user's log 28/11)
		if(i->params)
			for(int n = 0; i->params[n].name != NULL; n++)
				if(strcmp(i->params[n].name, "endpos") == 0 && i->params[n].value && atoi(i->params[n].value) > 0)
				{
					f_entry->media = true;
					f_entry->seconds = atoi(i->params[n].value);
					break;
				}
		if(f_entry->media)
			withLength++;
		CheckOneStation(entries == 0, file, listTitle);
		entries++;

		if(IsPlaylistExt(ext))
			f_entry->type = TYPE_PLAYLIST;

		if(menuCurrent == MENU_BROWSE_MUSIC)
		{
			// check if this file is in the playlist
			if(MusicPlaylistFind(f_entry))
				f_entry->icon = ICON_FILE_CHECKED;
			else
				f_entry->icon = ICON_FILE;
		}

	}

	pt_iter_destroy(&pt_iter);
	play_tree_free(list, 1);
	if(IsWebAddress(browser.dir))
		printf("playlist: %d rows, %d with a duration\n", entries, withLength);

	if(entries < 2)
		oneStation = false; // one entry: already played at once as before

	if(!browserReset)
	{
		MessageShow(MSG_LIST_NO_ENTRIES);
		return 0;
	}

	// back from a list inside this one: that list chosen, the rows as they
	// were (FindDirectory); otherwise the last loaded file
	if(browser.lastdir[0] != 0)
		FindDirectory();
	else
		FindFile();
	UpdateBrowser();

	return browser.numEntries;
}

/****************************************************************************
 * ParseOnlineMedia
 * 
 * Loads the current online media list into the filebrowser
 ***************************************************************************/
int ParseOnlineMedia()
{
	if(browserOnlineMedia.first == NULL)
		return 0;

	BROWSERENTRY *f_entry, *om_entry;

	if(browser.dir[0] != 0)
	{
		f_entry = AddEntryFiles();
		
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
		f_entry->type = TYPE_FOLDER;
		f_entry->icon = ICON_FOLDER;
	}

	char tmpurl[MAXPATHLEN];
	char tmpurl2[MAXPATHLEN*3];
	int dirLen = strlen(browser.dir);

	// both lists are walked and the file list is filled: in memory only,
	// nothing here waits for another thread
	BrowserLock();
	om_entry = browserOnlineMedia.first;
	while(om_entry)
	{
		if(!om_entry->file || !om_entry->url)
		{
			om_entry = om_entry->next;
			continue;
		}
		
		int filepathLen = strlen(om_entry->file);

		// add file
		if(strcmp(browser.dir, om_entry->file) == 0)
		{
			// unknown protocol - reject entry
			if(!IsAllowedProtocol(om_entry->url) && strstr(om_entry->url, "://") != NULL)
			{
				om_entry = om_entry->next;
				continue;
			}

			f_entry = AddEntryFiles();
			
			if(!f_entry)
				break;

			// a file of a device ("sd1:/...", the lists of My Lists) as it is
			if(IsAllowedProtocol(om_entry->url) ||
				(strstr(om_entry->url, ":/") && !strstr(om_entry->url, "://")))
				snprintf(tmpurl, MAXPATHLEN, "%s", om_entry->url);
			else // protocol not specified - assume http:// and append
				snprintf(tmpurl, MAXPATHLEN, "http://%s", om_entry->url);

			url_unescape_string(tmpurl2, tmpurl);
			f_entry->file = mem2_strdup(tmpurl2, MEM2_BROWSER);
			if(f_entry->file == NULL) //no mem
			{
				DeleteEntryFiles(f_entry);
				break;
			}
			if(om_entry->display)
			{
			f_entry->display = mem2_strdup(om_entry->display, MEM2_BROWSER);
				if(f_entry->display == NULL) //no mem
				{
					DeleteEntryFiles(f_entry);
					break;
				}
			}
			if(om_entry->image)
			{
			f_entry->image = mem2_strdup(om_entry->image, MEM2_BROWSER);
				if(f_entry->image == NULL) //no mem
				{
					DeleteEntryFiles(f_entry);
					break;
				}
			}
			f_entry->length = 0;
			f_entry->type = om_entry->type;
			f_entry->icon = om_entry->icon; // Favourites of My Lists: its star (mylists.cpp)
		}
		else if(filepathLen > dirLen && 
			strncmp(browser.dir, om_entry->file, dirLen) == 0)
		{
			char folder[MAXPATHLEN];
			strncpy(folder, &om_entry->file[dirLen], MAXPATHLEN-1);
			folder[MAXPATHLEN-1] = 0;
			char * end = strchr(folder, '/');
			if(end) *end = 0; // strip end
			
			// check if this folder was already added
			bool matchFound = false;
			f_entry = browser.first;
			while(f_entry)
			{
				if(f_entry->file && strcmp(f_entry->file, folder) == 0)
				{
					matchFound = true;
					break;
				}
				f_entry = f_entry->next;
			}

			if(!matchFound)
			{
				// add the folder
				f_entry = AddEntryFiles();
				
				if(!f_entry)
					break;

				f_entry->file = mem2_strdup(folder, MEM2_BROWSER);
				if(f_entry->file == NULL) //no mem
				{
					DeleteEntryFiles(f_entry);
					break;
				}
				f_entry->display = mem2_strdup(folder, MEM2_BROWSER);
				if(f_entry->display == NULL) //no mem
				{
					DeleteEntryFiles(f_entry);
					break;
				}
				f_entry->length = 0;
				f_entry->type = TYPE_FOLDER;
				f_entry->icon = ICON_FOLDER;
			}
		}
		om_entry = om_entry->next;
	}
	BrowserUnlock();

	// WitFLIX: Online Media keeps the order of onlinemedia.xml (no sorting)

	if(browser.lastdir[0] != 0)
		FindDirectory(); // try to find and select the last directory
	else if(findLoadedFile == 1)
		FindFile(); // try to find and select the last loaded file

	UpdateBrowser();
	return browser.numEntries;
}

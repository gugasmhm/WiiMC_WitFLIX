/****************************************************************************
 * WiiMC+ the user's lists on the screen: see menu_userlists.h
 ***************************************************************************/

#include <gccore.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <wiiuse/wpad.h>
#include <sys/param.h>

#include "libwiigui/gui.h"
#include "menu.h"
#include "menu_internal.h"
#include "menu_choicepanel.h"
#include "menu_userlists.h"
#include "wiimc.h"      // loadedFile, loadedFileDisplay: the channel of the star
#include "input.h"       // remoteHeld
#include "keys.h"
#include "filelist.h"
#include "video.h"       // screenwidth
#include "look/look.h"
#include "filebrowser.h"
#include "fileop.h"      // IsWebAddress
#include "userlists.h"
#include "utils/gettext.h"

#define HOLD_MS 500

// a name typed on the keyboard: no spaces at its start and end (user 25/11:
// " Radio" was taken as it was)
static void Trim(char *t)
{
	char *p = t;
	while(*p == ' ' || *p == '\t')
		p++;
	if(p != t)
		memmove(t, p, strlen(p) + 1);
	int n = strlen(t);
	while(n > 0 && (t[n-1] == ' ' || t[n-1] == '\t'))
		t[--n] = 0;
}      // A held this long on a station of a list: its options

/****************************************************************************
 * The star: "Save to a list"
 ***************************************************************************/
struct SaveData
{
	const char *url, *name, *logo;
	char lists[USERLISTS_MAX][USERLIST_NAME_LEN];
	int n;   // the lists; the row after them is "New list..."
};

// a list ticked or not: the station goes in or out, the panel stays open
static bool SaveChosen(ChoicePanel *p, int row, void *d)
{
	SaveData *s = (SaveData *)d;
	if(row >= s->n)
		return false; // "New list...": the keyboard, once the panel is closed
	const char *list = s->lists[row];
	if(p->GetBox(row))
		UserListRemove(list, s->url);
	else
		UserListAdd(list, s->name, s->url, s->logo);
	p->SetBox(row, UserListHas(list, s->url)); // what the file says now
	return true;
}

void SaveToListPanel(const char *url, const char *name, const char *logo, int right, int top, int kind)
{
	if(!url || !url[0] || (kind != USERLIST_RADIO && kind != USERLIST_TV))
		return;
	bool tv = kind == USERLIST_TV;
	SaveData *s = new SaveData;
	s->url = url;
	s->name = name && name[0] ? name : url;
	s->logo = logo ? logo : "";
	// only the lists of its kind: radios with radios, channels with channels
	// (user 25/11: never mixed)
	s->n = UserListsGet(s->lists, USERLISTS_MAX, kind);
	if(s->n > CHOICE_ROWS_MAX - 1)
		s->n = CHOICE_ROWS_MAX - 1; // the rows of the panel; "New list..." last

	ChoicePanel p("Save to a list");
	p.SetTitleIcon(look_ch_star_png);
	p.SetHint("A: add / remove \xc2\xb7 B: close");
	for(int i = 0; i < s->n; i++)
	{
		bool fav = UserListIsFavourites(s->lists[i]); // UserListsGet: the favourites first
		p.Add(UserListShownName(s->lists[i]), fav ? look_ch_star_png : tv ? look_ch_tv_png : look_ch_radio_png,
			UserListHas(s->lists[i], url) ? CHOICE_BOX_ON : CHOICE_BOX_OFF);
	}
	p.Add(tv ? "New channel list\xe2\x80\xa6" : "New radio list\xe2\x80\xa6", look_plus_png, CHOICE_NO_BOX, true, true);
	printf("lists: save to a list: %s \"%s\" (%d lists of %s)\n", url, s->name, s->n, tv ? "TV channels" : "radios");

	int row = p.Run(right, top, SaveChosen, s);
	if(row == s->n)
	{
		// a new list: its name, then the station in it (a name already
		// there: the station goes in that list), and its kind
		char list[USERLIST_NAME_LEN] = "";
		if(OnScreenKeyboard(list, USERLIST_NAME_LEN - 1, gettext("List name")) && (Trim(list), list[0]))
		{
			if(!UserListNameGood(list) || UserListIsFavourites(list))
				ErrorPrompt("A list name cannot have / \\ : * ? \" < > |");
			else if(!UserListAdd(list, s->name, url, s->logo) && !UserListHas(list, url))
				ErrorPrompt("The list could not be saved.");
			else
			{
				UserListSetKind(list, kind);
				printf("lists: new list \"%s\" with %s\n", list, url);
			}
		}
	}
	delete s;
}

// the star of the TV bar (25/11, bozza t3): the channel playing into the
// lists of channels. Its name and logo as its list has them
void SaveChannelPanel()
{
	char url[MAXPATHLEN], name[256], logo[512] = "";
	snprintf(url, sizeof(url), "%s", loadedFile);
	snprintf(name, sizeof(name), "%s", loadedFileDisplay);
	BrowserLock();
	for(BROWSERENTRY *e = browser.first; e; e = e->next)
		if(e->file && strcmp(e->file, url) == 0 && e->image && IsWebAddress(e->image))
		{
			snprintf(logo, sizeof(logo), "%s", e->image);
			break;
		}
	BrowserUnlock();
	SaveToListPanel(url, name, logo, screenwidth - LOOK_MARGIN, 90, USERLIST_TV);
}

// a list whose text does not say radio or TV: the user says it, once (it is
// written into the list). USERLIST_UNKNOWN when B closes the question
static int AskKind(const char *list, int top)
{
	ChoicePanel p(list);
	p.SetKicker("RADIO OR TV?");
	p.Add("Radio stations", look_ch_radio_png);
	p.Add("TV channels", look_ch_tv_png);
	int row = p.Run(screenwidth - LOOK_MARGIN, top, NULL, NULL);
	if(row < 0)
		return USERLIST_UNKNOWN;
	int kind = row == 0 ? USERLIST_RADIO : USERLIST_TV;
	UserListSetKind(list, kind);
	return kind;
}

/****************************************************************************
 * A held on a station of a list: "Options"
 ***************************************************************************/
static bool ListEntryHasOptions()
{
	char list[USERLIST_NAME_LEN];
	BrowserLock();
	bool has = UserListFromPath(browser.dir, list, sizeof(list)) && browser.selIndex &&
		browser.selIndex->file && browser.selIndex->type != TYPE_FOLDER &&
		IsWebAddress(browser.selIndex->file);
	BrowserUnlock();
	return has;
}

static bool ADown()
{
	u32 h = userInput[0].wpad ? remoteHeld : 0;
	return (h & (WPAD_BUTTON_A | WPAD_CLASSIC_BUTTON_A)) || (userInput[0].pad.btns_h & PAD_BUTTON_A);
}

static bool ListEntryHeldLong()
{
	KeyHold hold = KEY_HOLD(HOLD_MS, "A on a station of a list");
	KeyHoldDown(&hold);
	while(!guiShutdown)
	{
		usleep(THREAD_SLEEP);
		SIM_FRAME();
		int k = KeyHoldUpdate(&hold, ADown());
		if(k == KEY_LONG)
			return true;
		if(k == KEY_SHORT)
			return false;
	}
	return false;
}

// which of the entries with the address of e it is (0: the first), in the
// order of the list on the screen = the order of the file
static int NthOf(BROWSERENTRY *e)
{
	int nth = 0;
	for(BROWSERENTRY *x = browser.first; x && x != e; x = x->next)
		if(x->file && e->file && strcmp(x->file, e->file) == 0)
			nth++;
	return nth;
}

// the list read again (it changed); chosen and in sight: the nth entry of
// url (url NULL: the entry now at pos + shift, or the last)
static void ReloadList(const char *url, int nth, int rows, int shift = 0)
{
	BrowserLock();
	int top = browser.pageIndex;
	int pos = (browser.selIndex ? browser.selIndex->pos : 0) + shift;
	BrowserUnlock();
	BrowserChangeFolder(false, true);
	BrowserLock();
	browser.pageIndex = top;
	BROWSERENTRY *found = NULL, *atPos = NULL, *last = NULL;
	int seen = 0;
	for(BROWSERENTRY *e = browser.first; e; e = e->next)
	{
		last = e;
		if(e->pos == pos) atPos = e;
		if(url && !found && e->file && strcmp(e->file, url) == 0 && seen++ == nth) found = e;
	}
	BROWSERENTRY *e = found ? found : atPos ? atPos : last;
	if(e)
	{
		browser.selIndex = e;
		printf("lists: reloaded, entry %d chosen (%s)\n", e->pos, found ? "the same one" : "its place");
		if(e->pos < browser.pageIndex)
			browser.pageIndex = e->pos;
		else if(rows > 0 && e->pos >= browser.pageIndex + rows)
			browser.pageIndex = e->pos - rows + 1;
	}
	if(browser.pageIndex + rows > browser.numEntries)
		browser.pageIndex = browser.numEntries - rows;
	if(browser.pageIndex < 0)
		browser.pageIndex = 0;
	BrowserUnlock();
	UpdateBrowser();
}

enum { OPT_SAVE, OPT_RENAME, OPT_REMOVE, OPT_UP, OPT_DOWN };

struct OptionsData
{
	char list[USERLIST_NAME_LEN];
	char url[MAXPATHLEN];
	char logo[512];
	int nth;   // which of the entries with this address (a list may have it twice)
	int rows;
};

static bool OptionChosen(ChoicePanel *p, int row, void *d)
{
	OptionsData *o = (OptionsData *)d;
	if(row != OPT_UP && row != OPT_DOWN)
		return false; // rename, remove: once the panel is closed
	int step = row == OPT_UP ? -1 : 1;
	if(UserListMove(o->list, o->url, step, o->nth))
	{
		ReloadList(NULL, 0, o->rows, step); // the row moves under the panel: its new place
		BrowserLock();
		if(browser.selIndex)
			o->nth = NthOf(browser.selIndex); // past another copy of it: its count changed
		BrowserUnlock();
	}
	return true;
}

static void ListEntryOptions(int top, int rows)
{
	OptionsData *o = new OptionsData;
	char name[256];
	BrowserLock();
	bool ok = UserListFromPath(browser.dir, o->list, sizeof(o->list)) && browser.selIndex && browser.selIndex->file;
	if(ok)
	{
		snprintf(o->url, sizeof(o->url), "%s", browser.selIndex->file);
		snprintf(name, sizeof(name), "%s", browser.selIndex->display ? browser.selIndex->display : browser.selIndex->file);
		snprintf(o->logo, sizeof(o->logo), "%s", browser.selIndex->image && IsWebAddress(browser.selIndex->image) ? browser.selIndex->image : "");
		o->nth = NthOf(browser.selIndex);
	}
	BrowserUnlock();
	if(!ok)
	{
		delete o;
		return;
	}
	o->rows = rows;
	printf("lists: options of %s in \"%s\"\n", o->url, o->list);

	ChoicePanel p(name);
	p.SetKicker("OPTIONS");
	// first, apart: the station into the user's lists (25/11, bozza t2)
	p.Add("Save to a list\xe2\x80\xa6", look_ch_star_png);
	p.Add("Rename", look_ch_pen_png, CHOICE_NO_BOX, false, true);
	p.Add("Remove from the list", look_ch_trash_png);
	p.Add("Move up", look_ch_up_png);
	p.Add("Move down", look_ch_down_png);
	int row = p.Run(screenwidth - LOOK_MARGIN, top, OptionChosen, o);

	if(row == OPT_SAVE)
	{
		// the kind of the list it is in (asked when its text does not say)
		int kind = UserListKind(o->list);
		if(kind == USERLIST_UNKNOWN)
			kind = AskKind(o->list, top);
		if(kind != USERLIST_UNKNOWN)
		{
			SaveToListPanel(o->url, name, o->logo, screenwidth - LOOK_MARGIN, top, kind);
			ReloadList(NULL, 0, rows); // taken out of this very list, maybe: the same place
		}
	}
	else if(row == OPT_RENAME)
	{
		char caption[256], newName[USERLIST_NAME_LEN * 2];
		snprintf(caption, sizeof(caption), gettext("New name in \"%s\" \xc2\xb7 was: %s"),
			UserListShownName(o->list), name);
		snprintf(newName, sizeof(newName), "%s", name);
		if(OnScreenKeyboard(newName, sizeof(newName) - 1, caption))
		{
			Trim(newName);
			if(newName[0] && strcmp(newName, name) != 0)
			{
				if(UserListRename(o->list, o->url, newName, o->nth))
				{
					NowPlayingRenamed(o->url, newName);
					ReloadList(o->url, o->nth, rows);
				}
				else
					ErrorPrompt("The list could not be saved.");
			}
		}
	}
	else if(row == OPT_REMOVE)
	{
		if(UserListRemove(o->list, o->url, o->nth))
			ReloadList(NULL, 0, rows); // the one now at its place
		else
			ErrorPrompt("The list could not be saved.");
	}
	delete o;
}

/****************************************************************************
 * A held on a list in My Lists: "Options" (Rename list, Delete list; 25/11,
 * bozze t4/t5). Not on Favourites, as the favourites of the other apps
 ***************************************************************************/
static bool ListHasOptions(char *list, int len, char *path, int plen)
{
	char inList[USERLIST_NAME_LEN];
	BrowserLock();
	bool has = !UserListFromPath(browser.dir, inList, sizeof(inList)) && browser.selIndex &&
		browser.selIndex->file && browser.selIndex->type == TYPE_PLAYLIST &&
		UserListFromPath(browser.selIndex->file, list, len) && !UserListIsFavourites(list);
	if(has)
		snprintf(path, plen, "%s", browser.selIndex->file);
	BrowserUnlock();
	return has;
}

enum { LOPT_RENAME, LOPT_DELETE };

static void ListOptions(const char *list, const char *path, int top, int rows)
{
	printf("lists: options of the list \"%s\"\n", list);
	ChoicePanel p(list);
	p.SetKicker("OPTIONS");
	p.Add("Rename list", look_ch_pen_png);
	p.Add("Delete list", look_ch_trash_png);
	p.SetDanger(LOPT_DELETE);
	int row = p.Run(screenwidth - LOOK_MARGIN, top, NULL, NULL);

	if(row == LOPT_RENAME)
	{
		char caption[256], newName[USERLIST_NAME_LEN];
		snprintf(caption, sizeof(caption), gettext("New name of the list \xc2\xb7 was: %s"), list);
		snprintf(newName, sizeof(newName), "%s", list);
		if(!OnScreenKeyboard(newName, sizeof(newName) - 1, caption))
			return;
		Trim(newName);
		if(!newName[0] || strcmp(newName, list) == 0)
			return;
		if(!UserListNameGood(newName))
			ErrorPrompt("A list name cannot have / \\ : * ? \" < > |");
		else if(!UserListRenameList(list, newName))
			ErrorPrompt("There is already a list with this name, or it could not be renamed.");
		else
		{
			char to[MAXPATHLEN];
			snprintf(to, sizeof(to), "%s", path);
			char *slash = strrchr(to, '/');
			if(slash)
				snprintf(slash + 1, sizeof(to) - (slash + 1 - to), "%s.m3u", newName);
			ReloadList(to, 0, rows);
		}
	}
	else if(row == LOPT_DELETE)
	{
		char msg[300];
		snprintf(msg, sizeof(msg), gettext("\"%s\" goes from My Lists, with its stations. It cannot be undone."), list);
		if(WindowPrompt("Delete the list?", msg, "Delete", "Cancel") == 1)
		{
			if(UserListDelete(list))
				ReloadList(NULL, 0, rows); // the list now at its place is chosen
			else
				ErrorPrompt("The list could not be deleted.");
		}
	}
}

// WitFLIX: A held on a film, series or channel of Online Media (not in a
// list of My Lists): "Save to a list" (the favourites, a .m3u file in the
// lists folder of the app: nothing online)
static bool OnlineEntryFavourite(char *url, int ulen, char *name, int nlen, char *logo, int llen)
{
	if(menuCurrent != MENU_BROWSE_ONLINEMEDIA)
		return false;
	char inList[USERLIST_NAME_LEN];
	BrowserLock();
	bool ok = !UserListFromPath(browser.dir, inList, sizeof(inList)) && browser.selIndex &&
		browser.selIndex->file && browser.selIndex->type != TYPE_FOLDER &&
		IsWebAddress(browser.selIndex->file);
	if(ok)
	{
		snprintf(url, ulen, "%s", browser.selIndex->file);
		snprintf(name, nlen, "%s", browser.selIndex->display ? browser.selIndex->display : browser.selIndex->file);
		snprintf(logo, llen, "%s", browser.selIndex->image && IsWebAddress(browser.selIndex->image) ? browser.selIndex->image : "");
	}
	BrowserUnlock();
	return ok;
}

bool UserListsHoldA(int top, int rows)
{
	char list[USERLIST_NAME_LEN], path[MAXPATHLEN];
	char favUrl[MAXPATHLEN], favName[256], favLogo[512];
	bool onList = ListHasOptions(list, sizeof(list), path, sizeof(path));
	bool onFav = !onList && !ListEntryHasOptions() &&
		OnlineEntryFavourite(favUrl, sizeof(favUrl), favName, sizeof(favName), favLogo, sizeof(favLogo));
	if(onFav)
	{
		if(!ListEntryHeldLong())
			return false; // a press: it plays as usual
		SaveToListPanel(favUrl, favName, favLogo, screenwidth - LOOK_MARGIN, top, USERLIST_TV);
		return true;
	}
	if(!onList && !ListEntryHasOptions())
		return false;
	if(!ListEntryHeldLong())
		return false; // a press: it opens as usual
	if(onList)
		ListOptions(list, path, top, rows);
	else
		ListEntryOptions(top, rows);
	return true;
}

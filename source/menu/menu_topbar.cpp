/****************************************************************************
 * WiiMC+
 *
 * menu_topbar.cpp
 * The bar of the areas at the top (new look, docs/LOOK.md): drawn by the
 * look manager, no pictures but the white icons. The area shown has its
 * icon and its name on a box of the theme (the drafts), the others only
 * the icon, their name as the tooltip. The
 * buttons are the ones of menu.cpp (videosBtn...): what A does on them does
 * not change.
 ***************************************************************************/

#include <gccore.h>
#include <string.h>

#include "libwiigui/gui.h"
#include "menu.h"
#include "menu_internal.h"
#include "menu_topbar.h"
#include "look/look.h"
#include "look/look_images.h" // LookImageOfTheme
#include "look/look_logo.h"
#include "look_logo_png.h"
#include "settings.h"
#include "utils/gettext.h"
#include "filelist.h"

#define TABS 5
#define TAB_H 44
#define TAB_ICON 28   // the icons are 32x32, drawn at 28
#define TAB_PAD 9     // left and right of the icon of a tab without its name
#define BAR_TOP 18    // the tabs start here (the drafts: 17-61, inside what every TV shows)

struct AreaTab
{
	GuiButton *btn;
	LookBox *box;      // the area shown: a box of the theme
	LookBox *boxOver;  // pointed at: a lighter box
	GuiImageData *iconData;
	GuiImage *icon;
	GuiImage *iconOver; // pointed at, with a mark of the theme: the icon lit (27/11)
	GuiImage *mark;     // the theme's mark under the area shown (area_mark.png)
	GuiImage *markOver; // the same, faint, under an area pointed at
	GuiText *label;    // only for the area shown
	GuiTooltip *tip;   // its name, on the others
	int menu;          // MENU_...
};

static AreaTab tabs[TABS];
static int tabCount = 0;
static int shownMenu = -1;
static LookBox *barBg = NULL;
static LookBox *barLine = NULL;
// 27/11 (WiiMC Classic): a theme of the SD may mark the area shown with a
// picture (area_mark.png, 128x8: a stretch of the line lit, under the tab)
// instead of a box; ours is empty, so the built-in themes draw as before
static GuiImageData *markData = NULL;

// WitFLIX: the first tab is the logo WitFLIX (Online Media, never boxed: the
// gold FLIX would vanish on the gold box); the other one is the word
// "Settings" written at the right end of the bar, no icon
#define LOGO_H 28
static GuiImageData *wfLogoData = NULL;
static GuiImage *wfLogo = NULL;
static int wfLogoW = 0;

void TopBarWitflix(GuiButton *online, GuiButton *settings)
{
	wfLogoData = new GuiImageData(look_logo_png);
	f32 sc = (f32)LOGO_H / wfLogoData->GetHeight();
	wfLogoW = (int)(wfLogoData->GetWidth() * sc);
	wfLogo = new GuiImage(wfLogoData);
	wfLogo->SetScale(sc);
	wfLogo->SetAlignment(ALIGN_LEFT, ALIGN_MIDDLE);
	// GetLeft keeps the left edge of a scaled picture, so only the height is centred
	wfLogo->SetPosition(TAB_PAD, 0);
	for(int i = 0; i < tabCount; i++)
	{
		AreaTab *t = &tabs[i];
		if(t->btn == online)
		{
			t->btn->SetIcon(wfLogo);
			t->btn->SetIconOver(NULL);
			t->btn->SetTooltip(NULL);
			t->tip = NULL;
			t->label->SetText("");
		}
		else if(t->btn == settings)
		{
			t->icon->SetVisible(false);
			t->iconOver->SetVisible(false);
			t->label->SetText("Settings"); // the msgid: ResetText translates it again when the language is loaded
			t->label->SetPosition(TAB_PAD, 0);
			t->tip = NULL;
		}
	}
}

static bool ThemeHas(const u8 *png)
{
	const u8 *b;
	int l;
	return LookImageOfTheme(png, &b, &l);
}

// a picture drawn from x (left) as w wide (GetLeft already moves a scaled
// picture so that its left edge stays: 27/11, moving it here too put the
// mark 10 px left of its area, photo of the user)
static void Stretch(GuiImage *img, int x, int y, int w)
{
	img->SetScaleX((f32)w / img->GetWidth());
	img->SetPosition(x, y);
}

void TopBarSetupBackground(GuiWindow *w)
{
	barBg = new LookBox(screenwidth, LOOK_TOPBAR, look.bar, 0);
	barBg->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	barBg->SetPosition(0, 0);
	barLine = new LookBox(screenwidth, 3, look.barLine, 0);
	barLine->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	barLine->SetPosition(0, LOOK_TOPBAR);
	markData = new GuiImageData(look_area_mark_png);
	w->Append(barBg);
	w->Append(barLine);
}

// the theme now: its bar of the areas drawn or not (lookTopBarHidden)
void TopBarFollowTheme()
{
	if(barBg)
		barBg->SetVisible(!lookTopBarHidden);
	TopBarPlace(); // the theme's mark or the box under the area shown
}

GuiButton *TopBarAddTab(const u8 *iconPng, const char *name, int menu,
	UpdateCallback onA, GuiTrigger *trigA, GuiTooltip *tip)
{
	if(tabCount == TABS)
		return NULL;
	AreaTab *t = &tabs[tabCount++];
	t->menu = menu;
	t->box = new LookBox(46, TAB_H, look.areaOn); // the area shown (areaOn, 26/11)
	t->boxOver = new LookBox(46, TAB_H, look.row);
	t->iconData = new GuiImageData(iconPng);
	t->icon = new GuiImage(t->iconData);
	t->icon->SetScale(TAB_ICON / 32.0f);
	t->icon->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	t->icon->SetPosition(TAB_PAD - 2, (TAB_H - 32) / 2 + 2); // the glyphs sit high in their 32 px images: centred in the tab
	t->icon->SetTint(look.text2);
	t->iconOver = new GuiImage(t->iconData);
	t->iconOver->SetScale(TAB_ICON / 32.0f);
	t->iconOver->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	t->iconOver->SetPosition(TAB_PAD - 2, (TAB_H - 32) / 2 + 2);
	t->iconOver->SetTint(look.text);
	t->mark = new GuiImage(markData);
	t->mark->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	t->markOver = new GuiImage(markData);
	t->markOver->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	t->markOver->SetAlpha(140); // the hover: the line lit faintly (user 27/11, "B")
	t->label = new GuiText(name, 18, look.text);
	t->label->SetAlignment(ALIGN_LEFT, ALIGN_MIDDLE);
	t->label->SetPosition(TAB_PAD + TAB_ICON + 8, 0);
	t->label->SetVisible(false);

	t->btn = new GuiButton(46, TAB_H);
	t->btn->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	t->btn->SetImageOver(t->boxOver);
	t->btn->SetIcon(t->icon);
	t->btn->SetLabel(t->label);
	t->btn->SetTrigger(trigA);
	t->btn->SetSelectable(false);
	t->tip = tip;
	if(tip)
		t->btn->SetTooltip(tip);
	t->btn->SetUpdateCallback(onA);
	return t->btn;
}

// the tabs from the left; the one shown is wider, with its name (the
// drafts; the user, 20/11: the theme as in the drafts), so the tabs after
// it move when the area changes. The bench points at an area by name
// (punta-area, TopBarTabCentre). Hidden ones (DVD when off) take no room
#define TAB_W     (2 * TAB_PAD + TAB_ICON)
#define TAB_PITCH 56

static int lastSetTextW = -1;

void TopBarPlace()
{
	bool marks = markData && ThemeHas(look_area_mark_png);
	int x = LOOK_MARGIN;
	for(int i = 0; i < tabCount; i++)
	{
		AreaTab *t = &tabs[i];
		if(!t->btn->IsVisible())
			continue;
		bool on = t->menu == shownMenu;
		bool isLogo = wfLogo && t->menu == MENU_BROWSE_ONLINEMEDIA;
		bool isSet = wfLogo && t->menu == MENU_SETTINGS;
		if(isSet)
			lastSetTextW = t->label->GetTextWidth();
		int w = isLogo ? wfLogoW + 2 * TAB_PAD
			: isSet ? lastSetTextW + 2 * TAB_PAD + 6
			: on ? TAB_W + t->label->GetTextWidth() + 14 : TAB_W;
		t->btn->SetSize(w, TAB_H);
		t->box->SetSize(w, TAB_H);
		t->boxOver->SetSize(w, TAB_H);
		if(isLogo)
		{
			t->btn->SetImage(NULL);
			t->btn->SetImageOver(NULL);
			t->btn->SetIconOver(NULL);
		}
		else if(marks)
		{
			// the line lit under the area (centred on it: line 63-65, mark 8 tall)
			int my = LOOK_TOPBAR + 1 - 4 - BAR_TOP;
			Stretch(t->mark, 0, my, w);
			Stretch(t->markOver, 0, my, w);
			t->btn->SetImage(on ? t->mark : NULL);
			t->btn->SetImageOver(on ? t->mark : t->markOver);
			t->btn->SetIconOver(on ? NULL : t->iconOver);
		}
		else
		{
			t->btn->SetImage(on ? t->box : NULL);
			t->btn->SetImageOver(on ? t->box : t->boxOver);
			t->btn->SetIconOver(NULL);
		}
		t->icon->SetTint(on ? look.text : look.text2);
		t->label->SetVisible(isSet ? true : isLogo ? false : on);
		if(isSet)
			t->label->SetColor(on ? look.text : look.text2);
		t->btn->SetTooltip(on || isLogo || isSet ? NULL : t->tip); // the name is written: no tooltip
		if(isSet)
		{
			t->btn->SetPosition(screenwidth - LOOK_MARGIN - w, BAR_TOP);
			continue;
		}
		t->btn->SetPosition(x, BAR_TOP);
		x += w + (TAB_PITCH - TAB_W);
	}
}

// every frame (GUI thread): the written "Settings" is as wide as its text now.
// The width it had when the bar was made depended on the font and language at
// that moment and left the word cut at the edge until the first click
// (video of the user, 23/12)
void TopBarCheckWidth()
{
	if(!wfLogo)
		return;
	for(int i = 0; i < tabCount; i++)
	{
		AreaTab *t = &tabs[i];
		if(t->menu == MENU_SETTINGS && t->btn->IsVisible())
		{
			if(t->label->GetTextWidth() != lastSetTextW)
				TopBarPlace();
			return;
		}
	}
}

// the area of a screen (the music player is in Music, every settings
// screen in Settings)
void TopBarShowArea(int menu)
{
	if(menu == MENU_PLAYER)
		menu = MENU_BROWSE_ONLINEMEDIA; // WitFLIX: radio comes from there
	if(menu > MENU_SETTINGS)
		menu = MENU_SETTINGS;
	if(menu == shownMenu)
		return;
	shownMenu = menu;
	TopBarPlace();
}

// the bench (punta-area): the middle of the tab of an area on the screen
bool TopBarTabCentre(int menu, int *x, int *y)
{
	for(int i = 0; i < tabCount; i++)
	{
		AreaTab *t = &tabs[i];
		if(t->menu != menu || !t->btn->IsVisible())
			continue;
		*x = t->btn->GetLeft() + t->btn->GetWidth() / 2;
		*y = t->btn->GetTop() + TAB_H / 2;
		return true;
	}
	return false;
}

// the logo on the right of the bar: one picture (look_logo.h, user 25/11:
// not written with the font any more); the theme may bring its own
GuiButton *TopBarLogo()
{
	static LookLogo logo(21); // as the text of 21 px it was: about 80 px wide
	logo.SetAlignment(ALIGN_LEFT, ALIGN_MIDDLE);
	logo.SetPosition(0, 0);
	logo.FitParent(true);
	GuiButton *b = new GuiButton(logo.Width(), 46);
	b->SetAlignment(ALIGN_RIGHT, ALIGN_TOP);
	b->SetPosition(-LOOK_MARGIN, 18); // centred on the tabs (18-61)
	b->SetImage(&logo);
	return b;
}

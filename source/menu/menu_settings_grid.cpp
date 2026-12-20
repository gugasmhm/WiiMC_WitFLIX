/****************************************************************************
 * WiiMC+
 *
 * menu_settings_grid.cpp
 * The sections of the settings on tiles (menu_settings_grid.h)
 ***************************************************************************/

#include <gccore.h>
#include <stdio.h>
#include <string.h>

#include "menu.h"
#include "menu_internal.h"
#include "menu_settings_grid.h"
#include "input.h"

// the drafts: from the line under the path to 8 px over the back bar, 36
// px from the sides, 8 px between the tiles
#define GRID_TOP    LOOK_LIST_TOP
#define GRID_BOTTOM (480 - LOOK_BACKBAR_H - 8)
#define GRID_GAP    8

static SettingsGrid *shownGrid = NULL; // the grid on screen (the bench)

SettingsGrid::SettingsGrid() : count(0), cursor(0), padMode(false), lastX(0), lastY(0),
	headBg(NULL), headOver(NULL), headPill(NULL), headPillOver(NULL), headIconData(NULL), headIcon(NULL),
	headName(NULL), headLine(NULL), headPillTxt(NULL), headBtn(NULL), pillW(70)
{
	memset(btn, 0, sizeof(btn));
}

#define HEAD_H 66 // the strip (the drafts: 66 high, 10 over the tiles)

void SettingsGrid::SetHead(const u8 *iconPng, const char *n, const char *line, bool accent, const char *pill)
{
	int w = screenwidth - 2 * LOOK_MARGIN;
	if(!headBtn)
	{
		headBg = new LookBox(w, HEAD_H, look.sel, 14);
		headOver = new LookBox(w, HEAD_H, look.sel, 14);
		headIconData = new GuiImageData(iconPng);
		headIcon = new GuiImage(headIconData);
		headIcon->SetTint(look.text);
		headIcon->SetAlignment(ALIGN_LEFT, ALIGN_MIDDLE);
		headIcon->SetPosition(16, 0);
		headName = new GuiText(n, 20, look.text);
		headName->SetAlignment(ALIGN_LEFT, ALIGN_MIDDLE);
		headName->SetPosition(16 + 38 + 14, -11);
		headLine = new GuiText(NULL, 15, look.text2);
		headLine->SetAlignment(ALIGN_LEFT, ALIGN_MIDDLE);
		headLine->SetPosition(16 + 38 + 14, 12);
		headPillTxt = new GuiText(NULL, 15, look.text);
		headPill = new LookBox(70, 28, look.strip, 14);
		headPillOver = new LookBox(70, 28, look.sel, 14);
		headBtn = new GuiButton(w, HEAD_H);
		headBtn->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
		headBtn->SetImage(headBg);
		headBtn->SetImageOver(headOver);
		headBtn->SetIcon(headIcon);
		headBtn->SetLabel(headName, 0);
		headBtn->SetLabel(headLine, 1);
		headBtn->SetTrigger(trigA);
		headBtn->SetSelectable(false);
	}
	headBg->SetRing(look.barLine, 3);
	headOver->SetRing(look.text, 3);
	headLine->SetText(line);
	headLine->SetColor(accent ? look.accent : look.text2);
	headLine->SetFontSize(accent ? 16 : 15);
	headLine->SetMaxWidth(w - 16 - 38 - 14 - 110);
	headPillTxt->SetText(pill);
	int pw = headPillTxt->GetTextWidth() + 26;
	headPill->SetSize(pw, 28);
	headPill->SetFill(accent ? look.sel : look.strip);
	headPill->SetRing(accent ? look.ring : look.track, 2);
	headPillTxt->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	pillW = pw;
}

SettingsGrid::~SettingsGrid()
{
	if(shownGrid == this)
		shownGrid = NULL;
	Clear();
	delete headBtn; delete headBg; delete headOver; delete headPill; delete headPillOver;
	delete headIcon; delete headIconData; delete headName; delete headLine; delete headPillTxt;
}

bool SettingsGridTileCentre(int n, int *x, int *y)
{
	SettingsGrid *g = shownGrid;
	return g && g->TileCentre(n, x, y);
}

bool SettingsGrid::TileCentre(int n, int *x, int *y)
{
	if(n < 0 || n >= count)
		return false;
	*x = btn[n]->GetLeft() + btn[n]->GetWidth() / 2;
	*y = btn[n]->GetTop() + btn[n]->GetHeight() / 2;
	return true;
}

void SettingsGrid::Clear()
{
	for(int i = 0; i < count; i++)
	{
		delete btn[i]; delete bg[i]; delete over[i];
		delete icon[i]; delete iconData[i];
		delete name[i]; delete hint[i];
		btn[i] = NULL;
	}
	count = 0;
}

void SettingsGrid::Add(const u8 *iconPng, const char *n, const char *h)
{
	if(count >= GRID_MAX)
		return;
	int i = count++;
	bg[i] = new LookBox(280, 70, look.row, 10);
	over[i] = new LookBox(280, 70, look.sel, 10);
	over[i]->SetRing(look.ring, 3);
	iconData[i] = new GuiImageData(iconPng);
	icon[i] = new GuiImage(iconData[i]);
	icon[i]->SetTint(look.text);
	icon[i]->SetAlignment(ALIGN_LEFT, ALIGN_MIDDLE);
	icon[i]->SetPosition(12 - 1, 0); // 34 px in a picture of 36
	name[i] = new GuiText(n, LOOK_TEXT, look.text);
	name[i]->SetAlignment(ALIGN_LEFT, ALIGN_MIDDLE);
	hint[i] = new GuiText(h, LOOK_TEXT2, look.text2);
	hint[i]->SetAlignment(ALIGN_LEFT, ALIGN_MIDDLE);
	btn[i] = new GuiButton(280, 70);
	btn[i]->SetAlignment(ALIGN_LEFT, ALIGN_TOP);
	btn[i]->SetImage(bg[i]);
	btn[i]->SetImageOver(over[i]);
	btn[i]->SetIcon(icon[i]);
	btn[i]->SetLabel(name[i], 0);
	btn[i]->SetLabel(hint[i], 1);
	btn[i]->SetTrigger(trigA);
	btn[i]->SetSelectable(false);
}

void SettingsGrid::SetHint(int i, const char *h)
{
	if(i >= 0 && i < count)
		hint[i]->SetText(h);
}

// more than 10 sections (user 27/11: 12): 4 columns of small tiles, the icon
// over a short name (the drafts, 1-Home); fewer: 2 columns, name and line
int SettingsGrid::Columns()
{
	return (count > 10 || headBtn) ? 4 : 2; // WitFLIX: with the strip, always 4 columns under it (2 columns put the tiles over the strip: Geral and Visual opened Calibrate)
}

void SettingsGrid::Place()
{
	int top = GRID_TOP;
	if(headBtn)
	{
		// the drafts: the strip at 108, the tiles 10 under it, 66 high
		headBtn->SetPosition(LOOK_MARGIN, LOOK_LIST_TOP - 8);
		int px = screenwidth - LOOK_MARGIN - 16 - pillW, py = LOOK_LIST_TOP - 8 + HEAD_H / 2 - 14;
		headPill->SetPosition(px, py);
		headPillTxt->SetPosition(px + 13, py + 4);
		top = LOOK_LIST_TOP - 8 + HEAD_H + 10;
	}
	if(Columns() == 4)
	{
		int cols = 4, rows = (count + cols - 1) / cols;
		int w = (screenwidth - 2 * LOOK_MARGIN - (cols - 1) * GRID_GAP) / cols;
		int h = (GRID_BOTTOM - top - (rows - 1) * GRID_GAP) / rows;
		if(h > 84) h = 84;
		if(headBtn && h > 66) h = 66;
		for(int i = 0; i < count; i++)
		{
			int x = LOOK_MARGIN + (i % cols) * (w + GRID_GAP), y = top + (i / cols) * (h + GRID_GAP);
			bg[i]->SetSize(w, h);
			over[i]->SetSize(w, h);
			btn[i]->SetSize(w, h);
			btn[i]->SetPosition(x, y);
			// the icon in the middle, the short name (the hint) under it
			icon[i]->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
			icon[i]->SetPosition(0, -13);
			hint[i]->SetAlignment(ALIGN_CENTRE, ALIGN_MIDDLE);
			hint[i]->SetPosition(0, 21);
			hint[i]->SetFontSize(LOOK_TEXT2 + 1);
			hint[i]->SetColor(look.text);
			// a long name in another language (German "Bildschirmschoner", one
			// word): a smaller font before it is cut, down to 13 (one word
			// alone on its tile still reads)
			FitTextWidth(hint[i], w - 6);
			if(hint[i]->GetTextWidth() > w - 6)
				hint[i]->SetFontSize(13);
			hint[i]->SetMaxWidth(w - 6);
			name[i]->SetVisible(false);
		}
		ShowCursor();
		return;
	}
	int rows = (count + 1) / 2;
	if(rows < 1) rows = 1;
	int w = (screenwidth - 2 * LOOK_MARGIN - GRID_GAP) / 2;
	int h = (GRID_BOTTOM - GRID_TOP - (rows - 1) * GRID_GAP) / rows;
	if(h > 70) h = 70;
	for(int i = 0; i < count; i++)
	{
		int x = LOOK_MARGIN + (i % 2) * (w + GRID_GAP), y = GRID_TOP + (i / 2) * (h + GRID_GAP);
		bg[i]->SetSize(w, h);
		over[i]->SetSize(w, h);
		btn[i]->SetSize(w, h);
		btn[i]->SetPosition(x, y);
		// the name and its line, together in the middle (20 + 16)
		name[i]->SetPosition(12 + 34 + 12, -10);
		hint[i]->SetPosition(12 + 34 + 12, 11);
		name[i]->SetMaxWidth(w - 12 - 34 - 12 - 8);
		hint[i]->SetMaxWidth(w - 12 - 34 - 12 - 8);
	}
	ShowCursor();
}

void SettingsGrid::AppendTo(GuiWindow *w)
{
	shownGrid = this;
	if(headBtn)
	{
		w->Append(headBtn);
		w->Append(headPill);    // over the strip, its word over it
		w->Append(headPillTxt);
	}
	for(int i = 0; i < count; i++)
		w->Append(btn[i]);
}

void SettingsGrid::RemoveFrom(GuiWindow *w)
{
	if(shownGrid == this)
		shownGrid = NULL;
	if(headBtn)
	{
		w->Remove(headBtn);
		w->Remove(headPill);
		w->Remove(headPillTxt);
	}
	for(int i = 0; i < count; i++)
		w->Remove(btn[i]);
}

// the tile of the cursor lit as when pointed at; only while the arrows
// are used (with the pointer on the screen, the tile under it is lit: two
// lit tiles looked like two choices)
void SettingsGrid::ShowCursor()
{
	for(int i = 0; i < count; i++)
		btn[i]->SetImage(padMode && i == cursor ? over[i] : bg[i]);
	if(headBtn)
		headBtn->SetImage(padMode && cursor == -1 ? headOver : headBg);
}

int SettingsGrid::Update()
{
	if(headBtn && headBtn->GetState() == STATE_CLICKED)
	{
		headBtn->ResetState();
		cursor = -1;
		return GRID_HEAD;
	}
	for(int i = 0; i < count; i++)
		if(btn[i]->GetState() == STATE_CLICKED)
		{
			btn[i]->ResetState();
			cursor = i;
			return i;
		}

	WPADData *wp = userInput[0].wpad;
	u32 d = wp ? wp->btns_d : 0;
	u16 gd = userInput[0].pad.btns_d;
	// the pointer moved: it chooses (the cursor's light goes)
	if(wp && wp->ir.valid)
	{
		int px = (int)wp->ir.x, py = (int)wp->ir.y;
		if(padMode && (px - lastX > 12 || lastX - px > 12 || py - lastY > 12 || lastY - py > 12))
		{
			padMode = false;
			ShowCursor();
		}
		if(!padMode)
		{
			lastX = px;
			lastY = py;
		}
	}
	int c = cursor;
	if(cursor == -1) // on the strip: down to the first tile, nothing else
		c = (d & (WPAD_BUTTON_DOWN | WPAD_CLASSIC_BUTTON_DOWN) || gd & PAD_BUTTON_DOWN) ? 0 : -1;
	else if(d & (WPAD_BUTTON_LEFT | WPAD_CLASSIC_BUTTON_LEFT) || gd & PAD_BUTTON_LEFT) c -= 1;
	else if(d & (WPAD_BUTTON_RIGHT | WPAD_CLASSIC_BUTTON_RIGHT) || gd & PAD_BUTTON_RIGHT) c += 1;
	else if(d & (WPAD_BUTTON_UP | WPAD_CLASSIC_BUTTON_UP) || gd & PAD_BUTTON_UP) c -= Columns();
	else if(d & (WPAD_BUTTON_DOWN | WPAD_CLASSIC_BUTTON_DOWN) || gd & PAD_BUTTON_DOWN) c += Columns();
	bool arrow = (d & (WPAD_BUTTON_LEFT | WPAD_CLASSIC_BUTTON_LEFT | WPAD_BUTTON_RIGHT | WPAD_CLASSIC_BUTTON_RIGHT |
		WPAD_BUTTON_UP | WPAD_CLASSIC_BUTTON_UP | WPAD_BUTTON_DOWN | WPAD_CLASSIC_BUTTON_DOWN)) ||
		(gd & (PAD_BUTTON_LEFT | PAD_BUTTON_RIGHT | PAD_BUTTON_UP | PAD_BUTTON_DOWN));
	if(arrow)
	{
		if(!padMode) // the first arrow shows where the cursor is
		{
			padMode = true;
			if(wp && wp->ir.valid)
			{
				lastX = (int)wp->ir.x;
				lastY = (int)wp->ir.y;
			}
		}
		else if(c >= 0 && c < count)
			cursor = c;
		else if(c < 0 && headBtn && cursor >= 0 && cursor < Columns() && (d & (WPAD_BUTTON_UP | WPAD_CLASSIC_BUTTON_UP) || gd & PAD_BUTTON_UP))
			cursor = -1; // up from the first row: the strip
		else if(cursor == -1 && (d & (WPAD_BUTTON_DOWN | WPAD_CLASSIC_BUTTON_DOWN) || gd & PAD_BUTTON_DOWN))
			cursor = 0;
		ShowCursor();
	}
	// A with the arrows' cursor (or the pointer off the screen): its tile
	bool pointing = wp && wp->ir.valid && !padMode;
	if(!pointing && (d & (WPAD_BUTTON_A | WPAD_CLASSIC_BUTTON_A) || gd & PAD_BUTTON_A))
	{
		padMode = true;
		ShowCursor();
		return cursor == -1 ? GRID_HEAD : cursor;
	}
	return -1;
}

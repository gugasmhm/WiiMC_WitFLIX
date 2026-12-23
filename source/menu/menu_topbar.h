/****************************************************************************
 * WiiMC+
 *
 * menu_topbar.h
 * The bar of the areas at the top, new look (menu_topbar.cpp, docs/LOOK.md)
 ***************************************************************************/

#ifndef _MENU_TOPBAR_H_
#define _MENU_TOPBAR_H_

#include "libwiigui/gui.h"

// the bar and its line, appended first (under everything)
void TopBarSetupBackground(GuiWindow *w);
void TopBarFollowTheme();                 // the bar of the areas drawn or hidden as the theme says (ApplyTheme)
// one area: its white icon, its name (translated by GuiText), its MENU_...
// and what A does. Returns the button (the caller appends it)
GuiButton *TopBarAddTab(const u8 *iconPng, const char *name, int menu,
	UpdateCallback onA, GuiTrigger *trigA, GuiTooltip *tip);
// places the tabs again (after showing or hiding one: DVD)
void TopBarPlace();
void TopBarCheckWidth(); // every frame: the width of the written Settings
// the area now shown: its tab gets the box and the name
void TopBarShowArea(int menu);

void TopBarWitflix(GuiButton *online, GuiButton *settings); // WitFLIX: logo tab and written Settings
GuiButton *TopBarLogo(); // the logo written (the drafts)
bool TopBarTabCentre(int menu, int *x, int *y); // the bench: punta-area

#endif

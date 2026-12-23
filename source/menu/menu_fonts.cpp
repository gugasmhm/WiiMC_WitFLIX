/****************************************************************************
 * WiiMC
 * Tantric 2009-2012
 *
 * menu_fonts.cpp
 * Split from menu.cpp: the fonts (built-in, fonts/cyr.ttf, jp.ttf, cjk.ttf,
 * ko.ttf), the
 * language change and the theme change
 ***************************************************************************/

#include <gccore.h>
#include <ogcsys.h>
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <wiiuse/wpad.h>

#include "libwiigui/gui.h"
#include "menu.h"
#include "messages.h" // MessageShow, MessageAskRetry (docs/ERRORS.md)
#include "menu_internal.h"
#include "menu_topbar.h"
#include "wiimc.h"
#include "settings.h"
#include "filelist.h"
#include "utils/gettext.h" // LoadLanguage
#include "appfiles.h" // AppFilePath: the files in the app folder

static void ResetText()
{
	LoadLanguage();

	videobar->ResetText();
	audiobar->ResetText();

	if(mainWindow)
		mainWindow->ResetText();
	TopBarPlace(); // WitFLIX: the Settings tab is as wide as its text, now translated
}

static int currentFont = FONT_DEFAULT;
static u8 *ext_font_ttf = NULL;
// The fonts with more characters, from the smallest (fix275): each one has
// everything of the ones before it, so the smallest that covers the texts
// shown is loaded. 0 is the built-in font (Latin only)
static const char *levelFont[] = { NULL, "cyr.ttf", "jp.ttf", "cjk.ttf" };
#define FONT_LEVELS 4
static int fontLevel = 0;               // loaded: 0 built-in, 1 cyr, 2 jp, 3 cjk
static volatile int fontLevelWanted = 0; // needed by the texts shown so far
static int fontLevelFailed = FONT_LEVELS; // levels from here on could not be loaded
static int loadingLevel = 0;

extern "C" int FontLevelFor(unsigned int c); // utils/font_cover.c

// called for every text of the menu: notes if it needs a font with more
// characters (just a flag: the font is changed by CheckFontLevel)
extern "C" void NoteTextForFont(const wchar_t *t)
{
	if(!t)
		return;
	for(; *t; t++)
	{
		if(*t < 0x0400) // Latin, Greek: the built-in font (Cyrillic starts at 0x400)
			continue;
		int need = FontLevelFor(*t);
		if(need > fontLevelWanted)
			fontLevelWanted = need;
	}
}

void ChangeLanguage();

// loads the bigger font when texts needing it have appeared (main thread)
void CheckFontLevel()
{
	int target = fontLevelWanted < fontLevelFailed ? fontLevelWanted : fontLevelFailed - 1;
	if(target > fontLevel && currentFont != FONT_KOREAN)
		ChangeLanguage();
}

void ChangeLanguage()
{
	MessageCause error = MSG_NONE; // messages.h

	// cyr.ttf, jp.ttf and cjk.ttf (in the fonts folder) have the same Latin
	// letters as the built-in font plus Cyrillic (cyr), and Japanese (jp) or
	// Japanese, Chinese and Korean (cjk) with the Cyrillic too. They take
	// memory (84 KB, 1 and 3.4 MB), so they are loaded only when needed: for
	// the menu in that language, or when a name or a title with those
	// characters is shown (NoteTextForFont)
	{
		char filepath[MAXPATHLEN];
		int newFont = 0, level = fontLevelWanted;
		struct stat st;
		filepath[0] = 0;

		if(WiiSettings.language == LANG_JAPANESE && level < 2)
			level = 2;
		if((WiiSettings.language == LANG_RUSSIAN || WiiSettings.language == LANG_UKRAINIAN ||
			WiiSettings.language == LANG_BULGARIAN) && level < 1)
			level = 1;
		if(level >= fontLevelFailed)
			level = fontLevelFailed - 1;

		if(WiiSettings.language == LANG_KOREAN)
		{
			if(currentFont == FONT_KOREAN) return;
			AppFileIn(APPFILE_FONTS, "ko.ttf", filepath, sizeof(filepath));
			if(stat(filepath, &st) != 0) // before WiiMC+ 1.0.0: next to boot.dol
				AppFilePath("ko.ttf", filepath, sizeof(filepath));
			newFont = FONT_KOREAN;
		}
		else
		{
			// the font for this level, else a smaller one if its file is missing
			for(; level > 0; level--)
			{
				// in the fonts folder; also found next to boot.dol, where
				// jp.ttf and cjk.ttf were before WiiMC+ 1.0.0
				AppFileIn(APPFILE_FONTS, levelFont[level], filepath, sizeof(filepath));
				if(stat(filepath, &st) == 0)
					break;
				AppFilePath(levelFont[level], filepath, sizeof(filepath));
				if(level > 1 && stat(filepath, &st) == 0)
					break;
				if(level < fontLevelFailed)
					fontLevelFailed = level; // file missing: don't look for it again
			}
			if(level == 0)
				filepath[0] = 0; // built-in font
			else if(currentFont == FONT_JAPANESE && fontLevel == level) // already loaded: just the new texts
			{
				SuspendGui();
				ResetText();
				ResumeGui();
				return;
			}
			else
				newFont = FONT_JAPANESE;
		}
		loadingLevel = level;

		// try to load font
restart:
		FILE *file = filepath[0] ? fopen (filepath, "rb") : NULL;

		if(!file && WiiSettings.language == LANG_JAPANESE)
			error = MSG_FONT_MISSING;

		if(file)
		{
			fseeko(file,0,SEEK_END);
			u32 loadSize = ftello(file);

			if(loadSize == 0)
			{
				if(remove(filepath) == 0)
				{
					goto restart;
				}
				else
				{
					MessageShow(MSG_FONT_OPEN);
					goto error;
				}
			}

			if(ext_font_ttf)
			{
				SuspendGui();
				mem2_free(ext_font_ttf, MEM2_EXTFONT);
				ext_font_ttf = NULL;
			}

			if(AddMem2Area(loadSize+1024,MEM2_EXTFONT))
			{
				ext_font_ttf = (u8 *)mem2_memalign(32, loadSize, MEM2_EXTFONT); // can be a problem we have to see how to manage it
				if(ext_font_ttf)
				{
					fseeko(file,0,SEEK_SET);
					fread (ext_font_ttf, 1, loadSize, file);
				}
			}
			fclose(file);

			if(ext_font_ttf)
			{
				SuspendGui();
				DeinitFreeType();

				currentFont = newFont;
				if(InitFreeType(ext_font_ttf, loadSize))
				{
					fontLevel = (newFont == FONT_JAPANESE) ? loadingLevel : 0;
					ResetText();
					ResumeGui();
					return;
				}
				else
				{
					error = MSG_FONT_CORRUPT;
				}
			}
			else
			{
				error = MSG_FONT_NO_MEMORY;
			}
		}
error:
		if(loadingLevel > 0 && loadingLevel < fontLevelFailed)
			fontLevelFailed = loadingLevel; // not enough memory or bad file: don't retry it
		WiiSettings.language = WiiSettings.language;
		if(WiiSettings.language == LANG_KOREAN || WiiSettings.language == LANG_JAPANESE ||
			WiiSettings.language == LANG_RUSSIAN || WiiSettings.language == LANG_UKRAINIAN ||
			WiiSettings.language == LANG_BULGARIAN)
			WiiSettings.language = LANG_ENGLISH; // their letters are not in the built-in font
	}

	if(currentFont != FONT_DEFAULT)
	{
		SuspendGui();
		DeinitFreeType();
		if(ext_font_ttf) mem2_free(ext_font_ttf, MEM2_EXTFONT);
		ext_font_ttf = NULL;
		InitFreeType((u8*)font_ttf, font_ttf_size);
		currentFont = FONT_DEFAULT;
		fontLevel = 0;
		ResetText();
		ResumeGui();

		if(error != MSG_NONE)
			MessageShow(error);
	}
	else
	{
		SuspendGui();
		ResetText();
		ResumeGui();
	}
}


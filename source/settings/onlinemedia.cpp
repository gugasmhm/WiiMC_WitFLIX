/****************************************************************************
 * WiiMC
 * Tantric 2009-2012
 *
 * onlinemedia.cpp
 * Loading of the online media list (onlinemedia.xml)
 *
 * Split out of settings.cpp. The XML tree, the parser root and the read
 * buffer are local to each function: they used to be file scope statics
 * shared with the settings loaders, which meant that loading the online
 * media list overwrote the tree used by SaveSettings().
 ***************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <mxml.h>

#include "wiimc.h"
#include "settings.h"
#include "settings_internal.h"
#include "onlinemedia.h"
#include "filebrowser.h"
#include "fileop.h"
#include "utils/mem2_manager.h"
#include "witflix_conf.h"

static void RecurseOnlineMedia(mxml_node_t * top, char * path)
{
	mxml_node_t * next;

	next = mxmlFindElement(top, top, "link", NULL, NULL, MXML_DESCEND_FIRST);

	while(next != NULL)
	{
		const char *name = mxmlElementGetAttr(next, "name");
		const char *addr = mxmlElementGetAttr(next, "addr");
		const char *image = mxmlElementGetAttr(next, "image");
		const char *type = mxmlElementGetAttr(next, "type");

		if(name && addr) // this is a link
		{
			BROWSERENTRY *o_entry = AddEntryOnlineMedia();
			if(!o_entry)
				break;

			o_entry->file = mem2_strdup(path, MEM2_BROWSER);
			if(!o_entry->file) // no mem
			{
				DeleteEntryOnlineMedia(o_entry);
				break;
			}

			o_entry->url = mem2_strdup(addr, MEM2_BROWSER);
			if(!o_entry->url) // no mem
			{
				DeleteEntryOnlineMedia(o_entry);
				break;
			}

			o_entry->display = mem2_strdup(name, MEM2_BROWSER);
			if(!o_entry->display) // no mem
			{
				DeleteEntryOnlineMedia(o_entry);
				break;
			}

			if(image)
			{
				o_entry->image = mem2_strdup(image, MEM2_BROWSER);
				if(!o_entry->image) // no mem
				{
					DeleteEntryOnlineMedia(o_entry);
					break;
				}
			}

			if(type)
			{
				if(strncmp(type, "search", 6) == 0)
					o_entry->type = TYPE_SEARCH;
				else if(strncmp(type, "playlist", 8) == 0)
					o_entry->type = TYPE_PLAYLIST;
				else
					o_entry->type = TYPE_FILE;
			}
			else
			{
				char ext[7];
				GetExt(o_entry->url, ext);

				if(IsPlaylistExt(ext))
					o_entry->type = TYPE_PLAYLIST;
				else
					o_entry->type = TYPE_FILE;
			}
		}
		next = mxmlFindElement(next, top, "link", NULL, NULL, MXML_NO_DESCEND);
	}

	next = mxmlFindElement(top, top, "folder", NULL, NULL, MXML_DESCEND_FIRST);

	while(next != NULL)
	{
		const char * name = mxmlElementGetAttr(next, "name");

		if(name) // this is a folder
		{
			char *newpath;
			newpath = (char*) malloc((MAXPATHLEN+1)*sizeof(char));
			snprintf(newpath, MAXPATHLEN, "%s%s/", path, name);
			RecurseOnlineMedia(next, newpath);
			free(newpath);
		}
		next = mxmlFindElement(next, top, "folder", NULL, NULL, MXML_NO_DESCEND);
	}
}

static void ParseOnlineMediaText(const char *text)
{
	mxml_node_t * xml = mxmlLoadString(NULL, text, MXML_TEXT_CALLBACK);

	if(!xml)
		return;
	mxml_node_t * data = mxmlFindElement(xml, xml, "file", NULL, NULL, MXML_DESCEND);
	if(data) RecurseOnlineMedia(data, (char *)"");
	mxmlDelete(xml);
}

// the list fixed inside the program, if this build has one
bool LoadEmbeddedOnlineMedia()
{
	char * text = (char *)mem2_malloc(WITFLIX_CONF_SIZE + 1, MEM2_OTHER);

	if(!text)
		return false;

	bool found = witflix_conf_get(text, WITFLIX_CONF_SIZE + 1) > 0;
	if(found)
		ParseOnlineMediaText(text);
	mem2_free(text, MEM2_OTHER);
	return found;
}

/****************************************************************************
 * Load online media entries from specified file
 ***************************************************************************/
void LoadOnlineMediaFile(char * filepath)
{
	int offset = 0;
	char * savebuffer = NULL;

	savebuffer = (char *)mem2_malloc(SAVEBUFFERSIZE, MEM2_OTHER);

	if(!savebuffer)
		return;

	memset(savebuffer, 0, SAVEBUFFERSIZE);
	offset = LoadFile(savebuffer, SAVEBUFFERSIZE-1, filepath, SILENT); // keep the final 0 for the xml parser

	if (offset > 0)
		ParseOnlineMediaText(savebuffer);
	mem2_free(savebuffer, MEM2_OTHER);
}

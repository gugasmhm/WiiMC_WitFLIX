/****************************************************************************
 * WiiMC
 * Tantric 2009-2012
 *
 * settings.cpp
 * Settings save/load to XML file
 ***************************************************************************/

#include <gccore.h>
#include <stdio.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <ogcsys.h>
#include <mxml.h>
#include <ogc/conf.h>

#include "wiimc.h"
#include "menu.h"
#include "messages.h" // MessageShow, MessageAskRetry (docs/ERRORS.md)
#include "fileop.h"
#include "filebrowser.h"
#include "input.h"
#include "settings.h"
#include "settings_internal.h"
#include "settings_table.h"
#include "onlinemedia.h"
#include "utils/gettext.h"
#include "utils/mem2_manager.h"
#include "utils/tls.h"
#include "player.h"
#include "utils/safedir.h" // SafeMkdir: mkdir crashes on a device not mounted
#include "appfiles.h" // AppFilePath: the files in the app folder

struct SWiiSettings WiiSettings;
static char * savebuffer = NULL;

LANG languages[LANGUAGE_SIZE] = {
	{ "Default", "", "" },
	/*{ "Abkhazian", "ab", "abk" },
	{ "Afar", "aa", "aar" },
	{ "Afrikaans", "af", "afr" },
	{ "Albanian", "sq", "sqi" },
	{ "Amharic", "am", "amh" },
	{ "Arabic", "ar", "ara" },
	{ "Aragonese", "an", "arg" },
	{ "Armenian", "hy", "hye" },
	{ "Assamese", "as", "asm" },
	{ "Avestan", "ae", "ave" },
	{ "Aymara", "ay", "aym" },
	{ "Azerbaijani", "az", "aze" },
	{ "Bashkir", "ba", "bak" },
	{ "Basque", "eu", "baq" },
	{ "Bashkir", "ba", "bak" },
	{ "Basque", "eu", "baq" },
	{ "Belarusian", "be", "bel" },
	{ "Bengali", "bn", "ben" },
	{ "Bihari", "bh", "bih" },
	{ "Bislama", "bi", "bis" },
	{ "Bosnian", "bs", "bos" },
	{ "Breton", "br", "bre" },
	{ "Bulgarian", "bg", "bul" },
	{ "Burmese", "my", "mya" },
	{ "Byelorussian", "be", "bel" },
	{ "Cambodian", "km", "khm" },
	{ "Catalan", "ca", "cat" },*/
	
	/*{ "Corsican", "co", "cos" },
	{ "Ceske", "cs", "cze" },
	{ "Dansk", "da", "dan" },*/
	{ "English", "en", "eng" },
	//{ "Esperanto", "eo", "epo" },
	{ "Español", "es", "spa" },
	/*{ "Estonian", "et", "est" },
	{ "Finnish", "fi", "fin" },
	{ "Fiji", "fj", "fij" },
	{ "Faroese", "fo", "fao" }, */
	{ "Français", "fr", "fre" },
/*	{ "Frisian", "fy", "fry" },
	{ "Galician", "gl", "glg" },
	{ "Georgian", "ka", "geo" },
	{ "Greek", "el", "gre" },
	{ "Greenlandic", "kl", "kal" },
	{ "Guarani", "gn", "grn" },
	{ "Gujarati", "gu", "guj" },
	{ "Hausa", "ha", "hau" },
	{ "Hebrew", "he", "heb" },
	{ "Hindi", "hi", "hin" },
	{ "Hrvatski", "hr", "scr" },
	{ "Indonesian", "id", "ind" },
	{ "Interlingue", "ie", "ile" },
	{ "Inupiak", "ik", "ipk" },
	{ "Irish", "ga", "gle" },
	{ "Islenska", "is", "ice" },
	{ "Inuktitut", "iu", "iku" },*/
	{ "Italiano", "it", "ita" },
	{ "Português", "pt", "por" },
	//{ "Deutsch", "de", "ger" },
	{ "Chinese", "zh", "chi" },
	{ "Japanese", "ja", "jpn" },
	//{ "Javanese", "jw", "jav" },
	//{ "Kannada", "kn", "kan" },
	//{ "Kashmiri", "ks", "kas" },
	//{ "Kazakh", "kk", "kaz" },
	{ "Korean", "ko", "kor" }
	/*{ "Kurdish", "ku", "kur" },
	{ "Kinyarwanda", "rw", "kin" },
	{ "Kirghiz", "ky", "kir" },
	{ "Kirundi", "rn", "run" },
	{ "Latin", "la", "lat" },
	{ "Lingala", "ln", "lin" },
	{ "Laothian", "lo", "lao" },
	{ "Lithuanian", "lt", "lit" },
	{ "Latvian", "lv", "lav" },
	{ "Macedonian", "mk", "mac" },
	{ "Magyar", "hu", "hun" },
	{ "Malagasy", "mg", "mlg" },
	{ "Malay", "ms", "may" },
	{ "Malayalam", "ml", "mal" },
	{ "Maltese", "mt", "mlt" },
	{ "Maori", "mi", "mao" },
	{ "Marathi", "mr", "mar" },
	{ "Moldavian", "mo", "mol" },
	{ "Mongolian", "mn", "mon" },
	{ "Nauru", "na", "nau" },
	{ "Nederlands", "nl", "dut" },
	{ "Nepali", "ne", "nep" },
	{ "Norsk", "no", "nno" },
	{ "Occitan", "oc", "oci" },
	{ "Oriya", "or", "ori" },
	{ "Oromo", "om", "orm" },
	{ "Pashto,", "ps", "pus" },
	{ "Persian", "fa", "per" },
	{ "Polish", "pl", "pol" },
	{ "Panjabi", "pa", "pan" },
	{ "Quechua", "qu", "que" },
	{ "Romanian", "ro", "rum" },
	{ "Russian", "ru", "rus" },
	{ "Sangho", "sg", "sag" },
	{ "Samoan", "sm", "smo" },
	{ "Sanskrit", "sa", "san" },
	{ "Scots", "gd", "sco" },
	{ "Serbian", "sr", "scc" },
	{ "Shona", "sn", "sna" },
	{ "Sinhalese", "si", "sin" },
	{ "Sindhi", "sd", "snd" },
	{ "Slovak", "sk", "slo" },
	{ "Slovenian", "sl", "slv" },
	{ "Somali", "so", "som" },
	{ "Sundanese", "su", "sun" },
	{ "Swahili", "sw", "swa" },
	{ "Swedish", "sv", "swe" },
	{ "Tagalog", "tl", "tgl" },
	{ "Tajik", "tg", "tgk" },
	{ "Tamil", "ta", "tam" },
	{ "Tatar", "tt", "tat" },
	{ "Telugu", "te", "tel" },
	{ "Thai", "th", "tha" },
	{ "Tibetan", "bo", "tib" },
	{ "Tigrinya", "ti", "tir" },
	{ "Tonga", "to", "ton" },
	{ "Tsonga", "ts", "tso" },
	{ "Turkish", "tr", "tur" },
	{ "Turkmen", "tk", "tuk" },
	{ "Twi", "tw", "twi" },
	{ "Uighur", "ug", "uig" },
	{ "Ukrainian", "uk", "ukr" },
	{ "Urdu", "ur", "urd" },
	{ "Uzbek", "uz", "uzb" },
	{ "Vietnamese", "ui", "vie" },
	{ "Volapuk", "vo", "Vol" },
	{ "Welsh", "cy", "wel" },
	{ "Wolof", "wo", "wol" },
	{ "Xhosa", "xh", "xho" },
	{ "Yiddish", "yi", "yid" },
	{ "Yoruba", "yo", "yor" },
	{ "Zhuang", "za", "zha" },
	{ "Zulu", "zu", "zul" }*/
};

int GetLangIndex(char *lang)
{
	if(lang[0] == 0)
		return 0;

	for(int i=1; i < LANGUAGE_SIZE; i++)
		if(strcmp(lang, languages[i].abbrev) == 0)
			return i;
	return 0;
}

CP codepages[CODEPAGE_SIZE] = {
	{ "", "" },
	{ "utf-8", "UTF-8" },
	{ "ISO-8859-1", "Western European" },
	{ "ISO-8859-2", "Eastern European" },
	{ "ISO-8859-3", "South European" },
	{ "ISO-8859-4", "North European" },
	{ "ISO-8859-5", "Cyrillic alphabets" },
	{ "ISO-8859-6", "Arabic" },
	{ "ISO-8859-7", "Greek" },
	{ "ISO-8859-8", "Hebrew" },
	{ "ISO-8859-9", "Turkish" },
	{ "ISO-8859-10", "Nordic" },
	{ "ISO-8859-11", "Thai" },
	{ "ISO-8859-13", "Baltic and Polish" },
	{ "ISO-8859-14", "Celtic" },
	{ "Windows-1250", "Central/Eastern European" },
	{ "Windows-1251", "Cyrillic alphabets" },
	{ "Windows-1252", "Western European" },
	{ "Windows-1253", "Greek" },
	{ "Windows-1254", "Turkish" },
	{ "Windows-1255", "Hebrew" },
	{ "Windows-1256", "Arabic" },
	{ "Windows-1257", "Baltic" },
	{ "Windows-1258", "Vietnamese" },
	{ "shift_jis", "Japanese (Shift JIS)" },
	{ "gb2312", "Chinese Simplified (GB2312)" },
	{ "big5", "Chinese Traditional (Big5)" },
	{ "cp949", "Korean (CP949)" }
};

/****************************************************************************
 * Prepare settings data
 *
 * This sets up the save buffer for saving.
 ***************************************************************************/
static mxml_node_t *xml = NULL;
static mxml_node_t *data = NULL;
static mxml_node_t *section = NULL;
static mxml_node_t *item = NULL;
static mxml_node_t *elem = NULL;

static char temp[20];

static const char * toStr(int i)
{
	snprintf(temp, sizeof(temp), "%d", i);
	return temp;
}
static const char * FtoStr(float i)
{
	snprintf(temp, sizeof(temp), "%.2f", i);
	return temp;
}

static void createXMLSection(const char * name, const char * description)
{
	section = mxmlNewElement(data, "section");
	mxmlElementSetAttr(section, "name", name);
	mxmlElementSetAttr(section, "description", description);
}

static void createXMLSetting(const char * name, const char * description, const char * value)
{
	item = mxmlNewElement(section, "setting");
	mxmlElementSetAttr(item, "name", name);
	mxmlElementSetAttr(item, "value", value);
	mxmlElementSetAttr(item, "description", description);
}

static void createXMLVariable(const char * name, const char * description, const char * value)
{
	elem = mxmlNewElement(item, "variable");
	mxmlElementSetAttr(elem, "name", name);
	mxmlElementSetAttr(elem, "value", value);
	mxmlElementSetAttr(elem, "description", description);
}

static void createXMLSMBShare(int i)
{
	item = mxmlNewElement(section, "smbshare");
	mxmlElementSetAttr(item, "name", toStr(i));

	// create variables
	createXMLVariable("ip", "SMB Share IP", WiiSettings.smbConf[i].ip);
	createXMLVariable("share", "SMB Share Name", WiiSettings.smbConf[i].share);
	createXMLVariable("user", "SMB Share Username", WiiSettings.smbConf[i].user);
	createXMLVariable("pwd", "SMB Share Password", WiiSettings.smbConf[i].pwd);
	createXMLVariable("displayname", "SMB Display Name", WiiSettings.smbConf[i].displayname);
}

static void createXMLFTPSite(int i)
{
	item = mxmlNewElement(section, "ftpsite");
	mxmlElementSetAttr(item, "name", toStr(i));

	// create variables
	createXMLVariable("ip", "FTP IP", WiiSettings.ftpConf[i].ip);
	createXMLVariable("folder", "FTP Name", WiiSettings.ftpConf[i].folder);
	createXMLVariable("user", "FTP Username", WiiSettings.ftpConf[i].user);
	createXMLVariable("pwd", "FTP Password", WiiSettings.ftpConf[i].pwd);
	createXMLVariable("port", "FTP Port", toStr(WiiSettings.ftpConf[i].port));
	createXMLVariable("passive", "FTP Passive Mode", toStr(WiiSettings.ftpConf[i].passive));
	createXMLVariable("displayname", "FTP Display Name", WiiSettings.ftpConf[i].displayname);
}

static const char * XMLSaveCallback(mxml_node_t *node, int where)
{
	const char *name;

	name = mxmlGetElement(node);

	if(where == MXML_WS_BEFORE_CLOSE)
	{
		if(!strcmp(name, "file") || !strcmp(name, "section"))
			return ("\n");
		else if(!strcmp(name, "smbshare") || !strcmp(name, "ftpsite"))
			return ("\n\t");
	}
	if (where == MXML_WS_BEFORE_OPEN)
	{
		if(!strcmp(name, "file"))
			return ("\n");
		else if(!strcmp(name, "section"))
			return ("\n\n");
		else if(!strcmp(name, "setting") || !strcmp(name, "smbshare") || !strcmp(name, "ftpsite"))
			return ("\n\t");
		else if(!strcmp(name, "variable"))
			return ("\n\t\t");
	}
	return (NULL);
}


static int
prepareSettingsData ()
{
	xml = mxmlNewXML("1.0");
	mxmlSetWrapMargin(0); // disable line wrapping

	data = mxmlNewElement(xml, "file");
	mxmlElementSetAttr(data, "app", APPNAME);
	mxmlElementSetAttr(data, "version", APPVERSION);

	// every setting of the table (settings_table.cpp), section by section,
	// in the order of the file; the Network section holds the shares
	for(int sec = 0; sec < settingXmlSectionCount; sec++)
	{
		createXMLSection(settingXmlSections[sec].name, settingXmlSections[sec].desc);
		if(strcmp(settingXmlSections[sec].name, "Network") == 0)
		{
			for(int i=0; i<MAX_SHARES; i++)
				createXMLSMBShare(i);
			for(int i=0; i<MAX_SHARES; i++)
				createXMLFTPSite(i);
			continue;
		}
		for(int i = 0; i < settingTableCount; i++)
		{
			const SettingDef *t = &settingTable[i];
			if(strcmp(t->section, settingXmlSections[sec].name) != 0)
				continue;
			if(t->type == SET_INT)
				createXMLSetting(t->key, t->desc, toStr(*(int *)t->ptr));
			else if(t->type == SET_FLOAT)
				createXMLSetting(t->key, t->desc, FtoStr(*(float *)t->ptr));
			else
				createXMLSetting(t->key, t->desc, (char *)t->ptr);
		}
	}

	int datasize = mxmlSaveString(xml, (char *)savebuffer, SAVEBUFFERSIZE, XMLSaveCallback);

	mxmlDelete(xml);
	return datasize;
}

/****************************************************************************
 * loadXMLSetting
 *
 * Load XML elements into variables for an individual variable
 ***************************************************************************/

static void loadXMLSetting(char * var, const char * name, int maxsize)
{
	item = mxmlFindElement(xml, xml, "setting", "name", name, MXML_DESCEND);
	if(item)
	{
		const char * tmp = mxmlElementGetAttr(item, "value");
		if(tmp)
			snprintf(var, maxsize, "%s", tmp);
	}
}
static void loadXMLSetting(int * var, const char * name)
{
	item = mxmlFindElement(xml, xml, "setting", "name", name, MXML_DESCEND);
	if(item)
	{
		const char * tmp = mxmlElementGetAttr(item, "value");
		if(tmp)
			*var = atoi(tmp);
	}
}
static void loadXMLSetting(float * var, const char * name)
{
	item = mxmlFindElement(xml, xml, "setting", "name", name, MXML_DESCEND);
	if(item)
	{
		const char * tmp = mxmlElementGetAttr(item, "value");
		if(tmp)
			*var = atof(tmp);
	}
}

static void loadXMLVariable(char * var, const char * name, int maxsize)
{
	elem = mxmlFindElement(item, xml, "variable", "name", name, MXML_DESCEND);
	if(elem)
	{
		const char * tmp = mxmlElementGetAttr(elem, "value");
		if(tmp)
			snprintf(var, maxsize, "%s", tmp);
	}
}
static void loadXMLVariable(int * var, const char * name)
{
	elem = mxmlFindElement(item, xml, "variable", "name", name, MXML_DESCEND);
	if(elem)
	{
		const char * tmp = mxmlElementGetAttr(elem, "value");
		if(tmp)
			*var = atoi(tmp);
	}
}

static void loadXMLSMBShare(int i)
{
	item = mxmlFindElement(xml, xml, "smbshare", "name", toStr(i), MXML_DESCEND);

	if(item)
	{
		// find variables
		loadXMLVariable(WiiSettings.smbConf[i].ip, "ip", sizeof(WiiSettings.smbConf[i].ip));
		loadXMLVariable(WiiSettings.smbConf[i].share, "share", sizeof(WiiSettings.smbConf[i].share));
		loadXMLVariable(WiiSettings.smbConf[i].user, "user", sizeof(WiiSettings.smbConf[i].user));
		loadXMLVariable(WiiSettings.smbConf[i].pwd, "pwd", sizeof(WiiSettings.smbConf[i].pwd));
		loadXMLVariable(WiiSettings.smbConf[i].displayname, "displayname", sizeof(WiiSettings.smbConf[i].displayname));
	}
}

static void loadXMLFTPSite(int i)
{
	item = mxmlFindElement(xml, xml, "ftpsite", "name", toStr(i), MXML_DESCEND);

	if(item)
	{
		// find variables
		loadXMLVariable(WiiSettings.ftpConf[i].ip, "ip", sizeof(WiiSettings.ftpConf[i].ip));
		loadXMLVariable(WiiSettings.ftpConf[i].folder, "folder", sizeof(WiiSettings.ftpConf[i].folder));
		loadXMLVariable(WiiSettings.ftpConf[i].user, "user", sizeof(WiiSettings.ftpConf[i].user));
		loadXMLVariable(WiiSettings.ftpConf[i].pwd, "pwd", sizeof(WiiSettings.ftpConf[i].pwd));
		loadXMLVariable(&WiiSettings.ftpConf[i].port, "port");
		loadXMLVariable(&WiiSettings.ftpConf[i].passive, "passive");
		loadXMLVariable(WiiSettings.ftpConf[i].displayname, "displayname", sizeof(WiiSettings.ftpConf[i].displayname));
	}
}

/****************************************************************************
 * DefaultSettings
 *
 * Sets all the defaults!
 ***************************************************************************/
void DefaultSettings ()
{
	SettingsTableDefaults(); // settings_table.cpp
}

/****************************************************************************
 * FixInvalidSettings
 *
 * Resets invalid settings back to defaults
 ***************************************************************************/
static void FixInvalidSettings()
{
	SettingsTableCheck(); // settings_table.cpp
}

/****************************************************************************
 * Save settings
 ***************************************************************************/
bool
SaveSettings (bool silent)
{
	if(appDeviceGone) // docs/DEVICES.md
	{
		printf("settings: not saved, the device with WiiMC+'s folder is not there\n");
		return false;
	}
	char filepath[1024] = { 0 };
	int datasize;
	int offset = 0;
	DIR *dir = NULL;
	char path[6][MAXPATHLEN];
	int d=0;

	// We'll save using the first available method (probably SD) since this
	// is the method settings will be loaded from by default

	if(AppFolderKnown())
	{
		AppFilePath(APPFILE_SETTINGS, filepath, sizeof(filepath));
	}
	else
	{
		// populate list of potential paths
		if(CheckMount(DEVICE_SD, 1))
			snprintf(path[d++], MAXPATHLEN, "sd1:/apps/%s", APPFOLDER);

		for(int m=1; m<6; m++)
		{
			if(!CheckMount(DEVICE_USB, m))
				break;

			snprintf(path[d++], MAXPATHLEN, "usb%d:/apps/%s", m, APPFOLDER);
		}

		// no devices found
		if(d == 0)
		{
			if(!silent)
				MessageShow(MSG_NO_STORAGE);
			return false;
		}

		// try paths
		for(int i=0; i<d; i++)
		{
			dir = opendir(path[i]);

			if(!dir)
				continue;

			snprintf(filepath, sizeof(filepath), "%s", path[i]);
			closedir(dir);
			break;
		}

		// existing path not found - try to create path
		if(filepath[0] == 0)
		{
			if(CheckMount(DEVICE_SD, 1))
				strcpy(filepath, "sd1:");
			else
				strcpy(filepath, "usb1:");

			// ensure the necessary folders exists for saving
			strcat(filepath, "/apps");
			dir = opendir(filepath);
			if (!dir)
			{
				if(SafeMkdir(filepath, 0777) != 0)
				{
					if(!silent)
					{
						MessageShow(MSG_FOLDER_CREATE, filepath);
					}
					return false;
				}
			}
			else
			{
				closedir(dir);
			}

			strcat(filepath, "/");
			strcat(filepath, APPFOLDER);
			dir = opendir(filepath);
			if (!dir)
			{
				if(SafeMkdir(filepath, 0777) != 0)
				{
					if(!silent)
					{
						MessageShow(MSG_FOLDER_CREATE, filepath);
					}
					return false;
				}
			}
			else
			{
				closedir(dir);
			}
		}
		strcat(filepath, "/settings.xml");
	}

	if (!silent)
		ShowAction ("Saving settings...");

	FixInvalidSettings();
	savebuffer = (char *)mem2_malloc(SAVEBUFFERSIZE, MEM2_OTHER);

	if(savebuffer)
	{
		memset(savebuffer, 0, SAVEBUFFERSIZE);
		datasize = prepareSettingsData();
		offset = SaveFile(savebuffer, filepath, datasize, silent);
		mem2_free(savebuffer, MEM2_OTHER);
	}

	if(!silent)
		CancelAction();

	if (offset > 0)
	{
		strcpy(appPath, filepath); // save successful path
		char * end = strrchr(appPath, '/');
		end[0] = 0; // strip filename

		// save restore points
		AppFilePath(APPFILE_RESTORE_POINTS, filepath, sizeof(filepath));
		char * buff = Player_SaveRestorePoints(filepath);

		if(buff)
		{
			SaveFile(buff, filepath, strlen(buff), SILENT);
			mem2_free(buff, MEM2_OTHER);
		}
		return true;
	}

	if(!silent)
	{
		MessageShow(MSG_SETTINGS_SAVE, filepath);
	}
	return false;
}

/****************************************************************************
 * Load settings from specified file
 ***************************************************************************/
// from: NULL for a file the user edits (settings.default.xml); otherwise
// settings.xml is read from its best copy (docs/SAFE-SAVING.md) and from
// says which, SAFE_FROM_NONE when there is no good one
static bool LoadSettingsFile(char * filepath, SafeFrom *from = NULL)
{
	bool result = false;
	int offset = 0;

	savebuffer = (char *)mem2_malloc(SAVEBUFFERSIZE, MEM2_OTHER);

	if(!savebuffer)
		return false;

	memset(savebuffer, 0, SAVEBUFFERSIZE);
	if(from)
		offset = LoadSavedFile(savebuffer, SAVEBUFFERSIZE, filepath, from);
	else
		offset = LoadFile(savebuffer, SAVEBUFFERSIZE-1, filepath, SILENT); // keep the final 0 for the xml parser

	if (offset > 0)
	{
		xml = mxmlLoadString(NULL, savebuffer, MXML_TEXT_CALLBACK);

		if(xml)
		{
			// check settings version
			// we don't do anything with the version #, but we'll store it anyway
			item = mxmlFindElement(xml, xml, "file", "version", NULL, MXML_DESCEND);
			if(item) // a version entry exists
			{
				const char * version = mxmlElementGetAttr(item, "version");

				if(version && strlen(version) == 5)
				{
					// this code assumes version in format X.X.X
					// XX.X.X, X.XX.X, or X.X.XX will NOT work
					int verMajor = version[0] - '0';
					int verMinor = version[2] - '0';
					int verPoint = version[4] - '0';
					int curMajor = APPVERSION[0] - '0';
					int curMinor = APPVERSION[2] - '0';
					int curPoint = APPVERSION[4] - '0';

					// first we'll check that the versioning is valid
					if(!(verMajor >= 0 && verMajor <= 9 &&
						verMinor >= 0 && verMinor <= 9 &&
						verPoint >= 0 && verPoint <= 9))
						result = false;
					else if(verMajor < 1) // less than version 1.0.0
						result = false; // reset settings
					else if((verMajor*100 + verMinor*10 + verPoint) > 
							(curMajor*100 + curMinor*10 + curPoint)) // some future version
						result = false; // reset settings
					else
						result = true;
				}
			}
						

			if(result)
			{
				// every setting of the table (settings_table.cpp)
				SettingsTableBeforeLoad();
				for(int i = 0; i < settingTableCount; i++)
				{
					const SettingDef *t = &settingTable[i];
					if(t->type == SET_INT)
						loadXMLSetting((int *)t->ptr, t->key);
					else if(t->type == SET_FLOAT)
						loadXMLSetting((float *)t->ptr, t->key);
					else
						loadXMLSetting((char *)t->ptr, t->key, t->size);
				}
				for(int i=0; i<MAX_SHARES; i++)
				{
					loadXMLSMBShare(i);
					loadXMLFTPSite(i);
				}
				SettingsTableAfterLoad(); // conversions of older files, once
			}
			mxmlDelete(xml);
		}
	}

	mem2_free(savebuffer, MEM2_OTHER);
	return result;
}

/****************************************************************************
 * Load settings
 * Checks sources consecutively until we find a settings file
 ***************************************************************************/
// copies appPath/defname to filepath when filepath doesn't exist yet,
// so the user gets a file to edit (an update never overwrites it)
static void CopyDefaultFile(char *filepath, const char *defname)
{
	struct stat st;
	if(stat(filepath, &st) == 0)
		return;

	char defpath[MAXPATHLEN];
	AppFilePath(defname, defpath, MAXPATHLEN);
	if(stat(defpath, &st) != 0 || st.st_size <= 0 || st.st_size > SAVEBUFFERSIZE)
		return;

	// one byte more than the file: LoadFile reads a file only when it is
	// smaller than the room it gets (with the same size it read nothing, and
	// the starting Online Media list was never copied: user 28/11, 1.1.0)
	char *buf = (char *)mem2_malloc(st.st_size + 1, MEM2_OTHER);
	if(!buf)
		return;

	size_t size = LoadFile(buf, st.st_size + 1, defpath, SILENT);
	printf("first start: %s %s\n", defname, size > 0 ? "copied" : "NOT copied (not read)");
	if(size > 0)
		SaveFile(buf, filepath, size, SILENT);
	mem2_free(buf, MEM2_OTHER);
}

bool LoadSettings()
{
	static bool settingsLoaded = false;

	if(settingsLoaded) // already attempted loading
		return true;

	if(!AppFolderKnown())
		return false;

	bool settingsFound = false;
	char filepath[MAXPATHLEN];

	AppFilePath(APPFILE_SETTINGS, filepath, sizeof(filepath));
	SafeFrom from;
	settingsFound = LoadSettingsFile(filepath, &from);

	// first start (no settings.xml yet), or no good copy of it after a power
	// cut (docs/SAFE-SAVING.md): use the editable starting file shipped with
	// the app. settings.xml is written from it on exit. A good settings.xml of
	// another version is not replaced (the defaults of the code are used)
	if(!settingsFound && from == SAFE_FROM_NONE)
	{
		AppFilePath(APPFILE_SETTINGS_DEFAULT, filepath, sizeof(filepath));
		settingsFound = LoadSettingsFile(filepath);
	}

	// the authorities' certificates for https, read at the first secure
	// connection (fix224)
	AppFilePath(APPFILE_CACERT, filepath, sizeof(filepath));
	tls_set_ca_file(filepath);

	AppFilePath(APPFILE_ONLINEMEDIA, filepath, sizeof(filepath));
	// WitFLIX: the fixed list first; a onlinemedia.xml of the user adds to it
	if(!LoadEmbeddedOnlineMedia())
		CopyDefaultFile(filepath, APPFILE_ONLINEMEDIA_DEFAULT);
	LoadOnlineMediaFile(filepath);

	settingsLoaded = true; // attempted to load settings
	if(settingsFound)
	{
		FixInvalidSettings();
		ChangeLanguage();

		Player_ApplyVIScale();
		Player_ApplyDeflicker();
		Player_ApplyDoubleStrike();
		if(!WiiSettings.doubleStrike)
			Player_Apply576p();
		//if(WiiSettings.duplicateFrame > 0)
			//wiiDup();
		if(WiiSettings.night == 1)
			nightfade_cb();
		
		if(WiiSettings.tiledRender == 1)
			Player_SetTiledRender();
		else if(WiiSettings.tiledRender == 2) { // Automatic
			Player_SetTiledRender();
			Player_SetTiledAuto();
		}
		
		if(WiiSettings.debug == 5)
			WPAD_SetDataFormat(WPAD_CHAN_0, WPAD_FMT_BTNS_ACC);

		AppFilePath(APPFILE_RESTORE_POINTS, filepath, sizeof(filepath));
		char *buffer = (char *)mem2_malloc(50*1024, MEM2_OTHER);

		if(buffer)
		{
			int size = LoadSavedFile(buffer, 50*1024, filepath, NULL);
			if(size > 0)
				Player_LoadRestorePoints(buffer, size);
			mem2_free(buffer, MEM2_OTHER);
		}
	}
	return settingsFound;
}

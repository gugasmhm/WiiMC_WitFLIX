/****************************************************************************
 * WitFLIX versioncheck.cpp: see versioncheck.h
 ***************************************************************************/
#include <gccore.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "versioncheck.h"
#include "wiimc.h"
#include "settings.h"
#include "threads.h"
#include "menu.h"
#include "networkop.h"
#include "utils/http.h"
#include "utils/gettext.h"

#define VERSION_URL "https://raw.githubusercontent.com/gugasmhm/WiiMC_WitFLIX/witflix-112/hbc/version.txt"
#define VC_STACK (32*1024)
#define VC_TRIES 30     // every 10 s: 5 minutes for the network to be up
#define VC_MAX 512

static lwp_t vcThread = LWP_THREAD_NULL;
static u8 vcStack[VC_STACK] ATTRIBUTE_ALIGN (32);
static bool vcStarted = false;
static volatile bool vcFound = false;   // set by the thread when a newer version is there
static bool vcShown = false;
static char vcVersion[24] = "";
static char vcMessage[160] = "";

// "2.7.2" -> 20702; 0 when it is not a version
static int VersionNumber(const char *s)
{
	int part[3] = { 0, 0, 0 };
	int n = 0;
	if(*s < '0' || *s > '9')
		return 0;
	while(*s && n < 3)
	{
		if(*s >= '0' && *s <= '9')
		{
			part[n] = part[n] * 10 + (*s - '0');
			if(part[n] > 99)
				return 0;
		}
		else if(*s == '.')
			n++;
		else
			break;
		s++;
	}
	return part[0] * 10000 + part[1] * 100 + part[2];
}

enum { VC_NONET = -1, VC_NOANSWER = -2, VC_BAD = -3, VC_SAME = 0, VC_NEW = 1 };

// the whole check, on the calling thread: the network (started if nothing
// did), the file of GitHub, the comparison. silent: no window for the network
static int FetchLatest(bool silent, char *ver, int vlen, char *msgOut, int mlen)
{
	if(!NetworkReady() && !NetworkStarting())
		InitializeNetwork(silent);
	if(!NetworkReady())
		return VC_NONET;

	char *buf = (char *)malloc(VC_MAX + 1);
	if(!buf)
		return VC_NOANSWER;
	char url[200];
	snprintf(url, sizeof(url), "%s", VERSION_URL);
	u32 n = http_request(url, NULL, buf, VC_MAX, silent);
	printf("versioncheck: answer of %u bytes\n", (unsigned)n);
	if(n == 0 || n >= VC_MAX)
	{
		free(buf);
		return VC_NOANSWER;
	}
	buf[n] = 0;

	char *nl = strpbrk(buf, "\r\n");
	char *msg = NULL;
	if(nl)
	{
		*nl++ = 0;
		while(*nl == '\r' || *nl == '\n')
			nl++;
		msg = nl;
		char *end = strpbrk(msg, "\r\n");
		if(end)
			*end = 0;
	}
	int remote = VersionNumber(buf);
	int local = VersionNumber(APPVERSION);
	printf("versioncheck: remote %d, installed %d\n", remote, local);
	int ret = remote == 0 ? VC_BAD : remote > local ? VC_NEW : VC_SAME;
	snprintf(ver, vlen, "%s", buf);
	snprintf(msgOut, mlen, "%s", msg ? msg : "");
	free(buf);
	return ret;
}

static void *VersionThread(void *arg)
{
	for(int i = 0; i < VC_TRIES && !ExitRequested; i++)
	{
		sleep(i == 0 ? 3 : 10);
		char ver[24], msg[160];
		int r = FetchLatest(true, ver, sizeof(ver), msg, sizeof(msg));
		if(r == VC_NEW)
		{
			snprintf(vcVersion, sizeof(vcVersion), "%s", ver);
			snprintf(vcMessage, sizeof(vcMessage), "%s", msg);
			vcFound = true;
		}
		if(r != VC_NONET) // an answer, or none from GitHub: once per start
			break;
	}
	return NULL;
}

// Settings - General - Check for updates now: says what happened
void VersionCheckNow()
{
	ShowAction(gettext("Checking for updates..."));
	char ver[24], msg[160];
	int r = FetchLatest(false, ver, sizeof(ver), msg, sizeof(msg));
	CancelAction();

	char text[400];
	switch(r)
	{
		case VC_NEW:
			snprintf(text, sizeof(text), gettext("WitFLIX %s is available (you have %s)."), ver, APPVERSION);
			if(msg[0])
			{
				int n = strlen(text);
				snprintf(text + n, sizeof(text) - n, "\n%s", msg);
			}
			break;
		case VC_SAME:
			snprintf(text, sizeof(text), gettext("You have the latest version (%s)."), APPVERSION);
			break;
		case VC_NONET:
			snprintf(text, sizeof(text), "%s", gettext("The network is not available."));
			break;
		case VC_BAD:
			snprintf(text, sizeof(text), "%s", gettext("The version file could not be read."));
			break;
		default:
			snprintf(text, sizeof(text), "%s", gettext("GitHub did not answer. Check the internet and try again."));
	}
	WindowPrompt("Updates", text, "OK", NULL);
}

void VersionCheckStart()
{
	if(vcStarted || !WiiSettings.updateCheck)
		return;
	vcStarted = true;
	ThreadStart(&vcThread, "VersionCheck", VersionThread, NULL, vcStack, VC_STACK, 40);
}

void VersionCheckNotice()
{
	if(!vcFound || vcShown || !WiiSettings.updateCheck)
		return;
	vcShown = true;
	char text[400];
	snprintf(text, sizeof(text), gettext("WitFLIX %s is available (you have %s)."), vcVersion, APPVERSION);
	if(vcMessage[0])
	{
		int n = strlen(text);
		snprintf(text + n, sizeof(text) - n, "\n%s", vcMessage);
	}
	WindowPrompt("New version", text, "OK", NULL);
}

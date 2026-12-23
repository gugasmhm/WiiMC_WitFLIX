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

static void *VersionThread(void *arg)
{
	char *buf = (char *)malloc(VC_MAX + 1);
	if(!buf)
		return NULL;

	for(int i = 0; i < VC_TRIES && !ExitRequested; i++)
	{
		sleep(10);
		// the network starts only when something needs it (Start Network: when
		// needed) and nothing did: the notice asks for it, silently (user 23/12:
		// "when it enters WiiMC it does not open the internet")
		if(!NetworkReady() && !NetworkStarting())
			InitializeNetwork(true);
		if(!NetworkReady())
			continue;

		char url[200];
		snprintf(url, sizeof(url), "%s", VERSION_URL);
		u32 n = http_request(url, NULL, buf, VC_MAX, SILENT);
		if(n == 0 || n >= VC_MAX)
		{
			printf("versioncheck: no answer (%u)\n", (unsigned)n);
			break; // once per start: no GitHub, no notice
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
		if(remote > local)
		{
			snprintf(vcVersion, sizeof(vcVersion), "%s", buf);
			snprintf(vcMessage, sizeof(vcMessage), "%s", msg ? msg : "");
			vcFound = true;
		}
		break;
	}
	free(buf);
	return NULL;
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

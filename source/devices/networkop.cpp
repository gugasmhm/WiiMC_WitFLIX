/****************************************************************************
 * WiiMC
 * Tantric 2009-2012
 *
 * networkop.cpp
 * Network and SMB support routines
 ****************************************************************************/

#include <network.h>
#include <unistd.h>
#include <ogc/lwp_watchdog.h>
#include <mxml.h>

#include "wiimc.h"
#include "fileop.h"
#include "filebrowser.h"
#include "menu.h"
#include "networkop.h"
#include "player_events.h" // CheckMplayerNetwork()
#include "settings.h"
#include "utils/http.h"
#include "utils/gettext.h"
#include "libwiigui/gui.h"
#include "utils/3ds.h"

extern bool want3DS;

void ShowAction (const char *msg, UpdateCallback c);

static int netHalt = 0;
static bool networkInit = false;
char wiiIP[16] = { 0 };

/****************************************************************************
 * InitializeNetwork
 * Initializes the Wii/GameCube network interface
 ***************************************************************************/

static lwp_t networkthread = LWP_THREAD_NULL;
static u8 netstack[32768] ATTRIBUTE_ALIGN (32);

static void * netcb (void *arg)
{
	s32 res=-1;
	int retry;
	int wait;
	static bool prevInit = false;

	while(netHalt != 2)
	{
		retry = 5;
		
		while (retry > 0 && netHalt != 2)
		{
			net_deinit();
			
			if(prevInit)
			{
				prevInit=false; // only call net_wc24cleanup once
				net_wc24cleanup(); // kill wc24
				usleep(10000);
			}

			res = net_init_async(NULL, NULL);

			if(res != 0)
			{
				sleep(1);
				retry--;
				continue;
			}

			res = net_get_status();
			wait = 500; // only wait 10 sec

			while (res == -EBUSY && wait > 0 && netHalt != 2)
			{
				usleep(200000);
				res = net_get_status();
				wait--;
			}

			if (res == 0)
			{
				//3DS Controller
				if(want3DS)
					CTRInit();
				
				struct in_addr hostip;
				hostip.s_addr = net_gethostip();
				
				if (hostip.s_addr)
				{
					strcpy(wiiIP, inet_ntoa(hostip));
					networkInit = true;
					prevInit = true;
					break;
				}
			}

			retry--;
			usleep(2000);
		}

		if(netHalt != 2)
		{
			LWP_SuspendThread(networkthread);
			usleep(100);
		}
	}
	
	return NULL;
}

/****************************************************************************
 * StartNetworkThread
 *
 * Signals the network thread to resume, or creates a new thread
 ***************************************************************************/
void StartNetworkThread()
{
	netHalt = 0;

	if(networkthread == LWP_THREAD_NULL)
		LWP_CreateThread(&networkthread, netcb, NULL, netstack, 32768, 40);
	else
		LWP_ResumeThread(networkthread);
}

/****************************************************************************
 * StopNetworkThread
 *
 * Signals the network thread to stop
 ***************************************************************************/
static void StopNetworkThread()
{
	if(networkthread == LWP_THREAD_NULL || !LWP_ThreadIsSuspended(networkthread))
		return;

	netHalt = 2;

	LWP_ResumeThread(networkthread);

	// wait for thread to finish
	LWP_JoinThread(networkthread, NULL);
	networkthread = LWP_THREAD_NULL;
}

extern "C"{
void CheckMplayerNetwork() //to use in cache2.c in mplayer
{
	if(net_gethostip()==0)
	{
		networkInit = false;
		StartNetworkThread();	
	}
}
}

static bool cancelNetworkInit = false;

static void networkInitCallback(void *ptr)
{
	GuiButton *b = (GuiButton *)ptr;
	
	if(b->GetState() == STATE_CLICKED)
	{
		b->ResetState();
		cancelNetworkInit = true;
	}
}

bool InitializeNetwork(bool silent)
{
	if(networkInit)
		return true;

	ShowAction("Initializing network...", networkInitCallback);
	cancelNetworkInit = false;

	while(!networkInit)
	{
		StartNetworkThread();

		while (!LWP_ThreadIsSuspended(networkthread) && !cancelNetworkInit)
			usleep(50 * 1000);

		StopNetworkThread();

		if(silent || cancelNetworkInit)
			break;
	}

	CancelAction();

	return networkInit;
}

/****************************************************************************
 * CloseNetworkForExit
 * Shuts the network down, so nothing is left pending in IOS when the Wii
 * resets/returns to the loader.
 ***************************************************************************/
void CloseNetworkForExit()
{
	http_cancel = true;

	if(networkInit)
	{
		netHalt = 2;
		net_deinit();
		networkInit = false;
	}
}

/****************************************************************************
 * WiiMC
 * Tantric 2009-2012
 *
 * menu_errors.cpp
 * Split from menu.cpp: why a video was refused, failed or stopped
 ***************************************************************************/

#include <stdio.h>
#include <string.h>
#include <errno.h>

#include "menu.h"
#include "menu_internal.h"
#include "wiimc.h"
#include "settings.h"
#include "utils/gettext.h"
#include "errors.h" // the catalogue of the playback errors (docs/ERRORS.md)

// Set by MPlayer (mplayer.c, http.c) when a file is refused, fails or stops.
// wii_error is also read by MenuBrowse() in menu.cpp: it stays declared there
// and is repeated here (it is not in a header).
extern int wii_error;
extern int wii_error_w, wii_error_h; // video size that caused wii_error
extern int wii_error_errno; // errno when the file could not be opened
extern unsigned int wii_vcodec_fail_fourcc; // video codec MPlayer couldn't start
extern int wii_net_error;   // 1 address not found, 2 server did not answer, 3 https failed, 4 certificate refused
extern int wii_http_status; // HTTP status code of a failed request
extern "C" int wii_http_same_host_ok; // the same server served other files shortly before

// readable name for a video fourcc (MPlayer stores the first char in the low byte)
static void FourccName(unsigned int f, char *out, int len)
{
	char c[5];
	bool printable = true;

	for(int i=0; i < 4; i++)
	{
		c[i] = (f >> (8*i)) & 0xff;
		if(c[i] < 32 || c[i] > 126) printable = false;
	}
	c[4] = 0;

	if(!printable || f <= 1)
		snprintf(out, len, "?");
	else if(!strcasecmp(c, "hevc") || !strcasecmp(c, "hev1") || !strcasecmp(c, "hvc1") ||
			!strcasecmp(c, "h265") || !strcasecmp(c, "x265"))
		snprintf(out, len, "HEVC / H.265");
	else if(!strcasecmp(c, "vp90") || !strcasecmp(c, "vp09"))
		snprintf(out, len, "VP9");
	else if(!strcasecmp(c, "av01"))
		snprintf(out, len, "AV1");
	else
		snprintf(out, len, "%s", c);
}

// a channel or video of Online Media (web address): there is nothing to
// convert, the user can only pick another channel (fix215)
static bool IsOnlineStream(const char *file)
{
	return menuCurrent == MENU_BROWSE_ONLINEMEDIA &&
		(strncmp(file, "http:", 5) == 0 || strncmp(file, "https:", 6) == 0 ||
		 strncmp(file, "mms:", 4) == 0);
}

// Explain why a file was refused, failed or stopped (wii_error set by MPlayer).
// Returns true if a message was shown. Clears the error.
char lastLoadFile[1024]; // the file of the last load: loadedFile is cleared when nothing plays

bool ShowVideoError()
{
	char msg[512];
	const char *title = WiiErrorTitle(wii_error); // the catalogue (main/errors.cpp)
	bool online = IsOnlineStream(loadedFile[0] ? loadedFile : lastLoadFile);

	// WitFLIX: warning turned off. A video larger than the textures still
	// does not play (it would crash the Wii), it just goes back quietly.
	if(!WiiSettings.heavyWarning && (wii_error == WII_ERROR_RESOLUTION || wii_error == WII_ERROR_TOO_SLOW))
	{
		SaveDebugLog("video too heavy (warning turned off)", loadedFile[0] ? loadedFile : lastLoadFile);
		wii_error = 0;
		return true;
	}

	switch(wii_error)
	{
		case WII_ERROR_RESOLUTION: // larger than the video textures
			if(online)
				snprintf(msg, sizeof(msg), gettext("This channel is %dx%d: too large for the Wii. Choose a channel at 480p or lower."),
					wii_error_w, wii_error_h);
			else
				snprintf(msg, sizeof(msg), gettext("This video is %dx%d: too large for the Wii (maximum 1280x1024). Convert it to 640x480 to watch it."),
					wii_error_w, wii_error_h);
			break;
		case WII_ERROR_TOO_SLOW: // decoding can't keep up
			if(online)
				snprintf(msg, sizeof(msg), gettext("Playback stopped: this channel (%dx%d) is too heavy for the Wii to play smoothly. Choose a channel at 480p or lower."),
					wii_error_w, wii_error_h);
			else
				snprintf(msg, sizeof(msg), gettext("Playback stopped: this video (%dx%d) is too heavy for the Wii to play smoothly. Convert it to 640x480 (H.264 Baseline or XviD)."),
					wii_error_w, wii_error_h);
			break;
		case WII_ERROR_OPEN:
			if(wii_error_errno == ENOENT)
				snprintf(msg, sizeof(msg), "%s", gettext("File not found. It may have been moved, renamed or deleted."));
			else if(wii_error_errno == ENODEV)
				snprintf(msg, sizeof(msg), "%s", gettext("The device or network share is not connected."));
			else
				snprintf(msg, sizeof(msg), "%s", gettext("Could not open the file: the connection to the server failed or timed out. Try again."));
			break;
		case WII_ERROR_FORMAT:
			if(online)
				snprintf(msg, sizeof(msg), "%s", gettext("This channel's format was not recognized: it may be encrypted or in a format WiiMC does not support. Choose another channel."));
			else
				snprintf(msg, sizeof(msg), "%s", gettext("File format not recognized. The file may be incomplete, damaged, or in a format WiiMC does not support."));
			break;
		case WII_ERROR_READ:
			snprintf(msg, sizeof(msg), "%s", gettext("The connection dropped while opening the file. The server may be busy or limiting you after many requests: wait a minute and try again."));
			break;
		case WII_ERROR_NOCODEC:
			snprintf(msg, sizeof(msg), "%s", gettext("Neither the video nor the audio of this file is in a supported format."));
			break;
		case WII_ERROR_NET:
			if(wii_http_status == 404 || wii_http_status == 410)
				snprintf(msg, sizeof(msg), gettext("This link no longer works (HTTP %d): the file was removed or moved on the server."), wii_http_status);
			else if(wii_http_status == 429)
				snprintf(msg, sizeof(msg), "%s", gettext("Too many requests: the server is limiting you (HTTP 429). Wait a few minutes before trying again."));
			else if(wii_http_status == 503)
				snprintf(msg, sizeof(msg), "%s", gettext("The server is busy or limiting you (HTTP 503). Wait a few minutes before trying again."));
			else if((wii_http_status == 401 || wii_http_status == 403) && wii_http_same_host_ok)
				snprintf(msg, sizeof(msg), gettext("This file is not available (HTTP %d): the same server sends other files normally, so it was probably removed or made private."), wii_http_status);
			else if(wii_http_status == 401 || wii_http_status == 403)
				snprintf(msg, sizeof(msg), gettext("The server refused access to this file (HTTP %d). It may have been removed or made private; if every file from this site fails, the server is probably limiting you: wait a few minutes."), wii_http_status);
			else if(wii_http_status >= 500)
				snprintf(msg, sizeof(msg), gettext("The server has a problem (HTTP %d). Try again later."), wii_http_status);
			else if(wii_http_status > 0)
				snprintf(msg, sizeof(msg), gettext("The server rejected the request (HTTP %d)."), wii_http_status);
			else if(wii_net_error == WII_NET_LOST) // docs/NETWORK.md, "Lost while playing"
				snprintf(msg, sizeof(msg), "%s", gettext("The connection was lost for 10 minutes: playback stopped. Check the cable or the WiFi and the internet connection, then try again."));
			else if(wii_net_error == WII_NET_NOT_FOUND)
				snprintf(msg, sizeof(msg), "%s", gettext("Server address not found. Check the link and your internet connection."));
			else if(wii_net_error == WII_NET_HTTPS) // fix224
				snprintf(msg, sizeof(msg), "%s", gettext("The secure connection (https) to the server failed. Try again later, or choose another channel."));
			else if(wii_net_error == WII_NET_CERTIFICATE)
				snprintf(msg, sizeof(msg), "%s", gettext("The server's certificate is not valid (expired, or the Wii's date is wrong). To open it anyway, turn off Check Certificates in Settings - Online Media and Radio (advanced)."));
			else
				snprintf(msg, sizeof(msg), "%s", gettext("The server did not answer. It may be offline or overloaded. Try again later."));
			break;
		case WII_ERROR_NOMEM: // fix296
			if(wii_error_w > 0 && online)
				snprintf(msg, sizeof(msg), gettext("Playback stopped: the Wii does not have enough memory for this channel (%dx%d). Choose a channel at 480p or lower."),
					wii_error_w, wii_error_h);
			else if(wii_error_w > 0)
				snprintf(msg, sizeof(msg), gettext("Playback stopped: the Wii does not have enough memory for this video (%dx%d). Convert it to 640x480 (H.264 Baseline or XviD)."),
					wii_error_w, wii_error_h);
			else
				snprintf(msg, sizeof(msg), "%s", gettext("Playback stopped: the Wii does not have enough memory for this file."));
			break;
		case WII_ERROR_STUCK: // docs/PLAYBACK.md
			snprintf(msg, sizeof(msg), "%s", gettext("The video stopped responding for 20 seconds and was closed. The server or the device may have stopped sending data: try again."));
			break;
		case WII_ERROR_LOST: // fix217
			snprintf(msg, sizeof(msg), "%s", gettext("The channel stopped: the server no longer sends it, or the connection is too slow. Try again, or choose another channel."));
			break;
		default:
			return false;
	}

	printf("error %d (%s) told: %s\n", wii_error, WiiErrorName(wii_error), msg);
	wii_error = 0;
	SaveDebugLog(msg, loadedFile[0] ? loadedFile : lastLoadFile); // with the debug setting: what MPlayer said, for diagnosis
	WindowPrompt(gettext(title), msg, "OK", NULL);
	return true;
}

// The video stream of a video file could not be decoded (only audio would play).
void ShowVideoCodecError()
{
	char msg[512];
	char name[32];

	FourccName(wii_vcodec_fail_fourcc, name, sizeof(name));

	if(IsOnlineStream(loadedFile[0] ? loadedFile : lastLoadFile))
	{
		if(name[0] != '?')
			snprintf(msg, sizeof(msg), gettext("The video format of this channel (%s) is not supported by the Wii. Choose another channel."), name);
		else
			snprintf(msg, sizeof(msg), "%s", gettext("The video format of this channel is not supported by the Wii. Choose another channel."));
	}
	else if(name[0] != '?')
		snprintf(msg, sizeof(msg), gettext("The video format of this file (%s) is not supported by the Wii. Convert it to H.264 Baseline or XviD, 640x480."), name);
	else
		snprintf(msg, sizeof(msg), "%s", gettext("The video format of this file is not supported by the Wii (for example HEVC/H.265, VP9 or AV1). Convert it to H.264 Baseline or XviD, 640x480."));

	wii_vcodec_fail_fourcc = 0;
	WindowPrompt(gettext("Video not supported"), msg, "OK", NULL);
}

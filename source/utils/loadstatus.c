#include <stdio.h>
#include <string.h>
#include "loadstatus.h"

/* escritos pelas threads do player e do menu, lidos pela da tela */
static char server[64];
static volatile int stage; /* 0 nada ainda, 1 conectando, 2 conectado */
static volatile unsigned int received;
static unsigned long long since;
volatile int http_cancel = 0;

void loading_reset(unsigned long long now_ms)
{
	stage = 0;
	received = 0;
	since = now_ms;
}

void loading_connecting(const char *host)
{
	stage = 0;
	snprintf(server, sizeof(server), "%s", host ? host : "");
	stage = 1;
}

void loading_connected(void) { stage = 2; }
void loading_bytes(unsigned int bytes) { received += bytes; }

void loading_texts(unsigned long long now_ms, int cancelable, int cancelled,
		const load_words *words, char *status, int slen, char *hint, int hlen)
{
	int secs = now_ms > since ? (int) ((now_ms - since) / 1000) : 0;
	unsigned int bytes = received;
	char what[128] = "";

	if (cancelled)
		snprintf(what, sizeof(what), "%s", words->cancelling);
	else if (bytes > 0)
		snprintf(what, sizeof(what), words->received, (bytes + 1023) / 1024);
	else if (stage == 2)
		snprintf(what, sizeof(what), "%s", words->waiting);
	else if (stage == 1 && server[0])
		snprintf(what, sizeof(what), words->connecting, server);

	/* os segundos so quando demora */
	if (secs >= 2 && what[0])
		snprintf(status, slen, "%s  -  %d s", what, secs);
	else if (secs >= 2)
		snprintf(status, slen, "%d s", secs);
	else
		snprintf(status, slen, "%s", what);

	snprintf(hint, hlen, "%s", cancelable && !cancelled && secs >= 3 ? words->hint : "");
}

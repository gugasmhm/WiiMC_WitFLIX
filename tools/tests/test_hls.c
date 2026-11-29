/* Testa no computador o leitor HLS (stream/hls_core.c) com um canal ao vivo
 * falso e um relogio falso. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../source/mplayer/stream/hls_core.h"

#define TARGET 19000

static unsigned long long clock_ms, download_ms; /* tempo gasto por pedaco */
static unsigned long long publish_at;            /* quando surgem pedacos novos */
static unsigned long long fetched[16];           /* hora de cada leitura da lista */
static int nfetched, aborted, failures;

typedef struct { char text[256]; int pos, len, segment; } conn;

static void *t_open(const char *url, char *final_url)
{
	conn *c = calloc(1, sizeof(*c));
	const char *name = strrchr(url, '/') + 1;

	strcpy(final_url, url);
	if (strstr(name, ".m3u8"))
	{
		int first = clock_ms >= publish_at ? 3 : 0, i, n;
		if (nfetched < 16) fetched[nfetched++] = clock_ms;
		n = sprintf(c->text, "#EXTM3U\n#EXT-X-TARGETDURATION:19\n#EXT-X-MEDIA-SEQUENCE:%d\n", first);
		for (i = first; i < first + 3; i++)
			n += sprintf(c->text + n, "#EXTINF:19,\ns%d.ts\n", i);
	}
	else
	{
		sprintf(c->text, "[%s]", name);
		c->segment = 1;
	}
	c->len = strlen(c->text);
	return c;
}

static int t_read(void *h, char *buf, int len)
{
	conn *c = h;
	int n = c->len - c->pos;
	if (n > len) n = len;
	if (n <= 0) return 0;
	if (c->segment && !c->pos) clock_ms += download_ms;
	memcpy(buf, c->text + c->pos, n);
	c->pos += n;
	return n;
}

static void t_close(void *h) { free(h); }
static int t_aborted(void) { return aborted; }
static void t_sleep(int ms)
{
	clock_ms += ms;
	if (clock_ms > 600000) aborted = 1;
}
static void t_log(const char *msg) {}
static unsigned long long t_now(void) { return clock_ms; }

static const hls_io io = { t_open, t_read, t_close, t_aborted, t_sleep, t_log, t_now };

static void check(int ok, const char *what, unsigned long long value)
{
	printf("%s %s (%llu)\n", ok ? "ok    " : "FALHOU", what, value);
	if (!ok) failures++;
}

/* Le ate receber o pedaco s3, o primeiro que so existe depois da publicacao. */
static void play(unsigned long long per_segment, unsigned long long publish)
{
	char out[256] = "", buf[64];
	hls_t *h;
	int n;

	clock_ms = 1000; download_ms = per_segment; publish_at = 1000 + publish;
	nfetched = 0; aborted = 0;
	if (hls_open(&h, "http://t/live.m3u8", &io) != HLS_OK) { check(0, "abrir", 0); return; }
	while (!strstr(out, "[s3.ts]") && (n = hls_read(h, buf, sizeof(buf) - 1)) > 0)
	{
		buf[n] = 0;
		strncat(out, buf, sizeof(out) - strlen(out) - 1);
	}
	check(!strcmp(out, "[s0.ts][s1.ts][s2.ts][s3.ts]"), "pedacos em ordem", strlen(out));
	hls_close(h);
}

int main(void)
{
	/* internet lenta: os tres pedacos levaram 36 s e ja ha novos no servidor */
	play(12000, 30000);
	check(nfetched >= 2 && fetched[1] - fetched[0] == 36000,
			"relê a lista sem esperar quando ela ja esta velha", fetched[1] - fetched[0]);

	/* internet rapida: nao martelar o servidor */
	play(100, 25000);
	check(nfetched >= 2 && fetched[1] - fetched[0] == TARGET / 2,
			"espera meio pedaco desde a ultima leitura", fetched[1] - fetched[0]);
	check(nfetched >= 3 && fetched[2] - fetched[1] == TARGET / 2,
			"lista sem novidade: tenta de novo em meio pedaco", fetched[2] - fetched[1]);
	return failures ? 1 : 0;
}

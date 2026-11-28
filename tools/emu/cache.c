/* Roda o cache de rede de verdade (stream/cache2.c) no emulador, com uma fonte
 * falsa que entrega os dados devagar, e confere tudo o que foi lido. */
#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "config.h"
#include "stream/stream.h"
#include "stream/cache2.h"
#include "mem2_manager.h"
#include "mplayer_buffer.h"

/* o que o resto do aplicativo fornece ao cache */
unsigned char *global_buffer;
int getMESS, waitReload, cntReconnect, controlledbygui;
char fileplaying[1024] = "http://teste";
static int gave_up;
static lwp_t cthread;
static u8 cstack[128 * 1024] ATTRIBUTE_ALIGN(32);
static u8 rstack[64 * 1024] ATTRIBUTE_ALIGN(32);
extern void *mplayercachethread(void *arg);
void SuspendCacheThread(void) { LWP_SuspendThread(cthread); }
void ResumeCacheThread(void) { LWP_ResumeThread(cthread); }
bool CacheThreadSuspended(void) { return LWP_ThreadIsSuspended(cthread) ? true : false; }
void CheckMplayerNetwork(void) {}
void ShowProgress(const char *msg, int done, int total) {}
void wiiHlsDiag(const char *msg) { if (strstr(msg, "desistindo")) gave_up++; SYS_Report("EMUTEST info %s\n", msg); }
void mp_msg(int mod, int lev, const char *format, ...) {}
int stream_check_interrupt(int time) { usleep(time * 1000); return 0; }

/* a fonte falsa */
static int total, produced, stall_at;
static unsigned char pattern(int pos) { return (unsigned char)(pos * 7 + (pos >> 13)); }
static int source_fill(stream_t *s, char *buf, int len)
{
	int i;
	if (len > total - produced) len = total - produced;
	if (len <= 0) return 0;
	if (stall_at && produced >= stall_at) { stall_at = 0; usleep(3000 * 1000); }
	usleep(2000);
	for (i = 0; i < len; i++) buf[i] = pattern(produced + i);
	produced += len;
	return len;
}
int stream_read_internal(stream_t *s, void *buf, int len) { return s->fill_buffer(s, buf, len); }
int stream_seek_internal(stream_t *s, off_t newpos) { return -1; }
int stream_fill_buffer(stream_t *s) { return 0; }
int stream_seek_long(stream_t *s, off_t pos) { return 0; }
void stream_reset(stream_t *s) {}

static stream_t stream;

static void run(const char *name, int bytes, int stall, int pause_at)
{
	static char chunk[4096];
	int got = 0, wrong = 0, n, i, res, before = gave_up;
	u64 t0 = gettime();

	memset(&stream, 0, sizeof(stream));
	stream.fill_buffer = source_fill;
	stream.type = STREAMTYPE_STREAM;
	stream.fd = -1;
	total = bytes; produced = 0; stall_at = stall;

	res = stream_enable_cache(&stream, MPLAYER_BUFFER_SIZE, MPLAYER_BUFFER_SIZE / 500, MPLAYER_BUFFER_SIZE / 2);
	while (res == 1 && got < bytes) {
		n = bytes - got > (int) sizeof(chunk) ? (int) sizeof(chunk) : bytes - got;
		n = stream_read(&stream, chunk, n);
		if (n <= 0) break;
		for (i = 0; i < n; i++) if ((unsigned char) chunk[i] != pattern(got + i)) wrong++;
		got += n;
		if (pause_at && got >= pause_at) { pause_at = 0; usleep(3000 * 1000); }
	}
	if (res == 1) cache_uninit(&stream);
	SYS_Report("EMUTEST %s %s cache=%d lidos=%d/%d errados=%d desistencias=%d ms=%u\n",
		res == 1 && got == bytes && !wrong && gave_up == before ? "ok" : "FALHOU",
		name, res, got, bytes, wrong, gave_up - before, (unsigned) ticks_to_millisecs(gettime() - t0));
}

static void *reader(void *arg)
{
	SYS_Report("EMUTEST info relogio_ms=%llu\n", ticks_to_millisecs(gettime()));
	run("fonte_lenta_com_parada", 3 * 1024 * 1024, 1024 * 1024, 0);
	run("buffer_cheio_e_volta", 12 * 1024 * 1024, 0, 2 * 1024 * 1024);
	run("segundo_video", 1024 * 1024, 0, 0);
	return NULL;
}

int main(void)
{
	lwp_t rthread;
	AddMem2Area(MPLAYER_AREA_SIZE, MEM2_MPLAYER_BUFFER);
	global_buffer = mem2_malloc(MPLAYER_BUFFER_SIZE, MEM2_MPLAYER_BUFFER);
	LWP_CreateThread(&cthread, mplayercachethread, NULL, cstack, sizeof(cstack), 70);
	usleep(1000);
	/* o leitor roda na mesma prioridade da thread do MPlayer no aplicativo */
	LWP_CreateThread(&rthread, reader, NULL, rstack, sizeof(rstack), 68);
	LWP_JoinThread(rthread, NULL);
	SYS_Report("EMUTEST FIM\n");
	return 0;
}

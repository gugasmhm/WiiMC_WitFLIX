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
static lwp_t cthread;
static u8 cstack[128 * 1024] ATTRIBUTE_ALIGN(32);
static u8 rstack[64 * 1024] ATTRIBUTE_ALIGN(32);
extern void *mplayercachethread(void *arg);
void SuspendCacheThread(void) { LWP_SuspendThread(cthread); }
void ResumeCacheThread(void) { LWP_ResumeThread(cthread); }
bool CacheThreadSuspended(void) { return LWP_ThreadIsSuspended(cthread) ? true : false; }
void CheckMplayerNetwork(void) {}
void ShowProgress(const char *msg, int done, int total) {}
void mp_msg(int mod, int lev, const char *format, ...) {}
int stream_check_interrupt(int time) { usleep(time * 1000); return 0; }

/* a fonte falsa */
static int total, produced, stall_at, stall_ms, stall_hears_abort;
/* existe depois da correcao: o leitor HLS pergunta isto enquanto espera */
int wiiCacheAborting(void) __attribute__((weak));
static unsigned char pattern(int pos) { return (unsigned char)(pos * 7 + (pos >> 13)); }
static int source_fill(stream_t *s, char *buf, int len)
{
	int i;
	if (len > total - produced) len = total - produced;
	if (len <= 0) return 0;
	if (stall_at && produced >= stall_at) {
		/* copias: o video seguinte muda os valores com esta leitura presa */
		int ms, limit = stall_ms, hears = stall_hears_abort;
		stall_at = 0;
		for (ms = 0; ms < limit; ms += 100) {
			if (hears && wiiCacheAborting && wiiCacheAborting()) return 0;
			usleep(100 * 1000);
		}
		/* uma parada longa termina como conexao caida */
		if (limit > 3000) return 0;
	}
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
	int got = 0, wrong = 0, n, i, res, gave_up;
	u64 t0 = gettime();

	memset(&stream, 0, sizeof(stream));
	stream.fill_buffer = source_fill;
	stream.type = STREAMTYPE_STREAM;
	stream.fd = -1;
	total = bytes; produced = 0; stall_at = stall; stall_ms = 3000; stall_hears_abort = 0;

	res = stream_enable_cache(&stream, MPLAYER_BUFFER_SIZE, MPLAYER_BUFFER_SIZE / 500, MPLAYER_BUFFER_SIZE / 2);
	while (res == 1 && got < bytes) {
		n = bytes - got > (int) sizeof(chunk) ? (int) sizeof(chunk) : bytes - got;
		n = stream_read(&stream, chunk, n);
		if (n <= 0) break;
		for (i = 0; i < n; i++) if ((unsigned char) chunk[i] != pattern(got + i)) wrong++;
		got += n;
		if (pause_at && got >= pause_at) { pause_at = 0; usleep(3000 * 1000); }
	}
	gave_up = getMESS;
	if (res == 1) cache_uninit(&stream);
	SYS_Report("EMUTEST %s %s cache=%d lidos=%d/%d errados=%d desistiu=%d ms=%u\n",
		res == 1 && got == bytes && !wrong && !gave_up && !waitReload && !cntReconnect ? "ok" : "FALHOU",
		name, res, got, bytes, wrong, gave_up, (unsigned) ticks_to_millisecs(gettime() - t0));
}

/* a fonte para de entregar por mais tempo do que o leitor aceita esperar */
static void give_up(const char *name, int source_ms, int hears_abort, int must_stop, int max_ms)
{
	static char chunk[4096];
	int n, res, gave_up, stopped;
	unsigned ms;
	u64 t0;

	memset(&stream, 0, sizeof(stream));
	stream.fill_buffer = source_fill;
	stream.type = STREAMTYPE_STREAM;
	stream.fd = -1;
	total = 4 * 1024 * 1024; produced = 0; stall_at = 512 * 1024;
	stall_ms = source_ms; stall_hears_abort = hears_abort;

	res = stream_enable_cache(&stream, MPLAYER_BUFFER_SIZE, MPLAYER_BUFFER_SIZE / 500, MPLAYER_BUFFER_SIZE / 2);
	while (res == 1 && (n = stream_read(&stream, chunk, sizeof(chunk))) > 0) {}
	gave_up = getMESS;
	t0 = gettime();
	if (res == 1) cache_uninit(&stream);
	ms = (unsigned) ticks_to_millisecs(gettime() - t0);
	stopped = CacheThreadSuspended();
	SYS_Report("EMUTEST %s %s desistiu=%d thread_parada=%d encerrou_em_ms=%u recarga=%d\n",
		res == 1 && gave_up && (!must_stop || stopped) && ms < (unsigned) max_ms && waitReload ? "ok" : "FALHOU",
		name, gave_up, stopped, ms, waitReload);
}

static void *reader(void *arg)
{
	SYS_Report("EMUTEST info relogio_ms=%llu\n", ticks_to_millisecs(gettime()));
	run("fonte_lenta_com_parada", 3 * 1024 * 1024, 1024 * 1024, 0);
	run("buffer_cheio_e_volta", 12 * 1024 * 1024, 0, 2 * 1024 * 1024);
	run("segundo_video", 1024 * 1024, 0, 0);
	/* CACHE_STALL_MS=5000 e CACHE_STOP_MS=4000 neste teste (Makefile) */
	give_up("desiste_e_a_fonte_volta", 7000, 0, 1, 6000);
	run("video_depois_da_desistencia", 1024 * 1024, 0, 0);
	give_up("desiste_e_a_fonte_ouve_o_cancelamento", 60000, 1, 1, 1500);
	run("video_depois_do_cancelamento", 1024 * 1024, 0, 0);
	give_up("desiste_com_a_fonte_presa", 16000, 0, 0, 6000);
	run("video_depois_da_fonte_presa", 1024 * 1024, 0, 0);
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

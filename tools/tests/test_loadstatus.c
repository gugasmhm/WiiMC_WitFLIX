#include <stdio.h>
#include <string.h>
#include "../../source/utils/loadstatus.h"

static const load_words w = { "Conectando a %s", "Esperando o servidor",
	"Recebidos %u KB", "Cancelando...", "Aperte B para cancelar" };
static char status[200], hint[100];
static int failures;

static void at(unsigned long long ms, int cancelable, int cancelled,
		const char *want_status, const char *want_hint)
{
	loading_texts(ms, cancelable, cancelled, &w, status, sizeof(status), hint, sizeof(hint));
	if (strcmp(status, want_status) || strcmp(hint, want_hint))
	{
		printf("FALHOU %llu: [%s][%s], esperado [%s][%s]\n", ms, status, hint, want_status, want_hint);
		failures++;
	}
}

int main(void)
{
	loading_reset(1000);
	at(1500, 1, 0, "", "");
	at(3100, 1, 0, "2 s", "");
	loading_connecting("exemplo.com");
	at(1500, 1, 0, "Conectando a exemplo.com", "");
	loading_connected();
	at(5200, 1, 0, "Esperando o servidor  -  4 s", "Aperte B para cancelar");
	at(5200, 0, 0, "Esperando o servidor  -  4 s", "");
	loading_bytes(1500);
	at(1500, 1, 0, "Recebidos 2 KB", "");
	at(8000, 1, 1, "Cancelando...  -  7 s", "");
	loading_reset(9000);
	at(9100, 1, 0, "", ""); /* uma espera nova comeca do zero */
	printf("%s\n", failures ? "FALHOU" : "ok     textos de carregamento");
	return failures ? 1 : 0;
}

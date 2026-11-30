/* O que esta acontecendo enquanto um video ou uma lista abre, para a janela
 * de espera. Ideia e textos do WiiMC+ (Passha64, GPL). */
#ifndef LOADSTATUS_H
#define LOADSTATUS_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct
{
	const char *connecting; /* com um %s: o servidor */
	const char *waiting;
	const char *received;   /* com um %u: KB */
	const char *cancelling;
	const char *hint;
} load_words;

void loading_reset(unsigned long long now_ms);
void loading_connecting(const char *host); /* so o nome do servidor */
void loading_connected(void);
void loading_bytes(unsigned int bytes);
void loading_texts(unsigned long long now_ms, int cancelable, int cancelled,
		const load_words *words, char *status, int slen, char *hint, int hlen);

/* pedido para os downloads dos menus pararem (utils/http.cpp, tcp.c) */
extern volatile int http_cancel;

#ifdef __cplusplus
}
#endif
#endif

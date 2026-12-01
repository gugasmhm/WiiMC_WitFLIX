#ifndef WITFLIX_CONF_H
#define WITFLIX_CONF_H

#define WITFLIX_CONF_SIZE 8192

#ifdef __cplusplus
extern "C" {
#endif

/* copia a lista fixa para out; devolve o tamanho, 0 se nao houver */
int witflix_conf_get(char *out, int len);

#ifdef __cplusplus
}
#endif
#endif

/****************************************************************************
 * WitFLIX: lista de midia fixa dentro do executavel
 *
 * No repositorio este espaco fica vazio. Quem monta o pacote grava a lista
 * aqui, direto no boot.dol, com tools/embed_conf.py: enderecos com senha nao
 * entram no codigo-fonte publico.
 ***************************************************************************/
#include "witflix_conf.h"

__attribute__((used)) static volatile const char slot[WITFLIX_CONF_SIZE] =
	"@@WITFLIX_CONF_SLOT@@";

int witflix_conf_get(char *out, int len)
{
	int i;

	if (len <= 0 || slot[0] != '<') /* espaco ainda vazio */
		return 0;
	for (i = 0; i < len - 1 && i < WITFLIX_CONF_SIZE && slot[i]; i++)
		out[i] = slot[i];
	out[i] = 0;
	return i;
}

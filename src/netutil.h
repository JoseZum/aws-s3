#ifndef NETUTIL_H
#define NETUTIL_H

#include <stddef.h>

int enviar_todo(int df, const void *bufer, size_t longitud);
int recibir_todo(int df, void *bufer, size_t longitud);
int tcp_escuchar(int puerto);
int tcp_conectar(const char *host, int puerto);

#endif

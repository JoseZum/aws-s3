#ifndef BUCKET_H
#define BUCKET_H

#include "common.h"

int bucket_crear(const char *archivo);
int bucket_existe(const char *archivo);
int bucket_guardar(const char *archivo, const char *clave, const void *datos,
                   uint64_t tamano, uint64_t fecha);
int bucket_obtener(const char *archivo, const char *clave, char **salida,
                   uint64_t *tamano_salida, uint64_t *fecha_salida);
int bucket_borrar(const char *archivo, const char *clave);
int bucket_borrar_prefijo(const char *archivo, const char *prefijo);
int bucket_contar(const char *archivo);
int bucket_listar_humano(const char *archivo, const char *prefijo, char **salida);
int bucket_listar_maquina(const char *archivo, const char *prefijo, char **salida);

#endif

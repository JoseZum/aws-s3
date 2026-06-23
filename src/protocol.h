#ifndef PROTOCOL_H
#define PROTOCOL_H

#include "common.h"

typedef struct {
    char metodo[16];
    char ruta[BUF_RUTA];
    char origen_copia[BUF_RUTA];
    long longitud_contenido;
    uint64_t fecha;
} PeticionHttp;

typedef struct {
    int codigo;
    long longitud_contenido;
    uint64_t fecha;
} RespuestaHttp;

int http_leer_peticion(int df, PeticionHttp *peticion);
int http_enviar_peticion(int df, const char *metodo, const char *ruta,
                         const char *extra, const void *cuerpo, long longitud_cuerpo);
int http_leer_respuesta(int df, RespuestaHttp *respuesta);
int http_enviar_respuesta(int df, int codigo, const void *cuerpo, long longitud_cuerpo,
                          const char *extra);
const char *http_texto_estado(int codigo);

#endif

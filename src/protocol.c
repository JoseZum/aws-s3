#include "protocol.h"
#include "netutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>

static int leer_linea(int df, char *bufer, int maximo) {
    int i = 0;
    while (i < maximo - 1) {
        char c;
        ssize_t n = recv(df, &c, 1, 0);
        if (n <= 0) return -1;
        if (c == '\n') break;
        if (c != '\r') bufer[i++] = c;
    }
    bufer[i] = '\0';
    return i;
}

const char *http_texto_estado(int codigo) {
    switch (codigo) {
        case 200: return "OK";
        case 201: return "Created";
        case 204: return "No Content";
        case 400: return "Bad Request";
        case 404: return "Not Found";
        case 409: return "Conflict";
        default: return "Internal Server Error";
    }
}

int http_leer_peticion(int df, PeticionHttp *peticion) {
    char linea[BUF_RUTA];
    if (leer_linea(df, linea, sizeof(linea)) < 0) return -1;
    peticion->metodo[0] = '\0';
    peticion->ruta[0] = '\0';
    peticion->origen_copia[0] = '\0';
    peticion->longitud_contenido = 0;
    peticion->fecha = 0;
    sscanf(linea, "%15s %2047s", peticion->metodo, peticion->ruta);
    while (1) {
        int longitud = leer_linea(df, linea, sizeof(linea));
        if (longitud < 0) return -1;
        if (longitud == 0) break;
        if (strncasecmp(linea, "Content-Length:", 15) == 0) {
            peticion->longitud_contenido = strtol(linea + 15, NULL, 10);
        } else if (strncasecmp(linea, "X-Copy-Source:", 14) == 0) {
            const char *valor = linea + 14;
            while (*valor == ' ') valor++;
            strncpy(peticion->origen_copia, valor, BUF_RUTA - 1);
            peticion->origen_copia[BUF_RUTA - 1] = '\0';
        } else if (strncasecmp(linea, "X-Mtime:", 8) == 0) {
            peticion->fecha = strtoull(linea + 8, NULL, 10);
        }
    }
    return 0;
}

int http_enviar_peticion(int df, const char *metodo, const char *ruta,
                         const char *extra, const void *cuerpo, long longitud_cuerpo) {
    char cabecera[BUF_RUTA + 256];
    int n;
    if (extra && extra[0]) {
        n = snprintf(cabecera, sizeof(cabecera),
                     "%s %s HTTP/1.0\r\nContent-Length: %ld\r\n%s\r\n\r\n",
                     metodo, ruta, longitud_cuerpo, extra);
    } else {
        n = snprintf(cabecera, sizeof(cabecera),
                     "%s %s HTTP/1.0\r\nContent-Length: %ld\r\n\r\n",
                     metodo, ruta, longitud_cuerpo);
    }
    if (enviar_todo(df, cabecera, (size_t)n) < 0) return -1;
    if (longitud_cuerpo > 0 && cuerpo) {
        if (enviar_todo(df, cuerpo, (size_t)longitud_cuerpo) < 0) return -1;
    }
    return 0;
}

int http_leer_respuesta(int df, RespuestaHttp *respuesta) {
    char linea[BUF_RUTA];
    if (leer_linea(df, linea, sizeof(linea)) < 0) return -1;
    respuesta->codigo = 0;
    respuesta->longitud_contenido = 0;
    respuesta->fecha = 0;
    sscanf(linea, "%*s %d", &respuesta->codigo);
    while (1) {
        int longitud = leer_linea(df, linea, sizeof(linea));
        if (longitud < 0) return -1;
        if (longitud == 0) break;
        if (strncasecmp(linea, "Content-Length:", 15) == 0) {
            respuesta->longitud_contenido = strtol(linea + 15, NULL, 10);
        } else if (strncasecmp(linea, "X-Mtime:", 8) == 0) {
            respuesta->fecha = strtoull(linea + 8, NULL, 10);
        }
    }
    return 0;
}

int http_enviar_respuesta(int df, int codigo, const void *cuerpo, long longitud_cuerpo,
                          const char *extra) {
    char cabecera[512];
    int n;
    const char *texto = http_texto_estado(codigo);
    if (extra && extra[0]) {
        n = snprintf(cabecera, sizeof(cabecera),
                     "HTTP/1.0 %d %s\r\nContent-Length: %ld\r\n%s\r\n\r\n",
                     codigo, texto, longitud_cuerpo, extra);
    } else {
        n = snprintf(cabecera, sizeof(cabecera),
                     "HTTP/1.0 %d %s\r\nContent-Length: %ld\r\n\r\n",
                     codigo, texto, longitud_cuerpo);
    }
    if (enviar_todo(df, cabecera, (size_t)n) < 0) return -1;
    if (longitud_cuerpo > 0 && cuerpo) {
        if (enviar_todo(df, cuerpo, (size_t)longitud_cuerpo) < 0) return -1;
    }
    return 0;
}

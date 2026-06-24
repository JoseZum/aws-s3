#include "pathutil.h"
#include "common.h"

#include <stdio.h>
#include <string.h>

int es_uri_s3(const char *cadena) {
    return strncmp(cadena, "s3://", 5) == 0;
}

int parsear_uri_s3(const char *uri, char *bucket, char *clave) {
    if (!es_uri_s3(uri)) return -1;
    const char *p = uri + 5;
    const char *barra = strchr(p, '/');
    if (barra) {
        size_t largo = (size_t)(barra - p);
        if (largo > 255) largo = 255;
        memcpy(bucket, p, largo);
        bucket[largo] = '\0';
        strncpy(clave, barra + 1, BUF_RUTA - 1);
        clave[BUF_RUTA - 1] = '\0';
    } else {
        strncpy(bucket, p, 255);
        bucket[255] = '\0';
        clave[0] = '\0';
    }
    return 0;
}

void ruta_a_bucket_clave(const char *ruta, char *bucket, char *clave) {
    char temp[BUF_RUTA];
    strncpy(temp, ruta, sizeof(temp) - 1);
    temp[sizeof(temp) - 1] = '\0';
    char *consulta = strchr(temp, '?');
    if (consulta) *consulta = '\0';
    const char *p = temp;
    if (*p == '/') p++;
    const char *barra = strchr(p, '/');
    if (barra) {
        size_t largo = (size_t)(barra - p);
        if (largo > 255) largo = 255;
        memcpy(bucket, p, largo);
        bucket[largo] = '\0';
        strncpy(clave, barra + 1, BUF_RUTA - 1);
        clave[BUF_RUTA - 1] = '\0';
    } else {
        strncpy(bucket, p, 255);
        bucket[255] = '\0';
        clave[0] = '\0';
    }
}

int nombre_bucket_valido(const char *bucket) {
    if (bucket == NULL || bucket[0] == '\0') return 0;
    if (strcmp(bucket, ".") == 0 || strcmp(bucket, "..") == 0) return 0;
    if (strstr(bucket, "..") != NULL) return 0;
    for (const char *p = bucket; *p; p++)
        if (*p == '/' || *p == '\\') return 0;
    return 1;
}

int obtener_parametro(const char *ruta, const char *nombre, char *valor, int maximo) {
    const char *consulta = strchr(ruta, '?');
    if (!consulta) return 0;
    char patron[64];
    snprintf(patron, sizeof(patron), "%s=", nombre);
    const char *encontrado = strstr(consulta, patron);
    if (!encontrado) return 0;
    encontrado += strlen(patron);
    int i = 0;
    while (*encontrado && *encontrado != '&' && i < maximo - 1) valor[i++] = *encontrado++;
    valor[i] = '\0';
    return 1;
}

const char *nombre_base(const char *clave) {
    const char *barra = strrchr(clave, '/');
    return barra ? barra + 1 : clave;
}

int termina_en_barra(const char *cadena) {
    size_t n = strlen(cadena);
    return n > 0 && cadena[n - 1] == '/';
}

int empieza_con(const char *cadena, const char *prefijo) {
    return strncmp(cadena, prefijo, strlen(prefijo)) == 0;
}

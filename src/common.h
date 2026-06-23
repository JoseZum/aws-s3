#ifndef COMMON_H
#define COMMON_H

#include <stdint.h>

#define PUERTO_DEFECTO 8080
#define MAX_ENTRADAS 1024
#define MAX_LIBRES 512
#define MAX_CLAVE 256
#define MAGIA_BUCKET "AWSS3BKT"
#define EXT_BUCKET ".bkt"
#define BUF_RUTA 2048
#define BUF_URL (BUF_RUTA + 300)
#define ALMACEN_DEFECTO "storage"

typedef struct {
    char magia[8];
    uint32_t version;
    uint32_t num_entradas;
    uint32_t num_libres;
    uint32_t reservado;
    uint64_t inicio_datos;
    uint64_t fin_datos;
} Superbloque;

typedef struct {
    char clave[MAX_CLAVE];
    uint64_t desplazamiento;
    uint64_t tamano;
    uint64_t fecha;
    uint8_t usado;
    uint8_t relleno[7];
} Entrada;

typedef struct {
    uint64_t desplazamiento;
    uint64_t tamano;
} BloqueLibre;

#endif

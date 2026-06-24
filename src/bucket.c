#include "bucket.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>

typedef struct {
    int df;
    Superbloque super;
    Entrada entradas[MAX_ENTRADAS];
    BloqueLibre libres[MAX_LIBRES];
} Bucket;

typedef struct {
    char *datos;
    size_t longitud;
    size_t capacidad;
} Cadena;

static void cadena_iniciar(Cadena *c) {
    c->capacidad = 256;
    c->longitud = 0;
    c->datos = malloc(c->capacidad);
    c->datos[0] = '\0';
}

static void cadena_agregar(Cadena *c, const char *texto) {
    size_t tl = strlen(texto);
    if (c->longitud + tl + 1 > c->capacidad) {
        while (c->longitud + tl + 1 > c->capacidad) c->capacidad *= 2;
        c->datos = realloc(c->datos, c->capacidad);
    }
    memcpy(c->datos + c->longitud, texto, tl);
    c->longitud += tl;
    c->datos[c->longitud] = '\0';
}

static long bytes_cabecera(void) {
    return (long)sizeof(Superbloque) +
           (long)MAX_ENTRADAS * (long)sizeof(Entrada) +
           (long)MAX_LIBRES * (long)sizeof(BloqueLibre);
}

static int leer_en(int df, void *bufer, size_t longitud, off_t desp) {
    if (lseek(df, desp, SEEK_SET) < 0) return -1;
    size_t leidos = 0;
    char *p = (char *)bufer;
    while (leidos < longitud) {
        ssize_t n = read(df, p + leidos, longitud - leidos);
        if (n <= 0) return -1;
        leidos += (size_t)n;
    }
    return 0;
}

static int escribir_en(int df, const void *bufer, size_t longitud, off_t desp) {
    if (lseek(df, desp, SEEK_SET) < 0) return -1;
    size_t escritos = 0;
    const char *p = (const char *)bufer;
    while (escritos < longitud) {
        ssize_t n = write(df, p + escritos, longitud - escritos);
        if (n <= 0) return -1;
        escritos += (size_t)n;
    }
    return 0;
}

static int cargar(const char *archivo, Bucket *b) {
    b->df = open(archivo, O_RDWR);
    if (b->df < 0) return -1;
    off_t desp_entradas = (off_t)sizeof(Superbloque);
    off_t desp_libres = desp_entradas + (off_t)sizeof(Entrada) * MAX_ENTRADAS;
    if (leer_en(b->df, &b->super, sizeof(Superbloque), 0) < 0) { close(b->df); return -1; }
    if (leer_en(b->df, b->entradas, sizeof(Entrada) * MAX_ENTRADAS, desp_entradas) < 0) { close(b->df); return -1; }
    if (leer_en(b->df, b->libres, sizeof(BloqueLibre) * MAX_LIBRES, desp_libres) < 0) { close(b->df); return -1; }
    return 0;
}

static int volcar(Bucket *b) {
    off_t desp_entradas = (off_t)sizeof(Superbloque);
    off_t desp_libres = desp_entradas + (off_t)sizeof(Entrada) * MAX_ENTRADAS;
    if (escribir_en(b->df, &b->super, sizeof(Superbloque), 0) < 0) return -1;
    if (escribir_en(b->df, b->entradas, sizeof(Entrada) * MAX_ENTRADAS, desp_entradas) < 0) return -1;
    if (escribir_en(b->df, b->libres, sizeof(BloqueLibre) * MAX_LIBRES, desp_libres) < 0) return -1;
    return 0;
}

static void cerrar(Bucket *b) {
    close(b->df);
}

int bucket_existe(const char *archivo) {
    struct stat st;
    return stat(archivo, &st) == 0;
}

int bucket_crear(const char *archivo) {
    if (bucket_existe(archivo)) return -3;
    int df = open(archivo, O_RDWR | O_CREAT | O_EXCL, 0644);
    if (df < 0) return -1;
    Superbloque super;
    memset(&super, 0, sizeof(super));
    memcpy(super.magia, MAGIA_BUCKET, 8);
    super.version = 1;
    super.inicio_datos = (uint64_t)bytes_cabecera();
    super.fin_datos = super.inicio_datos;
    size_t directorio = sizeof(Entrada) * MAX_ENTRADAS + sizeof(BloqueLibre) * MAX_LIBRES;
    char *ceros = calloc(1, directorio);
    if (!ceros) { close(df); return -1; }
    if (escribir_en(df, &super, sizeof(super), 0) < 0) { free(ceros); close(df); return -1; }
    if (escribir_en(df, ceros, directorio, (off_t)sizeof(super)) < 0) { free(ceros); close(df); return -1; }
    free(ceros);
    close(df);
    return 0;
}

static int buscar_entrada(Bucket *b, const char *clave) {
    for (uint32_t i = 0; i < (uint32_t)MAX_ENTRADAS; i++)
        if (b->entradas[i].usado && strcmp(b->entradas[i].clave, clave) == 0) return (int)i;
    return -1;
}

static int ranura_libre(Bucket *b) {
    for (uint32_t i = 0; i < (uint32_t)MAX_ENTRADAS; i++)
        if (!b->entradas[i].usado) return (int)i;
    return -1;
}

static uint64_t asignar_espacio(Bucket *b, uint64_t tamano) {
    if (tamano == 0) return b->super.fin_datos;
    int mejor = -1;
    for (uint32_t i = 0; i < b->super.num_libres; i++) {
        if (b->libres[i].tamano >= tamano) {
            if (mejor < 0 || b->libres[i].tamano < b->libres[mejor].tamano) mejor = (int)i;
        }
    }
    if (mejor >= 0) {
        uint64_t desp = b->libres[mejor].desplazamiento;
        if (b->libres[mejor].tamano == tamano) {
            b->libres[mejor] = b->libres[b->super.num_libres - 1];
            b->super.num_libres--;
        } else {
            b->libres[mejor].desplazamiento += tamano;
            b->libres[mejor].tamano -= tamano;
        }
        return desp;
    }
    uint64_t desp = b->super.fin_datos;
    b->super.fin_datos += tamano;
    return desp;
}

static uint64_t asignar_al_final(Bucket *b, uint64_t tamano) {
    uint64_t desp = b->super.fin_datos;
    b->super.fin_datos += tamano;
    return desp;
}

static int comparar_libres(const void *a, const void *b) {
    const BloqueLibre *fa = (const BloqueLibre *)a;
    const BloqueLibre *fb = (const BloqueLibre *)b;
    if (fa->desplazamiento < fb->desplazamiento) return -1;
    if (fa->desplazamiento > fb->desplazamiento) return 1;
    return 0;
}

static void fusionar(Bucket *b) {
    if (b->super.num_libres == 0) return;
    qsort(b->libres, b->super.num_libres, sizeof(BloqueLibre), comparar_libres);
    uint32_t w = 0;
    for (uint32_t r = 1; r < b->super.num_libres; r++) {
        if (b->libres[w].desplazamiento + b->libres[w].tamano == b->libres[r].desplazamiento) {
            b->libres[w].tamano += b->libres[r].tamano;
        } else {
            w++;
            b->libres[w] = b->libres[r];
        }
    }
    b->super.num_libres = w + 1;
    uint32_t ultimo = b->super.num_libres - 1;
    if (b->libres[ultimo].desplazamiento + b->libres[ultimo].tamano == b->super.fin_datos) {
        b->super.fin_datos = b->libres[ultimo].desplazamiento;
        b->super.num_libres--;
    }
}

static int agregar_libre(Bucket *b, uint64_t desplazamiento, uint64_t tamano) {
    if (tamano == 0) return 0;
    if (b->super.num_libres >= (uint32_t)MAX_LIBRES) return -1;
    b->libres[b->super.num_libres].desplazamiento = desplazamiento;
    b->libres[b->super.num_libres].tamano = tamano;
    b->super.num_libres++;
    fusionar(b);
    return 0;
}

int bucket_guardar(const char *archivo, const char *clave, const void *datos,
                   uint64_t tamano, uint64_t fecha) {
    Bucket b;
    if (cargar(archivo, &b) < 0) return -1;
    int indice = buscar_entrada(&b, clave);
    if (indice >= 0) {
        if (b.entradas[indice].tamano != tamano) {
            uint64_t viejo_desplazamiento = b.entradas[indice].desplazamiento;
            uint64_t viejo_tamano = b.entradas[indice].tamano;
            b.entradas[indice].desplazamiento = asignar_al_final(&b, tamano);
            b.entradas[indice].tamano = tamano;
            agregar_libre(&b, viejo_desplazamiento, viejo_tamano);
        }
        if (tamano > 0 && escribir_en(b.df, datos, tamano, (off_t)b.entradas[indice].desplazamiento) < 0) { cerrar(&b); return -1; }
        b.entradas[indice].fecha = fecha;
        if (volcar(&b) < 0) { cerrar(&b); return -1; }
        cerrar(&b);
        return 0;
    }
    if (strlen(clave) >= MAX_CLAVE) { cerrar(&b); return -1; }
    int ranura = ranura_libre(&b);
    if (ranura < 0) { cerrar(&b); return -1; }
    uint64_t desp = asignar_espacio(&b, tamano);
    if (tamano > 0 && escribir_en(b.df, datos, tamano, (off_t)desp) < 0) { cerrar(&b); return -1; }
    memset(&b.entradas[ranura], 0, sizeof(Entrada));
    strcpy(b.entradas[ranura].clave, clave);
    b.entradas[ranura].desplazamiento = desp;
    b.entradas[ranura].tamano = tamano;
    b.entradas[ranura].fecha = fecha;
    b.entradas[ranura].usado = 1;
    b.super.num_entradas++;
    if (volcar(&b) < 0) { cerrar(&b); return -1; }
    cerrar(&b);
    return 0;
}

int bucket_obtener(const char *archivo, const char *clave, char **salida,
                   uint64_t *tamano_salida, uint64_t *fecha_salida) {
    Bucket b;
    if (cargar(archivo, &b) < 0) return -1;
    int indice = buscar_entrada(&b, clave);
    if (indice < 0) { cerrar(&b); return -2; }
    uint64_t tamano = b.entradas[indice].tamano;
    char *bufer = malloc(tamano ? tamano : 1);
    if (!bufer) { cerrar(&b); return -1; }
    if (tamano > 0 && leer_en(b.df, bufer, tamano, (off_t)b.entradas[indice].desplazamiento) < 0) {
        free(bufer);
        cerrar(&b);
        return -1;
    }
    *salida = bufer;
    *tamano_salida = tamano;
    if (fecha_salida) *fecha_salida = b.entradas[indice].fecha;
    cerrar(&b);
    return 0;
}

int bucket_borrar(const char *archivo, const char *clave) {
    Bucket b;
    if (cargar(archivo, &b) < 0) return -1;
    int indice = buscar_entrada(&b, clave);
    if (indice < 0) { cerrar(&b); return -2; }
    agregar_libre(&b, b.entradas[indice].desplazamiento, b.entradas[indice].tamano);
    b.entradas[indice].usado = 0;
    b.super.num_entradas--;
    if (volcar(&b) < 0) { cerrar(&b); return -1; }
    cerrar(&b);
    return 0;
}

int bucket_borrar_prefijo(const char *archivo, const char *prefijo) {
    Bucket b;
    if (cargar(archivo, &b) < 0) return -1;
    size_t largo = strlen(prefijo);
    int eliminados = 0;
    for (uint32_t i = 0; i < (uint32_t)MAX_ENTRADAS; i++) {
        if (b.entradas[i].usado && strncmp(b.entradas[i].clave, prefijo, largo) == 0) {
            agregar_libre(&b, b.entradas[i].desplazamiento, b.entradas[i].tamano);
            b.entradas[i].usado = 0;
            b.super.num_entradas--;
            eliminados++;
        }
    }
    if (volcar(&b) < 0) { cerrar(&b); return -1; }
    cerrar(&b);
    return eliminados;
}

int bucket_contar(const char *archivo) {
    Bucket b;
    if (cargar(archivo, &b) < 0) return -1;
    int cantidad = (int)b.super.num_entradas;
    cerrar(&b);
    return cantidad;
}

int bucket_listar_humano(const char *archivo, const char *prefijo, char **salida) {
    Bucket b;
    if (cargar(archivo, &b) < 0) return -1;
    size_t largo = strlen(prefijo);
    char **carpetas = malloc(sizeof(char *) * MAX_ENTRADAS);
    int num_carpetas = 0;
    Cadena objetos;
    cadena_iniciar(&objetos);
    for (uint32_t i = 0; i < (uint32_t)MAX_ENTRADAS; i++) {
        if (!b.entradas[i].usado) continue;
        if (strncmp(b.entradas[i].clave, prefijo, largo) != 0) continue;
        const char *resto = b.entradas[i].clave + largo;
        const char *barra = strchr(resto, '/');
        if (barra) {
            size_t lc = (size_t)(barra - resto) + 1;
            int encontrada = 0;
            for (int j = 0; j < num_carpetas; j++) {
                if (strlen(carpetas[j]) == lc && strncmp(carpetas[j], resto, lc) == 0) { encontrada = 1; break; }
            }
            if (!encontrada) {
                char *nombre = malloc(lc + 1);
                memcpy(nombre, resto, lc);
                nombre[lc] = '\0';
                carpetas[num_carpetas++] = nombre;
            }
        } else {
            char linea[512];
            char buf_tiempo[32];
            time_t t = (time_t)b.entradas[i].fecha;
            struct tm *tm_local = localtime(&t);
            strftime(buf_tiempo, sizeof(buf_tiempo), "%Y-%m-%d %H:%M:%S", tm_local);
            snprintf(linea, sizeof(linea), "%s %10llu %s\n",
                     buf_tiempo, (unsigned long long)b.entradas[i].tamano, resto);
            cadena_agregar(&objetos, linea);
        }
    }
    Cadena resultado;
    cadena_iniciar(&resultado);
    for (int j = 0; j < num_carpetas; j++) {
        char linea[512];
        snprintf(linea, sizeof(linea), "                           PRE %s\n", carpetas[j]);
        cadena_agregar(&resultado, linea);
        free(carpetas[j]);
    }
    free(carpetas);
    cadena_agregar(&resultado, objetos.datos);
    free(objetos.datos);
    *salida = resultado.datos;
    cerrar(&b);
    return 0;
}

int bucket_listar_maquina(const char *archivo, const char *prefijo, char **salida) {
    Bucket b;
    if (cargar(archivo, &b) < 0) return -1;
    size_t largo = strlen(prefijo);
    Cadena resultado;
    cadena_iniciar(&resultado);
    for (uint32_t i = 0; i < (uint32_t)MAX_ENTRADAS; i++) {
        if (!b.entradas[i].usado) continue;
        if (largo && strncmp(b.entradas[i].clave, prefijo, largo) != 0) continue;
        char linea[512];
        snprintf(linea, sizeof(linea), "%llu\t%llu\t%s\n",
                 (unsigned long long)b.entradas[i].tamano,
                 (unsigned long long)b.entradas[i].fecha,
                 b.entradas[i].clave);
        cadena_agregar(&resultado, linea);
    }
    *salida = resultado.datos;
    cerrar(&b);
    return 0;
}

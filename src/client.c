#include "common.h"
#include "netutil.h"
#include "protocol.h"
#include "pathutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <utime.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>

typedef struct {
    char **elementos;
    int cantidad;
    int capacidad;
} ListaCadenas;

typedef struct {
    char **claves;
    uint64_t *tamanos;
    uint64_t *fechas;
    int cantidad;
    int capacidad;
} Listado;

static const char *host_servidor(void) {
    const char *h = getenv("AWS_S3_HOST");
    return h ? h : "127.0.0.1";
}

static int puerto_servidor(void) {
    const char *p = getenv("AWS_S3_PORT");
    return p ? atoi(p) : PUERTO_DEFECTO;
}

static void lc_iniciar(ListaCadenas *l) {
    l->cantidad = 0;
    l->capacidad = 16;
    l->elementos = malloc(sizeof(char *) * l->capacidad);
}

static void lc_agregar(ListaCadenas *l, const char *valor) {
    if (l->cantidad == l->capacidad) {
        l->capacidad *= 2;
        l->elementos = realloc(l->elementos, sizeof(char *) * l->capacidad);
    }
    l->elementos[l->cantidad++] = strdup(valor);
}

static void lc_liberar(ListaCadenas *l) {
    for (int i = 0; i < l->cantidad; i++) free(l->elementos[i]);
    free(l->elementos);
}

static int lc_contiene(ListaCadenas *l, const char *valor) {
    for (int i = 0; i < l->cantidad; i++)
        if (strcmp(l->elementos[i], valor) == 0) return 1;
    return 0;
}

static void lst_iniciar(Listado *l) {
    l->cantidad = 0;
    l->capacidad = 16;
    l->claves = malloc(sizeof(char *) * l->capacidad);
    l->tamanos = malloc(sizeof(uint64_t) * l->capacidad);
    l->fechas = malloc(sizeof(uint64_t) * l->capacidad);
}

static void lst_agregar(Listado *l, uint64_t tamano, uint64_t fecha, const char *clave) {
    if (l->cantidad == l->capacidad) {
        l->capacidad *= 2;
        l->claves = realloc(l->claves, sizeof(char *) * l->capacidad);
        l->tamanos = realloc(l->tamanos, sizeof(uint64_t) * l->capacidad);
        l->fechas = realloc(l->fechas, sizeof(uint64_t) * l->capacidad);
    }
    l->claves[l->cantidad] = strdup(clave);
    l->tamanos[l->cantidad] = tamano;
    l->fechas[l->cantidad] = fecha;
    l->cantidad++;
}

static void lst_liberar(Listado *l) {
    for (int i = 0; i < l->cantidad; i++) free(l->claves[i]);
    free(l->claves);
    free(l->tamanos);
    free(l->fechas);
}

static int lst_buscar(Listado *l, const char *clave) {
    for (int i = 0; i < l->cantidad; i++)
        if (strcmp(l->claves[i], clave) == 0) return i;
    return -1;
}

static int hacer_peticion(const char *metodo, const char *ruta, const char *extra,
                          const void *cuerpo, long longitud_cuerpo, int *codigo_salida,
                          char **cuerpo_salida, long *longitud_salida, uint64_t *fecha_salida) {
    int df = tcp_conectar(host_servidor(), puerto_servidor());
    if (df < 0) {
        fprintf(stderr, "no se pudo conectar al servidor %s:%d\n", host_servidor(), puerto_servidor());
        return -1;
    }
    if (http_enviar_peticion(df, metodo, ruta, extra, cuerpo, longitud_cuerpo) < 0) {
        close(df);
        return -1;
    }
    RespuestaHttp respuesta;
    if (http_leer_respuesta(df, &respuesta) < 0) {
        close(df);
        return -1;
    }
    char *recibido = NULL;
    if (respuesta.longitud_contenido > 0) {
        recibido = malloc((size_t)respuesta.longitud_contenido + 1);
        if (recibir_todo(df, recibido, (size_t)respuesta.longitud_contenido) < 0) {
            free(recibido);
            close(df);
            return -1;
        }
        recibido[respuesta.longitud_contenido] = '\0';
    }
    close(df);
    if (codigo_salida) *codigo_salida = respuesta.codigo;
    if (longitud_salida) *longitud_salida = respuesta.longitud_contenido;
    if (fecha_salida) *fecha_salida = respuesta.fecha;
    if (cuerpo_salida) *cuerpo_salida = recibido;
    else free(recibido);
    return 0;
}

static int leer_archivo_local(const char *ruta, char **bufer, long *longitud) {
    int df = open(ruta, O_RDONLY);
    if (df < 0) return -1;
    struct stat st;
    if (fstat(df, &st) != 0) {
        close(df);
        return -1;
    }
    long n = (long)st.st_size;
    char *b = malloc(n ? n : 1);
    long leidos = 0;
    while (leidos < n) {
        ssize_t r = read(df, b + leidos, n - leidos);
        if (r <= 0) {
            free(b);
            close(df);
            return -1;
        }
        leidos += r;
    }
    close(df);
    *bufer = b;
    *longitud = n;
    return 0;
}

static void crear_directorios(const char *ruta) {
    char temp[BUF_RUTA];
    strncpy(temp, ruta, sizeof(temp) - 1);
    temp[sizeof(temp) - 1] = '\0';
    for (char *p = temp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(temp, 0755);
            *p = '/';
        }
    }
}

static int escribir_archivo_local(const char *ruta, const char *bufer, long longitud) {
    crear_directorios(ruta);
    int df = open(ruta, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (df < 0) return -1;
    long escritos = 0;
    while (escritos < longitud) {
        ssize_t w = write(df, bufer + escritos, longitud - escritos);
        if (w <= 0) {
            close(df);
            return -1;
        }
        escritos += w;
    }
    close(df);
    return 0;
}

static int es_directorio(const char *ruta) {
    struct stat st;
    if (stat(ruta, &st) != 0) return 0;
    return S_ISDIR(st.st_mode);
}

static int existe_ruta(const char *ruta) {
    struct stat st;
    return stat(ruta, &st) == 0;
}

static uint64_t fecha_archivo(const char *ruta) {
    struct stat st;
    if (stat(ruta, &st) != 0) return 0;
    return (uint64_t)st.st_mtime;
}

static uint64_t tamano_archivo(const char *ruta) {
    struct stat st;
    if (stat(ruta, &st) != 0) return 0;
    return (uint64_t)st.st_size;
}

static void fijar_fecha(const char *ruta, uint64_t fecha) {
    struct utimbuf t;
    t.actime = (time_t)fecha;
    t.modtime = (time_t)fecha;
    utime(ruta, &t);
}

static void borrar_local(const char *ruta) {
    struct stat st;
    if (stat(ruta, &st) != 0) return;
    if (S_ISDIR(st.st_mode)) {
        DIR *dir = opendir(ruta);
        if (dir) {
            struct dirent *entrada;
            while ((entrada = readdir(dir))) {
                if (strcmp(entrada->d_name, ".") == 0 || strcmp(entrada->d_name, "..") == 0) continue;
                char hijo[BUF_RUTA];
                snprintf(hijo, sizeof(hijo), "%s/%s", ruta, entrada->d_name);
                borrar_local(hijo);
            }
            closedir(dir);
        }
        rmdir(ruta);
    } else {
        unlink(ruta);
    }
}

static void recorrer(const char *base, const char *rel, ListaCadenas *salida) {
    char ruta_dir[BUF_RUTA];
    if (rel[0]) snprintf(ruta_dir, sizeof(ruta_dir), "%s/%s", base, rel);
    else snprintf(ruta_dir, sizeof(ruta_dir), "%s", base);
    DIR *dir = opendir(ruta_dir);
    if (!dir) return;
    struct dirent *entrada;
    while ((entrada = readdir(dir))) {
        if (strcmp(entrada->d_name, ".") == 0 || strcmp(entrada->d_name, "..") == 0) continue;
        char rel_hijo[BUF_RUTA];
        if (rel[0]) snprintf(rel_hijo, sizeof(rel_hijo), "%s/%s", rel, entrada->d_name);
        else snprintf(rel_hijo, sizeof(rel_hijo), "%s", entrada->d_name);
        char ruta_hijo[BUF_URL];
        snprintf(ruta_hijo, sizeof(ruta_hijo), "%s/%s", base, rel_hijo);
        struct stat st;
        if (stat(ruta_hijo, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) recorrer(base, rel_hijo, salida);
        else if (S_ISREG(st.st_mode)) lc_agregar(salida, rel_hijo);
    }
    closedir(dir);
}

static void normalizar_prefijo(const char *entrada, char *salida) {
    if (entrada[0] == '\0') {
        salida[0] = '\0';
        return;
    }
    if (termina_en_barra(entrada)) snprintf(salida, BUF_RUTA, "%s", entrada);
    else snprintf(salida, BUF_RUTA, "%s/", entrada);
}

static void quitar_barra(const char *entrada, char *salida) {
    snprintf(salida, BUF_RUTA, "%s", entrada);
    size_t n = strlen(salida);
    while (n > 1 && salida[n - 1] == '/') {
        salida[n - 1] = '\0';
        n--;
    }
}

static void parsear_listado(const char *texto, Listado *l) {
    lst_iniciar(l);
    const char *p = texto;
    while (p && *p) {
        const char *fin = strchr(p, '\n');
        size_t largo = fin ? (size_t)(fin - p) : strlen(p);
        char linea[BUF_RUTA];
        if (largo >= sizeof(linea)) largo = sizeof(linea) - 1;
        memcpy(linea, p, largo);
        linea[largo] = '\0';
        if (largo > 0) {
            unsigned long long tamano = 0;
            unsigned long long fecha = 0;
            char clave[BUF_RUTA];
            clave[0] = '\0';
            if (sscanf(linea, "%llu\t%llu\t%2047[^\n]", &tamano, &fecha, clave) >= 3)
                lst_agregar(l, (uint64_t)tamano, (uint64_t)fecha, clave);
        }
        if (!fin) break;
        p = fin + 1;
    }
}

static int obtener_listado(const char *bucket, const char *prefijo, Listado *salida) {
    char ruta[BUF_URL];
    snprintf(ruta, sizeof(ruta), "/%s/?prefix=%s&recursive=true", bucket, prefijo);
    int codigo = 0;
    char *cuerpo = NULL;
    long longitud = 0;
    if (hacer_peticion("GET", ruta, NULL, NULL, 0, &codigo, &cuerpo, &longitud, NULL) < 0) return -1;
    if (codigo != 200) {
        free(cuerpo);
        return -1;
    }
    parsear_listado(cuerpo ? cuerpo : "", salida);
    free(cuerpo);
    return 0;
}

static int subir_archivo(const char *local, const char *bucket, const char *clave) {
    char *bufer = NULL;
    long longitud = 0;
    if (leer_archivo_local(local, &bufer, &longitud) < 0) {
        fprintf(stderr, "no se pudo leer %s\n", local);
        return -1;
    }
    char clave_final[BUF_RUTA];
    if (clave[0] == '\0' || termina_en_barra(clave))
        snprintf(clave_final, sizeof(clave_final), "%s%s", clave, nombre_base(local));
    else
        snprintf(clave_final, sizeof(clave_final), "%s", clave);
    char ruta[BUF_URL];
    snprintf(ruta, sizeof(ruta), "/%s/%s", bucket, clave_final);
    char extra[64];
    snprintf(extra, sizeof(extra), "X-Mtime: %llu", (unsigned long long)fecha_archivo(local));
    int codigo = 0;
    int res = hacer_peticion("PUT", ruta, extra, bufer, longitud, &codigo, NULL, NULL, NULL);
    free(bufer);
    if (res < 0 || codigo >= 400) {
        fprintf(stderr, "error subiendo %s\n", local);
        return -1;
    }
    printf("subida: %s a s3://%s/%s\n", local, bucket, clave_final);
    return 0;
}

static int subir_directorio(const char *local, const char *bucket, const char *prefijo_clave) {
    ListaCadenas archivos;
    lc_iniciar(&archivos);
    recorrer(local, "", &archivos);
    char prefijo[BUF_RUTA];
    normalizar_prefijo(prefijo_clave, prefijo);
    int res = 0;
    for (int i = 0; i < archivos.cantidad; i++) {
        char ruta_local[BUF_URL];
        char clave[BUF_URL];
        snprintf(ruta_local, sizeof(ruta_local), "%s/%s", local, archivos.elementos[i]);
        snprintf(clave, sizeof(clave), "%s%s", prefijo, archivos.elementos[i]);
        if (subir_archivo(ruta_local, bucket, clave) < 0) res = -1;
    }
    lc_liberar(&archivos);
    return res;
}

static int descargar_a(const char *bucket, const char *clave, const char *ruta_local) {
    char ruta[BUF_URL];
    snprintf(ruta, sizeof(ruta), "/%s/%s", bucket, clave);
    int codigo = 0;
    char *cuerpo = NULL;
    long longitud = 0;
    uint64_t fecha = 0;
    if (hacer_peticion("GET", ruta, NULL, NULL, 0, &codigo, &cuerpo, &longitud, &fecha) < 0) return -1;
    if (codigo != 200) {
        fprintf(stderr, "error descargando s3://%s/%s\n", bucket, clave);
        free(cuerpo);
        return -1;
    }
    int esc = escribir_archivo_local(ruta_local, cuerpo ? cuerpo : "", longitud);
    free(cuerpo);
    if (esc < 0) {
        fprintf(stderr, "no se pudo escribir %s\n", ruta_local);
        return -1;
    }
    if (fecha) fijar_fecha(ruta_local, fecha);
    printf("descarga: s3://%s/%s a %s\n", bucket, clave, ruta_local);
    return 0;
}

static int descargar_prefijo(const char *bucket, const char *prefijo_clave, const char *destino_local) {
    char prefijo[BUF_RUTA];
    normalizar_prefijo(prefijo_clave, prefijo);
    Listado l;
    if (obtener_listado(bucket, prefijo, &l) < 0) return -1;
    size_t largo_prefijo = strlen(prefijo);
    char base[BUF_RUTA];
    quitar_barra(destino_local, base);
    int res = 0;
    for (int i = 0; i < l.cantidad; i++) {
        const char *rel = l.claves[i] + largo_prefijo;
        char ruta_local[BUF_URL];
        snprintf(ruta_local, sizeof(ruta_local), "%s/%s", base, rel);
        if (descargar_a(bucket, l.claves[i], ruta_local) < 0) res = -1;
    }
    lst_liberar(&l);
    return res;
}

static int copiar_objeto(const char *bo, const char *co, const char *bd, const char *cd) {
    char extra[BUF_RUTA];
    char ruta[BUF_URL];
    snprintf(extra, sizeof(extra), "X-Copy-Source: /%s/%s", bo, co);
    snprintf(ruta, sizeof(ruta), "/%s/%s", bd, cd);
    int codigo = 0;
    if (hacer_peticion("PUT", ruta, extra, NULL, 0, &codigo, NULL, NULL, NULL) < 0) return -1;
    if (codigo >= 400) {
        fprintf(stderr, "error copiando s3://%s/%s\n", bo, co);
        return -1;
    }
    printf("copia: s3://%s/%s a s3://%s/%s\n", bo, co, bd, cd);
    return 0;
}

static int copiar_prefijo(const char *bo, const char *cpo, const char *bd, const char *cpd) {
    char prefijo_o[BUF_RUTA];
    char prefijo_d[BUF_RUTA];
    normalizar_prefijo(cpo, prefijo_o);
    normalizar_prefijo(cpd, prefijo_d);
    Listado l;
    if (obtener_listado(bo, prefijo_o, &l) < 0) return -1;
    size_t largo_prefijo = strlen(prefijo_o);
    int res = 0;
    for (int i = 0; i < l.cantidad; i++) {
        const char *rel = l.claves[i] + largo_prefijo;
        char clave_destino[BUF_URL];
        snprintf(clave_destino, sizeof(clave_destino), "%s%s", prefijo_d, rel);
        if (copiar_objeto(bo, l.claves[i], bd, clave_destino) < 0) res = -1;
    }
    lst_liberar(&l);
    return res;
}

static int borrar_objeto(const char *bucket, const char *clave) {
    char ruta[BUF_URL];
    snprintf(ruta, sizeof(ruta), "/%s/%s", bucket, clave);
    int codigo = 0;
    char *cuerpo = NULL;
    if (hacer_peticion("DELETE", ruta, NULL, NULL, 0, &codigo, &cuerpo, NULL, NULL) < 0) return -1;
    if (codigo >= 400) {
        fprintf(stderr, "%s\n", cuerpo ? cuerpo : "error eliminando");
        free(cuerpo);
        return -1;
    }
    free(cuerpo);
    printf("eliminado: s3://%s/%s\n", bucket, clave);
    return 0;
}

static int borrar_prefijo(const char *bucket, const char *clave) {
    char ruta[BUF_URL];
    snprintf(ruta, sizeof(ruta), "/%s/%s?recursive=true", bucket, clave);
    int codigo = 0;
    if (hacer_peticion("DELETE", ruta, NULL, NULL, 0, &codigo, NULL, NULL, NULL) < 0) return -1;
    if (codigo >= 400) {
        fprintf(stderr, "error eliminando s3://%s/%s\n", bucket, clave);
        return -1;
    }
    printf("eliminado: s3://%s/%s (recursivo)\n", bucket, clave);
    return 0;
}

static int tiene_opcion(int argc, char **argv, const char *opcion) {
    for (int i = 2; i < argc; i++)
        if (strcmp(argv[i], opcion) == 0) return 1;
    return 0;
}

static const char *posicional_n(int argc, char **argv, int inicio, int n) {
    int c = 0;
    for (int i = inicio; i < argc; i++) {
        if (strncmp(argv[i], "--", 2) == 0) continue;
        if (c == n) return argv[i];
        c++;
    }
    return NULL;
}

static int comando_ls(int argc, char **argv) {
    const char *objetivo = posicional_n(argc, argv, 2, 0);
    char ruta[BUF_URL];
    if (!objetivo) {
        snprintf(ruta, sizeof(ruta), "/");
    } else {
        char bucket[256];
        char clave[BUF_RUTA];
        if (parsear_uri_s3(objetivo, bucket, clave) < 0) {
            fprintf(stderr, "ruta s3 invalida: %s\n", objetivo);
            return 1;
        }
        snprintf(ruta, sizeof(ruta), "/%s/?prefix=%s", bucket, clave);
    }
    int codigo = 0;
    char *cuerpo = NULL;
    long longitud = 0;
    if (hacer_peticion("GET", ruta, NULL, NULL, 0, &codigo, &cuerpo, &longitud, NULL) < 0) return 1;
    if (codigo != 200) {
        if (cuerpo) fprintf(stderr, "%s\n", cuerpo);
        free(cuerpo);
        return 1;
    }
    if (cuerpo) {
        fputs(cuerpo, stdout);
        free(cuerpo);
    }
    return 0;
}

static int comando_mb(int argc, char **argv) {
    const char *objetivo = posicional_n(argc, argv, 2, 0);
    char bucket[256];
    char clave[BUF_RUTA];
    if (!objetivo || parsear_uri_s3(objetivo, bucket, clave) < 0 || bucket[0] == '\0') {
        fprintf(stderr, "uso: aws-s3 mb s3://bucket\n");
        return 1;
    }
    char ruta[BUF_URL];
    snprintf(ruta, sizeof(ruta), "/%s", bucket);
    int codigo = 0;
    char *cuerpo = NULL;
    if (hacer_peticion("PUT", ruta, NULL, NULL, 0, &codigo, &cuerpo, NULL, NULL) < 0) return 1;
    if (codigo == 201) {
        printf("bucket creado: %s\n", bucket);
        free(cuerpo);
        return 0;
    }
    fprintf(stderr, "%s\n", cuerpo ? cuerpo : "error creando bucket");
    free(cuerpo);
    return 1;
}

static int comando_rb(int argc, char **argv) {
    const char *objetivo = posicional_n(argc, argv, 2, 0);
    int forzar = tiene_opcion(argc, argv, "--force");
    char bucket[256];
    char clave[BUF_RUTA];
    if (!objetivo || parsear_uri_s3(objetivo, bucket, clave) < 0 || bucket[0] == '\0') {
        fprintf(stderr, "uso: aws-s3 rb s3://bucket [--force]\n");
        return 1;
    }
    char ruta[BUF_URL];
    if (forzar) snprintf(ruta, sizeof(ruta), "/%s?force=true", bucket);
    else snprintf(ruta, sizeof(ruta), "/%s", bucket);
    int codigo = 0;
    char *cuerpo = NULL;
    if (hacer_peticion("DELETE", ruta, NULL, NULL, 0, &codigo, &cuerpo, NULL, NULL) < 0) return 1;
    if (codigo == 204) {
        printf("bucket eliminado: %s\n", bucket);
        free(cuerpo);
        return 0;
    }
    fprintf(stderr, "%s\n", cuerpo ? cuerpo : "error eliminando bucket");
    free(cuerpo);
    return 1;
}

static int comando_rm(int argc, char **argv) {
    const char *objetivo = posicional_n(argc, argv, 2, 0);
    int recursivo = tiene_opcion(argc, argv, "--recursive");
    char bucket[256];
    char clave[BUF_RUTA];
    if (!objetivo || parsear_uri_s3(objetivo, bucket, clave) < 0) {
        fprintf(stderr, "uso: aws-s3 rm s3://bucket/clave [--recursive]\n");
        return 1;
    }
    if (recursivo) return borrar_prefijo(bucket, clave) < 0 ? 1 : 0;
    return borrar_objeto(bucket, clave) < 0 ? 1 : 0;
}

static int comando_cp(int argc, char **argv) {
    const char *origen = posicional_n(argc, argv, 2, 0);
    const char *destino = posicional_n(argc, argv, 2, 1);
    int recursivo = tiene_opcion(argc, argv, "--recursive");
    if (!origen || !destino) {
        fprintf(stderr, "uso: aws-s3 cp ORIGEN DESTINO [--recursive]\n");
        return 1;
    }
    int origen_s3 = es_uri_s3(origen);
    int destino_s3 = es_uri_s3(destino);
    if (!origen_s3 && destino_s3) {
        char bucket[256];
        char clave[BUF_RUTA];
        parsear_uri_s3(destino, bucket, clave);
        if (es_directorio(origen)) {
            if (!recursivo) {
                fprintf(stderr, "cp: se requiere --recursive para copiar directorios\n");
                return 1;
            }
            return subir_directorio(origen, bucket, clave) < 0 ? 1 : 0;
        }
        return subir_archivo(origen, bucket, clave) < 0 ? 1 : 0;
    }
    if (origen_s3 && !destino_s3) {
        char bucket[256];
        char clave[BUF_RUTA];
        parsear_uri_s3(origen, bucket, clave);
        if (recursivo) return descargar_prefijo(bucket, clave, destino) < 0 ? 1 : 0;
        char ruta_local[BUF_URL];
        if (es_directorio(destino) || termina_en_barra(destino))
            snprintf(ruta_local, sizeof(ruta_local), "%s/%s", destino, nombre_base(clave));
        else
            snprintf(ruta_local, sizeof(ruta_local), "%s", destino);
        return descargar_a(bucket, clave, ruta_local) < 0 ? 1 : 0;
    }
    if (origen_s3 && destino_s3) {
        char bo[256];
        char co[BUF_RUTA];
        char bd[256];
        char cd[BUF_RUTA];
        parsear_uri_s3(origen, bo, co);
        parsear_uri_s3(destino, bd, cd);
        if (recursivo) return copiar_prefijo(bo, co, bd, cd) < 0 ? 1 : 0;
        char clave_final[BUF_RUTA];
        if (cd[0] == '\0' || termina_en_barra(cd))
            snprintf(clave_final, sizeof(clave_final), "%s%s", cd, nombre_base(co));
        else
            snprintf(clave_final, sizeof(clave_final), "%s", cd);
        return copiar_objeto(bo, co, bd, clave_final) < 0 ? 1 : 0;
    }
    fprintf(stderr, "cp: se requiere al menos una ruta s3://\n");
    return 1;
}

static int comando_mv(int argc, char **argv) {
    const char *origen = posicional_n(argc, argv, 2, 0);
    const char *destino = posicional_n(argc, argv, 2, 1);
    int recursivo = tiene_opcion(argc, argv, "--recursive");
    if (!origen || !destino) {
        fprintf(stderr, "uso: aws-s3 mv ORIGEN DESTINO [--recursive]\n");
        return 1;
    }
    int origen_s3 = es_uri_s3(origen);
    int destino_s3 = es_uri_s3(destino);
    if (!origen_s3 && destino_s3) {
        char bucket[256];
        char clave[BUF_RUTA];
        parsear_uri_s3(destino, bucket, clave);
        int res;
        if (es_directorio(origen)) {
            if (!recursivo) {
                fprintf(stderr, "mv: se requiere --recursive para mover directorios\n");
                return 1;
            }
            res = subir_directorio(origen, bucket, clave);
        } else {
            res = subir_archivo(origen, bucket, clave);
        }
        if (res == 0) borrar_local(origen);
        return res < 0 ? 1 : 0;
    }
    if (origen_s3 && !destino_s3) {
        char bucket[256];
        char clave[BUF_RUTA];
        parsear_uri_s3(origen, bucket, clave);
        int res;
        if (recursivo) {
            res = descargar_prefijo(bucket, clave, destino);
            if (res == 0) borrar_prefijo(bucket, clave);
        } else {
            char ruta_local[BUF_URL];
            if (es_directorio(destino) || termina_en_barra(destino))
                snprintf(ruta_local, sizeof(ruta_local), "%s/%s", destino, nombre_base(clave));
            else
                snprintf(ruta_local, sizeof(ruta_local), "%s", destino);
            res = descargar_a(bucket, clave, ruta_local);
            if (res == 0) borrar_objeto(bucket, clave);
        }
        return res < 0 ? 1 : 0;
    }
    if (origen_s3 && destino_s3) {
        char bo[256];
        char co[BUF_RUTA];
        char bd[256];
        char cd[BUF_RUTA];
        parsear_uri_s3(origen, bo, co);
        parsear_uri_s3(destino, bd, cd);
        int res;
        if (recursivo) {
            res = copiar_prefijo(bo, co, bd, cd);
            if (res == 0) borrar_prefijo(bo, co);
        } else {
            char clave_final[BUF_RUTA];
            if (cd[0] == '\0' || termina_en_barra(cd))
                snprintf(clave_final, sizeof(clave_final), "%s%s", cd, nombre_base(co));
            else
                snprintf(clave_final, sizeof(clave_final), "%s", cd);
            res = copiar_objeto(bo, co, bd, clave_final);
            if (res == 0) borrar_objeto(bo, co);
        }
        return res < 0 ? 1 : 0;
    }
    fprintf(stderr, "mv: se requiere al menos una ruta s3://\n");
    return 1;
}

static int sincronizar_local_a_s3(const char *dir_local, const char *bucket,
                                  const char *prefijo_clave, int borrar) {
    ListaCadenas archivos;
    lc_iniciar(&archivos);
    recorrer(dir_local, "", &archivos);
    char prefijo[BUF_RUTA];
    normalizar_prefijo(prefijo_clave, prefijo);
    Listado remoto;
    if (obtener_listado(bucket, prefijo, &remoto) < 0) {
        lc_liberar(&archivos);
        return 1;
    }
    for (int i = 0; i < archivos.cantidad; i++) {
        char ruta_local[BUF_URL];
        char clave[BUF_URL];
        snprintf(ruta_local, sizeof(ruta_local), "%s/%s", dir_local, archivos.elementos[i]);
        snprintf(clave, sizeof(clave), "%s%s", prefijo, archivos.elementos[i]);
        uint64_t tam_local = tamano_archivo(ruta_local);
        uint64_t fecha_local = fecha_archivo(ruta_local);
        int indice = lst_buscar(&remoto, clave);
        if (indice < 0 || remoto.tamanos[indice] != tam_local || fecha_local > remoto.fechas[indice])
            subir_archivo(ruta_local, bucket, clave);
    }
    if (borrar) {
        size_t largo_prefijo = strlen(prefijo);
        for (int i = 0; i < remoto.cantidad; i++) {
            const char *rel = remoto.claves[i] + largo_prefijo;
            if (!lc_contiene(&archivos, rel)) borrar_objeto(bucket, remoto.claves[i]);
        }
    }
    lst_liberar(&remoto);
    lc_liberar(&archivos);
    return 0;
}

static int sincronizar_s3_a_local(const char *bucket, const char *prefijo_clave,
                                  const char *dir_local, int borrar) {
    char prefijo[BUF_RUTA];
    normalizar_prefijo(prefijo_clave, prefijo);
    Listado remoto;
    if (obtener_listado(bucket, prefijo, &remoto) < 0) return 1;
    size_t largo_prefijo = strlen(prefijo);
    char base[BUF_RUTA];
    quitar_barra(dir_local, base);
    for (int i = 0; i < remoto.cantidad; i++) {
        const char *rel = remoto.claves[i] + largo_prefijo;
        char ruta_local[BUF_URL];
        snprintf(ruta_local, sizeof(ruta_local), "%s/%s", base, rel);
        uint64_t tam_local = existe_ruta(ruta_local) ? tamano_archivo(ruta_local) : 0;
        uint64_t fecha_local = existe_ruta(ruta_local) ? fecha_archivo(ruta_local) : 0;
        if (!existe_ruta(ruta_local) || tam_local != remoto.tamanos[i] || remoto.fechas[i] > fecha_local)
            descargar_a(bucket, remoto.claves[i], ruta_local);
    }
    if (borrar) {
        ListaCadenas archivos;
        lc_iniciar(&archivos);
        recorrer(base, "", &archivos);
        for (int i = 0; i < archivos.cantidad; i++) {
            char clave[BUF_URL];
            snprintf(clave, sizeof(clave), "%s%s", prefijo, archivos.elementos[i]);
            if (lst_buscar(&remoto, clave) < 0) {
                char ruta_local[BUF_URL];
                snprintf(ruta_local, sizeof(ruta_local), "%s/%s", base, archivos.elementos[i]);
                unlink(ruta_local);
                printf("eliminado: %s\n", ruta_local);
            }
        }
        lc_liberar(&archivos);
    }
    lst_liberar(&remoto);
    return 0;
}

static int comando_sync(int argc, char **argv) {
    const char *origen = posicional_n(argc, argv, 2, 0);
    const char *destino = posicional_n(argc, argv, 2, 1);
    int borrar = tiene_opcion(argc, argv, "--delete");
    if (!origen || !destino) {
        fprintf(stderr, "uso: aws-s3 sync ORIGEN DESTINO [--delete]\n");
        return 1;
    }
    int origen_s3 = es_uri_s3(origen);
    int destino_s3 = es_uri_s3(destino);
    if (!origen_s3 && destino_s3) {
        char bucket[256];
        char clave[BUF_RUTA];
        parsear_uri_s3(destino, bucket, clave);
        return sincronizar_local_a_s3(origen, bucket, clave, borrar);
    }
    if (origen_s3 && !destino_s3) {
        char bucket[256];
        char clave[BUF_RUTA];
        parsear_uri_s3(origen, bucket, clave);
        return sincronizar_s3_a_local(bucket, clave, destino, borrar);
    }
    fprintf(stderr, "sync: se requiere una ruta local y una ruta s3://\n");
    return 1;
}

static void uso(void) {
    fprintf(stderr, "uso: aws-s3 <comando> [argumentos]\n");
    fprintf(stderr, "comandos: ls, mb, cp, mv, rm, sync, rb\n");
}

int main(int argc, char **argv) {
    if (argc < 2) {
        uso();
        return 1;
    }
    const char *comando = argv[1];
    if (strcmp(comando, "ls") == 0) return comando_ls(argc, argv);
    if (strcmp(comando, "mb") == 0) return comando_mb(argc, argv);
    if (strcmp(comando, "rb") == 0) return comando_rb(argc, argv);
    if (strcmp(comando, "rm") == 0) return comando_rm(argc, argv);
    if (strcmp(comando, "cp") == 0) return comando_cp(argc, argv);
    if (strcmp(comando, "mv") == 0) return comando_mv(argc, argv);
    if (strcmp(comando, "sync") == 0) return comando_sync(argc, argv);
    fprintf(stderr, "comando no reconocido: %s\n", comando);
    uso();
    return 1;
}

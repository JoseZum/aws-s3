#include "common.h"
#include "netutil.h"
#include "protocol.h"
#include "bucket.h"
#include "pathutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <signal.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/socket.h>

static void ruta_bucket(const char *almacen, const char *bucket, char *salida) {
    snprintf(salida, BUF_RUTA, "%s/%s%s", almacen, bucket, EXT_BUCKET);
}

static void enviar_texto(int df, int codigo, const char *mensaje) {
    http_enviar_respuesta(df, codigo, mensaje, (long)strlen(mensaje), NULL);
}

static char *listar_buckets(const char *almacen) {
    char *bufer = malloc(65536);
    size_t usados = 0;
    bufer[0] = '\0';
    DIR *dir = opendir(almacen);
    if (dir) {
        struct dirent *entrada;
        size_t le = strlen(EXT_BUCKET);
        while ((entrada = readdir(dir))) {
            const char *nombre = entrada->d_name;
            size_t ln = strlen(nombre);
            if (ln > le && strcmp(nombre + ln - le, EXT_BUCKET) == 0) {
                size_t largo_nombre = ln - le;
                if (usados + largo_nombre + 2 < 65536) {
                    memcpy(bufer + usados, nombre, largo_nombre);
                    usados += largo_nombre;
                    bufer[usados++] = '\n';
                    bufer[usados] = '\0';
                }
            }
        }
        closedir(dir);
    }
    return bufer;
}

static void atender_get(int df, PeticionHttp *peticion, const char *almacen,
                        const char *bucket, const char *clave) {
    char ruta_b[BUF_RUTA];
    if (bucket[0] == '\0') {
        char *texto = listar_buckets(almacen);
        enviar_texto(df, 200, texto);
        free(texto);
        return;
    }
    ruta_bucket(almacen, bucket, ruta_b);
    if (!bucket_existe(ruta_b)) {
        enviar_texto(df, 404, "el bucket no existe");
        return;
    }
    if (clave[0] == '\0') {
        char prefijo[BUF_RUTA] = "";
        char recursivo[8] = "";
        char *texto = NULL;
        obtener_parametro(peticion->ruta, "prefix", prefijo, sizeof(prefijo));
        if (obtener_parametro(peticion->ruta, "recursive", recursivo, sizeof(recursivo)) && strcmp(recursivo, "true") == 0)
            bucket_listar_maquina(ruta_b, prefijo, &texto);
        else
            bucket_listar_humano(ruta_b, prefijo, &texto);
        enviar_texto(df, 200, texto);
        free(texto);
        return;
    }
    char *datos = NULL;
    uint64_t tamano = 0;
    uint64_t fecha = 0;
    int res = bucket_obtener(ruta_b, clave, &datos, &tamano, &fecha);
    if (res == 0) {
        char extra[64];
        snprintf(extra, sizeof(extra), "X-Mtime: %llu", (unsigned long long)fecha);
        http_enviar_respuesta(df, 200, datos, (long)tamano, extra);
        free(datos);
    } else if (res == -2) {
        enviar_texto(df, 404, "el objeto no existe");
    } else {
        enviar_texto(df, 500, "error interno");
    }
}

static void atender_put(int df, PeticionHttp *peticion, const char *almacen,
                        const char *bucket, const char *clave, const char *cuerpo) {
    char ruta_b[BUF_RUTA];
    ruta_bucket(almacen, bucket, ruta_b);
    if (clave[0] == '\0') {
        int res = bucket_crear(ruta_b);
        if (res == 0) enviar_texto(df, 201, "bucket creado");
        else if (res == -3) enviar_texto(df, 409, "el bucket ya existe");
        else enviar_texto(df, 500, "no se pudo crear el bucket");
        return;
    }
    if (!bucket_existe(ruta_b)) {
        enviar_texto(df, 404, "el bucket no existe");
        return;
    }
    if (peticion->origen_copia[0]) {
        char bucket_o[256];
        char clave_o[BUF_RUTA];
        char ruta_o[BUF_RUTA];
        ruta_a_bucket_clave(peticion->origen_copia, bucket_o, clave_o);
        ruta_bucket(almacen, bucket_o, ruta_o);
        char *datos = NULL;
        uint64_t tamano = 0;
        uint64_t fecha = 0;
        int res = bucket_obtener(ruta_o, clave_o, &datos, &tamano, &fecha);
        if (res != 0) {
            enviar_texto(df, 404, "el objeto origen no existe");
            return;
        }
        int esc = bucket_guardar(ruta_b, clave, datos, tamano, fecha ? fecha : (uint64_t)time(NULL));
        free(datos);
        if (esc == 0) enviar_texto(df, 200, "objeto copiado");
        else enviar_texto(df, 500, "no se pudo copiar el objeto");
        return;
    }
    uint64_t fecha = peticion->fecha ? peticion->fecha : (uint64_t)time(NULL);
    int esc = bucket_guardar(ruta_b, clave, cuerpo ? cuerpo : "", (uint64_t)peticion->longitud_contenido, fecha);
    if (esc == 0) enviar_texto(df, 201, "objeto almacenado");
    else enviar_texto(df, 500, "no se pudo almacenar el objeto");
}

static void atender_borrar(int df, PeticionHttp *peticion, const char *almacen,
                           const char *bucket, const char *clave) {
    char ruta_b[BUF_RUTA];
    ruta_bucket(almacen, bucket, ruta_b);
    if (!bucket_existe(ruta_b)) {
        enviar_texto(df, 404, "el bucket no existe");
        return;
    }
    if (clave[0] == '\0') {
        char forzar[8] = "";
        int es_forzar = obtener_parametro(peticion->ruta, "force", forzar, sizeof(forzar)) && strcmp(forzar, "true") == 0;
        int cantidad = bucket_contar(ruta_b);
        if (cantidad > 0 && !es_forzar) {
            enviar_texto(df, 409, "el bucket no esta vacio");
            return;
        }
        remove(ruta_b);
        enviar_texto(df, 204, "");
        return;
    }
    char recursivo[8] = "";
    int es_recursivo = obtener_parametro(peticion->ruta, "recursive", recursivo, sizeof(recursivo)) && strcmp(recursivo, "true") == 0;
    if (es_recursivo) {
        int res = bucket_borrar_prefijo(ruta_b, clave);
        if (res >= 0) enviar_texto(df, 200, "objetos eliminados");
        else enviar_texto(df, 500, "error interno");
        return;
    }
    int res = bucket_borrar(ruta_b, clave);
    if (res == 0) enviar_texto(df, 204, "");
    else if (res == -2) enviar_texto(df, 404, "el objeto no existe");
    else enviar_texto(df, 500, "error interno");
}

static void atender_cliente(int df, const char *almacen) {
    PeticionHttp peticion;
    if (http_leer_peticion(df, &peticion) < 0) return;
    char *cuerpo = NULL;
    if (peticion.longitud_contenido > 0) {
        cuerpo = malloc((size_t)peticion.longitud_contenido);
        if (!cuerpo) {
            enviar_texto(df, 500, "sin memoria");
            return;
        }
        if (recibir_todo(df, cuerpo, (size_t)peticion.longitud_contenido) < 0) {
            free(cuerpo);
            return;
        }
    }
    char bucket[256];
    char clave[BUF_RUTA];
    ruta_a_bucket_clave(peticion.ruta, bucket, clave);
    if (bucket[0] != '\0' && !nombre_bucket_valido(bucket)) {
        enviar_texto(df, 400, "nombre de bucket invalido");
        free(cuerpo);
        return;
    }
    if (strcmp(peticion.metodo, "GET") == 0) {
        atender_get(df, &peticion, almacen, bucket, clave);
    } else if (strcmp(peticion.metodo, "PUT") == 0) {
        atender_put(df, &peticion, almacen, bucket, clave, cuerpo);
    } else if (strcmp(peticion.metodo, "DELETE") == 0) {
        atender_borrar(df, &peticion, almacen, bucket, clave);
    } else {
        enviar_texto(df, 400, "metodo no soportado");
    }
    free(cuerpo);
}

int main(int argc, char **argv) {
    int puerto = PUERTO_DEFECTO;
    char almacen[BUF_RUTA] = ALMACEN_DEFECTO;
    if (argc >= 2) puerto = atoi(argv[1]);
    if (argc >= 3) {
        strncpy(almacen, argv[2], sizeof(almacen) - 1);
        almacen[sizeof(almacen) - 1] = '\0';
    }
    signal(SIGPIPE, SIG_IGN);
    mkdir(almacen, 0755);
    int df_escucha = tcp_escuchar(puerto);
    if (df_escucha < 0) {
        fprintf(stderr, "no se pudo abrir el puerto %d\n", puerto);
        return 1;
    }
    printf("aws-s3_server escuchando en el puerto %d, almacenamiento %s\n", puerto, almacen);
    fflush(stdout);
    while (1) {
        int df_cliente = accept(df_escucha, NULL, NULL);
        if (df_cliente < 0) continue;
        atender_cliente(df_cliente, almacen);
        close(df_cliente);
    }
    return 0;
}

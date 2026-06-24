#ifndef PATHUTIL_H
#define PATHUTIL_H

int es_uri_s3(const char *cadena);
int nombre_bucket_valido(const char *bucket);
int parsear_uri_s3(const char *uri, char *bucket, char *clave);
void ruta_a_bucket_clave(const char *ruta, char *bucket, char *clave);
int obtener_parametro(const char *ruta, const char *nombre, char *valor, int maximo);
const char *nombre_base(const char *clave);
int termina_en_barra(const char *cadena);
int empieza_con(const char *cadena, const char *prefijo);

#endif

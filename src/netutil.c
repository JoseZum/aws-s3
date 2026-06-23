#include "netutil.h"

#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

int enviar_todo(int df, const void *bufer, size_t longitud) {
    const char *p = (const char *)bufer;
    size_t enviados = 0;
    while (enviados < longitud) {
        ssize_t n = send(df, p + enviados, longitud - enviados, 0);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            return -1;
        }
        enviados += (size_t)n;
    }
    return 0;
}

int recibir_todo(int df, void *bufer, size_t longitud) {
    char *p = (char *)bufer;
    size_t recibidos = 0;
    while (recibidos < longitud) {
        ssize_t n = recv(df, p + recibidos, longitud - recibidos, 0);
        if (n == 0) return -1;
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        recibidos += (size_t)n;
    }
    return 0;
}

int tcp_escuchar(int puerto) {
    int df = socket(AF_INET, SOCK_STREAM, 0);
    if (df < 0) return -1;
    int opcion = 1;
    setsockopt(df, SOL_SOCKET, SO_REUSEADDR, &opcion, sizeof(opcion));
    struct sockaddr_in direccion;
    memset(&direccion, 0, sizeof(direccion));
    direccion.sin_family = AF_INET;
    direccion.sin_addr.s_addr = htonl(INADDR_ANY);
    direccion.sin_port = htons((uint16_t)puerto);
    if (bind(df, (struct sockaddr *)&direccion, sizeof(direccion)) < 0) {
        close(df);
        return -1;
    }
    if (listen(df, 16) < 0) {
        close(df);
        return -1;
    }
    return df;
}

int tcp_conectar(const char *host, int puerto) {
    int df = socket(AF_INET, SOCK_STREAM, 0);
    if (df < 0) return -1;
    struct sockaddr_in direccion;
    memset(&direccion, 0, sizeof(direccion));
    direccion.sin_family = AF_INET;
    direccion.sin_port = htons((uint16_t)puerto);
    if (inet_pton(AF_INET, host, &direccion.sin_addr) <= 0) {
        close(df);
        return -1;
    }
    if (connect(df, (struct sockaddr *)&direccion, sizeof(direccion)) < 0) {
        close(df);
        return -1;
    }
    return df;
}

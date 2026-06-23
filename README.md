# aws-s3

Simulador de almacenamiento de objetos estilo AWS S3, cliente y servidor en C
sobre sockets TCP. Proyecto 3 de Principios de Sistemas Operativos (TEC).

La documentación formal está en `DOCUMENTACION.md` y la rúbrica de cumplimiento
en `RUBRICA.md`.

## Compilación

```
make
```

Genera `bin/aws-s3` (cliente) y `bin/aws-s3_server` (servidor).

## Ejecución

Servidor (puerto y directorio de almacenamiento opcionales):

```
./bin/aws-s3_server 8080 storage
```

Cliente (toma el host y el puerto de `AWS_S3_HOST` y `AWS_S3_PORT`, por defecto
127.0.0.1 y 8080):

```
export AWS_S3_PORT=8080
./bin/aws-s3 mb s3://mi-bucket
./bin/aws-s3 cp archivo.txt s3://mi-bucket/
./bin/aws-s3 cp foto.bin s3://mi-bucket/imagenes/foto.bin
./bin/aws-s3 ls s3://mi-bucket/
./bin/aws-s3 cp s3://mi-bucket/imagenes/foto.bin ./
./bin/aws-s3 cp ./carpeta s3://mi-bucket/backup/ --recursive
./bin/aws-s3 mv s3://mi-bucket/a.txt s3://otro-bucket/a.txt
./bin/aws-s3 rm s3://mi-bucket/backup/ --recursive
./bin/aws-s3 sync ./carpeta s3://mi-bucket/datos/ --delete
./bin/aws-s3 rb s3://mi-bucket --force
```

## Pruebas

Pruebas funcionales (comandos, integridad y mejor ajuste):

```
bash tests/run_tests.sh
```

Levanta el servidor en un puerto temporal, ejecuta la secuencia completa de
comandos sobre datos de texto y binarios, verifica la integridad con md5 y
`diff -r`, y deja la salida en `tests/salida_pruebas.txt`.

Pruebas de rendimiento (tiempos y velocidad de transferencia):

```
bash tests/bench.sh
```

Mide el tiempo de subida y descarga de archivos de varios tamaños (de 4 KB a
50 MB), calcula la velocidad efectiva en MB/s y cronometra una sincronización
incremental de muchos archivos pequeños.

## Comandos soportados

| Comando | Descripción |
|---------|-------------|
| `ls` | Lista buckets o el contenido de un bucket y sus prefijos |
| `mb` | Crea un nuevo bucket |
| `cp` | Copia archivos entre local y S3, o entre dos ubicaciones S3 |
| `mv` | Mueve un objeto (copia seguida de eliminación del origen) |
| `rm` | Elimina objeto(s); `--recursive` para un prefijo completo |
| `sync` | Sincroniza un directorio local con un bucket o viceversa; `--delete` |
| `rb` | Elimina un bucket; solo vacíos por defecto, `--force` para forzar |

#!/bin/bash
set -u

BASE="$(cd "$(dirname "$0")/.." && pwd)"
S3="$BASE/bin/aws-s3"
SRV="$BASE/bin/aws-s3_server"
WORK="$(mktemp -d)"
STORAGE="$WORK/storage"
PORT=$(( (RANDOM % 1000) + 8000 ))
export AWS_S3_PORT=$PORT
export AWS_S3_HOST=127.0.0.1
FALLOS=0

linea() { printf '\n=========================================================\n%s\n=========================================================\n' "$1"; }

verificar() {
    if [ "$1" = "$2" ]; then
        echo "RESULTADO: $3"
    else
        echo "RESULTADO: ERROR, $4 (esperado '$2', obtenido '$1')"
        FALLOS=$((FALLOS + 1))
    fi
}

bktsize() { stat -c%s "$STORAGE/$1$2" 2>/dev/null; }

"$SRV" "$PORT" "$STORAGE" > "$WORK/server.log" 2>&1 &
SRV_PID=$!

for i in $(seq 1 30); do
    if (exec 3<>/dev/tcp/127.0.0.1/$PORT) 2>/dev/null; then exec 3>&- 3<&-; break; fi
    sleep 0.1
done

linea "Entorno de pruebas"
echo "binario cliente : $S3"
echo "binario servidor: $SRV"
echo "almacenamiento  : $STORAGE"
echo "puerto          : $PORT"

linea "Preparacion de datos de prueba (texto y binario)"
mkdir -p "$WORK/local/docs" "$WORK/local/imagenes"
printf 'Reporte de ventas trimestre 1\n' > "$WORK/local/docs/reporte.txt"
printf 'Lista de tareas pendientes\n' > "$WORK/local/docs/tareas.txt"
printf 'Notas generales del proyecto\n' > "$WORK/local/nota.txt"
head -c 4096 /dev/urandom > "$WORK/local/imagenes/foto.bin"
head -c 100000 /dev/urandom > "$WORK/local/imagenes/grande.bin"
cp /bin/ls "$WORK/local/programa.bin"
echo "archivos locales creados:"
find "$WORK/local" -type f -exec ls -l {} \; | awk '{print $5, $9}'

linea "mb: crear buckets"
"$S3" mb s3://fotos
"$S3" mb s3://respaldo

linea "ls: listar buckets existentes"
"$S3" ls

linea "cp: subir un archivo de texto a la raiz del bucket"
"$S3" cp "$WORK/local/nota.txt" s3://fotos/

linea "cp: subir un binario a un prefijo (carpeta simulada)"
"$S3" cp "$WORK/local/imagenes/foto.bin" s3://fotos/imagenes/foto.bin

linea "cp --recursive: subir un directorio completo"
"$S3" cp "$WORK/local" s3://fotos/backup/ --recursive

linea "ls: contenido de la raiz del bucket (muestra prefijos y objetos)"
"$S3" ls s3://fotos/

linea "ls: contenido de un prefijo"
"$S3" ls s3://fotos/imagenes/

linea "ls: contenido del prefijo backup"
"$S3" ls s3://fotos/backup/

linea "cp: descargar un binario y verificar integridad con md5"
mkdir -p "$WORK/salida"
"$S3" cp s3://fotos/imagenes/foto.bin "$WORK/salida/foto.bin"
o1=$(md5sum "$WORK/local/imagenes/foto.bin" | awk '{print $1}')
o2=$(md5sum "$WORK/salida/foto.bin" | awk '{print $1}')
echo "md5 original  : $o1"
echo "md5 recuperado: $o2"
verificar "$o1" "$o2" "integridad binaria correcta" "fallo de integridad binaria"

linea "cp: descargar un ejecutable y ejecutarlo para probar que sirve"
"$S3" cp s3://fotos/backup/programa.bin "$WORK/salida/programa.bin"
p1=$(md5sum "$WORK/local/programa.bin" | awk '{print $1}')
p2=$(md5sum "$WORK/salida/programa.bin" | awk '{print $1}')
echo "md5 original  : $p1"
echo "md5 recuperado: $p2"
verificar "$p1" "$p2" "integridad del ejecutable correcta" "fallo de integridad del ejecutable"
chmod +x "$WORK/salida/programa.bin"
echo "ejecucion del binario recuperado (listando $WORK/docs_demo):"
mkdir -p "$WORK/docs_demo"; touch "$WORK/docs_demo/a" "$WORK/docs_demo/b"
"$WORK/salida/programa.bin" "$WORK/docs_demo"

linea "cp --recursive: descargar un prefijo completo y comparar arboles"
"$S3" cp s3://fotos/backup/ "$WORK/restore/" --recursive
echo "comparacion (diff -r) entre el directorio original y el restaurado:"
if diff -r "$WORK/local" "$WORK/restore" >/dev/null 2>&1; then echo "RESULTADO: los arboles son identicos"; else echo "RESULTADO: ERROR, diferencias encontradas"; diff -r "$WORK/local" "$WORK/restore"; FALLOS=$((FALLOS + 1)); fi

linea "cp s3 a s3: copiar un objeto entre dos buckets"
"$S3" cp s3://fotos/imagenes/foto.bin s3://respaldo/foto-copia.bin
"$S3" ls s3://respaldo/

linea "mv s3 a s3: mover (copia + eliminacion del origen)"
"$S3" mv s3://fotos/nota.txt s3://respaldo/nota-movida.txt
echo "--- fotos despues del mv (nota.txt ya no esta) ---"
"$S3" ls s3://fotos/
echo "--- respaldo despues del mv (aparece nota-movida.txt) ---"
"$S3" ls s3://respaldo/

linea "mv local a s3: mover un archivo local (desaparece del disco local)"
printf 'temporal\n' > "$WORK/temp_mover.txt"
"$S3" mv "$WORK/temp_mover.txt" s3://respaldo/movido-desde-local.txt
if [ -f "$WORK/temp_mover.txt" ]; then echo "RESULTADO: ERROR, el local sigue existiendo"; FALLOS=$((FALLOS + 1)); else echo "RESULTADO: el archivo local fue eliminado tras el mv"; fi

linea "Re-subida con el MISMO tamano: se sobrescribe en el mismo lugar"
printf 'AAAAAAAAAAAAAAAAAAAA' > "$WORK/ver.txt"
"$S3" cp "$WORK/ver.txt" s3://respaldo/ver.txt
antes=$(bktsize respaldo .bkt)
printf 'BBBBBBBBBBBBBBBBBBBB' > "$WORK/ver.txt"
"$S3" cp "$WORK/ver.txt" s3://respaldo/ver.txt
despues=$(bktsize respaldo .bkt)
"$S3" cp s3://respaldo/ver.txt "$WORK/ver_back.txt"
echo "contenido recuperado: $(cat "$WORK/ver_back.txt")"
echo "tamano del bucket antes=$antes despues=$despues"
verificar "$(cat "$WORK/ver_back.txt")" "BBBBBBBBBBBBBBBBBBBB" "contenido sobrescrito correcto" "el contenido sobrescrito no coincide"
verificar "$despues" "$antes" "mismo tamano, el espacio se reuso en el lugar" "el bucket cambio de tamano con re-subida del mismo tamano"

linea "Re-subida con DISTINTO tamano: se libera el espacio viejo y se reasigna"
printf 'corto' > "$WORK/ver.txt"
"$S3" cp "$WORK/ver.txt" s3://respaldo/ver.txt
"$S3" cp s3://respaldo/ver.txt "$WORK/ver_back2.txt"
echo "contenido recuperado tras cambio de tamano: $(cat "$WORK/ver_back2.txt")"
verificar "$(cat "$WORK/ver_back2.txt")" "corto" "contenido recuperado tras cambio de tamano correcto" "el contenido tras cambio de tamano no coincide"

linea "Lista de espacios libres y mejor ajuste (best fit)"
"$S3" mb s3://libres
"$S3" cp "$WORK/local/imagenes/grande.bin" s3://libres/A.bin
cp "$WORK/local/imagenes/grande.bin" "$WORK/B.bin"
"$S3" cp "$WORK/B.bin" s3://libres/B.bin
"$S3" cp "$WORK/B.bin" s3://libres/C.bin
crece1=$(bktsize libres .bkt)
echo "tamano del bucket con A, B, C: $crece1"
"$S3" rm s3://libres/B.bin
echo "se elimino B.bin (queda un hueco en medio que entra a la lista de libres)"
head -c 80000 /dev/urandom > "$WORK/D.bin"
"$S3" cp "$WORK/D.bin" s3://libres/D.bin
crece2=$(bktsize libres .bkt)
echo "tamano del bucket tras eliminar B y subir D (80000 < 100000): $crece2"
verificar "$crece2" "$crece1" "el bucket no crecio, D reuso el hueco de B por mejor ajuste" "el bucket crecio, no se reuso el hueco"
"$S3" cp s3://libres/D.bin "$WORK/D_back.bin"
d1=$(md5sum "$WORK/D.bin" | awk '{print $1}'); d2=$(md5sum "$WORK/D_back.bin" | awk '{print $1}')
verificar "$d1" "$d2" "D.bin integro tras reusar el hueco" "fallo de integridad en D.bin"

linea "rm --recursive: eliminar un prefijo completo"
"$S3" rm s3://fotos/backup/ --recursive
echo "--- fotos despues del rm recursivo (backup eliminado) ---"
"$S3" ls s3://fotos/

linea "sync local a s3: primera ejecucion sube todo lo nuevo"
"$S3" mb s3://sincro
"$S3" sync "$WORK/local" s3://sincro/
linea "sync local a s3: segunda ejecucion no sube nada (sin cambios)"
echo "(no debe aparecer ninguna linea de subida abajo)"
"$S3" sync "$WORK/local" s3://sincro/
echo "(fin de la segunda ejecucion)"

linea "sync: tras modificar un archivo solo se sube ese"
printf 'contenido modificado y mas largo que antes\n' > "$WORK/local/docs/reporte.txt"
"$S3" sync "$WORK/local" s3://sincro/

linea "sync --delete: al borrar un archivo local tambien se borra en destino"
rm "$WORK/local/docs/tareas.txt"
"$S3" sync "$WORK/local" s3://sincro/ --delete

linea "sync s3 a local: replicar el bucket en un directorio local nuevo"
"$S3" sync s3://sincro/ "$WORK/desde_s3/"
echo "archivos descargados por sync:"
find "$WORK/desde_s3" -type f | sed "s#$WORK/desde_s3/##" | sort

linea "rb: eliminar un bucket NO vacio sin --force (debe fallar)"
"$S3" rb s3://respaldo

linea "rb --force: eliminar un bucket no vacio forzando"
"$S3" rb s3://respaldo --force

linea "rb: eliminar un bucket vacio"
"$S3" rm s3://libres/A.bin
"$S3" rm s3://libres/C.bin
"$S3" rm s3://libres/D.bin
"$S3" rb s3://libres

linea "ls: estado final de los buckets"
"$S3" ls

kill "$SRV_PID" 2>/dev/null
wait "$SRV_PID" 2>/dev/null
rm -rf "$WORK"
linea "Pruebas finalizadas"
if [ "$FALLOS" -eq 0 ]; then
    echo "TODAS LAS VERIFICACIONES PASARON"
    exit 0
fi
echo "FALLARON $FALLOS VERIFICACION(ES)"
exit 1

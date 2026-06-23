#!/bin/bash
set -u
BASE="$(cd "$(dirname "$0")/.." && pwd)"
S3="$BASE/bin/aws-s3"
SRV="$BASE/bin/aws-s3_server"
W="$(mktemp -d)"
STORAGE="$W/storage"
PORT=$(( (RANDOM % 1000) + 8900 ))
export AWS_S3_PORT=$PORT AWS_S3_HOST=127.0.0.1
"$SRV" "$PORT" "$STORAGE" >/dev/null 2>&1 &
SP=$!
for i in $(seq 1 30); do (exec 3<>/dev/tcp/127.0.0.1/$PORT) 2>/dev/null && { exec 3>&- 3<&-; break; }; sleep 0.1; done

"$S3" mb s3://bench >/dev/null

ms() { date +%s%3N; }

medir() {
    local etiqueta="$1" bytes="$2"
    local archivo="$W/in_$etiqueta.bin"
    local salida="$W/out_$etiqueta.bin"
    head -c "$bytes" /dev/urandom > "$archivo"
    local t0 t1 tsub tbaj
    t0=$(ms); "$S3" cp "$archivo" "s3://bench/$etiqueta.bin" >/dev/null; t1=$(ms); tsub=$((t1 - t0))
    t0=$(ms); "$S3" cp "s3://bench/$etiqueta.bin" "$salida" >/dev/null; t1=$(ms); tbaj=$((t1 - t0))
    local mb thsub thbaj
    mb=$(awk "BEGIN{printf \"%.2f\", $bytes/1048576}")
    if [ "$tsub" -gt 0 ]; then thsub=$(awk "BEGIN{printf \"%.1f\", ($bytes/1048576)/($tsub/1000)}"); else thsub="inf"; fi
    if [ "$tbaj" -gt 0 ]; then thbaj=$(awk "BEGIN{printf \"%.1f\", ($bytes/1048576)/($tbaj/1000)}"); else thbaj="inf"; fi
    local ok
    if cmp -s "$archivo" "$salida"; then ok="OK"; else ok="ERROR"; fi
    printf "%-8s | %8s MB | %6s ms | %8s MB/s | %6s ms | %8s MB/s | %s\n" \
        "$etiqueta" "$mb" "$tsub" "$thsub" "$tbaj" "$thbaj" "$ok"
}

echo "tamano   | tam (MB)   | sub(ms) | sub (MB/s)   | baj(ms) | baj (MB/s)   | integridad"
echo "---------+------------+---------+--------------+---------+--------------+-----------"
medir 4KB 4096
medir 100KB 102400
medir 1MB 1048576
medir 5MB 5242880
medir 20MB 20971520
medir 50MB 52428800

echo ""
echo "=== sync: directorio con muchos archivos pequenos ==="
mkdir -p "$W/arbol/sub1" "$W/arbol/sub2"
for n in $(seq 1 200); do head -c 1024 /dev/urandom > "$W/arbol/sub$((n%2+1))/f$n.bin"; done
total=$(find "$W/arbol" -type f | wc -l)
t0=$(ms); "$S3" sync "$W/arbol" s3://bench/arbol/ >/dev/null; t1=$(ms)
echo "sync inicial de $total archivos de 1KB: $((t1-t0)) ms"
t0=$(ms); "$S3" sync "$W/arbol" s3://bench/arbol/ >/dev/null; t1=$(ms)
echo "sync sin cambios (segunda corrida):     $((t1-t0)) ms"

kill $SP 2>/dev/null; wait $SP 2>/dev/null; rm -rf "$W"

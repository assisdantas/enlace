#!/usr/bin/env bash
# Programas malformados e falta de memória.
#
#   testes/malformados.sh [-t SEGUNDOS] [-s SEMENTE] [-- opções do compilador...]
#
# Sem -s, a semente é a hora: cada execução testa programas novos. Se algo falhar, a semente e o
# programa são mostrados, e o programa fica em testes/malformado.enlace.
cd "$(dirname "$0")/.." || exit 2
raiz="$PWD"; segundos=30; semente="$(date +%s)000000"
while getopts t:s: op "$@"; do
    case $op in t) segundos=$OPTARG ;; s) semente=$OPTARG ;; *) exit 2 ;; esac
done
shift $((OPTIND - 1))
temp="$(mktemp -d)"
processos=()
trap 'kill "${processos[@]}" 2>/dev/null; rm -rf "$temp"' EXIT
"${CC:-gcc}" -std=c11 -Wall -Wextra -Werror -O2 -o "$temp/malformados.exe" testes/malformados.c "$@" || exit 2
# os que gravam arquivos ficam de fora: um deles, estragado, poderia gravar em qualquer lugar
programas="$(grep -L escrever_arquivo_texto examples/[0-9]*.enlace testes/casos/*.enlace)"
# um processo por núcleo, até 4: cada um interrompe uma parte dos programas em cada ponto, e depois sorteia programas só dele
partes=$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 1); [ "$partes" -gt 4 ] && partes=4
for ((i = 0; i < partes; i++)); do
    mkdir "$temp/$i"; cp $programas examples/lib_*.enlace "$temp/$i/"; cp -R testes/casos/modulos "$temp/$i/"
    (cd "$temp/$i" && exec "$temp/malformados.exe" "$segundos" "$semente" "$i" "$partes" $(basename -a $programas)) >"$temp/$i.txt" 2>&1 &
    processos+=($!)
done
codigo=0
for ((i = 0; i < partes; i++)); do
    wait "${processos[i]}"; este=$?
    sed "s/^/[$((i + 1)) de $partes] /" "$temp/$i.txt"
    if [ "$este" != 0 ]; then
        codigo=$este
        echo "código $este, semente inicial $semente. Programa em teste:"
        [ -f "$temp/$i/atual.enlace" ] && cp "$temp/$i/atual.enlace" "$raiz/testes/malformado.enlace" && head -c 3000 "$temp/$i/atual.enlace"
    fi
done
exit "$codigo"

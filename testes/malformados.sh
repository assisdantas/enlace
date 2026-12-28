#!/usr/bin/env bash
# Programas malformados e falta de memória.
#
#   testes/malformados.sh [-t SEGUNDOS] [-s SEMENTE] [opções do compilador...]
#
# Sem -s, a semente é a hora: cada execução testa programas novos. Se algo falhar, a semente e o
# programa são mostrados, e o programa fica em testes/malformado.enlace.
cd "$(dirname "$0")/.." || exit 2
raiz="$PWD"; segundos=30; semente="$(date +%s)000000"
while getopts t:s: op "$@"; do
    case $op in t) segundos=$OPTARG ;; s) semente=$OPTARG ;; *) exit 2 ;; esac
done
shift $((OPTIND - 1))
[ "$1" != -- ] || shift
temp="$(mktemp -d)"
trap 'rm -rf "$temp"' EXIT
"${CC:-gcc}" -std=c11 -Wall -Wextra -Werror -O2 -o "$temp/malformados.exe" testes/malformados.c "$@" || exit 2
# os que gravam arquivos ficam de fora: um deles, estragado, poderia gravar em qualquer lugar
programas="$(grep -L escrever_arquivo_texto examples/[0-9]*.enlace testes/casos/*.enlace)"
mkdir "$temp/p"; cp $programas examples/lib_*.enlace "$temp/p/"; cp -R testes/casos/modulos "$temp/p/"
cd "$temp/p" || exit 2
"$temp/malformados.exe" "$segundos" "$semente" $(basename -a $programas); codigo=$?
if [ "$codigo" != 0 ]; then
    echo "código $codigo, semente inicial $semente. Programa em teste:"
    [ -f atual.enlace ] && cp atual.enlace "$raiz/testes/malformado.enlace" && head -c 3000 atual.enlace
fi
exit "$codigo"

#!/usr/bin/env bash
# A biblioteca para outros programas (src/enlace_api.h).
#
#   testes/api.sh [-t SEGUNDOS] [-s SEMENTE] [-- opções do compilador...]
#
# Sem -s, a semente é a hora: cada execução sorteia outros usos. Se algo falhar, a semente é mostrada.
cd "$(dirname "$0")/.." || exit 2
segundos=10; semente="$(date +%s)000"
while getopts t:s: op "$@"; do
    case $op in t) segundos=$OPTARG ;; s) semente=$OPTARG ;; *) exit 2 ;; esac
done
shift $((OPTIND - 1))
temp="$(mktemp -d)"
trap 'rm -rf "$temp"' EXIT
fios=-pthread; [ "${OS:-}" = Windows_NT ] && fios=
"${CC:-gcc}" -std=c11 -Wall -Wextra -Werror -O2 -o "$temp/api.exe" testes/api.c $fios "$@" || exit 2
cd testes/api || exit 2
"$temp/api.exe" "$segundos" "$semente"; codigo=$?
[ "$codigo" = 0 ] || echo "código $codigo, semente $semente"
exit "$codigo"

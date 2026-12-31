#!/usr/bin/env bash
# Pastas autorizadas trocadas e movidas por outro processo durante a abertura de um arquivo (D72).
#
#   testes/trocas.sh [-t SEGUNDOS] [-f PASTA_DOS_FONTES] [-- opções do compilador...]
#
# -f testa outra versão do interpretador: com os fontes da v0.12.0, precisa falhar.
raiz="$(cd "$(dirname "$0")/.." && pwd)"; segundos=16; fontes="$raiz/src"
while getopts t:f: op "$@"; do
    case $op in t) segundos=$OPTARG ;; f) fontes="$(cd "$OPTARG" && pwd)" || exit 2 ;; *) exit 2 ;; esac
done
shift $((OPTIND - 1))
temp="$(mktemp -d)"
# apaga sem seguir os atalhos que uma falha pode ter deixado
trap 'cd /; [ "${OS:-}" = Windows_NT ] && cmd //c "rd /s /q $(cygpath -w "$temp")" || rm -rf "$temp"' EXIT
grep -q ler_fonte "$fontes/enlace.h" || set -- "$@" -DSEM_REGISTRO
fios=-pthread; [ "${OS:-}" = Windows_NT ] && { fios=; fontes="$(cygpath -m "$fontes")"; }
"${CC:-gcc}" -std=c11 -Wall -Wextra -Werror -O2 -I"$fontes" -o "$temp/trocas.exe" "$raiz/testes/trocas.c" $fios "$@" || exit 2
mkdir "$temp/disco" && cd "$temp/disco" && "$temp/trocas.exe" "$segundos"

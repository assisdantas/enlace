#!/usr/bin/env bash
# Confere que vários programas rodam no mesmo processo sem um interferir no outro.
#
#   testes/instancias.sh [opções do compilador...]      ex.: testes/instancias.sh -lm
cd "$(dirname "$0")/.." || exit 2
temp="$(mktemp -d)"
trap 'rm -rf "$temp"' EXIT
fios=-pthread; [ "${OS:-}" = Windows_NT ] && fios=
"${CC:-gcc}" -std=c11 -Wall -Wextra -Werror -O2 -o "$temp/instancias.exe" testes/instancias.c $fios "$@" || exit 2
# programas que gravam arquivos ficam de fora: eles interfeririam uns nos outros pelo disco
programas="$(grep -L escrever_arquivo_texto examples/[0-9]*.enlace testes/casos/*.enlace)"
"$temp/instancias.exe" "$temp" $programas   # os nomes não têm espaço

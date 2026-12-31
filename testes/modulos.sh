#!/usr/bin/env bash
# Módulos: uma identidade por arquivo, lido uma vez, por qualquer caminho que leve a ele (D70).
#
#   testes/modulos.sh [-- opções do compilador...]
cd "$(dirname "$0")/.." || exit 2
[ "${1:-}" = -- ] && shift
temp="$(mktemp -d)"
trap 'rm -rf "$temp"' EXIT
"${CC:-gcc}" -std=c11 -Wall -Wextra -Werror -O2 -o "$temp/modulos.exe" testes/contar_leituras.c "$@" || exit 2
PYTHONUTF8=1 "$(command -v python3 || command -v python)" testes/modulos.py "$temp/modulos.exe"

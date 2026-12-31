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
# e os do ERP Lab, menos os que medem memória, os lentos, os que precisam de limite, argumentos ou entrada, os de um sistema só e os que mostram caminhos do disco
lab="$(comm -12 \
    <(grep -rL --include='*.enlace' -E 'escrever_arquivo_texto|gravar|ler_arquivo_texto|carregar|cenarios/|^// (memoria|tempo|sistemas|limites|argumentos|entrada):' enlace-erp-lab/testes | sed 's/\.enlace$//' | sort) \
    <(grep -rL --include='*.txt' -E '<LAB>|<TESTES>' enlace-erp-lab/testes | sed 's/\.txt$//' | sort) | sed 's/$/.enlace/')"
printf '%s\n' $programas $lab | "$temp/instancias.exe" "$temp"   # os nomes não têm espaço

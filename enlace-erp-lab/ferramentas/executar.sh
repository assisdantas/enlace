#!/usr/bin/env bash
# Compila o interpretador e executa o ERP ou um dos cenários.
#   ferramentas/executar.sh                        demonstração (app/principal.enlace)
#   ferramentas/executar.sh processamento_tarefas  um arquivo de cenarios/
cd "$(dirname "$0")/.." || exit 2
CC="${CC:-gcc}"
case "$(uname)" in Linux|Darwin) bibliotecas=-lm ;; *) bibliotecas= ;; esac
mkdir -p dados/saida
# shellcheck disable=SC2086
"$CC" -std=c11 -Wall -Wextra -Werror -O2 -o dados/saida/enlace.exe ../src/*.c $bibliotecas || exit 2
if [ $# -eq 0 ]; then
    # só o que a demonstração usa: gravar também lê, para conferir e para guardar a gravação anterior
    exec dados/saida/enlace.exe --ler dados --gravar dados/saida app/principal.enlace
fi
[ -f "cenarios/$1.enlace" ] || { echo "cenário desconhecido: $1" >&2; exit 2; }
# Os cenários gravam na pasta atual.
cd dados/saida && exec ./enlace.exe --ler . --gravar . --ler ../.. "../../cenarios/$1.enlace"

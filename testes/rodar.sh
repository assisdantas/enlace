#!/usr/bin/env bash
# Roda examples/ e testes/casos/ e compara saída, erros e código de saída com testes/esperado/.
#
#   testes/rodar.sh [-n REPETIÇÕES] [-g] [caminho/do/enlace]
#
#   -n N   repete cada programa N vezes (padrão 1). Use 80 ou mais ao mexer em tarefas,
#          exceções ou memória: falhas nessas áreas podem ser intermitentes.
#   -g     grava a saída atual como esperada. Confira o resultado com 'git diff'.
rodar_um() {
    programa="$1"; nome="$(basename "$programa" .enlace)"
    esperado="$RAIZ/testes/esperado/$nome.txt"
    # pasta própria: programas que gravam arquivos não interferem uns nos outros
    dir="$TEMP_TESTES/$nome"; mkdir -p "$dir/testes"
    cp -R "$RAIZ/examples" "$dir/"; cp -R "$RAIZ/testes/casos" "$dir/testes/"
    cd "$dir" || return 1
    if [ "$GRAVAR" = 0 ] && [ ! -f "$esperado" ]; then echo "FALHOU $nome: sem saída esperada"; return 1; fi
    [ "$GRAVAR" = 1 ] || quer="$(<"$esperado")"
    falhas=0
    for ((i = 0; i < REPETICOES; i++)); do
        "$BIN" "$programa" >saida 2>erros; codigo=$?
        obtido="$(<saida)"$'\n--- erros\n'"$(<erros)"$'\n--- codigo '"$codigo"
        obtido="${obtido//$'\r'/}"
        if [ "$GRAVAR" = 1 ]; then printf '%s\n' "$obtido" >"$esperado"; echo "gravado $nome"; return 0; fi
        if [ "$obtido" != "$quer" ]; then falhas=$((falhas + 1)); printf '%s\n' "$obtido" >ultima_falha; fi
    done
    if [ "$falhas" -gt 0 ]; then
        echo "FALHOU $nome: $falhas de $REPETICOES"
        diff "$esperado" ultima_falha | head -n 20
        return 1
    fi
    echo "ok $nome"
}
# uso interno: o xargs abaixo chama este mesmo script, um processo por programa. (Exportar a
# função com 'export -f' perdia o \r do código em algumas versões do bash no Windows.)
if [ "$1" = --um ]; then rodar_um "$2"; exit; fi

cd "$(dirname "$0")/.." || exit 2
export RAIZ="$PWD" REPETICOES=1 GRAVAR=0
while getopts n:g op; do
    case $op in n) REPETICOES=$OPTARG ;; g) GRAVAR=1 ;; *) exit 2 ;; esac
done
shift $((OPTIND - 1))
bin="${1:-./enlace}"
[ -x "$bin" ] || bin="$bin.exe"
[ -x "$bin" ] || { echo "interpretador não encontrado: ${1:-./enlace}"; exit 2; }
export BIN="$(cd "$(dirname "$bin")" && pwd)/$(basename "$bin")"
export TEMP_TESTES="$(mktemp -d)"
trap 'rm -rf "$TEMP_TESTES"' EXIT

nucleos="$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 2)"
[ "$nucleos" -le 4 ] || nucleos=$((nucleos * 3 / 4))   # deixa folga pra máquina
if printf '%s\n' examples/[0-9]*.enlace testes/casos/*.enlace |
    xargs -P "$nucleos" -I{} bash "$RAIZ/testes/rodar.sh" --um {}; then
    echo "Tudo certo ($REPETICOES repetição(ões) por programa)."
else
    echo "Há falhas."; exit 1
fi

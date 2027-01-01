#!/usr/bin/env bash
# Uso (pelo CI): testes/empacotar.sh VERSÃO PASTA_BINARIOS PASTA_SAIDA
# Cada subpasta de PASTA_BINARIOS (ex.: enlace-linux-x64/) vira um pacote com binário, biblioteca,
# exemplos, documentação e licença.
set -euo pipefail
versao="$1" binarios="$2"
mkdir -p "$3"; saida="$(cd "$3" && pwd)"
temp="$(mktemp -d)"; trap 'rm -rf "$temp"' EXIT
for pasta in "$binarios"/enlace-*/; do
    nome="$(basename "$pasta")"; pacote="enlace-$versao-${nome#enlace-}"
    mkdir "$temp/$pacote"
    cp "$pasta"/* "$temp/$pacote/"
    chmod +x "$temp/$pacote"/enlace*
    cp src/enlace_api.h "$temp/$pacote/"
    cp -R examples LICENSE README.md LINGUAGEM.md MUDANCAS.md INTEGRACAO.md ROADMAP.md HISTORICO.md projeto "$temp/$pacote/"
    if [[ "$nome" == *windows* ]]; then (cd "$temp" && zip -qr "$saida/$pacote.zip" "$pacote")
    else tar -czf "$saida/$pacote.tar.gz" -C "$temp" "$pacote"; fi
done

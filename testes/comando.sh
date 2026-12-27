#!/usr/bin/env bash
# Testa o que os programas de testes/casos não alcançam: opções da linha de comando e arquivos
# especiais do Linux.   Uso: testes/comando.sh [caminho/do/enlace]
cd "$(dirname "$0")/.." || exit 2
bin="${1:-./enlace}"; [ -x "$bin" ] || bin="$bin.exe"
temp="$(mktemp -d)"; trap 'rm -rf "$temp"' EXIT
falhas=0
# conferir NOME CÓDIGO TRECHO_ESPERADO comando...   (a entrada padrão chega ao comando)
conferir() {
    local nome="$1" codigo="$2" trecho="$3" saida obtido; shift 3
    saida="$("$@" 2>&1)"; obtido=$?
    if [ "$obtido" = "$codigo" ] && [[ "$saida" == *"$trecho"* ]]; then echo "ok $nome"
    else echo "FALHOU $nome: código $obtido, saída: $saida"; falhas=1; fi
}
versao="$(sed -n 's/^#define ENLACE_VERSAO "\(.*\)"$/\1/p' enlace.c)"
conferir versao 0 "Enlace $versao" "$bin" --versao
conferir sem_argumento 1 "uso:" "$bin"
conferir versao_com_acento 0 "Enlace $versao" "$bin" --versão
conferir arquivo_inexistente 1 "não foi possível abrir" "$bin" nao_existe.enlace

# nomes de arquivo com acento e fora do alfabeto latino: programa, módulo, gravação e leitura
abs="$PWD/${bin#./}"; [ -x "$abs" ] || abs="$bin"
printf 'func nome() -> texto:\n    retornar "módulo"\n' >"$temp/módulo.enlace"
cat >"$temp/ação_привет.enlace" <<'FIM'
importar "módulo.enlace" como m
func principal():
    escrever_arquivo_texto("relatório.txt", "conteúdo do {m.nome()}")
    imprimir(ler_arquivo_texto("relatório.txt"))
FIM
na_temp() { (cd "$temp" && "$@"); }
conferir nomes_com_acento 0 "conteúdo do módulo" na_temp "$abs" "ação_привет.enlace"
conferir nome_gravado 0 "conteúdo do módulo" cat "$temp/relatório.txt"

if [ "$(uname)" = Linux ]; then
    printf 'func principal():\n    escrever_arquivo_texto("/dev/full", "abc")\n' >"$temp/cheio.enlace"
    conferir disco_cheio 1 "falha ao gravar" "$bin" "$temp/cheio.enlace"
    printf 'func principal():\n    ler_arquivo_texto("/tmp")\n' >"$temp/pasta.enlace"
    conferir ler_pasta 1 "falha ao ler" "$bin" "$temp/pasta.enlace"
    printf 'func principal():\n    imprimir(tamanho(ler_arquivo_texto("/dev/stdin")))\n' >"$temp/canal.enlace"
    conferir ler_canal 0 300000 "$bin" "$temp/canal.enlace" < <(head -c 300000 /dev/zero | tr '\0' a)
fi
[ "$falhas" = 0 ] && echo "Tudo certo na linha de comando."
exit "$falhas"

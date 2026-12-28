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
versao="$(sed -n 's/^#define ENLACE_VERSAO "\(.*\)"$/\1/p' src/enlace.h)"
conferir versao 0 "Enlace $versao" "$bin" --versao
conferir sem_argumento 1 "uso:" "$bin"
conferir verificar 0 "Nenhum erro encontrado." "$bin" --verificar examples/01_ola.enlace
conferir verificar_sem_arquivo 2 "uso:" "$bin" --verificar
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

# 'importar' parte da pasta do arquivo; o que o programa grava, da pasta em que ele é executado
mkdir -p "$temp/projeto/partes" "$temp/outra"
printf 'func nome() -> texto:\n    retornar "achado"\n' >"$temp/projeto/partes/base.enlace"
printf 'importar "base.enlace" como b\nfunc nome() -> texto:\n    retornar b.nome()\n' >"$temp/projeto/partes/meio.enlace"
printf 'importar "partes/meio.enlace" como m\nfunc principal():\n    imprimir(m.nome())\n    escrever_arquivo_texto("gravado.txt", "x")\n' >"$temp/projeto/a.enlace"
printf 'importar "volta.enlace" como v\nfunc principal():\n    imprimir(1)\n' >"$temp/projeto/ida.enlace"
printf 'importar "../projeto/ida.enlace" como i\n' >"$temp/projeto/volta.enlace"
em() { (cd "$temp/$1" && shift && "$@"); }
conferir importar_mesma_pasta 0 achado em projeto "$abs" a.enlace
conferir importar_de_outra_pasta 0 achado em outra "$abs" ../projeto/a.enlace
conferir importar_caminho_completo 0 achado em outra "$abs" "$temp/projeto/a.enlace"
conferir gravacao_na_pasta_de_execucao 0 x cat "$temp/outra/gravado.txt"
conferir ciclo_relativo 1 "importação cíclica" em projeto "$abs" ida.enlace
conferir ciclo_caminho_completo 1 "importação cíclica" em outra "$abs" "$temp/projeto/ida.enlace"
printf 'importar "%s" como m\nfunc principal():\n    imprimir(m.nome())\n' "$(cygpath -m "$temp" 2>/dev/null || echo "$temp")/projeto/partes/meio.enlace" >"$temp/outra/completo.enlace"
conferir importar_modulo_por_caminho_completo 0 achado "$bin" "$temp/outra/completo.enlace"
if [ "${OS:-}" = Windows_NT ]; then
    conferir importar_com_barra_do_windows 0 achado em outra "$abs" '..\projeto\a.enlace'
fi

# a saída chega a quem a lê enquanto o programa ainda roda
printf 'func principal():\n    imprimir("primeira linha")\n    enquanto verdadeiro: ceder\n' >"$temp/sem_fim.enlace"
"$bin" "$temp/sem_fim.enlace" >"$temp/saida.txt" & processo=$!
for _ in $(seq 100); do [ -s "$temp/saida.txt" ] && break; sleep 0.1; done
cp "$temp/saida.txt" "$temp/antes_do_fim.txt"   # encerrar o processo também soltaria a saída retida
kill "$processo" 2>/dev/null; wait "$processo" 2>/dev/null
conferir saida_na_hora 0 "primeira linha" cat "$temp/antes_do_fim.txt"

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

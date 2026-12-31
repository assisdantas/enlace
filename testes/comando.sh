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
    saida="$("$@" 2>&1)"; obtido=$?; saida="${saida//$'\r'/}"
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

# limites de memória e de tempo: 'tentar' não os captura, e o código de saída é 3
cat >"$temp/laco.enlace" <<'FIM'
func principal():
    tentar:
        enquanto verdadeiro:
            ceder
    capturar erro:
        imprimir("capturou")
FIM
cat >"$temp/cresce.enlace" <<'FIM'
func principal():
    var l: Lista<texto> = []
    tentar:
        enquanto verdadeiro:
            adicionar(l, "abc")
    capturar erro:
        imprimir("capturou")
FIM
cat >"$temp/dobra.enlace" <<'FIM'
func principal():
    var a := "abc"
    enquanto verdadeiro:
        a = a + a
FIM
# imprimir um valor assim dá 2 elevado a 48 passos dentro de uma só instrução; comparar dois, só alguns
cat >"$temp/igual.enlace" <<'FIM'
tipo No(a: Lista<No>, b: Lista<No>)
func montar() -> Lista<No>:
    var l: Lista<No> = []
    var i := 0
    enquanto i < 48:
        l = [No(l, l)]
        i = i + 1
    retornar l
func principal():
    imprimir(montar() == montar())
FIM
sed 's/montar() == montar()/tamanho("{montar()}")/' "$temp/igual.enlace" >"$temp/imprime.enlace"
cat >"$temp/procura.enlace" <<'FIM'
func principal():
    var a := "aaaaaaaaaaaaaaaa"
    var i := 0
    enquanto i < 17:
        a = a + a
        i = i + 1
    imprimir(contem(a + a, a + "b"))
FIM
cat >"$temp/circulos.enlace" <<'FIM'
tipo No(nome: texto, outros: Lista<No>)
func principal():
    var i := 0
    enquanto i < 40000:
        var a := No("a{i}", [])
        adicionar(a.outros, a)
        i = i + 1
    imprimir("fim")
FIM
# junto com o processo inteiro, que não pode demorar muito mais que o limite
no_tempo() { local ini=$SECONDS codigo; "$@"; codigo=$?; [ $((SECONDS - ini)) -le 20 ] || echo "demorou $((SECONDS - ini)) s"; return $codigo; }
conferir tempo_laco 3 "erro: linha 4: o programa passou do limite de 1 segundo" no_tempo "$bin" --tempo 1 "$temp/laco.enlace"
conferir comparacao_com_repeticao 0 verdadeiro no_tempo "$bin" --tempo 10 "$temp/igual.enlace"
conferir tempo_procura 3 "erro: linha 7: o programa passou do limite de 1 segundo" no_tempo "$bin" --tempo 1 "$temp/procura.enlace"
# a carga também para: muitas funções em um arquivo, e módulos que importam módulos, lidos de novo a cada vez
awk 'BEGIN { for (i = 0; i < 40000; i++) printf "func f%d(n: inteiro) -> inteiro:\n    retornar n + %d\n", i, i; print "func principal():\n    imprimir(1)" }' >"$temp/muitas.enlace"
conferir tempo_ao_carregar 3 "erro: o programa passou do limite de 1 segundo ao carregar" no_tempo "$bin" --tempo 1 "$temp/muitas.enlace"
conferir tempo_folgado 0 "Olá" "$bin" --tempo 600 examples/01_ola.enlace
for p in cresce dobra imprime; do conferir "memoria_$p" 3 "erro: o programa passou do limite de 32 MB de memória" "$bin" --memoria 32 "$temp/$p.enlace"; done
conferir memoria_com_circulos 0 fim "$bin" --memoria 2 "$temp/circulos.enlace"
conferir memoria_com_acento 0 fim "$bin" --tempo 600 --memória 2 "$temp/circulos.enlace"
# tarefas: criar, esperar, perder e cancelar sem parar cabe em pouca memória; um limite não esconde a falha que veio antes
cat >"$temp/tarefas.enlace" <<'FIM'
func ciclo(l: Lista<Tarefa>) -> Lista<Tarefa>:
    ceder
    retornar l
func falha():
    imprimir(1 / 0)
func parada():
    enquanto verdadeiro:
        ceder
func principal():
    var i := 0
    enquanto i < 5000:
        var l: Lista<Tarefa> = []
        adicionar(l, tarefa ciclo(l))
        adicionar(l, tarefa parada())
        esperar(l[0])
        cancelar(l[1])
        tentar:
            esperar(tarefa falha())
        capturar erro:
            i = i + 1
    imprimir("fim")
FIM
cat >"$temp/espera.enlace" <<'FIM'
func falha():
    imprimir(1 / 0)
func parada():
    enquanto verdadeiro:
        ceder
func principal():
    var perdida := tarefa falha()
    esperar(tarefa parada())
FIM
conferir memoria_com_tarefas 0 fim "$bin" --memoria 2 "$temp/tarefas.enlace"
conferir tempo_em_esperar 3 "erro na tarefa da linha 7: linha 2: divisão por zero" no_tempo "$bin" --tempo 1 "$temp/espera.enlace"
for v in 0 -1 1.5 abc 1000000 ""; do conferir "limite_invalido_'$v'" 2 "--memoria espera um número inteiro de MB, de 1 a 999999" "$bin" --memoria "$v" examples/01_ola.enlace; done
conferir limite_sem_valor 2 "--tempo espera um número inteiro de segundos" "$bin" --tempo
# o que vem depois do arquivo é do programa, mesmo com nome de opção; entrada.py confere os acentos
printf 'func principal():\n    imprimir(argumentos())\n    imprimir(ler_linha())\n' >"$temp/args.enlace"
conferir argumentos_com_nome_de_opcao 0 $'[--tempo, 1, --versao]\nNada' "$bin" --memoria 64 "$temp/args.enlace" --tempo 1 --versao </dev/null
conferir ler_linha_restrito 0 $'[]\nAlgo(olá)' "$bin" --restrito "$temp/args.enlace" <<<"olá"
conferir ler_linha_sem_entrada 1 "linha 3: ler_linha(): falha ao ler a entrada" bash -c '"$0" "$1" <&-' "$bin" "$temp/args.enlace"
conferir ler_linha_memoria 3 "passou do limite de 2 MB" "$bin" --memoria 2 "$temp/args.enlace" < <(head -c 9000000 /dev/zero | tr '\0' a)
conferir ler_linha_tempo 3 "linha 3: o programa passou do limite de 1 segundo" "$bin" --tempo 1 "$temp/args.enlace" < <(sleep 2; echo tarde)
# --formatar vale para '*', que no Linux e no macOS é trocado antes de chegar aqui
mkdir -p "$temp/padrao/ação"; cp examples/01_ola.enlace "$temp/padrao/ação/a.enlace"; printf 'func  principal( ):\n    imprimir(1)\n' >"$temp/padrao/ação/b.enlace"
conferir formatar_varios 1 "b.enlace: fora do formato" "$bin" --formatar --conferir "$temp"/padrao/ação/*.enlace
[ "${OS:-}" != Windows_NT ] || conferir formatar_padrao 1 "b.enlace: fora do formato" "$bin" --formatar --conferir "$(cygpath -m "$temp")/padrao/ação/*.enlace"

# permissões: só as pastas autorizadas, por qualquer caminho; permissoes.py sorteia muitos outros
mkdir -p "$temp/perm/livre" "$temp/perm/fechada" "$temp/perm/projeto/partes"
echo -n segredo >"$temp/perm/fechada/a.txt"; echo -n publico >"$temp/perm/livre/a.txt"
cat >"$temp/perm/projeto/p.enlace" <<'FIM'
importar "partes/m.enlace" como m
func ler(caminho: texto):
    tentar:
        imprimir(ler_arquivo_texto(caminho))
    capturar erro:
        imprimir(erro)
func principal():
    ler("livre/a.txt")
    ler("livre/nao_existe.txt")
    ler("livre/../fechada/a.txt")
    tentar:
        escrever_arquivo_texto("livre/novo.txt", m.nome())
        imprimir("gravou")
    capturar erro:
        imprimir(erro)
FIM
printf 'func nome() -> texto:\n    retornar "módulo"\n' >"$temp/perm/projeto/partes/m.enlace"
printf 'importar "../livre/fora.enlace" como f\nfunc principal():\n    imprimir(f.nome())\n' >"$temp/perm/projeto/importa.enlace"
cp "$temp/perm/projeto/partes/m.enlace" "$temp/perm/livre/fora.enlace"
p=projeto/p.enlace
conferir sem_restricao 0 $'publico\nlinha 4: não foi possível abrir \'livre/nao_existe.txt\' pra leitura\nsegredo\ngravou' em perm "$abs" $p
rm "$temp/perm/livre/novo.txt"
conferir restrito 0 $'linha 4: sem permissão para ler \'livre/a.txt\'\nlinha 4: sem permissão para ler \'livre/nao_existe.txt\'\nlinha 4: sem permissão para ler \'livre/../fechada/a.txt\'\nlinha 12: sem permissão para gravar \'livre/novo.txt\'' em perm "$abs" --restrito $p
conferir so_ler 0 $'publico\nlinha 4: não foi possível abrir \'livre/nao_existe.txt\' pra leitura\nlinha 4: sem permissão para ler \'livre/../fechada/a.txt\'\nlinha 12: sem permissão para gravar' em perm "$abs" --ler livre $p
conferir nada_gravado 1 "" test -e "$temp/perm/livre/novo.txt"
conferir so_gravar 0 $'linha 4: sem permissão para ler \'livre/../fechada/a.txt\'\ngravou' em perm "$abs" --gravar livre $p
conferir duas_pastas 0 $'\nsegredo\ngravou' em perm "$abs" --tempo 60 --ler livre --ler fechada/ --memoria 64 --gravar livre $p
conferir importar_sem_permissao 1 "linha 1: sem permissão para ler 'livre/fora.enlace'" em perm "$abs" --restrito projeto/importa.enlace
conferir importar_com_permissao 0 módulo em perm "$abs" --ler livre projeto/importa.enlace
conferir importar_da_pasta_do_programa 0 "sem permissão" em perm/projeto "$abs" --restrito p.enlace
conferir pasta_que_nao_existe 2 "erro: não foi possível encontrar a pasta autorizada 'nada'" em perm "$abs" --ler nada $p
conferir pasta_faltando 2 "erro: --gravar espera uma pasta" "$bin" --gravar
conferir pasta_vazia 2 "erro: --ler espera uma pasta" "$bin" --ler "" examples/01_ola.enlace
printf 'func principal():\n    imprimir(ler_arquivo_texto("livre/a.txt"))\n    escrever_arquivo_texto("livre/a.txt", "x")\n    imprimir(ler_arquivo_texto("livre/a.txt"))\n' >"$temp/perm/um.enlace"
conferir um_arquivo_autorizado 0 $'publico\nx' em perm "$abs" --ler livre/a.txt --gravar livre/a.txt um.enlace
if [ "${OS:-}" != Windows_NT ]; then   # uma pasta em que se passa, mas que não se lista
    mkdir -p "$temp/perm/livre/passagem/dentro"; echo -n achado >"$temp/perm/livre/passagem/dentro/b.txt"
    printf 'func principal():\n    imprimir(ler_arquivo_texto("livre/passagem/dentro/b.txt"))\n' >"$temp/perm/passa.enlace"
    [ "$(uname)" = Linux ] && chmod 311 "$temp/perm/livre/passagem"
    conferir pasta_de_passagem 0 achado em perm "$abs" --ler livre passa.enlace
    chmod 755 "$temp/perm/livre/passagem"
fi
conferir opcao_desconhecida 2 "uso:" "$bin" --nada examples/01_ola.enlace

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

# Como executar

É preciso ter um compilador C (GCC ou Clang) e `bash`. Os testes usam também Python 3, sem bibliotecas extras. No Windows,
use o Git Bash ou o MSYS2.

## ERP

```sh
bash enlace-erp-lab/ferramentas/executar.sh                        # demonstração
bash enlace-erp-lab/ferramentas/executar.sh operacao_normal        # um cenário
```

O script compila o interpretador e grava os arquivos em `enlace-erp-lab/dados/saida`, que não faz parte do repositório. O programa só tem permissão para ler e gravar
o que usa.

| Cenário | O que mostra |
|---|---|
| `operacao_normal` | Do cadastro aos relatórios, com gravação e leitura |
| `dados_invalidos` | Operações recusadas e arquivos estragados, sem alterar o estado |
| `grande_volume` | 1.000 clientes e 500 pedidos de 10 itens, com totais conferidos por fórmula |
| `processamento_tarefas` | Pedidos em lotes, com tarefas que devolvem resultado, um vigia cancelado e pedidos recusados |

## Balcão, pelo teclado

`app/balcao.enlace` atende sobre uma base que já existe, e a altera quando recebe `gravar`. Vende, recebe e consulta; `ajuda` mostra os comandos:

```sh
cp -r enlace-erp-lab/dados/exemplo base
enlace --ler base --gravar base enlace-erp-lab/app/balcao.enlace base 2027-03-01
```

Também aceita os comandos de um arquivo, com `< comandos.txt`.

## Dentro de um programa em Python

`integracao/loja.py` precisa da biblioteca do Enlace, compilada como em [INTEGRACAO.md](../INTEGRACAO.md), e de uma pasta vazia, onde grava a base:

```sh
ENLACE_BIBLIOTECA=./enlace.dll python enlace-erp-lab/integracao/loja.py PASTA
```

No Linux, o arquivo é `libenlace.so`; no macOS, `libenlace.dylib`.

## Dentro de um programa em C

`integracao/caixa.c` vende, recebe e fatura em uma base que já existe, e a altera. Compilado com o interpretador junto, não precisa da biblioteca:

```sh
gcc -std=c11 -O2 -DENLACE_BIBLIOTECA -Isrc -o caixa enlace-erp-lab/integracao/caixa.c src/*.c -lm
cp -r enlace-erp-lab/dados/exemplo base
./caixa enlace-erp-lab/app/servico.enlace base
```

## Testes

```sh
bash enlace-erp-lab/ferramentas/validar.sh                         # todos, uma vez
bash enlace-erp-lab/ferramentas/validar.sh -n 80                   # com 80 repetições
bash enlace-erp-lab/ferramentas/validar.sh --so integracao         # só uma parte
CC=clang bash enlace-erp-lab/ferramentas/validar.sh                # outro compilador
```

Antes dos testes, `ferramentas/conferir_comandos.py` usa o ERP para conferir `--verificar`, `--analisar`, `--formatar` e a saída
entregue na hora. O caixa em C roda e tem a saída comparada com `integracao/caixa.txt`. Depois, `ferramentas/conferir_biblioteca.py` usa o ERP dentro do Python e compara os resultados com os do interpretador.

O relatório fica em `enlace-erp-lab/relatorio/`, em Markdown e JSON. Ele separa:

| Situação | Significado |
|---|---|
| Aprovado | Saída, erros e código iguais aos esperados em todas as repetições |
| Reprovado | Diferença não explicada. Faz o comando terminar com erro |
| Defeito confirmado | O teste exige o comportamento certo, e o interpretador ainda não o tem |
| Limitação conhecida | O teste registra o comportamento de hoje. Não conta como aprovado |
| Ignorado | Teste de outro sistema operacional. Não conta como aprovado |

Quando um defeito confirmado passa a funcionar, o comando avisa e termina com erro, para o teste ser atualizado.

## Programas estragados ao acaso

```sh
python enlace-erp-lab/ferramentas/mutar.py CAMINHO_DO_INTERPRETADOR -n 10000
```

A mesma semente gera sempre os mesmos programas, enquanto os arquivos de origem não mudarem. `--parte 1/2` e
`--parte 2/2` dividem o trabalho.

## Desempenho

A medição roda um programa por vez e não faz parte da suíte. Os resultados e o comando estão em
[DESEMPENHO.md](DESEMPENHO.md).

## Escrever um teste

Um programa `.enlace` e um `.txt` de mesmo nome, com a saída, uma linha `--- erros`, os erros e `--- codigo N`. O
programa começa por `// recurso:` e `// esperado:`, que diz de onde vem o valor esperado. `// limites: --memoria 8 --ler <LAB>` executa com essas opções. `// argumentos:` (com `<LAB>`) e
`// entrada:` dão o que o programa recebe depois do nome e o que lê do teclado, com `\n` entre as linhas (e `\t` e `\r`). As outras opções estão no
começo de `ferramentas/validar.py`.

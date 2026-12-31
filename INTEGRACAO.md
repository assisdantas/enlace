# Enlace dentro de outro programa

A partir da v0.12, um sistema que já existe pode executar regras escritas em Enlace. O sistema carrega o programa, chama as funções dele com
valores e recebe o resultado. Um erro na regra chega como uma mensagem, e o sistema continua.

A biblioteca é um arquivo só, sem dependências: `enlace.dll` no Windows, `libenlace.so` no Linux e `libenlace.dylib` no macOS. Ela tem uma API em
C, que qualquer linguagem capaz de chamar C consegue usar. Há exemplos prontos em C, Python e Lazarus.

## Primeiro exemplo

A regra, em `desconto.enlace`:

```enlace
func desconto(total: decimal, cliente_antigo: booleano) -> decimal:
    se total > 1000.0 e cliente_antigo:
        retornar total * 0.1
    retornar 0.0
```

O programa em C que a executa:

```c
#include <stdio.h>
#include "enlace_api.h"

int main(void) {
    EnlaceInstancia *regras = enlace_criar();
    if (enlace_carregar_arquivo(regras, "desconto.enlace") != ENLACE_OK) {
        printf("%s\n", enlace_erro(regras));
        enlace_destruir(regras);
        return 1;
    }
    EnlaceValor *argumentos[2], *resultado;
    argumentos[0] = enlace_novo_decimal(regras, "1500.00");
    argumentos[1] = enlace_novo_booleano(regras, 1);
    if (enlace_chamar(regras, "desconto", argumentos, 2, &resultado) == ENLACE_OK)
        printf("Desconto: %s\n", enlace_texto(resultado));
    else
        printf("Erro na regra: %s\n", enlace_erro(regras));
    enlace_destruir(regras);   /* com todos os valores */
    return 0;
}
```

```saida
Desconto: 150
```

Um programa carregado assim não precisa de `principal`. Ele é conferido inteiro antes da primeira chamada: com um erro de tipo em qualquer
lugar, nada é executado.

## Obter a biblioteca

Os pacotes da v0.12 em diante trazem a biblioteca pronta e o arquivo `enlace_api.h`. A do Linux pede um sistema recente, como o Ubuntu 24.04; em um mais
antigo, compile-a. Para compilar, basta um compilador de C:

```text
Windows   gcc -std=c11 -O2 -shared -static-libgcc -fvisibility=hidden -DENLACE_BIBLIOTECA -o enlace.dll src/*.c -lm
Linux     gcc -std=c11 -O2 -shared -fPIC -fvisibility=hidden -DENLACE_BIBLIOTECA -o libenlace.so src/*.c -lm
macOS     cc -std=c11 -O2 -shared -fPIC -fvisibility=hidden -DENLACE_BIBLIOTECA -o libenlace.dylib src/*.c -lm
```

O programa em C só precisa do cabeçalho e da biblioteca:

```text
gcc -Isrc -o exemplo exemplo.c enlace.dll
```

A biblioteca e o programa precisam ser da mesma arquitetura. Um programa de 32 bits precisa da biblioteca compilada para 32
bits, que não vem nos pacotes. Em 32 bits, cabem perto de 200 tarefas ao mesmo tempo.

## Outras linguagens

| Linguagem | O que usar | Exemplo |
|---|---|---|
| C e C++ | [`enlace_api.h`](src/enlace_api.h) | [`exemplo.c`](examples/integracao/exemplo.c) |
| Python 3.8 ou mais novo | [`enlace.py`](examples/integracao/enlace.py), que converte os valores sozinho | [`exemplo.py`](examples/integracao/exemplo.py) |
| Lazarus e Free Pascal | [`enlace.pas`](examples/integracao/enlace.pas), com interfaces que se soltam sozinhas | [`exemplo_lazarus.lpr`](examples/integracao/exemplo_lazarus.lpr) |

Os três executam as mesmas regras, de [`regras.enlace`](examples/integracao/regras.enlace), e os testes conferem que o resultado é o mesmo.

Em Python:

```text
with Enlace("regras.enlace", memoria_mb=64, segundos=5) as regras:
    media = regras.chamar("preco_medio", Decimal("100"), 8)
```

`chamar` devolve uma cópia. Para um valor grande, ou que as regras alteram entre uma chamada e outra, `guardar` devolve o próprio valor, que fica no
Enlace:

```text
sistema = regras.guardar("abrir", "dados")
regras.chamar("vender", sistema, 10, 3)
```

No Lazarus, todo valor já funciona assim:

```text
Regras := AbrirEnlace('regras.enlace', 64, 5);
Media := Regras.Chamar('preco_medio', [Regras.Dinheiro(100), Regras.Inteiro(8)]);
```

## Erros

Toda função que devolve `int` responde com um destes códigos. Se não for `ENLACE_OK`, `enlace_erro` diz o motivo.

| Código | Significa | O que fazer |
|---|---|---|
| `ENLACE_OK` | Deu certo | |
| `ENLACE_ERRO` | Erro no programa em Enlace: ao carregar, ou durante a execução, sem um `tentar` que o capturasse | Mostrar a mensagem, que tem a linha |
| `ENLACE_USO` | Pedido inválido de quem chama: função que não existe, argumento de outro tipo, quantidade errada | Corrigir o sistema |
| `ENLACE_LIMITE` | Passou do limite de memória ou de tempo | Destruir a instância e criar outra |
| `ENLACE_ENCERRADA` | A instância terminou, nesta chamada ou antes: recursão sem fim ou falta de memória | Destruir a instância e criar outra |

- **Depois de `ENLACE_ERRO` em uma chamada, a instância continua**, e a próxima chamada funciona. O que a regra já tinha alterado continua alterado.
- **Se carregar falhar**, a instância terminou. Todos os erros de tipo vêm em uma mensagem só, um por linha.
- **Os argumentos são conferidos** antes de executar, inclusive o que há dentro de listas e tipos. A regra nunca recebe um texto onde espera um número.
- **Um erro esperado** fica melhor como valor: uma regra que devolve `Resultado<T, texto>` responde `Ok` ou `Erro`, e os dois são `ENLACE_OK`.
- **`enlace_endereco`** tem três respostas só dela, mostradas em [Tipos de módulos](#tipos-de-módulos).
- **Trate um código que você não conhece como erro.** Versões seguintes podem acrescentar outros; os que existem não mudam de número.
- **`enlace_encerrada`** diz se a instância ainda aceita chamadas.

## Valores

Um valor pertence à instância que o criou, e só serve nela.

| Em Enlace | Criar | Ler |
|---|---|---|
| `inteiro` | `enlace_novo_inteiro` | `enlace_inteiro` |
| `decimal` | `enlace_novo_decimal`, a partir de um texto como `"1234.56"` | `enlace_texto` |
| `booleano` | `enlace_novo_booleano` | `enlace_booleano` |
| `data` | `enlace_novo_data`, a partir de `"2026-12-31"` | `enlace_texto` |
| `texto` | `enlace_novo_texto` | `enlace_texto` |
| `Lista<T>` | `enlace_novo_lista` e `enlace_adicionar` | `enlace_tamanho` e `enlace_item` |
| um `tipo` do programa | `enlace_novo_tipo`, com os campos na ordem da declaração | `enlace_campo`, e `enlace_nome_do_campo` para listar |
| `Opcional` e `Resultado` | `enlace_novo_caso`, com `"Algo"`, `"Nada"`, `"Ok"` ou `"Erro"` | `enlace_nome` e `enlace_conteudo` |

- **`enlace_tipo`** diz o que um valor é, e `enlace_texto` mostra qualquer um como `imprimir` mostraria.
- **Decimais passam como texto** para continuarem exatos. Não converta de `double`: `0.1` já não é exato antes de chegar aqui.
- **Todos os textos são UTF-8.** Um texto fora de UTF-8 é recusado. No Windows, os argumentos de `main` em C não vêm em UTF-8, e um caminho com acento não seria
  encontrado: converta-os antes, como faz [`caixa.c`](enlace-erp-lab/integracao/caixa.c).
- **Soltar:** cada valor criado ou recebido é solto com `enlace_soltar`, inclusive o que `enlace_item`, `enlace_campo` e `enlace_conteudo` devolvem. Usar um
  valor para montar outro não o entrega: ele continua seu. `enlace_destruir` solta o que sobrou, e depois disso nenhum valor pode ser usado nem solto.
- **Textos devolvidos são da biblioteca:** o de `enlace_texto` vale até o valor ser solto ou o texto ser pedido de novo; os de `enlace_erro` e `enlace_saida`, até a
  próxima chamada. Copie o que precisar guardar.
- **Um valor recebido pode voltar em outra chamada**, sem cópia. É assim que um sistema guarda o estado das regras entre as chamadas.
- **Uma lista é a mesma dos dois lados:** se a regra a altera, `enlace_tamanho` mostra a mudança. Depois de usada, só o programa em Enlace pode alterá-la.
- **Funções e tarefas** devolvidas por uma regra só servem para ser passadas a outra chamada. As tarefas ainda em andamento no fim de uma chamada são canceladas.

## Tipos de módulos

Se o programa carregado importa outros, o que eles declaram é alcançado pelos apelidos, um depois do outro:

```text
enlace_chamar(regras, "vendas.p.novo", NULL, 0, &produto);
enlace_novo_tipo(regras, "vendas.p.Produto", campos, 2);
```

`vendas` é um apelido no programa, e `p`, um apelido dentro do módulo `vendas`. O que é `privado` em um módulo não é alcançado.

Para criar outro valor do mesmo `tipo` de um que você recebeu, `enlace_nome` não basta: ele devolve `Produto`, sem os apelidos. Peça o endereço:

```text
const char *endereco;
if (enlace_endereco(produto, &endereco) == ENLACE_OK)
    outro = enlace_novo_tipo(regras, endereco, campos, 2);
```

| Resposta | Significa |
|---|---|
| `ENLACE_OK` | `endereco` serve para `enlace_novo_tipo`, na mesma instância |
| `ENLACE_SEM_ENDERECO` | O valor não é de um `tipo` declarado no programa: é um número, uma lista, um `Algo`... |
| `ENLACE_PRIVADO` | O `tipo` é `privado` em um módulo. O valor pode ser lido e passado de volta, mas não criado de fora |
| `ENLACE_SEM_MEMORIA` | Faltou memória, e a instância terminou |
| `ENLACE_LIMITE` | Passou do limite de memória, e a instância terminou |
| `ENLACE_ENCERRADA` | A instância já tinha terminado |
| `ENLACE_USO` | Um dos dois argumentos é `NULL` |

- **Fora de `ENLACE_OK`**, `endereco` recebe `NULL`. O texto é da biblioteca e vale até o valor ser solto.
- **Se houver mais de um caminho**, vem o que tem menos apelidos e, entre esses, o primeiro em ordem alfabética, byte a byte. A ordem das importações não importa.
- **Não guarde o endereço** em arquivo ou banco de dados: ele muda se alguém trocar um apelido no programa.
- **Em Python**, é `valor.endereco`, e uma cópia que `chamar()` devolveu já volta para o tipo certo. **Em Lazarus**, é `Valor.Endereco`.

## Limites e permissões

Na linha de comando, um programa acessa o que você acessa. Aqui é o contrário: a regra não abre nenhum arquivo até o sistema autorizar a pasta.

```text
enlace_limitar(regras, 64, 5);                       /* 64 MB, e 5 segundos por chamada */
enlace_autorizar(regras, "tabelas", ENLACE_LER);
enlace_autorizar(regras, "saida", ENLACE_LER | ENLACE_GRAVAR);
```

- **A entrada e os argumentos do seu sistema não chegam à regra:** nela, `ler_linha()` dá sempre `Nada`, e `argumentos()`, uma lista vazia.
- **Os dois vêm antes de carregar**, e valem para a instância inteira. Um `0` em `enlace_limitar` é sem limite.
- **O arquivo do programa e os módulos na pasta dele** não precisam de autorização. Um módulo de fora dela, como `../comum/datas.enlace`, precisa.
- **A pasta autorizada é a que existe nessa hora.** Se ela for movida, ou se outra tomar o lugar dela, os acessos seguintes são recusados.
- **`enlace_carregar_texto`** recebe o programa em vez do arquivo, para regras guardadas em um banco de dados. O nome só aparece em mensagens, e os módulos
  importados precisam estar em uma pasta autorizada para leitura.
- **`imprimir` não escreve na tela.** `enlace_saida` devolve o que a última chamada escreveu.
- **Regras de quem você não confia** pedem também o isolamento do sistema. Um defeito do interpretador estaria dentro do seu processo.

## Threads e desempenho

- **Uma instância é usada por uma thread de cada vez.** Pode mudar de thread entre as chamadas. Instâncias diferentes rodam ao mesmo tempo, sem trava.
- **Carregue uma vez e chame muitas.** Carregar lê e confere o programa inteiro. Uma chamada custa cerca de 1 microssegundo no Linux e 25 no Windows, além da
  regra em si.
- **A pilha de quem chama pode ser pequena.** A regra roda em uma pilha própria.
- **Contas inválidas** com ponto flutuante não interrompem o sistema, mesmo no Lazarus, que liga essa interrupção.

## Todas as funções

| Função | O que faz |
|---|---|
| `enlace_versao()` | A versão da biblioteca |
| `enlace_criar()` | Uma instância vazia, ou `NULL` se faltar memória |
| `enlace_destruir(instancia)` | Solta a instância e todos os valores dela |
| `enlace_limitar(instancia, memoria_mb, segundos)` | Limites de memória e de tempo. O tempo vale para cada chamada, inclusive a que carrega o programa |
| `enlace_autorizar(instancia, pasta, acesso)` | Deixa ler ou gravar em uma pasta |
| `enlace_carregar_arquivo(instancia, caminho)` | Lê e confere um programa |
| `enlace_carregar_texto(instancia, nome, programa)` | O mesmo, com o programa em um texto |
| `enlace_chamar(instancia, funcao, argumentos, quantos, resultado)` | Executa uma função; a de um módulo é `"apelido.nome"`, com quantos apelidos forem precisos. O resultado pode ser `NULL` |
| `enlace_erro(instancia)` | O motivo da última falha |
| `enlace_saida(instancia)` | O que a última chamada escreveu com `imprimir` |
| `enlace_encerrada(instancia)` | `1` se a instância não aceita mais chamadas |
| `enlace_novo_inteiro(instancia, valor)` | |
| `enlace_novo_decimal(instancia, valor)` | De um texto com ponto, com até 38 dígitos |
| `enlace_novo_booleano(instancia, valor)` | |
| `enlace_novo_data(instancia, valor)` | De um texto `aaaa-mm-dd` |
| `enlace_novo_texto(instancia, valor)` | |
| `enlace_novo_lista(instancia)` | Uma lista vazia |
| `enlace_adicionar(lista, item)` | Põe um item no fim, até a lista ser usada |
| `enlace_novo_tipo(instancia, nome, campos, quantos)` | Um valor de um `tipo` do programa; o de um módulo é `"apelido.Nome"` |
| `enlace_novo_caso(instancia, caso, conteudo)` | `Algo`, `Ok` ou `Erro`; ou `Nada`, com `NULL` |
| `enlace_tipo(valor)` | `ENLACE_INTEIRO`, `ENLACE_TEXTO`, `ENLACE_LISTA` e os outros |
| `enlace_inteiro(valor)` | `0` se não for inteiro |
| `enlace_booleano(valor)` | `0` se não for booleano |
| `enlace_texto(valor)` | Qualquer valor, como texto |
| `enlace_nome(valor)` | O nome do `tipo`, sem apelido, ou do caso |
| `enlace_endereco(valor, &endereco)` | O nome com os apelidos, que `enlace_novo_tipo` aceita |
| `enlace_tamanho(valor)` | Quantos itens ou campos |
| `enlace_nome_do_campo(valor, posicao)` | A partir de 0 |
| `enlace_item(lista, posicao)` | A partir de 0, ou `NULL` se não existir |
| `enlace_campo(valor, nome)` | `NULL` se não existir |
| `enlace_conteudo(caso)` | O que há dentro de `Algo`, `Ok` ou `Erro` |
| `enlace_soltar(valor)` | Diz que o sistema não precisa mais do valor |

## Uma aplicação completa

[`loja.py`](enlace-erp-lab/integracao/loja.py) é uma loja em Python, com as vendas em SQLite, que usa o estoque, os descontos e as contas a receber de um pequeno ERP
escrito em Enlace. As regras chamadas estão em [`servico.enlace`](enlace-erp-lab/app/servico.enlace).

## O que ainda não existe

- Uma regra chamar uma função do sistema. Passe os dados como argumentos.
- Interromper uma chamada a partir de outra thread. Use o limite de tempo.
- Acesso a um campo por posição, e passar argumentos pelo nome.

Até a 1.0, a API pode mudar entre versões. O que mudar estará no [histórico](HISTORICO.md).

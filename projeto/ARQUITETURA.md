# Arquitetura do Enlace

Como o interpretador é hoje e para onde vai. O comportamento da linguagem está na
[referência](../LINGUAGEM.md); os motivos das escolhas, nas [decisões](DECISOES.md).

## Visão geral

O Enlace é um interpretador em C11, na pasta `src/`, sem dependências além da
biblioteca padrão. Um programa passa por fases em ordem, e só chega à execução sem nenhum erro.

```text
arquivo .enlace
   |  leitura      UTF-8, com ou sem BOM; CRLF vira LF
   v
 lexador           texto -> tokens; indentação vira início e fim de bloco
   v
 parser            tokens -> árvore; resolve 'importar' e junta os módulos
   v
 checador          percorre a árvore inteira e reúne todos os erros
   |               se houver algum, nada é executado
   v
 avaliador         executa a árvore, dentro da tarefa principal
   |
 escalonador       reveza as tarefas em uma única thread
```

## Componentes

| Arquivo em `src/` | Entrada principal | Responsabilidade |
|---|---|---|
| `enlace.h` | | Tipos e funções que as partes dividem entre si |
| `main.c` | `main` | Linha de comando |
| `instancia.c` | `enlace_rodar`, `enlace_executar` | Uma instância: abrir, carregar, executar e fechar |
| `api.c`, `enlace_api.h` | `enlace_chamar` | A biblioteca para outros programas. O cabeçalho é o único feito para ser usado de fora |
| `base.c` | `xmalloc`, `erro_fonte`, `ler_arquivo` | Memória da instância, diagnósticos e arquivos com nomes Unicode |
| `permissoes.c` | `aplicar_permissoes`, `abrir_autorizado` | Que arquivos o programa pode abrir |
| `lexador.c` | `lexar` | Tokens e indentação |
| `parser.c` | `parse` | Árvore (`Node`), com escapes e interpolação de textos |
| `modulos.c` | `mesclar_importado` | Junção dos módulos importados |
| `checador.c` | `checar_programa` | Nomes, tipos, argumentos, exaustividade; escopos em `EscopoTipo` |
| `analise.c` | `criar_simbolo`, `usar_simbolo` | Nomes do programa e descrição da linguagem, para editores |
| `sugestoes.c` | `considerar`, `voce_quis_dizer` | O nome mais parecido com um que não existe |
| `formatador.c` | `formatar_arquivo` | Reescreve os espaços do programa, sem tocar nos tokens |
| `valores.c` | `value_retain`, `value_release` | Contagem de referências, escopos (`Env`), comparação e texto de `Value` |
| `ciclos.c` | `liberar_ciclos`, `acompanhar` | Liberação de valores que se referem em círculo |
| `decimal.c` | `dec_somar`, `dec_dividir`, `dec_arredondar` | Contas com o decimal exato, em 256 bits |
| `datas.c` | `data_montar`, `data_partes` | Calendário |
| `avaliador.c` | `avaliar`, `executar`, `chamar_funcao` | Execução da árvore e erros |
| `biblioteca.c` | tabela `BUILTINS` | Funções embutidas, usadas pelo checador e pela execução |
| `tarefas.c` | `escalonador_rodar`, `trocar_para` | Troca de contexto cooperativa |

Uma função que só um arquivo usa é `static`. As que outros usam são declaradas em `enlace.h`, no grupo do seu arquivo. As pequenas
e chamadas o tempo todo ficam inteiras ali, para que a divisão não custe velocidade.

## Regras que sustentam o projeto

- **`Value` pequeno, `avaliar` enxuta.** Os dois são pagos em cada nível de recursão (D48). O que só um tipo usa fica na `union` de
  `Value`: conferir `tipo` antes de ler. Meça com `gcc -fstack-usage`, também com `-fsanitize=address`.
- **Tudo ou nada.** Com um erro de tipo, nenhuma instrução é executada.
- **Na dúvida, aceitar.** O checador não recusa o que não sabe, mas recusa o que sabe estar errado.
- **Posse dos valores.** Ler de um recipiente devolve uma referência nova; guardar consome a
  recebida. Todo código novo segue essa regra.
- **Arquivo pedido pelo programa só abre por `abrir_autorizado`** (D65). `abrir_arquivo` é para o que quem executa escolheu.
- **Erro não vaza recurso.** O que está em uso durante a execução de um bloco fica registrado na
  tarefa, para ser liberado quando um erro salta para o `capturar`.
- **Limite aplicado ao guardar.** O checador deixa no nó de cada atribuição e de cada `retornar` o tipo escrito na anotação, e o
  avaliador ajusta o valor a ele em `no_limite`. Campos e parâmetros usam a própria declaração. O valor em si não leva limite nenhum.
- **Nenhuma conta em ponto flutuante**, fora de `seno`, `cosseno`, `log`, `log10` e potência com expoente que não é inteiro.
- **Nenhuma variável global que mude.** O estado da instância fica em `Enlace`, que toda função recebe como `en`; o de
  uma chamada, na `Tarefa`.
- **Uma só fonte da linguagem.** Nenhuma ferramenta reimplementa as regras do interpretador.

## Instâncias

`enlace_rodar` cria uma instância, executa ou confere um arquivo e devolve o código de saída. Várias podem existir no mesmo
processo, uma depois da outra ou em threads diferentes ao mesmo tempo ([D34](DECISOES.md)).

- **Saída e erros** vão para os arquivos que quem chamou escolheu. Cada `imprimir` escreve a linha inteira de uma vez.
- **Encerramento:** um erro fatal passa por `encerrar`, que volta para `enlace_rodar` de qualquer ponto. Nada chama `exit`,
  fora de `main`. Dentro de uma tarefa, a volta passa pelo escalonador, porque a pilha é outra.
- **Memória:** todo bloco de `xmalloc` fica numa lista da instância. `enlace_fechar` devolve o que sobrou, inclusive ciclos e o que um
  erro abandonou. `free` direto não serve para esses blocos: use `xfree`.
- **Limites de uso** ([D60](DECISOES.md)): `enlace_rodar` recebe `LimitesDeUso`. Com limite de memória, cada bloco guarda antes dele o
  próprio tamanho, por um caminho separado em `base.c`. Para o tempo, `passo` conta instruções e olha o relógio a cada 64. Na
  carga, conta tokens, nós, nomes trocados e procuras por nome, que são a parte que cresce com o quadrado do programa. Todo laço em C
  cujo tamanho depende dos dados, e não só do que já está na memória, precisa chamar `passo`.
- **O que continua dividido** é do processo: pasta de trabalho e arquivos em disco.

`testes/instancias.sh` roda a suíte em sequência e em oito threads, e confere os resultados e a memória devolvida.

## Biblioteca

A API ([D66](DECISOES.md)) usa a mesma instância em várias chamadas. O guia de uso é [INTEGRACAO.md](../INTEGRACAO.md).

- **Cada chamada é uma execução completa.** `enlace_executar` prepara o escalonador, roda uma função de `api.c` como a tarefa principal e o desfaz, porque a chamada
  seguinte pode vir de outra thread. Tarefas que sobram são canceladas, como no fim de `principal`.
- **Dois tipos de erro.** O que `tentar` capturaria acaba a tarefa principal com o estado `FALHOU`: tudo é solto, e a instância continua. O que passa por
  `encerrar` (limites, falta de memória, pilha) abandona o que estava em andamento: a instância só serve para ser destruída.
- **Fora de uma tarefa** só rodam operações que não executam código do programa. Se faltar memória nelas, `encerrar` cai no `setjmp` de `SE_FALTAR_MEMORIA`.
- **O que vem de fora é conferido em `serve_inteiro`**, sem recursão, contra os tipos declarados: o checador só viu o programa. Os tipos calculados ali são soltos no
  fim, para que chamar muitas vezes não acumule memória.
- **Saída e erros** ficam em `texto_saida` e `texto_erros`, porque `saida` e `erros` são `NULL`. Escreva erros sempre com `escrever_erros`. O texto dos erros não conta para o
  limite de memória, e tem espaço reservado para a mensagem de falta de memória.
- **`main.c` fica vazio** com `-DENLACE_BIBLIOTECA`. Com `-fvisibility=hidden`, só o que está no cabeçalho é visível.

`testes/api.sh` confere resultados e mensagens, recusa cada pedido de memória, sorteia usos errados e usa oito threads. `testes/integracao.sh` compila a biblioteca, roda
os exemplos e compara os símbolos visíveis com o cabeçalho.

## Troca de tarefas

| Sistema | Mecanismo |
|---|---|
| Windows | Fibers |
| Linux e macOS, em x86-64 e ARM64 | Troca de pilha própria |
| Outros processadores | Threads que se alternam, uma por vez |

Os três são testados a cada alteração. Nenhum usa função obsoleta do sistema.

### Execução e registro

Uma tarefa tem duas partes ([D62](DECISOES.md)):

- **`Tarefa`** é a execução: pilha, tratadores de erro, `vivos` e escopo. É liberada assim que acaba.
- **`Registro`** é o que as variáveis guardam (`V_TAREFA`): estado e, no fim, o resultado ou o texto do erro. Começa com um `RcList`, e por isso é contado,
  solto e procurado em círculos pelo mesmo código de uma lista.

Regras de `tarefas.c`:

- **Uma tarefa está em uma fila só**, ou em nenhuma, enquanto roda: `prontas`, ou a `espera_por_ela` de outra. `sair_da_fila` serve para as duas.
- **Toda execução acaba em `terminar`**: função que terminou, erro, cancelamento e fim de `principal`. Ali se guarda o resultado, se acorda quem esperava e
  se solta o que a tarefa usava, dos valores mais novos aos mais antigos, e por fim escopo e pilha. Nunca é a tarefa que está rodando, e nada ali
  executa código do programa. Um bloco de limpeza da linguagem, se vier, é chamado desse ponto.
- **Um erro que ninguém captura** salta para `Tarefa.falha`, na base da pilha. Só na `principal` ele encerra o programa.
- **`falhas`** lista, na ordem em que ocorreram, as que `esperar` não entregou. Não conta como referência: quando a última some, `enterrar` deixa o
  registro vivo para o relato (`relatar_depois`), e a troca de tarefa seguinte o escreve. `relatar_falhas` não pede memória.
- **`Tarefa` é um nome comum para o parser.** Quem decide se é o tipo da linguagem é `resolver_nomes`, no checador, que sabe o que cada arquivo declara.

`testes/modulos.sh` pede o mesmo módulo por vários caminhos, atalhos e pastas, com um interpretador que conta os arquivos abertos (`contar_leituras.c`).

`testes/permissoes.py` sorteia caminhos para sair das pastas autorizadas, com atalhos e nomes especiais do Windows, e confere o disco depois.

**Abertura com restrição** ([D72](DECISOES.md)): um caminho conferido é só um texto, e outro processo pode mudar o que ele indica. Por isso `abrir_em` não abre pelo
nome. Ele abre a pasta autorizada, confere que é a mesma do começo, pela identidade que o sistema dá a ela, e chega ao arquivo a partir dali:

- **Linux e macOS:** uma parte do caminho de cada vez, com `openat` e `O_NOFOLLOW`. Um caminho real não tem atalhos; se um aparece, foi posto depois.
- **Windows:** a pasta autorizada fica aberta de um jeito que ninguém pode movê-la; a pasta do arquivo é aberta e conferida; e o arquivo é aberto **dentro** dela, com
  `NtCreateFile`. Pelo caminho não serviria: uma pasta vazia pode virar uma junção mesmo enquanto está aberta.
- **Gravação:** o conteúdo antigo só é apagado depois da conferência.
- **Entre abrir e fechar esses arquivos** nada pode pedir memória, porque a falta dela abandonaria o que está aberto.

`testes/trocas.sh` faz o papel do outro processo. Troca e move pastas antes de cada chamada ao sistema, desfaz em outra, e depois repete com um fio que não para.
Um controle abre do jeito antigo e precisa ser furado; senão, o teste não provaria nada. Com `-f`, testa os fontes de outra versão: os da v0.12.0 falham.

`testes/tarefas.py` compara programas sorteados com um modelo do escalonador escrito à parte, em Python.

## Memória

Textos, listas, valores de `tipo` e escopos têm um contador de referências. Copiar uma lista copia o ponteiro para
o mesmo bloco, e por isso uma alteração aparece em todas as variáveis que a guardam.

- **`RcList.mudancas`** conta as vezes em que um item saiu ou mudou de posição, e `para cada` a confere no fim de cada volta ([D74](DECISOES.md)). Tire itens só por
  `rclist_remove_at`, e aumente o contador ao reordenar.
- **Escopos de bloco** são criados e liberados a cada uso, para que um laço longo não acumule memória.
- **Saltos** (`retornar`, `?` e erros) abandonam blocos pela metade. O que eles seguravam fica na pilha `vivos`
  da tarefa, e quem recebe o salto libera.
- **A liberação usa uma fila**, não recursão, para suportar estruturas encadeadas longas. A cópia, a comparação e a conversão em texto também não
  usam recursão. A comparação, depois de mil pares, passa a anotar os que já viu ([D61](DECISOES.md)).
- **Função guardada na própria variável do escopo que ela captura** formaria um ciclo. Esse elo é tratado à parte
  e não conta como referência.
- **Os outros ciclos** ficam para `ciclos.c` ([D58](DECISOES.md)). Entre duas instruções, ele desconta de cada contador as referências que
  vêm de dentro do próprio conjunto acompanhado. Quem fica sem nenhuma de fora, e não é alcançado por quem tem, é liberado.
  - Só são acompanhados os valores que podem formar um círculo. Ao guardar algo em uma lista ou `tipo`, use `rclist_push` ou `rclist_trocar`,
    que cuidam disso.
  - Toda referência guardada em uma lista ou escopo precisa estar no contador. A que falta faria um valor em uso ser liberado; a que sobra só
    o mantém vivo.
  - Compilar com `-DENLACE_CICLOS_SEMPRE` faz a procura a cada instrução. É assim que o GitHub testa, com o detector de erros de memória.
- **Expressões** também usam a pilha `vivos` ([D59](DECISOES.md)). Quem calculou um valor e ainda vai avaliar outra coisa chama `segurar`, e depois
  `largar`, para voltar a ser o dono. `chamar_funcao` e `aplicar_limite` ficam com o que recebem, mesmo quando dão erro.

## Chamadas, saltos e erros

- `retornar` e `?` usam uma pilha de `setjmp`/`longjmp`; `tentar` usa outra. As duas pertencem à tarefa.
- **Limite de chamadas:** 512 por tarefa (`MAX_PROFUNDIDADE`). `checar_pilha` encerra o programa antes, com a mesma
  mensagem, se a pilha C de 8 MB da tarefa estiver no fim. Os argumentos ficam em `alloca`, para manter pequeno o
  quadro de `avaliar`.
- **`relancar`:** durante o `capturar`, o `tentar` continua na pilha, marcado como usado. Assim, um `tentar`
  aninhado não interfere no erro externo.
- **`setjmp` no Windows de 64 bits recebe quadro nulo** (`_setjmp(buf, NULL)`). Com o endereço do quadro, `longjmp` desfaz a
  pilha como numa exceção de C++. Isso é lento e derrubava o programa de vez em quando em código otimizado. Até a v0.7, o
  contorno era compilar `executar` e `chamar_funcao` sem otimização.

O custo de uma chamada não depende do tamanho do programa: cada nó lembra onde achou a função, o método ou o tipo (`Node.achado`, D64). Como o nó é de
uma instância só, isso não é estado compartilhado.

## Escolhas do parser e do checador

- **Função criada no lugar é uma só expressão.** Dentro de parênteses o lexador não emite fim de linha, então não há
  como delimitar um bloco ali.
- **Apelidos** valem por arquivo (`inicio_aliases`) e são resolvidos depois de cada declaração lida, por `renomear_nos`,
  que sabe quais variáveis locais os escondem.
- **Diagnósticos:** erros anteriores à execução passam por `erro_fonte` (interrompe a leitura) ou `erro_tipo` (continua),
  sempre com um código. `arquivo_atual` diz o arquivo; cada nó guarda o seu. `--verificar` mostra a lista e encerra antes de
  criar a tarefa principal.
- **`tarefa`** calcula função, objeto e argumentos ao agendar (`agendar_tarefa`) e os guarda em um escopo da tarefa, que não alcança o de quem a criou.
- **Módulos** são juntados na leitura: cada declaração recebe um nome interno, `3.nome`, com o número do arquivo, ou `3::nome` se é `privado` ([D70](DECISOES.md)).
  Nenhum dos dois pode ser escrito no código. `apelido.nome` vira o nome interno assim que é lido (`nome_de_modulo`). Cada arquivo entra uma vez, e os apelidos
  dele ficam em `Arquivo.apelidos`, onde `nome_por_caminho` os segue para a biblioteca, e `caminho_ate` faz o contrário.
- **Nomes nas mensagens:** `imprimir` usa `nome_simples`, e as mensagens, `nome_mostrado` ou `tipo_nome_legivel`, que acrescentam o arquivo se houver outro tipo com o
  mesmo nome. Nunca mostre `decl->str`, `dono` ou `t->nome` direto: são nomes internos. Os erros saem pela ordem dos caminhos, e um círculo é acusado depois da
  leitura, em cada `importar` que faz parte dele (`acusar_ciclos`): a ordem das importações não muda a saída.
- **Isolamento dos módulos** ([D63](DECISOES.md)): depois da junção, um nome interno só pode ter vindo do próprio módulo ou de um `importar`, e um nome simples só vale
  no arquivo da declaração. `visivel` confere isso, comparando `decl->arquivo` com o arquivo em que o nome está escrito. Para procurar um tipo por um nome
  **escrito**, use `achar_tipo_escrito`; `achar_tipo_decl` é para um tipo já resolvido. Um `apelido.nome` que não existe fica como foi escrito, e
  nenhuma declaração tem esse nome. Se o programa declara um nome de função embutida, `separar_embutidas` faz os módulos
  chamarem `::nome`.
- **Registro de módulos** ([D70](DECISOES.md)): `en->arquivos`, um por arquivo, reconhecido pelo caminho real (`identificar_arquivo`) e lido uma vez. O programa é o
  0, e não tem caminho real se veio de um texto. O caminho pedido parte da pasta real de quem importa; o do programa, da pasta pela qual ele foi chamado. O arquivo
  aberto é o do caminho real, e com restrição passa por `abrir_em`. `pilha_importacao` tem os que estão sendo lidos: um deles de novo é um círculo.
- **Como um arquivo é mostrado** (`registrar_modulo`): a partir da pasta do programa, como quem executa a escreveu. Só aparece um caminho inteiro se o programa foi
  chamado por um; sem relativo, aparece o final que distingue. `--analisar` e o formato JSON sempre dão um caminho que o editor pode abrir.
- **Tipo desconhecido** (`TB_DESCONHECIDO`) é compatível com qualquer outro. É o caso do `T` de um `tipo` com
  parâmetro e dos itens de `[]` sem anotação.
- **O checador** para em 256 erros. Cada função é conferida separadamente, a partir das assinaturas das outras.

## Programas malformados e falta de memória

`testes/malformados.sh` compila o interpretador junto com o teste e não abre um processo por programa: são cerca de 1.400 programas por
segundo.

- **Falta de memória:** cada programa da suíte roda de novo para cada pedido de memória que faz (até 1.500 pontos por
  programa), com aquele pedido recusado. Precisa terminar com `erro: sem memória` e código 1.
- **Falta de tempo:** o mesmo, com um relógio falso que acaba em cada passo, da leitura do arquivo ao fim da execução. Precisa terminar com
  código 3.
- **Malformados:** trechos dos programas são apagados, repetidos, trocados, misturados e aninhados. Cada resultado é conferido
  e executado. Um limite de memória encerra os que ficariam em laço sem fim.
- **Em todos os casos,** o interpretador não pode cair, precisa devolver toda a memória, e o que `--verificar` aceita não pode ser
  recusado por erro de tipo na execução.

Os programas são divididos entre até quatro processos, um por núcleo: cada um interrompe todos os programas em uma parte dos pontos, e depois sorteia programas só dele.
Em um processo só, com os detectores de memória, essa parte fixa levaria mais de meia hora.

No GitHub ([`malformados.yml`](../.github/workflows/malformados.yml)), roda dois minutos a cada mudança e uma hora por semana, com
detectores de erro de memória.

## Páginas do site geradas dos documentos

| Documento, que é a única fonte | Página |
|---|---|
| `LINGUAGEM.md` | `docs/referencia/` |
| `MUDANCAS.md` | `docs/mudancas/` |
| `INTEGRACAO.md` | `docs/integracao/` |
| `ROADMAP.md` | `docs/versoes/` |
| `projeto/AUDITORIA.md` | `docs/auditoria/` |

`testes/paginas.py` gera todas com o modelo `testes/pagina.modelo.html`. Ele também confere:

- os exemplos da referência, das mudanças, do README e da página inicial produzem a saída mostrada;
- toda palavra reservada e função embutida do interpretador está documentada;
- a lista de versões da página inicial é igual à tabela de `ROADMAP.md`;
- `MUDANCAS.md` tem uma seção para cada versão, inclusive a atual;
- a contagem de defeitos da auditoria é a das tabelas;
- os links entre documentos existem, e as páginas estão em dia;
- que o site e o README citam a versão atual do Enlace e da extensão do VS Code.

## Limites da arquitetura atual

| Limite | Consequência | Versão |
|---|---|---|
| Uma regra não chama funções do sistema que a executa | Os dados vão todos como argumentos | A definir (D66) |
| Em 32 bits, perto de 200 tarefas ao mesmo tempo | Cada uma reserva 8 MB de endereços; passar disso é um erro que encerra a instância | – |

## Ferramentas

A extensão do VS Code pergunta tudo ao próprio interpretador: erros, nomes, tipos e formatação. Ela seleciona e apresenta; nunca
decide se um programa está certo. Quando houver um segundo editor, essa parte vira um servidor de linguagem, usado pelos dois
([D41](DECISOES.md)).

```text
enlace (C)  --análise em JSON-->  extensão do VS Code
```

O desenho completo está em
[`ferramentas/ARCHITECTURE.md`](ferramentas/ARCHITECTURE.md).

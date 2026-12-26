# Interpretador Enlace em C

Interpretador de referência em C puro (C11), sem nenhuma dependência além
da libc padrão. Compila com `gcc`/`clang`/MSVC e roda como binário nativo
— nenhum runtime externo instalado na máquina alvo.

**Decisão de design**: Enlace permanece uma linguagem **interpretada** (não
compilada pra binário nativo por programa). Isso garante portabilidade de
verdade — o mesmo `.enlace` roda idêntico em qualquer SO onde exista o
interpretador, sem passo de build por plataforma. Veja a seção 7 de
`enlace-especificacao.md` pro raciocínio completo.

## Build

```bash
gcc -std=c11 -Wall -Wextra -O2 -o enlace enlace.c
```

Windows com MinGW/MSYS2 (mesmo comando, só troca o nome do binário):
```powershell
gcc -std=c11 -Wall -Wextra -O2 -o enlace.exe enlace.c
```

Um único arquivo (`enlace.c`), sem Makefile, sem `.h` separados.

## Uso

```bash
./enlace examples/05_faturas.enlace
```

## Novidades desta versão

### 1. Checador de tipos estático

Antes de executar qualquer instrução, o interpretador roda uma passada
completa de checagem de tipos sobre a árvore sintática inteira. Se
encontrar problema, **nada é executado** — todos os erros são reportados
de uma vez, com número de linha, e o programa sai com código 1.

O que é pego hoje:
- variável ou função usada sem ter sido definida (typo em nome);
- número de argumentos errado em chamada de função ou construtor de `tipo`;
- `inteiro` operado com `decimal` sem conversão explícita (`+`, `-`, `*`,
  `/`, `%`);
- acesso a campo que não existe num `tipo` (struct);
- `combinar` não exaustivo sobre `Opcional`/`Resultado` (falta `Algo`/`Nada`
  ou `Ok`/`Erro`, sem curinga `_` cobrindo o resto);
- operador `?` usado em algo que não é `Opcional`/`Resultado`.

Veja `examples/07_com_erros.enlace` — um programa com 6 erros de propósito
diferentes. Rodando:

```bash
./enlace examples/07_com_erros.enlace
```

produz os 6 erros com linha exata, e código de saída 1, **sem imprimir
nada** — nenhuma instrução chega a rodar. É a demonstração concreta da
promessa da especificação: "mecanismos que previnem falhas críticas antes
mesmo do programa rodar".

**Limitações conscientes desta primeira versão do checador**: compatibilidade
de tipo é "frouxa" quando a inferência não tem certeza (evita bloquear
código válido por falso positivo); não há checagem de ownership/uso-após-
-mover ainda; genéricos aninhados profundos (`Lista<Opcional<Lista<T>>>`)
são checados só estruturalmente, sem unificação completa.

### 2. Lexador aceita listas multi-linha

Antes, `[...]` precisava caber numa linha só (mesma limitação do
tokenizador do Python). Agora o lexador rastreia a profundidade de `()` e
`[]` abertos: enquanto profundidade > 0, quebras de linha não fecham a
linha lógica nem dependem de indentação — exatamente como Python/JS fazem
dentro de parênteses. Veja `examples/06_lista_multilinha.enlace`.

## Arquivos

- `enlace.c` — lexador, AST, parser, checador de tipos, avaliador, `main`.
- `examples/*.enlace`:
  - `01_ola.enlace` — interpolação de texto básica.
  - `02_opcional.enlace` — `Opcional` (`Algo`/`Nada`) buscando num registro.
  - `03_resultado.enlace` — `Resultado` com propagação de erro via `?`.
  - `04_lacos.enlace` — `para cada` / `enquanto`.
  - `05_faturas.enlace` — `tipo` + `Resultado` + `combinar` + `para cada`.
  - `06_lista_multilinha.enlace` — mesmo cenário de `05`, mas com a lista
    literal quebrada em várias linhas.
  - `07_com_erros.enlace` — 6 erros de tipo propositais, pra ver o
    checador em ação.
  - `08_listas_mutaveis.enlace` — `adicionar`/`remover`/atribuição por índice/
    `ordenar`/`inverter`, aliasing de lista compartilhada, e a stdlib básica de
    texto/matemática (ver seção 12 de `LINGUAGEM.md`).
  - `09_closures.enlace` — funções anônimas (`func(x): ...`) fechando sobre variável
    local, `map` com callback inline, argumentos nomeados, valores default e varargs
    (ver seção 14 de `LINGUAGEM.md`).
  - `10_metodos_e_generics.enlace` — métodos em `tipo` (`func nome(self: T, ...) em T:`)
    e `tipo Pilha<T>(...)` genérico (ver seção 14 de `LINGUAGEM.md`).
  - `11_modulos.enlace` + `lib_geometria.enlace` — `importar "..." como apelido`, chamada
    de função e construção de `tipo` qualificadas (`apelido.nome`).
  - `12_tentar_capturar.enlace` — `tentar/capturar` sobre índice fora dos limites e
    divisão por zero, continuando a execução normalmente depois.
  - `13_tarefas.enlace` — produtor/consumidor cooperativo com `tarefa`/`ceder`.
  - `14_fase7.enlace` + `lib_privado.enlace` — slicing de lista, `relancar`, módulo com
    declaração `privado`, e a stdlib nova (arquivo, aleatório, log10).

## Gerenciamento de memória e listas mutáveis (Fase 1 do roadmap)

- **Reference counting**: `Value`/`Env` deixaram de vazar tudo. Strings e o bloco
  compartilhado de lista/struct/tagged (`RcList`) são refcontados; escopos de bloco
  (`se`/`enquanto`/`para cada`/`combinar`) são liberados a cada iteração, não só no fim
  da função — um laço de milhões de iterações roda com memória estável. Duas lacunas
  conscientes (ciclos de referência, e blocos ativos no momento de um `retornar`
  antecipado) estão documentadas na seção 14 de `LINGUAGEM.md`.
- **Listas agora mutam**: `adicionar(lista, valor)`, `remover(lista, indice)`,
  `lista[i] = valor`, `ordenar(lista)`, `inverter(lista)` — todas in-place, visíveis em
  qualquer alias da mesma lista (mutação por referência compartilhada).
- **Stdlib básica**: builtins de texto (`maiusculo`, `minusculo`, `aparar`, `contem`,
  `substituir`, `dividir_texto`, `unir_texto`) e matemática (`abs`, `piso`, `teto`,
  `arredondar`, `raiz`, `potencia`, `minimo`, `maximo`), registrados numa tabela central
  (`BUILTINS[]` em `enlace.c`) — adicionar um builtin novo é uma linha só.
- **Bug corrigido**: `inteiro / inteiro` agora produz `inteiro` truncado tanto em tempo
  de execução quanto no checador de tipos (antes o valor real era `decimal` mas o tipo
  inferido dizia `inteiro`).

Isso é a Fase 1 de um roadmap maior rumo a uma linguagem mais completa (closures,
módulos, tratamento de erro genérico, concorrência real). Fases futuras ficam para
sessões seguintes.

## Funções de primeira classe (Fase 2 do roadmap)

- **Closures de verdade**: `func(x: inteiro64) -> inteiro64: x + base` como expressão
  fecha sobre o `Env` vivo do escopo onde aparece — captura variável local, sobrevive ao
  retorno da função que a criou. Corpo é sempre uma única expressão com retorno
  implícito (sem forma de bloco — ver seção 14 de `LINGUAGEM.md` pro porquê).
- **Ciclo de auto-captura resolvido**: guardar um fecho na própria variável do escopo que
  ele fecha (o padrão mais comum) não vaza mais — tratado como caso especial na
  contagem de referência (ciclos indiretos entre dois fechos continuam não detectados).
- **Argumentos nomeados, valores default e varargs**: tanto em chamada de função quanto
  em construção de `tipo` (campos nomeados, inclusive fora de ordem).

Ver `examples/09_closures.enlace`.

## Métodos e generics de usuário (Fase 3 do roadmap)

- **Métodos em `tipo`**: `func nome(self: TipoDono, ...) em TipoDono:` — chamado como
  `instancia.nome(args)`, reaproveitando a sintaxe `em` que antes era só aceita e
  descartada. `self` é um parâmetro explícito comum, não palavra reservada.
- **`tipo` genérico**: `tipo Pilha<T>(itens: Lista<T>)` — `T` vira compatível com
  qualquer tipo dentro dos campos desse `tipo`; não há unificação real nem propagação
  do parâmetro genérico pra métodos declarados separadamente (ver seção 14 de
  `LINGUAGEM.md` pro que isso implica na prática).

Ver `examples/10_metodos_e_generics.enlace`.

## Módulos (Fase 4 do roadmap)

- `importar "caminho/arquivo.enlace" como apelido` no topo do arquivo — funções e `tipo`s
  do arquivo importado ficam acessíveis como `apelido.nome`. Caminho resolvido relativo
  ao diretório de trabalho do processo. Importação cíclica é erro fatal de parse.

Ver `examples/11_modulos.enlace` + `examples/lib_geometria.enlace`.

## Tratamento de erro genérico (Fase 5 do roadmap)

- `tentar: bloco capturar erro: bloco` — captura exceções lançadas dentro do `tentar`,
  mesmo vindas de várias chamadas de função abaixo. Convertidos de fatal (`exit(1)`) pra
  capturável: índice fora dos limites, campo/método inexistente, `combinar` não
  exaustivo, `'para cada'` sobre não-lista, valor não chamável, e divisão/módulo inteiro
  por zero (bug novo corrigido — antes disso podia derrubar o processo com `SIGFPE`).
  Erros de contrato de builtin e do próprio interpretador continuam sempre fatais.
  **Limitação real**: uma exceção que atravessa N chamadas de função aninhadas vaza um
  `Env` por chamada no meio do caminho (o `longjmp` pula a limpeza normal) — bem mais
  visível que o leak já documentado do `retornar` antecipado. Ver seção 14 de
  `LINGUAGEM.md`.

Ver `examples/12_tentar_capturar.enlace`.

## Concorrência cooperativa (Fase 6 do roadmap)

- `tarefa expr` enfileira uma nova tarefa (corrotina com pilha C própria — Fiber API no
  Windows, `ucontext.h` no POSIX) sem rodar na hora; `ceder` devolve o processador pro
  escalonador round-robin, que retoma a próxima tarefa pronta exatamente de onde ela
  parou. `principal()` roda como só mais uma tarefa — quando termina, o processo sai na
  hora e tarefas pendentes são abandonadas (igual goroutine em Go sem `WaitGroup`).
- Cooperativo numa única thread, não paralelismo real — por isso o reference counting da
  Fase 1 continua seguro sem operações atômicas: só uma tarefa roda por vez, o mundo só
  muda entre um `ceder` e o próximo.
- Backend Windows (Fiber API) testado nesta sessão; backend POSIX (`ucontext.h`)
  implementado por simetria mas não validado em Linux/macOS ainda.

Ver `examples/13_tarefas.enlace`.

## Fase 7 — correções e lacunas de baixo risco

- **Vazamento do `tentar/capturar` corrigido**: de ~350MB pra ~21MB no mesmo teste de 200
  mil lançamentos através de 3 níveis de chamada (ver seção 14 de `LINGUAGEM.md`).
- **`relancar`**: propaga o erro capturado pro `tentar` externo seguinte, só dentro de um
  bloco `capturar`.
- **Slicing de lista**: `lista[ini:fim]`, `lista[:fim]`, `lista[ini:]`, `lista[:]` — cria
  lista nova, índices fora dos limites são recortados em vez de erro.
- **Stdlib maior**: `ler_arquivo_texto`/`escrever_arquivo_texto`, `agora_ms`,
  `aleatorio`/`aleatorio_inteiro`, `seno`/`cosseno`/`log`/`log10`.
- **`privado`**: `privado func`/`privado tipo` não é exportado por `importar` (continua
  chamável por nome comum dentro do próprio arquivo).

Roadmap restante (generics reais, coletor de ciclos, paralelismo com threads do SO,
herança/interfaces) documentado em detalhe pra sessões futuras — cada um é, sozinho, do
tamanho de uma fase inteira anterior, com risco alto o suficiente pra merecer sessão
dedicada e bateria de stress test própria.

Ver `examples/14_fase7.enlace` + `examples/lib_privado.enlace`.

## Confirmando portabilidade sem dependências

```bash
ldd enlace
```
No Linux, deve mostrar só `libc.so.6` — nenhum Python, nenhuma VM.

## Próximos passos naturais

- Checagem de ownership (uso-após-mover) no mesmo checador estático.
- Bytecode + máquina virtual registrada, se performance virar gargalo real
  (mantendo portabilidade, sem reintroduzir codegen nativo por plataforma).
- Mensagens de erro com sugestão ("você quis dizer 'imprimir'?").

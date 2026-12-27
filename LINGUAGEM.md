# A linguagem Enlace — referência do estado atual

Este documento descreve a linguagem Enlace **exatamente como o interpretador `enlace.c`
a implementa hoje** — não a especificação/visão de longo prazo, nem features planejadas.
Sempre que o comportamento real diverge do que a sintaxe sugere, ou uma feature é aceita
mas não tem efeito, isso é sinalizado explicitamente na seção **Observações de
implementação**.

Palavras-chave e mensagens de erro são em português; os exemplos funcionais ficam em
`examples/*.enlace`.

## 1. Estrutura de um programa

Um arquivo `.enlace` é uma sequência de declarações de topo, cada uma sendo `func` ou
`tipo`, opcionalmente precedidas de `importar` (módulos, ver seção 14). O arquivo
executado deve conter uma função `principal()`, o ponto de entrada:

```enlace
tipo Cliente(codigo: inteiro64, nome: texto)

func buscar_cliente(codigo: inteiro64, base: Lista<Cliente>) -> Opcional<Cliente>:
    ...

func principal():
    ...
```

Se `principal` não existir, o interpretador aborta com `erro: função 'principal' não
encontrada` antes mesmo de rodar o checador de tipos.

## 2. Léxico

- **Indentação significativa**, estilo Python: blocos são abertos/fechados por
  aumento/diminuição do nível de indentação (tabs contam como 4 colunas). Indentação
  inconsistente é erro fatal de lex.
- Dentro de `(...)` ou `[...]`, quebras de linha **não** fecham a linha lógica e não
  disparam regras de indentação — permite listas e chamadas multi-linha
  (`examples/06_lista_multilinha.enlace`).
- Quebras de linha podem ser LF ou CRLF (Windows). O arquivo deve ser UTF-8, com ou sem BOM.
- Comentários: `// até o fim da linha`. Não há comentários de bloco.
- Identificadores aceitam acentuação (qualquer byte ≥ 0x80 é tratado como parte de
  identificador — não há validação de UTF-8 real, é um teste de byte alto).
- O acento faz parte do nome: `preço` e `preco` são diferentes. Para evitar confusão, declarar um
  nome que só difere no acento de outro visível no mesmo lugar é erro, e o uso do nome trocado
  sugere o certo. Vale para variáveis, parâmetros, campos, funções, métodos e tipos.
- Literais numéricos aceitam `_` como separador (`1_000`). `123.45` é decimal; sem ponto
  é inteiro. Um inteiro que não cabe em 64 bits é erro.
- Strings usam `"..."` e podem ocupar várias linhas. Os escapes são `\n`, `\t`, `\r`, `\"`,
  `\\`, `\{` e `\}`; qualquer outro é erro. String sem aspas de fechamento também é erro.

### Palavras-chave

```
func  funcao  var  tipo  escopo  se  senao  senaose
combinar  caso  retornar  enquanto  para  cada  em
tarefa  verdadeiro  falso  e  ou  nao
importar  como  tentar  capturar  ceder  relancar  privado
```

`func` e `funcao` são sinônimos. As formas com acento também valem: `função`, `senão`,
`senãose`, `não` e `relançar`.

### Operadores e pontuação

```
->  :=  ==  !=  <=  >=
+  -  *  /  %  =
<  >  (  )  [  ]
,  :  .  ?  !  ...
```

`!` e `nao` são sinônimos como operador unário de negação lógica; `-` é negação
aritmética (unária) e subtração (binária).

## 3. Tipos primitivos

| Sintaxe                  | Representação interna | Observação |
|---------------------------|-----------------------|---|
| `inteiro`, `inteiro32`, `inteiro64` | `long long` (64 bits) | as três formas são **idênticas** hoje — não há distinção de largura, `inteiro32` não trunca |
| `decimal` ou `decimal(P, E)` | `double`               | precisão e escala são **parseadas e descartadas**; não há ponto fixo, é sempre IEEE 754 double |
| `texto`                    | string C (`char *`)    | |
| `booleano`                 | `verdadeiro` / `falso` | |

## 4. Variáveis

```enlace
var nome: texto = "Assis"     // com anotação de tipo explícita, usa '='
var total := 0                // sem anotação, tipo inferido, usa ':='
```

`parse_var_decl` aceita `=` OU `:=` de forma intercambiável — a distinção sintática
`:=` vs `=` **não é imposta**: você pode escrever `var x: inteiro = 5` ou até
`var x := 5` sem checagem cruzada entre presença de anotação e qual operador foi usado.
`var` sempre cria uma nova ligação no escopo atual (não há `const`).

O valor atribuído precisa ser compatível com o tipo da variável, campo ou item de lista.

Atribuição a variável ou campo já existente usa `=` (sem `var`):

```enlace
total = total + v
fatura.valor = 0
```

## 5. Funções

```enlace
func nome(param1: Tipo1, param2: Tipo2) -> TipoRetorno:
    ...
```

- Parâmetros são obrigatoriamente tipados; retorno é opcional (sem `->`, o checador
  trata o tipo de retorno como desconhecido).
- Função com `->` precisa chegar a um `retornar` com valor por todos os caminhos.
- `func nome(self: Tipo, ...) em Tipo:` declara um **método** de `Tipo` (ver seção 14). O
  nome depois de `em` precisa ser um `tipo` conhecido — senão é erro de tipo.
- Corpo de função é sempre um bloco indentado. A forma de instrução única na mesma linha
  só vale para blocos de controle de fluxo (`se x: imprimir(x)`).
- Chamadas aceitam argumentos posicionais e nomeados; parâmetros podem ter valor default e
  o último pode ser variádico (`...ns: inteiro64`) — ver seção 14.
- Recursão é limitada a 512 chamadas por tarefa (`MAX_PROFUNDIDADE`); passar disso é erro
  fatal "pilha de chamadas excedida" — ver seção 14, "Limite de recursão".
- Funções são valores de primeira classe (`V_FUNC`, com `closure`), então podem ser
  passadas/armazenadas em variáveis, pelo nome ou como função anônima
  (`func(x: inteiro64): x + 1`, ver seção 14).

## 6. Tipos compostos (`tipo`)

```enlace
tipo Cliente(codigo: inteiro64, nome: texto)
```

Declara um "tipo nomeado" (equivalente a struct/record). Instâncias são criadas
chamando o nome como construtor, com campos posicionais ou nomeados:
`Cliente(4521, "Padaria Bom Pão")`.
Campos são acessados com `.`: `cliente.nome`. Campos podem ser reatribuídos:
`cliente.nome = "outro"`.

`tipo escopo Nome(...)` também é aceito (a palavra `escopo` é opcional e simplesmente
ignorada pelo parser) — reservado para semântica futura, sem efeito hoje.

`tipo` aceita métodos (`func ... em Tipo:`) e parâmetros genéricos (`tipo Pilha<T>(...)`),
estes sem checagem real de `T` — ver seção 14. Não existem herança nem interfaces.

## 7. `Lista<T>`

Literal: `[1, 2, 3]` ou multi-linha:

```enlace
var faturas = [
    Fatura(1, 15000, verdadeiro),
    Fatura(2, 0, verdadeiro)
]
```

Indexação: `lista[0]` (inteiro, sem suporte a índice negativo; fora dos limites é erro
capturável com `tentar`, fatal se ninguém capturar). Slicing: `lista[ini:fim]`. Mutação
in-place: `lista[i] = v`, `adicionar`, `remover`, `ordenar`, `inverter` (seção 12).
`[]` tem tipo de elemento "desconhecido", compatível com qualquer anotação.

`tamanho(lista)` retorna o número de elementos.

## 8. `Opcional<T>` e `Resultado<T, E>`

Tipos-soma embutidos, com construtores tratados especialmente pelo lexer/parser/checador
(`eh_tag_construtora`):

- `Opcional<T>`: `Algo(valor)` ou `Nada` (sem parênteses).
- `Resultado<T, E>`: `Ok(valor)` ou `Erro(motivo)`.

Desconstrução é feita com `combinar`/`caso` (ver seção 9). O operador postfixo `?`
("propagação") faz *early return* do `Erro`/`Nada` de dentro da função atual, ou
"desembrulha" o valor de `Ok`/`Algo`:

```enlace
func calcular_media(total: inteiro64, qtd: inteiro64) -> Resultado<inteiro64, texto>:
    var media := dividir(total, qtd)?   // se dividir(...) for Erro(x), a função retorna Erro(x) aqui mesmo
    retornar Ok(media)
```

Implementação: `?` usa o mesmo mecanismo de `setjmp`/`longjmp` que `retornar` — ele
retorna imediatamente da função **mais interna que está executando**, não de um bloco.

## 9. Controle de fluxo

### `se` / `senaose` / `senao`

```enlace
se condicao:
    ...
senaose outra_condicao:
    ...
senao:
    ...
```

### `enquanto`

```enlace
enquanto i < 3:
    imprimir("contagem: {i}")
    i = i + 1
```

### `para cada ... em ...`

Itens acrescentados durante o laço ficam de fora; remover itens encurta o laço.

Itera apenas sobre `Lista<T>` — usar em outro tipo é erro capturável em
runtime ("'para cada' requer uma lista").

```enlace
para cada f em faturas:
    se f.vencida:
        total = total + f.valor
```

### `combinar` / `caso`

Pattern matching sobre qualquer valor, mas só tem suporte real (construtor com
bind de campos) para `Opcional`/`Resultado`:

```enlace
combinar buscar_cliente(codigo, base):
    caso Algo(cliente):
        imprimir("Encontrado: {cliente.nome}")
    caso Nada:
        imprimir("Cliente {codigo} não existe na base")
```

Padrões suportados (`parse_padrao`):
- literal (`caso 0:`, `caso "x":`, `caso verdadeiro:`)
- bind simples (`caso x:` — captura qualquer valor no nome `x`)
- curinga `_`
- construtor com sub-padrões (`caso Algo(x):`, `caso Ok(v):`), inclusive aninhados
- construtor sozinho (`caso Nada:`, `caso Ok:`), que aceita qualquer conteúdo
- guarda opcional: `caso Algo(x) se x > 10:`

Em runtime, se nenhum `caso` casar, é **erro capturável** ("'combinar' não exaustivo").
Para `Opcional`/`Resultado` a exaustividade já é verificada estaticamente (ver seção 13);
para outros valores, não.

### `retornar`

`retornar` sem valor ou `retornar expressao`. Implementado via `longjmp` para o frame da
chamada atual (mesmo mecanismo do `?`).

### `tentar` / `capturar` / `relancar`

```enlace
tentar:
    imprimir(lista[99])
capturar erro:
    imprimir("falhou: {erro}")
```

`erro` é uma mensagem `texto`. `relancar`, só dentro de `capturar`, repassa o erro ao
`tentar` externo. A seção 14 lista quais erros são capturáveis e quais são sempre fatais.

### `tarefa` / `ceder` — concorrência cooperativa

```enlace
tarefa alguma_chamada(...)
ceder
```

`tarefa expr` cria uma nova **tarefa cooperativa** (corrotina com pilha C própria) e **enfileira**,
sem rodar na hora — quem chamou `tarefa` continua executando normalmente logo em seguida.
`ceder` devolve o processador de vez pro escalonador, que roda a próxima tarefa pronta da
fila (round-robin simples); a tarefa que cedeu volta pro fim da fila e retoma exatamente
de onde parou (inclusive no meio de chamadas de função aninhadas, `tentar/capturar` etc.)
na próxima vez que for a vez dela. Terminar a chamada (a função retornar) também cede o
processador implicitamente.

**Cooperativo, não paralelo de verdade**: só uma tarefa roda por vez — nunca há duas
mutando o mesmo `Value` ao mesmo tempo, só entrelaçadas nos pontos onde `ceder` aparece no
código. É exatamente por isso que o reference counting (seção 14) continua seguro sem
precisar de operações atômicas nem lock: da perspectiva de qualquer tarefa, o mundo só
muda entre um `ceder` e o próximo.

A função `principal()` roda dentro desse mesmo mecanismo, como só mais uma tarefa — quando
ela **termina, o processo sai imediatamente**, e qualquer tarefa ainda pendente na fila é
abandonada (mesmo comportamento de goroutines em Go sem `sync.WaitGroup`: nada espera por
elas por padrão). Se `principal()` nunca cede nem termina, nenhuma tarefa spawnada chega a
rodar — `ceder` é o único ponto onde o controle passa pra outra tarefa.

Limitações conhecidas:
- Profundidade de chamada por tarefa é `MAX_PROFUNDIDADE = 512` (cada tarefa tem sua
  própria pilha de retorno/exceção alocada à parte, então isso é por tarefa, não do
  programa inteiro) — ver seção 14, "Limite de recursão".
- Cada tarefa reserva 8 MB de endereçamento pra sua pilha C; memória
  física só é ocupada conforme o uso. Dezenas de milhares de tarefas simultâneas pendentes
  ainda pesam; não há pool/reciclagem de pilhas.
- Sem cancelamento, sem `aguardar`/join explícito numa tarefa específica, sem valor de
  retorno acessível de uma tarefa depois que ela termina (o valor da chamada é
  simplesmente descartado).
- A troca entre tarefas usa fibers no Windows e uma troca de pilha própria em Linux e macOS
  (x86-64 e ARM64). Em outros processadores, cada tarefa vira uma thread POSIX, com uma só
  rodando por vez: o comportamento é o mesmo, mas trocar de tarefa custa mais e o sistema
  limita quantas podem existir. Compile esses casos com `-pthread`.

## 10. Interpolação de texto

```enlace
imprimir("Olá, {nome}! Total: {total + 1}")
```

Qualquer coisa entre `{` e `}` dentro de uma string é relexada e reparseada como uma
expressão Enlace completa (suporta chaves aninhadas contando profundidade). Precisa ser uma
única expressão; aspas dentro dela são escritas `\"`, e uma chave literal, `\{`. Não há
formatação (largura, casas decimais, etc.) — cada valor é convertido para texto com
`valor_para_texto`.

## 11. Operadores

Precedência (do menor para o maior, `parse_expressao` → `parse_ou` → ... → `parse_postfixa`):

```
ou
e
== !=
< > <= >=
+ -
* / %
unários: - nao !
postfixos: chamada() .campo [indice] [ini:fim] ?
```

- `e`/`ou` fazem **curto-circuito** (avaliam o lado direito só se necessário).
- `+` entre `texto` e qualquer outra coisa faz concatenação (convertendo o outro
  operando para texto); entre numéricos, soma.
- Operações entre inteiros que passam do limite de `inteiro64` são **erro capturável**, nunca
  dão a volta. Divisão e resto por zero também, inclusive entre decimais.
- `<`, `>`, `<=` e `>=` comparam números entre si ou textos entre si. A ordem dos textos é a dos
  bytes em UTF-8: maiúsculas antes de minúsculas, e letras acentuadas depois de `z`.
- `==` e `!=` comparam o conteúdo: duas listas, dois valores do mesmo `tipo` ou dois `Algo` são
  iguais se todos os seus itens forem. Duas funções só são iguais se forem o mesmo valor.
- As condições de `se`, `enquanto` e guardas, e os lados de `e`/`ou`/`nao`, precisam ser
  booleanos.

## 12. Funções embutidas (builtins)

Registradas numa tabela central (`BUILTINS[]` em `enlace.c`) usada tanto pelo checador de
tipos quanto pelo runtime — adicionar uma nova é uma linha nessa tabela, nada mais.

| Nome | Assinatura efetiva | Comportamento |
|---|---|---|
| `imprimir(...)` | variádica | imprime os argumentos separados por espaço + quebra de linha; aceita qualquer tipo |
| `tamanho(x)` | 1 argumento | número de itens da `Lista`, ou de caracteres do `texto` |
| `adicionar(lista, valor)` | 2 argumentos | acrescenta `valor` ao fim de `lista`, **mutando in-place** (visível em todo alias da mesma lista) |
| `remover(lista, indice)` | 2 argumentos | remove e devolve o item em `indice`, mutando `lista` in-place; erro capturável se fora dos limites |
| `ordenar(lista)` | 1 argumento | ordena `lista` in-place, ascendente (só números ou só textos) |
| `inverter(lista)` | 1 argumento | inverte `lista` in-place |
| `ler_arquivo_texto(caminho)` | 1 argumento texto | -> `texto`; lança erro capturável se não conseguir ler, ou se não for um arquivo de texto |
| `escrever_arquivo_texto(caminho, conteudo)` | 2 argumentos texto | grava (sobrescrevendo); lança erro capturável se não conseguir abrir ou gravar |
| `agora_ms()` | sem argumentos | -> `inteiro`, milissegundos desde 1970 (relógio do sistema) |
| `aleatorio()` | sem argumentos | -> `decimal` em `[0, 1)` |
| `aleatorio_inteiro(min, max)` | 2 argumentos inteiro | -> `inteiro` em `[min, max]` (inclusive); não serve para segurança |
| `seno(x)` / `cosseno(x)` / `log(x)` / `log10(x)` | 1 argumento numérico | -> `decimal` |
| `maiusculo(s)` / `minusculo(s)` | 1 argumento texto | conversão de caixa, para o alfabeto português e demais letras latinas de U+00C0 a U+00FE |
| `aparar(s)` | 1 argumento texto | remove espaços/tabs/quebras de linha das pontas |
| `contem(s, sub)` | 2 argumentos texto | `verdadeiro` se `sub` aparece em `s` |
| `substituir(s, de, para)` | 3 argumentos texto | substitui todas as ocorrências de `de` por `para` |
| `dividir_texto(s, sep)` | 2 argumentos texto | -> `Lista<texto>`, separando `s` por `sep` |
| `unir_texto(lista, sep)` | 2 argumentos | -> `texto`, juntando os elementos de `lista` (convertidos via `valor_para_texto`) com `sep` entre eles |
| `abs(x)` | 1 argumento numérico | valor absoluto, preserva `inteiro`/`decimal` |
| `piso(x)` / `teto(x)` / `arredondar(x)` | 1 argumento numérico | -> `inteiro` |
| `decimal(x)` | 1 argumento numérico | converte `inteiro` em `decimal` (um `decimal` passa sem mudança); não converte texto |
| `raiz(x)` | 1 argumento numérico | -> `decimal` |
| `potencia(base, exp)` | 2 argumentos numéricos | -> `decimal` |
| `minimo(a, b)` / `maximo(a, b)` | 2 argumentos numéricos | devolve `a` ou `b` (sem conversão) |

Listas mutam **por referência compartilhada**: `var b := a; adicionar(b, x)` também muda
`a`, porque `a`/`b` apontam pro mesmo bloco `RcList` internamente (ver seção 14).

## 13. Checador de tipos estático

Antes de executar qualquer instrução, `checar_programa` percorre a AST inteira. Se
encontrar qualquer erro, **nenhuma instrução é executada** — todos os erros são
coletados (até `MAX_ERROS_TIPO = 256`) e impressos de uma vez, com número de linha, e o
processo sai com código 1.

O que é pego hoje:
- variável ou função usada sem estar definida (typo em nome);
- dois nomes que só diferem no acento, no mesmo lugar;
- argumentos errados em chamada de função, método, construtor de `tipo` ou função embutida:
  quantidade, tipo, nome inexistente ou repetido;
- atribuição de um tipo a uma variável, campo ou lista de outro;
- lista com itens de tipos diferentes, e índice que não é inteiro;
- condição que não é booleana, e comparação entre tipos diferentes;
- função com `->` que pode terminar sem devolver valor;
- tipo inexistente em uma anotação, e nome de função, `tipo` ou método repetido;
- `relancar` fora de `capturar`;
- `inteiro` operado com `decimal` sem conversão explícita (`+ - * / %`);
- acesso a campo que não existe em um `tipo`;
- `combinar` não exaustivo sobre `Opcional`/`Resultado` (falta `Algo`/`Nada` ou
  `Ok`/`Erro`, sem curinga `_` ou bind cobrindo o resto). Caso com guarda, ou que só aceita
  certos conteúdos (`caso Algo(1)`), não conta;
- operador `?` usado em algo que não é `Opcional`/`Resultado`, ou em função que devolve
  outra coisa.

Ver `examples/07_com_erros.enlace` para os 6 casos de erro de propósito.

### Limitações conscientes do checador

- **Compatibilidade "frouxa"**: quando um dos lados é `TB_DESCONHECIDO` (inferência não
  soube o tipo), `tipos_compativeis` aceita qualquer coisa — evita bloquear código
  válido por falso positivo, ao custo de não pegar todo erro real.
- Funções guardadas em variáveis (`Funcao`) não têm assinatura: chamá-las com argumentos errados
  só é percebido na execução.
- Sem checagem de ownership / uso-após-mover.
- Genéricos aninhados (`Lista<Opcional<Lista<T>>>`) são checados só estruturalmente
  (comparação recursiva de `p1`/`p2`), sem unificação completa de tipos.
- **Escopo local de checagem por função**: `checar_programa` roda uma checagem
  independente por função, sem escopo compartilhado entre funções além da tabela global
  de declarações — não há inferência bidirecional entre chamador e chamado além da
  assinatura declarada.

## 14. Observações de implementação (comportamentos não óbvios / divergências)

Estas são características reais do código atual que alguém escrevendo ou lendo Enlace
hoje deveria saber, mesmo que não estejam refletidas na "intenção" da linguagem:

- **`/` entre dois `inteiro` agora produz `inteiro` truncado em runtime**, igual ao
  checador de tipos já inferia (`v_int(a.ival / b.ival)`, truncamento em direção a zero,
  como em C/Pascal). Tipo estático e valor real não divergem mais nessa operação —
  `dividir(a, b)` em `examples/03_resultado.enlace` devolve um `V_INT` de verdade dentro
  do `Resultado<inteiro64, texto>`. Para divisão real, os dois lados precisam ser `decimal`
  (`3.0 / 2.0`); converta um `inteiro` com `decimal(x)`: `decimal(a) / decimal(b)`.
- **Reference counting**: `Value` não tem mais um único `free`-nunca-chamado. As partes
  que vivem no heap (`V_STR`, e o bloco `RcList` compartilhado por `V_LISTA`/tagged
  payload/campos de struct, e `Env` — inclusive o encadeamento de escopo) são
  refcontadas. A convenção é: **ler** de um contêiner (`env_obter`, acesso a
  campo/índice, extração de payload de `Opcional`/`Resultado`) **retém** antes de
  devolver; **guardar** num contêiner (`env_definir`, `env_atribuir`, `adicionar`)
  **consome** a referência recebida. Escopos de bloco (`se`/`enquanto`/`para
  cada`/`combinar`) são criados e liberados a cada iteração/uso, não só no fim da função
  — é isso que garante que um laço de milhões de iterações não cresce em memória sem
  limite. Quando `retornar`, `?` ou um erro abandona
  blocos pela metade, quem recebe o salto libera o que eles seguravam (a pilha `vivos` de cada
  tarefa). Liberar uma estrutura encadeada longa usa uma fila, não recursão.
  **Lacunas conhecidas**: (1) ciclos indiretos de referência nunca são coletados, inclusive uma
  lista que contém a si mesma — só a auto-captura direta é tratada, ver "Fecho guardado na
  própria variável" abaixo; (2) valores temporários de uma expressão interrompida no meio por um
  erro ou `?` (ex.: o texto já montado em `"a" + f()?`) não são liberados.
- **Listas mutam por referência compartilhada**: listas (`V_LISTA`) e os payloads de
  tagged/struct usam um bloco `RcList { rc, len, cap, itens }` só deles — copiar uma
  `Value` de lista (passar como argumento, atribuir a outra variável) copia o ponteiro
  pro mesmo bloco, então `adicionar`/`remover`/atribuição por índice feitos por qualquer
  alias são visíveis em todos os outros. Campos de struct continuam com a mesma
  semântica de referência documentada antes (mutação de campo visível em cópias
  superficiais).
- `tipo escopo Nome(...)` é sintaxe válida sem efeito semântico (placeholder).
- **Limite de recursão**: há duas barreiras, ambas com o mesmo erro fatal "pilha de
  chamadas excedida" (não capturável por `tentar`). A primeira é `MAX_PROFUNDIDADE` (512
  chamadas por tarefa, contando `principal`). A segunda, `checar_pilha`, dispara quando a
  pilha C da tarefa (`TAREFA_TAM_PILHA`, 8 MB) está perto do fim — só acontece antes da
  primeira quando cada nível tem dezenas de expressões aninhadas. Pra manter o quadro de
  `avaliar` pequeno, os vetores de argumentos usam `alloca` com o tamanho exato da chamada,
  o que também permite chamadas com mais de 64 argumentos.
- `decimal(P, E)` não aplica a precisão/escala declaradas — é sempre `double`.
- `inteiro`, `inteiro32`, `inteiro64` são idênticos em runtime.
- Listas vazias (`[]`) e valores sem inferência suficiente ficam com tipo
  `TB_DESCONHECIDO`, o que os torna compatíveis com qualquer anotação de tipo no
  checador (nenhum erro é emitido, mesmo que o uso real depois seja incompatível).
- `decimal` é impresso com até 15 dígitos significativos; valores muito grandes ou pequenos
  aparecem em notação científica.
- Erro capturável sem nenhum `tentar` ativo se comporta como fatal: imprime na stderr e sai
  com código 1 (ver "Tratamento de erro genérico" abaixo).
- `tamanho` de texto conta caracteres Unicode: um emoji composto, ou uma letra seguida de acento
  separado, conta mais de um.
- Código com centenas de níveis de aninhamento é recusado ("código aninhado demais"), e uma
  chamada aceita no máximo 1000 argumentos.
- **Funções anônimas (`func(params) [-> tipo]: expressão`) são closures de verdade**:
  fecham sobre o `Env` vivo do escopo onde aparecem (mesmo ponteiro que as funções de
  topo já usavam para `globais`), então enxergam e capturam variáveis locais da função
  que as envolve, inclusive depois que essa função retorna (`criar_somador` em
  `examples/09_closures.enlace`). O corpo é **sempre uma única expressão com retorno
  implícito** (sem `retornar`) — não existe forma de bloco multi-instrução pra lambda.
  Duas razões técnicas, não só de gosto: (1) é a única forma que funciona dentro dos
  parênteses de uma chamada, onde o lexador suprime `NEWLINE` (seção 2); (2) mesmo fora
  de parênteses, um corpo em bloco consumiria o `NEWLINE`/`DEDENT` que a instrução
  externa (`var x := func(...): ...`) também esperava pra terminar a própria linha. Pra
  corpo com múltiplas instruções, declare uma função nomeada normal e passe-a por nome
  (já é valor de primeira classe) — só não fecha sobre variável local.
- **Fecho guardado na própria variável do escopo que ele fecha** (`var f := func(x):
  x + variavel_local`, o padrão mais comum) cria um ciclo de posse que RC simples nunca
  zeraria sozinho (`env` → entrada `f` → closure → o mesmo `env`). Isso é tratado como
  caso especial: esse elo específico não conta pra contagem de referência, então esse
  padrão comum não vaza (validado com meio milhão de fechos criados em laço, memória
  estável). Ciclos **indiretos** (fecho A preso a B, B preso a A) continuam não
  detectados e vazam — teoricamente possível, mas exige escrever isso de propósito.
- **Argumentos nomeados** (`f(y: 2, x: 1)`), **valores default**
  (`func f(x: inteiro64, y: inteiro64 = 10):`) e **varargs**
  (`func f(...ns: inteiro64):`, vira `Lista<inteiro64>` dentro do corpo) funcionam pra
  chamada de função **e** construção de `tipo` (`Ponto(y: 2, x: 1)` reordena os campos
  nomeados). Métodos também.

- **Métodos em `tipo`**: `func nome(self: TipoDono, outros...) [-> tipo] em TipoDono:
  corpo` declara um MÉTODO em vez de função livre — chamado como
  `instancia.nome(resto)`, nunca por nome solto (não entra em `globais` nem em
  `achar_funcao_decl`). `self` é um parâmetro explícito comum (não é palavra reservada,
  só convenção) — o primeiro parâmetro sempre recebe a instância que precede o `.`.
  Reaproveita a sintaxe `em` que já existia (antes descartada sem efeito). Dispatch é só
  por NOME do método dentro do tipo do receptor — se o nome bater com um CAMPO de dado
  em vez de método, o campo tem prioridade (permite campo que guarda uma função comum).
- **Generics de usuário em `tipo`**: `tipo Pilha<T>(itens: Lista<T>)` — o(s) parâmetro(s)
  genérico(s) (`T`, `U`) viram `TB_DESCONHECIDO` (compatível com qualquer coisa) dentro
  dos campos DESSE `tipo`, então `Pilha([1,2,3])`/`Pilha(["a","b"])` compilam sem exigir
  uma instanciação concreta separada por tipo de elemento — não há unificação real nem
  checagem de que todo uso de `Pilha<T>` no programa usa o MESMO `T` consistentemente
  (ex.: nada impede misturar `adicionar` de tipos diferentes na "mesma" pilha, do ponto
  de vista do checador). **Não se estende a métodos** declarados separadamente com `em
  Pilha`: ali `T` é um nome sem relação com o conteúdo da pilha, compatível só com ele mesmo. Pra generics reais (unificação,
  especialização por instanciação, propagação pra métodos) seria preciso generalizar
  `Tipo.p1/p2` (dois slots fixos) pra uma lista de parâmetros de verdade — não feito
  ainda, ver seção 15.

- **Módulos**: `importar "caminho/arquivo.enlace" como apelido` no topo do arquivo — lê,
  lexa e parseia o arquivo importado imediatamente (recursivo, o próprio arquivo importado
  pode ter seus próprios `importar`), e funde as declarações de topo dele (funções e
  `tipo`s — não métodos, que continuam acessíveis via `.` na instância) renomeadas com
  prefixo `"apelido."`. `apelido.nome(...)` **não é um valor em tempo de execução nem
  acesso de campo** — o parser reescreve `apelido.nome` pra um único identificador
  qualificado `"apelido.nome"` assim que reconhece `apelido` como um alias de import já
  visto (por isso `importar` tem que vir antes de qualquer uso do alias no arquivo). Vale
  também em anotações: `func area(r: apelido.Retangulo)`.
  Caminho é resolvido relativo ao **diretório de trabalho do processo**, não ao arquivo
  que importa (limitação da versão simples — sem resolução de caminho relativo real).
  Cada ocorrência de `importar` faz sua própria mescla independente, mesmo que o mesmo
  arquivo já tenha sido importado em outro lugar do programa: se dois módulos B e C
  importam o mesmo `"base.enlace"`, cada um recebe sua PRÓPRIA cópia renomeada
  consistentemente (`b.base.X` e `c.base.X` são símbolos DIFERENTES, não
  intercambiáveis, mesmo vindo do mesmo arquivo fonte) — dedupe de verdade (uma única
  cópia compartilhada, tipos intercambiáveis num diamante de import) exigiria rastrear o
  prefixo "canônico" de cada símbolo através do grafo de imports, não implementado nessa
  versão. Importação cíclica (A importa B importa A) é sempre detectada e é erro fatal
  de parse, em qualquer arquivo do ciclo.

- **Tratamento de erro genérico**: `tentar: bloco capturar nome: bloco` captura exceções
  lançadas dentro do bloco `tentar`, inclusive as lançadas várias chamadas de função
  abaixo (não só diretamente no bloco) — `nome` é ligado a uma mensagem `texto` dentro do
  bloco `capturar`. Usa uma pilha de `setjmp`/`longjmp` **independente** da pilha de
  `retornar`/`?` (`pilha_excecao`, separada de `pilha_retorno`); um `lancar_erro` interno
  pula direto pro handler `tentar` ativo mais próximo, atravessando quantas chamadas de
  função estiverem no meio — e restaura `profundidade` pro valor de antes do `tentar`
  (senão um laço que lança e captura repetidamente esgotaria `MAX_PROFUNDIDADE` mesmo em
  código raso, já que o `longjmp` pula por cima da baixa normal de `chamar_funcao`).
  São capturáveis: índice de lista fora dos limites, campo/método inexistente, `combinar` não
  exaustivo em runtime, `'para cada'` sobre algo que não é lista, valor não chamável, divisão e
  resto por zero, resultado inteiro fora do limite, operação ou comparação entre tipos que não a
  aceitam, e falhas de arquivo. Argumentos errados numa chamada, `variável não definida` e erros
  do próprio interpretador (pilha de chamadas excedida, sem memória) são sempre fatais.
- **`relancar`**: propaga o erro do `capturar` atual pro `tentar` ativo seguinte mais externo, ou é
  fatal se não houver nenhum. Durante o `capturar`, o `tentar` continua ocupando sua posição em
  `pilha_excecao`, marcado como já usado: por isso um `tentar` aninhado ali dentro não
  interfere no erro externo. `executar` e `chamar_funcao` são compiladas em `-O0`: com
  otimização, o GCC/MinGW-w64 15.2 chegou a corromper memória em 20 a 30% das execuções. O
  desenho atual corrigiu defeitos que podem ter sido a causa, mas o atributo só deve sair depois
  de verificação própria.
- **Slicing de lista**: `lista[ini:fim]`, com qualquer um dos dois lados podendo faltar
  (`lista[:fim]`, `lista[ini:]`, `lista[:]`). Sempre cria uma **lista nova** (com os itens
  retidos, não uma view/referência pro array original) — índices fora dos limites são
  recortados pro intervalo válido em vez de erro (`lista[2:100]` não estoura, só vai até o
  fim; `ini > fim` depois do recorte dá lista vazia). Nome interno do nó é `ND_SLICE`,
  reaproveita `n->a` (alvo) e `n->b` (início), com o fim opcional guardado em `n->list[0]`.
- **Módulos: `privado`**: `privado func nome(...):` ou `privado tipo Nome(...):` só pode ser
  usado dentro do próprio arquivo. Ao importar, a declaração recebe um nome interno que não
  existe na sintaxe (`apelido::nome`): quem importa não consegue alcançá-la, e privados de mesmo
  nome em módulos diferentes não se misturam.

## 15. O que a linguagem explicitamente não tem (ainda)

- Generics de usuário com checagem real (unificação, propagação pra métodos) — `T` em
  `tipo Pilha<T>(...)` ainda é frouxo (`TB_DESCONHECIDO`), não um parâmetro de tipo de
  verdade (ver seção 14, "Generics de usuário em `tipo`").
- Herança/interfaces.
- Caminho de `importar` relativo ao arquivo que importa.
- Decimal exato, com precisão e arredondamento definidos.
- Permissões e limites de execução: um programa acessa os mesmos arquivos que o usuário.
- Uso embutido em outros programas.
- Builtins de regex, compressão, rede, ou matemática além do conjunto da seção 12
  (trigonométricas/log/log10 adicionadas na Fase 7, mas ainda sem tangente, funções
  hiperbólicas, etc.).
- Paralelismo de verdade (multi-core) — `tarefa`/`ceder` (seção 9) são concorrência
  **cooperativa** numa única thread do SO, não paralelismo.
- `aguardar`/join numa tarefa específica, cancelamento de tarefa, valor de retorno
  acessível de uma tarefa depois que ela termina.
- Coleta de lixo geracional / detecção de ciclos de referência indiretos (ver seção 14 —
  RC simples só quebra o ciclo direto de auto-captura de closure, não persegue ciclos
  gerais).

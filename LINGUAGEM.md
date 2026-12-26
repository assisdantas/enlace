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
- Quebras de linha podem ser LF ou CRLF (Windows).
- Comentários: `// até o fim da linha`. Não há comentários de bloco.
- Identificadores aceitam acentuação (qualquer byte ≥ 0x80 é tratado como parte de
  identificador — não há validação de UTF-8 real, é um teste de byte alto).
- Literais numéricos aceitam `_` como separador (`1_000`). `123.45` é decimal; sem ponto
  é inteiro.
- Strings usam `"..."`, com `\` como escape simples (o caractere seguinte é copiado
  literalmente — não há decodificação de `\n`, `\t` etc., é apenas "não trate `\"` como
  fim de string").

### Palavras-chave

```
func  funcao  var  tipo  escopo  se  senao  senaose
combinar  caso  retornar  enquanto  para  cada  em
tarefa  verdadeiro  falso  e  ou  nao
importar  como  tentar  capturar  ceder  relancar  privado
```

`func` e `funcao` são sinônimos.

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
| `decimal(P, E)`           | `double`               | precisão e escala são **parseadas e descartadas**; não há ponto fixo, é sempre IEEE 754 double |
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
  trata o tipo de retorno como desconhecido, e nada valida chamadas de `retornar` sem
  valor).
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
- construtor com sub-padrões (`caso Algo(x):`, `caso Ok(v):`)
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
expressão Enlace completa (suporta chaves aninhadas contando profundidade). Não há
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
- `%` sempre usa `ival` de ambos os operandos (assume inteiros).
- Comparação `==`/`!=` só compara valores do mesmo tipo "compatível" (numéricos entre
  si, texto com texto, booleano com booleano); comparação entre tipos incompatíveis
  (ex.: struct com struct) sempre dá `falso`/`verdadeiro` sem erro.

## 12. Funções embutidas (builtins)

Registradas numa tabela central (`BUILTINS[]` em `enlace.c`) usada tanto pelo checador de
tipos quanto pelo runtime — adicionar uma nova é uma linha nessa tabela, nada mais.

| Nome | Assinatura efetiva | Comportamento |
|---|---|---|
| `imprimir(...)` | variádica | imprime os argumentos separados por espaço + quebra de linha; aceita qualquer tipo |
| `tamanho(x)` | 1 argumento | tamanho de `Lista` ou `texto`; erro fatal para qualquer outro tipo |
| `adicionar(lista, valor)` | 2 argumentos | acrescenta `valor` ao fim de `lista`, **mutando in-place** (visível em todo alias da mesma lista) |
| `remover(lista, indice)` | 2 argumentos | remove e devolve o item em `indice`, mutando `lista` in-place; erro capturável se fora dos limites |
| `ordenar(lista)` | 1 argumento | ordena `lista` in-place, ascendente (numérico por valor, texto por `strcmp`) |
| `inverter(lista)` | 1 argumento | inverte `lista` in-place |
| `ler_arquivo_texto(caminho)` | 1 argumento texto | -> `texto`; lança erro capturável se não conseguir abrir |
| `escrever_arquivo_texto(caminho, conteudo)` | 2 argumentos texto | grava (sobrescrevendo); lança erro capturável se não conseguir abrir |
| `agora_ms()` | sem argumentos | -> `inteiro`, milissegundos (relógio de parede, não uptime do processo) |
| `aleatorio()` | sem argumentos | -> `decimal` em `[0, 1)` |
| `aleatorio_inteiro(min, max)` | 2 argumentos inteiro | -> `inteiro` em `[min, max]` (inclusive); `rand()` simples, não criptográfico |
| `seno(x)` / `cosseno(x)` / `log(x)` / `log10(x)` | 1 argumento numérico | -> `decimal` |
| `maiusculo(s)` / `minusculo(s)` | 1 argumento texto | conversão de caixa **byte a byte** (só ASCII — acentos em UTF-8 não são alterados, mesma limitação de "byte alto" do lexador, ver seção 2) |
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
- número de argumentos errado em chamada de função ou construtor de `tipo`;
- `inteiro` operado com `decimal` sem conversão explícita (`+ - * / %`);
- acesso a campo que não existe em um `tipo`;
- `combinar` não exaustivo sobre `Opcional`/`Resultado` (falta `Algo`/`Nada` ou
  `Ok`/`Erro`, sem curinga `_` ou bind cobrindo o resto);
- operador `?` usado em algo que não é `Opcional`/`Resultado`.

Ver `examples/07_com_erros.enlace` para os 6 casos de erro de propósito.

### Limitações conscientes do checador

- **Compatibilidade "frouxa"**: quando um dos lados é `TB_DESCONHECIDO` (inferência não
  soube o tipo), `tipos_compativeis` aceita qualquer coisa — evita bloquear código
  válido por falso positivo, ao custo de não pegar todo erro real.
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
  limite. **Duas lacunas conhecidas, aceitas conscientemente**: (1) ciclos de
  referência indiretos (ex.: uma estrutura cuja closure captura outra que captura a
  primeira) nunca são coletados — só o ciclo direto de auto-captura é tratado, ver
  "Fecho guardado na própria variável" abaixo; (2) um `retornar`/`?` que interrompe a execução
  de dentro de blocos aninhados pula, via `longjmp`, a liberação dos escopos daqueles
  blocos especificamente ativos no momento do retorno antecipado (blocos de iterações já
  concluídas antes do retorno já foram liberados normalmente) — um leak limitado pela
  profundidade de aninhamento no ponto de retorno, não pelo número de iterações do laço.
  Além disso, valores temporários de expressão que nunca chegam a ser guardados em
  variável, lista/campo, ou usados como argumento de função de usuário (ex.: o operando
  de um `combinar ... caso _:` descartado, ou o resultado de uma guarda `se`) também não
  são liberados individualmente — leak pequeno, limitado pela complexidade da expressão,
  não pelo laço em volta dela.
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
- `imprimir_valor` de `V_DEC` usa `%g` — pode imprimir em notação científica para
  valores muito grandes/pequenos.
- Erro capturável sem nenhum `tentar` ativo se comporta como fatal: imprime na stderr e sai
  com código 1 (ver "Tratamento de erro genérico" abaixo).
- `maiusculo`/`minusculo` operam byte a byte (via `toupper`/`tolower` da libc, locale
  "C") — só afetam ASCII; acentos em UTF-8 (bytes ≥ 0x80) passam intocados, consistente
  com o resto do lexador/runtime não fazer validação real de UTF-8.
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
  nomeados). O checador valida nome/tipo de cada argumento nomeado, mas **não** valida a
  contagem exata de obrigatórios preenchidos quando há mistura de nomeado com
  posicional/default (evita falso positivo à custa de deixar passar uma omissão real,
  que aí vira erro em runtime — "parâmetro não informado").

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
  Pilha` — `T` usado na assinatura de um método vira um `TB_NOMEADO` literal "T" comum
  (provavelmente nunca compatível com nada), porque o parser já saiu de escopo dos
  parâmetros genéricos quando chega no método. Pra generics reais (unificação,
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
  visto (por isso `importar` tem que vir antes de qualquer uso do alias no arquivo).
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
  Convertidos pra exceção capturável (antes eram sempre fatais, `exit(1)`): índice de
  lista fora dos limites (leitura, escrita, `remover()`), campo/método inexistente,
  `combinar` não exaustivo em runtime, `'para cada'` sobre algo que não é lista, valor não
  chamável, e **divisão/módulo inteiro por zero** (bug novo corrigido nesta fase — antes
  disso `a / 0` com `a`/`0` inteiros era comportamento indefinido em C, podia derrubar o
  processo com `SIGFPE`; agora é sempre um erro tratável, capturado ou fatal). Erros de
  contrato de builtin (tipo/contagem errada de argumento), `variável não definida`
  (deveria ter sido pega estaticamente) e erros do próprio interpretador (pilha de
  chamada excedida, sem memória) continuam sempre fatais — não passam por
  `tentar/capturar`.
  **Vazamento de frame corrigido (Fase 7.1)**: cada `Tarefa` mantém uma `pilha_envs[]`
  paralela a `pilha_retorno`/`pilha_excecao` — `chamar_funcao` registra seu `local` no
  índice da profundidade atual ao entrar; o `catch` de `tentar`, antes de restaurar
  `profundidade`, libera (`env_release`) todo `local` registrado entre a profundidade de
  quando o `tentar` começou e a profundidade no momento do erro — exatamente os frames que
  o `longjmp` pulou sem rodar sua limpeza normal. Revalidado com os mesmos 200 mil
  lançamentos através de 3 níveis de chamada aninhada: de ~350MB pra ~21MB de pico
  (memória "normal" de programa rodando, não mais um vazamento proporcional ao número de
  exceções).
- **`relancar`**: usável só dentro de um bloco `capturar` (checagem em runtime via
  `Tarefa.profundidade_captura`, um contador que sobe ao entrar num `capturar` e desce ao
  sair — fora disso é erro fatal). Propaga o mesmo valor de erro pro `tentar` ativo
  seguinte mais externo, ou fatal se não houver nenhum. A mesma restauração de
  `profundidade`/`profundidade_captura` do item acima também se aplica quando o
  relançamento atravessa frames — sem isso, um `relancar` de dentro de chamadas aninhadas
  deixaria `profundidade_captura` inflado pra sempre.
  **Implementado como "trampolim de dois saltos curtos"**, não um salto único direto pro
  handler avô: `relancar` só salta até um `jmp_buf` próprio do `tentar` atual
  (`Tarefa.pilha_relancar[minha_exc]`, no mesmo "nível de profundidade de pilha" que um
  `lancar_erro` comum alcançaria); dali, um SEGUNDO `longjmp`, separado, sobe pro handler
  pai. Motivo: um único `longjmp` saltando direto de dentro do corpo do `capturar`
  (potencialmente muitos níveis de chamada abaixo) pro handler avô, pulando por cima do
  `tentar` intermediário inteiro, causava **corrupção de memória intermitente
  (~20-30% das execuções) em `-O1`/`-O2`** no GCC/MinGW-w64 15.2 usado no desenvolvimento — um
  problema de geração de código do compilador para `setjmp`/`longjmp` encadeado dentro de
  funções grandes e mutuamente recursivas (`executar`/`avaliar`), não um bug de lógica:
  reproduzido de forma consistente, mas uma reprodução isolada e mínima em C puro (sem o
  resto do interpretador) **não** reproduziu o problema, e forçar só as funções
  `executar`/`chamar_funcao` a compilar em `-O0`
  (`__attribute__((optimize("O0")))`, resto do arquivo continua em `-O2`) eliminou a
  corrupção de forma confiável (0 falhas em centenas de execuções, antes ~20-30%) — a
  correção que ficou. O redesenho pro trampolim de dois saltos foi tentado antes dessa
  descoberta e não resolveu sozinho, mas foi mantido porque é estruturalmente mais simples
  de raciocinar (nunca salta de um contexto arbitrariamente fundo, sempre de um contexto
  raso "acabado de chegar") — ver os comentários em `ND_TRY`/`ND_RELANCAR` no código.
- **Slicing de lista**: `lista[ini:fim]`, com qualquer um dos dois lados podendo faltar
  (`lista[:fim]`, `lista[ini:]`, `lista[:]`). Sempre cria uma **lista nova** (com os itens
  retidos, não uma view/referência pro array original) — índices fora dos limites são
  recortados pro intervalo válido em vez de erro (`lista[2:100]` não estoura, só vai até o
  fim; `ini > fim` depois do recorte dá lista vazia). Nome interno do nó é `ND_SLICE`,
  reaproveita `n->a` (alvo) e `n->b` (início), com o fim opcional guardado em `n->list[0]`.
- **Módulos: `privado`**: `privado func nome(...):` ou `privado tipo Nome(...):` marca a
  declaração como não-exportável — continua chamável por nome comum de dentro do próprio
  arquivo (inclusive por outra declaração pública do mesmo arquivo), mas não vira
  `apelido.nome` pra quem importa (`achar_funcao_decl`/`achar_tipo_decl` simplesmente nunca
  encontram o nome qualificado, porque ele nunca foi criado). Reaproveita `Node.bval`
  (não usado em `ND_FUNC_DECL`/`ND_TIPO_DECL`) como flag. **Limitação**: declarações
  privadas mantêm o nome original sem qualificação nenhuma no programa final mesclado —
  podem colidir com outro nome idêntico vindo de outro arquivo importado ou do próprio
  programa principal; não há um namespace de verdade isolando módulos entre si, só entre
  público/privado dentro de um arquivo.

## 15. O que a linguagem explicitamente não tem (ainda)

- Generics de usuário com checagem real (unificação, propagação pra métodos) — `T` em
  `tipo Pilha<T>(...)` ainda é frouxo (`TB_DESCONHECIDO`), não um parâmetro de tipo de
  verdade (ver seção 14, "Generics de usuário em `tipo`").
- Herança/interfaces.
- Namespace de verdade entre módulos (`privado` distingue público/privado dentro de UM
  arquivo, mas declarações privadas de arquivos diferentes ainda podem colidir por nome
  — ver seção 14, "Módulos: `privado`").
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

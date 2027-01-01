# Referência da linguagem Enlace

Tudo o que a linguagem faz hoje. Os exemplos desta página são executados a cada alteração do projeto, e a
saída mostrada é a do interpretador.

O Enlace ainda é um protótipo: a sintaxe pode mudar até a versão 1.0. O que cada versão mudou, e o que
exige ajuste, está em [O que mudou na linguagem](MUDANCAS.md). O que ainda não existe, em [Limitações](#limitações).

## Primeiro programa

Um programa é um arquivo de texto com a extensão `.enlace`. A execução começa na função `principal`,
que é obrigatória e não recebe parâmetros.

```enlace
func principal():
    var nome := "mundo"
    imprimir("Olá, {nome}!")
```

```saida
Olá, mundo!
```

Para executar, passe o arquivo ao interpretador:

```text
./enlace programa.enlace
```

No Windows, use `.\enlace.exe programa.enlace`. O arquivo precisa ter a função `principal`: sem ela, ele é um [módulo](#módulos), que só outro programa usa. O que vier depois do arquivo é [do programa](#argumentos-e-teclado). A opção `--versao` mostra a versão instalada.

Antes de executar, o Enlace confere o programa inteiro. Se houver erro, nenhuma instrução roda. O programa
termina com código 0 quando dá certo e 1 quando há erro.

## Estrutura do código

Fora das funções só pode haver importações de [módulos](#módulos), funções e tipos. Não há variáveis globais. A
ordem das funções e dos tipos não importa, mas um módulo precisa ser importado antes de ser usado.

- **Blocos** são marcados pela indentação, como em Python. Use quatro espaços; um tab vale quatro colunas.
- **Bloco de uma instrução** pode ficar na mesma linha: `se x > 0: imprimir(x)`. No corpo de uma função,
  não.
- **Linhas longas** podem ser quebradas livremente dentro de `(...)` e `[...]`.
- **Comentários** começam com `//` e vão até o fim da linha. Não há comentário de bloco.
- **O arquivo** precisa estar em UTF-8; em outra codificação, ele é recusado. Quebras de linha do Windows e do Linux funcionam.

### Nomes

Nomes podem ter letras, números e `_`, mas não começam por número. Acentos são aceitos e fazem parte do nome:
`preço` e `preco` são diferentes. Para evitar confusão, o Enlace recusa dois nomes que só diferem no acento no
mesmo lugar. Uma variável também não pode ter o nome de um `tipo` do mesmo
arquivo nem de `Algo`, `Nada`, `Ok` e `Erro`.

```enlace
func principal():
    var preço := 10
    imprimir(preco)
```

```saida
1 erro(s) de tipo -- o programa não foi executado:
  linha 3: variável não definida: 'preco'. Você quis dizer 'preço'?
```

A sugestão aparece quando existe um nome parecido, inclusive de função, campo, tipo, módulo ou palavra da linguagem: `imprimr` sugere `imprimir`, e
`enquato x < 3:` sugere `enquanto`. Em nomes de até três letras, só o acento e as maiúsculas contam, e nomes que diferem em um número, como `valor1` e
`valor2`, nunca são confundidos.

### Palavras reservadas

```text
func  funcao  tipo  privado  importar  como  var
se  senao  senaose  enquanto  para  cada  em  combinar  caso  retornar
tentar  capturar  relancar  tarefa  ceder
verdadeiro  falso  e  ou  nao
```

`func` e `funcao` são a mesma palavra. As formas com acento também valem: `função`, `senão`, `senãose`,
`não` e `relançar`.

`fixo` e `interface` não são reservadas. Só têm função especial antes de outro nome, como em `fixo x := 1` e `interface Nome:`. Nos outros
lugares, servem de nome para campos, parâmetros, variáveis e o que mais você precisar:

```enlace
tipo Custo(fixo, variavel: decimal)

func principal():
    var custo := Custo(fixo: 100.0, variavel: 25.5)
    custo.fixo = 110.0
    imprimir(custo.fixo + custo.variavel)
```

```saida
135.5
```

Se faltar o nome depois delas, como em `fixo := 5`, a mensagem diz isso.

`parar` e `continuar` também não são reservadas: só têm função especial sozinhas, como instrução. `parar = 1` e `parar()` usam uma variável e uma função suas.

## Tipos básicos

| Tipo | Guarda | Exemplos |
|---|---|---|
| `inteiro` | Números inteiros de 64 bits | `42`, `-7`, `1_000_000` |
| `decimal` | Números com casas decimais, exatos | `3.14`, `10.0` |
| `data` | Um dia do calendário | `data(2026, 12, 28)` |
| `texto` | Texto em Unicode | `"São Paulo"` |
| `booleano` | Verdadeiro ou falso | `verdadeiro`, `falso` |

### Decimal

O `decimal` guarda o número exatamente como você o escreve, e por isso serve para dinheiro:

```enlace
func principal():
    imprimir(0.1 + 0.2 == 0.3)
    imprimir(1.10 * 3.0, 7.0 / 2.0)
    imprimir(2.0 / 3.0)
```

```saida
verdadeiro
3.3 3.5
0.66666666666666666666666666666666666667
```

- **Tamanho:** até 38 dígitos ao todo, e até 38 casas depois do ponto.
- **Conta que não cabe em 38 dígitos**, como `2.0 / 3.0`, perde só as últimas casas, arredondadas. Soma, subtração, multiplicação e
  divisão arredondam uma única vez, a partir do resultado exato. O resto (`%`) é sempre exato.
- **Parte inteira que não cabe** em 38 dígitos é erro, que `tentar` captura. Nunca há "infinito" nem "não é um número".
- **Arredondamento:** o dígito mais próximo; na metade exata, o que se afasta do zero: `2.5` vira `3` e `-2.5` vira `-3`. Para outras
  regras, veja [as funções de números](#funções-de-números).
- **Zeros no fim** não fazem parte do valor: `1.50` é o mesmo que `1.5`, e aparece assim. Para mostrar duas casas, use
  [`formatar`](#texto-e-número).

### Limite escrito no tipo

`decimal(P, E)` e `inteiro32` limitam o que uma variável, um parâmetro, um campo ou o resultado de uma função pode guardar:

| Tipo | O que aceita |
|---|---|
| `decimal(10, 2)` | Até 10 dígitos, 2 deles depois do ponto; o que passa de 2 casas é arredondado |
| `inteiro32` | De -2147483648 a 2147483647 |
| `inteiro64` | O mesmo que `inteiro` |

```enlace
tipo Item(nome: texto, preco: decimal(10, 2), quantidade: inteiro32)

func principal():
    var i := Item("Café", 19.999, 3)
    imprimir(i)
    i.preco = 10.0 / 3.0
    imprimir(i.preco, i.preco * 3.0)
    tentar:
        i.quantidade = 3000000000
    capturar erro:
        imprimir(erro)
```

```saida
Item(Café, 20, 3)
3.33 9.99
linha 9: 3000000000 não cabe em inteiro32
```

- **O limite vale sempre que algo é guardado ali**, não só na criação. Valor que não cabe é erro, e o anterior continua lá.
- **O limite não acompanha o valor.** As contas usam 38 dígitos ou 64 bits, e só o que é guardado se ajusta. Em
  `var x := i.preco`, `x` é um `decimal` sem limite.

O limite também pode ficar entre `<` e `>`, a partir da v0.10. Ele passa a ser da lista, e vale para tudo que entrar nela, mesmo por outra variável:

```enlace
func total(itens: Lista<decimal>) -> decimal:
    var soma := 0.0
    para cada x em itens:
        soma = soma + x
    retornar soma

func principal():
    var precos: Lista<decimal(10, 2)> = [19.999, 5.0]
    adicionar(precos, 10.0 / 3.0)
    imprimir(precos, total(precos))
```

```saida
[20, 5, 3.33] 28.33
```

- **Uma lista com limite** pode ser usada onde se pede `Lista<decimal>`, como em `total`.
- **Uma lista sem limite** não pode ser usada onde se pede `Lista<decimal(10, 2)>`, porque os valores dela mudariam para quem já a usa.
  Passe uma nova, com `precos[:]`: ela não herda o limite e recebe o de onde for guardada.
- **Vale o mesmo** para os [tipos com parâmetro](#tipos-com-parâmetro): em `Pilha<decimal(10, 2)>`, todo `T` tem o limite.

### Data

Uma `data` é um dia, sem hora, dos anos 1 a 9999. `d.ano`, `d.mes`, `d.dia` e `d.dia_semana` são inteiros, e a semana vai de 1,
segunda-feira, a 7, domingo.

```enlace
func principal():
    var vence := data(2027, 1, 31)
    imprimir(vence, vence.mes, vence.dia_semana)
    imprimir(somar_dias(vence, 1), somar_meses(vence, 1))
    imprimir(vence < data(2027, 2, 1), dias_entre(vence, data(2027, 12, 25)))
    imprimir(formatar_data(vence, "dd/mm/aaaa"))
```

```saida
2027-01-31 1 7
2027-02-01 2027-02-28
verdadeiro 328
31/01/2027
```

Datas podem ser comparadas e ordenadas. Uma data não muda: as funções devolvem outra. Todas estão em
[Funções de data](#funções-de-data).

## Variáveis

`var` cria uma variável. O tipo é descoberto pelo valor, ou declarado por você.

```enlace
func principal():
    var total := 0
    var cidade: texto = "Recife"
    total = total + 5
    imprimir(cidade, total)
```

```saida
Recife 5
```

O costume é usar `:=` sem tipo e `=` com tipo, mas os dois são aceitos em ambos os casos. Toda variável recebe
um valor ao ser criada, e o tipo dela não muda depois.

Uma variável existe até o fim do bloco em que foi criada. Repetir `var` com o mesmo nome cria outra variável, que
pode ter outro tipo.

### Várias variáveis com o mesmo valor

Uma declaração pode criar várias variáveis do mesmo tipo, com um valor inicial que vale para todas. Disponível a partir da v0.10.

```enlace
func principal():
    var entradas, saidas: inteiro64 = 0
    var manha, tarde: Lista<texto> = ["café"]
    entradas = entradas + 5
    adicionar(tarde, "lanche")
    imprimir(entradas, saidas, manha, tarde)
```

```saida
5 0 [café] [café, lanche]
```

- **Cada variável tem o próprio valor.** Ele é calculado uma vez só, e cada uma recebe uma [cópia completa](#listas-são-compartilhadas):
  mudar a lista de uma não muda a da outra, nem a original.
- **O tipo é obrigatório**, com `=`. `var a, b := 0` é recusado.
- **Tudo ou nada:** se o valor não couber no tipo, nenhuma das variáveis é criada.
- **`fixo a, b: inteiro = 1`** funciona do mesmo jeito.
- **Valores diferentes** pedem declarações separadas. Funções, e tipos que as guardam, também.

### Valores fixos

`fixo` declara um valor que não pode ser alterado: a variável não recebe outro, e o que há dentro dela também não muda. Disponível a
partir da v0.10.

```enlace
func acrescentar(nomes: Lista<texto>):
    adicionar(nomes, "Caio")

func principal():
    fixo taxa: decimal(5, 2) = 12.5
    var equipe := ["Ana", "Bia"]
    fixo inicial := equipe
    adicionar(equipe, "Davi")
    imprimir(taxa, equipe, inicial)
    tentar:
        acrescentar(inicial)
    capturar erro:
        imprimir(erro)
```

```saida
12.5 [Ana, Bia, Davi] [Ana, Bia]
linha 2: o valor é fixo e não pode ser alterado; copiar(x) cria outro, que pode
```

- **Mudar pelo próprio nome**, como em `taxa = 1.0` ou `adicionar(inicial, "Eva")`, é recusado antes de executar. Por outro caminho,
  como na função acima, é um erro que `tentar` captura.
- **O valor não acompanha a origem:** se outra variável já usa a lista ou o `tipo`, `fixo` guarda uma cópia completa.
- **Uma função** guardada em `fixo` não pode ser trocada, mas as variáveis em volta que ela usa continuam podendo mudar.

## Texto

Textos ficam entre aspas duplas e podem ocupar várias linhas. Dentro deles, `{...}` insere o valor de uma
expressão.

```enlace
func principal():
    var itens := ["caneta", "papel"]
    imprimir("São {tamanho(itens)} itens, e o primeiro é {itens[0]}.")
    imprimir("Chaves de verdade: \{assim\}")
    imprimir("Total: " + "R$ 10")
```

```saida
São 2 itens, e o primeiro é caneta.
Chaves de verdade: {assim}
Total: R$ 10
```

| Escreva | Para obter |
|---|---|
| `\n` | Nova linha |
| `\t` | Tabulação |
| `\r` | Retorno de carro |
| `\"` | Aspas |
| `\\` | Barra invertida |
| `\{` e `\}` | Chaves |

O `+` só junta texto com texto. Para juntar outros valores, use `{...}`. Dentro das chaves, aspas são escritas
`\"`. Para definir as casas de um número, use [`formatar`](#texto-e-número).

## Operadores

Da menor para a maior precedência:

| Operadores | Função |
|---|---|
| `ou` | Um dos dois é verdadeiro |
| `e` | Os dois são verdadeiros |
| `==` `!=` | Igual, diferente |
| `<` `>` `<=` `>=` | Comparação |
| `+` `-` | Soma, subtração; `+` também junta textos |
| `*` `/` `%` | Multiplicação, divisão, resto |
| `nao` `!` `-` | Negação, número negativo |
| `f(x)` `x.campo` `x[i]` `x?` | Chamada, campo, item, propagação |

```enlace
func principal():
    imprimir(7 / 2, -7 / 2, 7 % 3)
    imprimir(7.0 / 2.0, decimal(7) / 2.0)
    imprimir([1, 2] == [1, 2], "Z" < "a")
    imprimir(verdadeiro e nao falso)
```

```saida
3 -3 1
3.5 3.5
verdadeiro verdadeiro
verdadeiro
```

- **Divisão entre inteiros** descarta a parte decimal. Para obtê-la, converta com `decimal(x)`.
- **Inteiro e decimal** não se misturam em contas sem essa conversão.
- **Conta que não cabe** em 64 bits, ou em 38 dígitos no `decimal`, é erro, assim como divisão e resto por zero. O número nunca dá a volta.
- **Inteiro e decimal podem ser comparados**, e a comparação é exata: `1 == 1.0`.
- **Datas** só podem ser comparadas entre si: `<` significa "antes de".
- **`==` compara o conteúdo**, inclusive de listas e de valores de um `tipo`. Só compare valores do mesmo tipo.
- **Não há limite de níveis** para comparar ou imprimir, a partir da v0.11. Listas que contêm a si mesmas são iguais se percorrer uma e outra
  nunca mostra diferença, e aparecem com `...` no lugar da repetição.
- **Textos** são ordenados pelos bytes em UTF-8: maiúsculas vêm antes de minúsculas, e letras acentuadas,
  depois do `z`.
- **`e` e `ou`** só avaliam o lado direito quando precisam.
- **Condições** são sempre booleanas: `se 1:` não é aceito.

## Decisões e repetições

### `se`, `senaose`, `senao`

```enlace
func situacao(nota: inteiro) -> texto:
    se nota >= 7:
        retornar "aprovado"
    senaose nota >= 5:
        retornar "recuperação"
    senao:
        retornar "reprovado"

func principal():
    imprimir(situacao(8), situacao(5), situacao(2))
```

```saida
aprovado recuperação reprovado
```

### `enquanto`

```enlace
func principal():
    var i := 1
    enquanto i <= 3:
        imprimir("contagem: {i}")
        i = i + 1
```

```saida
contagem: 1
contagem: 2
contagem: 3
```

### `para cada`

Percorre os itens de uma lista. Outro valor, como um texto, é recusado antes de executar.

```enlace
func principal():
    para cada fruta em ["uva", "manga"]:
        imprimir(fruta)
```

```saida
uva
manga
```

**Mudar a lista durante o laço:**

| O que o laço faz com a lista que percorre | O que acontece |
|---|---|
| Acrescentar itens com `adicionar` | Permitido; eles ficam fora deste laço |
| Trocar um item, como em `lista[0] = x` | Permitido; se ele ainda não foi visitado, o laço recebe o novo |
| `remover`, `ordenar` ou `inverter` | Erro no fim da volta, que `tentar` captura |

Com os itens em outras posições, o laço pularia alguns e repetiria outros. O erro ocorre mesmo que a mudança seja feita por uma função chamada no laço ou por outra
tarefa, e mesmo que a lista termine com o mesmo tamanho. Para remover enquanto percorre, percorra uma cópia:

```enlace
func principal():
    var fila := [5, 8, 13]
    para cada n em copiar(fila):
        se n % 2 != 0: remover(fila, 0)
    imprimir(fila)
```

```saida
[13]
```

Remover e sair na mesma volta, com `parar` ou `retornar`, é permitido.

### Sair do laço e pular um item

`parar` termina o laço, e `continuar` passa para a próxima volta. Valem em `enquanto` e em `para cada`.

```enlace
func principal():
    para cada n em [4, -1, 7, 0, 9]:
        se n < 0: continuar
        se n == 0: parar
        imprimir(n)
```

```saida
4
7
```

- **Laços um dentro do outro:** só o mais próximo é afetado. Para sair de todos, ponha-os em uma função e use `retornar`.
- **Fora de um laço**, são erro antes de executar. Uma função chamada no laço não pode parar o laço de quem a chamou.
- **Dentro de `tentar`, `capturar`, `se` e `combinar`**, funcionam do mesmo jeito.
- **`enquanto verdadeiro` com um `parar`** pode chegar ao fim. Se a função devolve um valor, falta um `retornar` depois do laço.

## Funções

Todo parâmetro tem tipo. Se a função devolve um valor, o tipo dele vem depois de `->`, e todos os caminhos
precisam chegar a um `retornar`.

```enlace
func dobro(n: inteiro) -> inteiro:
    retornar n * 2

func saudar(nome: texto, saudacao: texto = "Olá"):
    imprimir("{saudacao}, {nome}!")

func area(largura, altura: decimal) -> decimal:
    retornar largura * altura

func somar(...numeros: inteiro) -> inteiro:
    var total := 0
    para cada n em numeros:
        total = total + n
    retornar total

func principal():
    imprimir(dobro(21))
    saudar("Ana")
    saudar(saudacao: "Bom dia", nome: "Beto")
    imprimir(area(2.0, 1.5))
    imprimir(somar(1, 2, 3))
```

```saida
42
Olá, Ana!
Bom dia, Beto!
3
6
```

- **Parâmetros do mesmo tipo** podem dividir a anotação: em `largura, altura: decimal`, os dois são `decimal`. Um parâmetro
  com valor padrão ou `...` é declarado sozinho, com o próprio tipo. Disponível a partir da v0.8.
- **Valor padrão:** `saudacao: texto = "Olá"` torna o argumento opcional.
- **Argumentos com nome** podem vir em qualquer ordem.
- **`...` no último parâmetro** aceita vários valores, que chegam como uma lista.

### Funções como valores

Uma função pode ser guardada, passada adiante e criada no lugar. O tipo dela diz o que recebe e o que devolve, como em
`func(inteiro, texto) -> booleano`.

```enlace
func aplicar(itens: Lista<inteiro>, f: func(inteiro) -> inteiro) -> Lista<inteiro>:
    var saida: Lista<inteiro> = []
    para cada item em itens:
        adicionar(saida, f(item))
    retornar saida

func triplo(n: inteiro) -> inteiro:
    retornar n * 3

func principal():
    var fator := 10
    imprimir(aplicar([1, 2], triplo))
    imprimir(aplicar([1, 2], func(n: inteiro): n * fator))
```

```saida
[3, 6]
[10, 20]
```

A função criada no lugar é sempre uma única expressão, sem `retornar`. Ela enxerga as variáveis em volta e
acompanha as mudanças delas, mesmo depois que a função de fora termina.

- **O que é conferido:** `aplicar([1], maiusculo)` é recusado antes de executar, porque `maiusculo` recebe texto. Também é
  conferida cada chamada da função guardada.
- **Sem `->`**, como em `func(texto)`, o que ela devolve não importa. Parâmetros com valor padrão podem sobrar.
- **Argumentos com nome** não são aceitos em uma função guardada com esse tipo, porque ele não tem os nomes.
- **`Funcao`** aceita qualquer função e não confere a chamada: se os argumentos estiverem errados, o erro só aparece na hora. É também
  o tipo de `var f := triplo`, que pode receber depois uma função diferente. Em `fixo f := triplo`, a chamada é conferida.

O tipo com parâmetros está disponível a partir da v0.10. Com [parâmetros de tipo](#funções-com-parâmetro-de-tipo), uma função como
`mapear` serve para qualquer lista:

```enlace
func mapear<T, U>(itens: Lista<T>, f: func(T) -> U) -> Lista<U>:
    var saida: Lista<U> = []
    para cada item em itens:
        adicionar(saida, f(item))
    retornar saida

func principal():
    var precos := mapear([5, 8], func(n: inteiro): "R$ {n}")
    imprimir(precos, mapear(precos, tamanho))
```

```saida
[R$ 5, R$ 8] [4, 4]
```

### Limite de chamadas

Uma função pode chamar a si mesma. O limite é de 512 chamadas umas dentro das outras em cada tarefa, incluindo
`principal`; passar dele encerra o programa. Uma chamada aceita até 1000 argumentos.

## Listas

`Lista<T>` guarda itens do mesmo tipo, a partir da posição 0.

```enlace
func principal():
    var notas := [7, 9, 4]
    adicionar(notas, 10)
    notas[2] = 6
    imprimir(notas, tamanho(notas))
    imprimir(notas[0], notas[1:3], notas[:1], notas[2:])
    ordenar(notas)
    imprimir(notas)
```

```saida
[7, 9, 6, 10] 4
7 [9, 6] [7] [6, 10]
[6, 7, 9, 10]
```

- **Posição inexistente** é erro, que pode ser [capturado](#erros-durante-a-execução). Não há posição negativa.
- **`lista[início:fim]`** cria uma lista nova, sem incluir o fim. Limites fora da lista são ajustados.
- **A lista vazia** `[]` aceita qualquer tipo de item. Declare o tipo para que os itens sejam conferidos:
  `var nomes: Lista<texto> = []`.

### Listas são compartilhadas

Atribuir uma lista a outra variável, ou passá-la a uma função, não faz cópia: as duas são a mesma lista. `copiar(x)`, disponível a partir da
v0.10, cria uma cópia completa, que não divide nada com a original.

```enlace
func principal():
    var a := [[1], [2]]
    var mesma := a
    var fatia := a[:]
    var copia := copiar(a)
    adicionar(mesma, [3])
    adicionar(a[0], 9)
    imprimir(a)
    imprimir(fatia)
    imprimir(copia)
```

```saida
[[1, 9], [2], [3]]
[[1, 9], [2]]
[[1], [2]]
```

| Valor | `var b := a` | `a[:]` | `copiar(a)` |
|---|---|---|---|
| Número, texto, booleano, data | Mudar uma variável nunca muda a outra | | O mesmo valor |
| Lista | A mesma lista | Outra lista, com os mesmos itens dentro | Outra lista, com cópia de tudo o que há dentro |
| `tipo` | O mesmo valor: mudar um campo aparece nas duas | | Outro valor, com cópia de cada campo |
| `Algo`, `Ok` e `Erro` | O conteúdo é o mesmo | | Cópia do conteúdo |
| Função | A mesma função | | A mesma função, com as mesmas variáveis em volta |

A cópia mantém os [limites](#limite-escrito-no-tipo) e pode ser alterada, mesmo que a original seja [fixa](#valores-fixos). Uma lista que
aparece em dois lugares da original aparece nos mesmos dois lugares da cópia, ainda como uma só.

## Tipos próprios

`tipo` reúne valores com nome. Para criar um, chame o tipo como uma função.

```enlace
tipo Cliente(codigo: inteiro, nome: texto)

func principal():
    var c := Cliente(1, "Ana")
    c.nome = "Ana Maria"
    imprimir(c.nome)
    imprimir(c == Cliente(nome: "Ana Maria", codigo: 1))
```

```saida
Ana Maria
verdadeiro
```

Campos do mesmo tipo podem dividir a anotação, como os parâmetros: `tipo Ponto(x, y: decimal)`.

Como as listas, esses valores são compartilhados: duas variáveis podem se referir ao mesmo cliente.

### Métodos

Um método é uma função declarada com `em Tipo`. O primeiro parâmetro recebe o valor antes do ponto; o costume é
chamá-lo de `self`.

```enlace
tipo Conta(saldo: inteiro)

func depositar(self: Conta, valor: inteiro) em Conta:
    self.saldo = self.saldo + valor

func positiva(self: Conta) -> booleano em Conta:
    retornar self.saldo > 0

func principal():
    var conta := Conta(0)
    conta.depositar(50)
    imprimir(conta.saldo, conta.positiva())
```

```saida
50 verdadeiro
```

Se um campo e um método tiverem o mesmo nome, vale o campo.

### Tipos com parâmetro

Um tipo pode deixar em aberto o tipo do que guarda. O nome entre `<` e `>` vale nos campos e nos métodos.

```enlace
tipo Pilha<T>(itens: Lista<T>)

func empilhar(self: Pilha<T>, valor: T) em Pilha:
    adicionar(self.itens, valor)

func topo(self: Pilha<T>) -> T em Pilha:
    retornar self.itens[tamanho(self.itens) - 1]

func principal():
    var numeros := Pilha([1, 2])
    numeros.empilhar(3)
    var nomes: Pilha<texto> = Pilha([])
    nomes.empilhar("Ana")
    imprimir(numeros.topo() + 1, nomes)
```

```saida
4 Pilha([Ana])
```

Misturar tipos é erro antes de executar: `numeros.empilhar("Ana")` é recusado, porque `numeros` é uma `Pilha<inteiro>`.

- **O tipo é descoberto pelos valores.** Em `Pilha([1, 2])`, `T` é `inteiro`. Em `Pilha([])` ainda não se sabe, e o primeiro uso
  define: depois de `empilhar(1)`, a pilha é de inteiros. Para dizer antes, declare: `var nomes: Pilha<texto> = Pilha([])`.
- **Vários parâmetros** são separados por vírgula: `tipo Par<A, B>(primeiro: A, segundo: B)`.
- **Dentro dos métodos**, um valor do tipo `T` pode ser guardado, passado adiante, comparado com `==` e mostrado. Contas e
  campos são recusados, porque dependem do tipo.
- **Um método pode servir a um caso só:** `func soma(self: Pilha<inteiro>) -> inteiro em Pilha` só pode ser chamado em uma pilha de inteiros.
- **Sem `<` e `>`**, `Pilha` aceita uma pilha de qualquer coisa. Em um método com `self: Pilha`, o que ela guarda não é conferido.

### Funções com parâmetro de tipo

Uma função também pode declarar parâmetros entre `<` e `>`, para dizer que o que ela devolve acompanha o que recebeu.

```enlace
func primeiro<T>(itens: Lista<T>, padrao: T) -> T:
    se tamanho(itens) == 0:
        retornar padrao
    retornar itens[0]

func principal():
    var idade := primeiro([30, 25], 0)
    imprimir(idade + 1, primeiro(["Ana"], "ninguém"))
```

```saida
31 Ana
```

`primeiro([30, 25], "ninguém")` é recusado, porque o valor padrão não é do tipo dos itens. O tipo é sempre descoberto pelos
argumentos: não há como escrevê-lo na chamada. Os métodos também aceitam os próprios parâmetros, além dos do tipo.

Dentro da função, vale para `T` o mesmo que nos métodos: guardar, passar adiante, comparar com `==` e mostrar.

Tipos conferidos e funções com parâmetro estão disponíveis a partir da v0.10.

### Interfaces

Uma interface diz o que um valor precisa saber fazer, sem dizer de que tipo ele é. Um tipo a cumpre quando tem todos os
métodos dela; não é preciso declarar isso em lugar nenhum. Disponível a partir da v0.10.

```enlace
interface Cobravel:
    func descricao() -> texto
    func total() -> decimal

tipo Produto(nome: texto, preco: decimal)
tipo Servico(nome: texto, horas: decimal)

func descricao(self: Produto) -> texto em Produto:
    retornar self.nome
func total(self: Produto) -> decimal em Produto:
    retornar self.preco

func descricao(self: Servico) -> texto em Servico:
    retornar "{self.nome}, {self.horas} h"
func total(self: Servico) -> decimal em Servico:
    retornar self.horas * 80.0

func somar(itens: Lista<Cobravel>) -> decimal:
    var soma := 0.0
    para cada item em itens:
        imprimir(item.descricao())
        soma = soma + item.total()
    retornar soma

func principal():
    imprimir(somar([Produto("Caneta", 2.5), Servico("Instalação", 1.5)]))
```

```saida
Caneta
Instalação, 1.5 h
122.5
```

Os métodos são escritos como são chamados: sem `self`, sem corpo e sem valor padrão. Se o tipo não cumpre, o erro aparece antes de
executar e diz o que falta:

```enlace
interface Cobravel:
    func total() -> decimal

tipo Brinde(nome: texto)

func cobrar(x: Cobravel):
    imprimir(x.total())

func principal():
    cobrar(Brinde("Chaveiro"))
```

```saida
1 erro(s) de tipo -- o programa não foi executado:
  linha 10: 'x' de 'cobrar' espera Cobravel, recebeu Brinde; falta o método 'total', que é func() -> decimal
```

- **Com um valor de interface**, só se usam os métodos dela, sem argumentos com nome. Os campos e os outros métodos do tipo não aparecem.
- **O método do tipo pode ter mais parâmetros**, se os que sobram tiverem valor padrão.
- **`Lista<Cobravel>` guarda tipos diferentes.** Uma `Lista<Produto>` não serve no lugar dela, porque nela alguém poderia pôr um
  `Servico`. Para aceitar as duas, declare a exigência em um parâmetro de tipo, como abaixo.
- **Números, textos, listas e datas** não cumprem interfaces: só valores de um `tipo`.
- **Uma interface pode ter parâmetros**, como `interface Comparavel<T>:`, e ser `privado`.

Em uma função ou em um `tipo`, `T: Interface` exige que `T` a cumpra. O resultado continua sendo do tipo que entrou:

```enlace
interface Comparavel<T>:
    func vem_antes(outro: T) -> booleano

tipo Aluno(nome: texto, nota: decimal)

func vem_antes(self: Aluno, outro: Aluno) -> booleano em Aluno:
    retornar self.nota > outro.nota

func primeiro_de<T: Comparavel<T>>(itens: Lista<T>) -> T:
    var escolhido := itens[0]
    para cada item em itens:
        se item.vem_antes(escolhido): escolhido = item
    retornar escolhido

func principal():
    var melhor := primeiro_de([Aluno("Ana", 8.5), Aluno("Bia", 9.0)])
    imprimir(melhor.nome)
```

```saida
Bia
```

## `Opcional` e `Resultado`

Uma função que pode não ter resposta devolve `Opcional<T>`: `Algo(valor)` ou `Nada`. Uma função que pode falhar
devolve `Resultado<T, E>`: `Ok(valor)` ou `Erro(motivo)`.

```enlace
func dividir(a: inteiro, b: inteiro) -> Resultado<inteiro, texto>:
    se b == 0:
        retornar Erro("não dá para dividir {a} por zero")
    retornar Ok(a / b)

func metade_da_divisao(a: inteiro, b: inteiro) -> Resultado<inteiro, texto>:
    var parte := dividir(a, b)?
    retornar Ok(parte / 2)

func mostrar(r: Resultado<inteiro, texto>):
    combinar r:
        caso Ok(valor):
            imprimir("deu {valor}")
        caso Erro(motivo):
            imprimir("falhou: {motivo}")

func principal():
    mostrar(metade_da_divisao(20, 2))
    mostrar(metade_da_divisao(20, 0))
```

```saida
deu 5
falhou: não dá para dividir 20 por zero
```

O `?` depois de um valor retira o conteúdo de `Ok` ou `Algo`. Se for `Erro` ou `Nada`, a função atual termina ali e
devolve isso a quem a chamou. Por esse motivo, ele só vale em funções que também devolvem `Resultado` ou
`Opcional`. Com `Resultado`, o tipo do erro precisa ser o mesmo nas duas.

## `combinar` e `caso`

`combinar` compara um valor com vários padrões, de cima para baixo, e executa o primeiro que servir.

```enlace
func descrever(n: Opcional<inteiro>) -> texto:
    combinar n:
        caso Algo(0):
            retornar "zero"
        caso Algo(x) se x > 100:
            retornar "grande: {x}"
        caso Algo(x):
            retornar "número {x}"
        caso Nada:
            retornar "sem número"

func principal():
    imprimir(descrever(Algo(0)))
    imprimir(descrever(Algo(500)))
    imprimir(descrever(Algo(7)))
    imprimir(descrever(Nada))
```

```saida
zero
grande: 500
número 7
sem número
```

| Padrão | Aceita |
|---|---|
| `caso 0`, `caso -1`, `caso "x"`, `caso verdadeiro` | Exatamente aquele valor |
| `caso x` | Qualquer valor, que recebe o nome `x` |
| `caso _` | Qualquer valor, sem dar nome |
| `caso Algo(x)`, `caso Ok(Algo(x))` | Aquela forma, com o conteúdo em `x` |
| `caso Ok` | Aquela forma, com qualquer conteúdo |
| `caso x se x > 10` | O padrão, desde que a condição seja verdadeira |

Para `Opcional` e `Resultado`, o Enlace exige que todos os casos sejam tratados. Um caso com condição, ou que só
aceita certo conteúdo, não conta. Para os outros valores isso não é conferido antes, e chegar ao fim sem nenhum
caso é erro na execução.

## Erros durante a execução

`tentar` protege um bloco. Se algo falhar ali dentro, mesmo em uma função chamada por ele, a execução passa para
`capturar`, que recebe a mensagem como texto.

```enlace
func principal():
    var precos := [100, 200]
    tentar:
        imprimir(precos[10])
    capturar erro:
        imprimir("Capturado: {erro}")
    imprimir("O programa continua.")
```

```saida
Capturado: linha 4: índice fora dos limites
O programa continua.
```

Dentro de `capturar`, `relancar` passa o mesmo erro para o `tentar` de fora:

```enlace
func principal():
    tentar:
        tentar:
            imprimir(1 / 0)
        capturar erro:
            imprimir("por dentro")
            relancar
    capturar erro:
        imprimir("por fora: {erro}")
```

```saida
por dentro
por fora: linha 4: divisão por zero
```

**Podem ser capturados:** posição inexistente em lista, campo ou método inexistente, `combinar` sem caso que sirva,
`para cada` em algo que não é lista, conta que não cabe em 64 bits, divisão por zero, operação entre tipos que não
a aceitam, chamada de algo que não é função, argumento errado que só aparece ao executar, em função embutida ou em
`Funcao`, e falhas de arquivo.

**Sempre encerram o programa:** excesso de chamadas umas dentro das outras e falta de memória.

Um erro que ninguém captura mostra a mensagem e encerra o programa com código 1. A mensagem começa pela linha.
Quando o erro vem de uma função embutida, é a linha em que ela foi chamada. Quando acontece dentro de um módulo, o arquivo vem antes:
`impostos.enlace, linha 2: divisão por zero`.

Para falhas esperadas, prefira `Resultado`: ele aparece no tipo da função, e quem chama precisa tratá-lo.

## Módulos

`importar` traz funções e tipos de outro arquivo, com um apelido.

```enlace
// arquivo: geometria.enlace
tipo Retangulo(largura, altura: inteiro)

func area(r: Retangulo) -> inteiro:
    retornar multiplicar(r.largura, r.altura)

privado func multiplicar(a: inteiro, b: inteiro) -> inteiro:
    retornar a * b
```

```enlace
importar "geometria.enlace" como geo

func principal():
    var r := geo.Retangulo(3, 4)
    imprimir(geo.area(r))
```

```saida
12
```

- **O caminho** parte da pasta do arquivo que importa, não importa de onde você execute o programa. Use `/` para entrar
  em uma pasta e `..` para voltar: `importar "../comum/datas.enlace" como datas`.
- **Um arquivo aberto por um atalho** do sistema (*link* simbólico ou junção) importa a partir da pasta em que ele realmente está.
- **Só o `importar` funciona assim.** Os arquivos que o programa lê e grava partem da pasta em que ele é executado.
- **O apelido** vale só no arquivo que faz o `importar`. Uma variável local com o mesmo nome o esconde.
- **`privado`** impede o uso de uma função, tipo, interface ou método fora do próprio arquivo. Um método privado também não conta para
  cumprir uma [interface](#interfaces).
- **Dois arquivos não podem se importar** um ao outro, nem em círculo.
- **Um arquivo é um módulo só:** se dois arquivos importam o mesmo, por qualquer caminho, recebem os mesmos tipos e funções, e os valores de um
  servem no outro. Arquivos diferentes são módulos diferentes, mesmo com o conteúdo igual.
- **Cada apelido é de um módulo só** no arquivo. Repetir um é erro.
- **O apelido não faz parte do nome do tipo:** `imprimir` mostra `Ponto(1, 2)`, e não `geo.Ponto(1, 2)`. Nas mensagens de erro, se o programa tiver dois tipos
  com o mesmo nome, o arquivo vem junto: `Ponto (comum/geometria.enlace)`.

### O que um módulo enxerga

A partir da v0.11, um arquivo enxerga só o que ele declara, o que ele importa e as [funções embutidas](#funções-embutidas). Nunca o que
está em quem o importa:

```enlace
// arquivo: calculo.enlace
func total(valor: decimal) -> decimal:
    retornar valor + frete()
```

```enlace
importar "calculo.enlace" como calculo

func frete() -> decimal:
    retornar 10.0

func principal():
    imprimir(calculo.total(50.0))
```

```saida
1 erro(s) de tipo -- o programa não foi executado:
  calculo.enlace, linha 3: função ou variável não definida: 'frete'
```

Assim o módulo funciona igual em qualquer programa. O que ele precisa de fora chega por argumento, que pode ser um valor, uma função ou
um valor que cumpra uma interface.

- **Funções com nome de embutida** valem só no arquivo que as declara. Se o seu programa tem uma função `tamanho`, os módulos continuam usando a embutida.
- **Um módulo não acrescenta métodos** a um tipo de outro arquivo: `em` só aceita um tipo do próprio arquivo.

## Tarefas

`tarefa` agenda uma chamada, e `ceder` passa a vez. As tarefas se revezam: só uma roda por vez, e a troca acontece
apenas em `ceder`, em `esperar` ou quando uma tarefa termina.

```enlace
func contar(nome: texto):
    para cada i em [1, 2]:
        imprimir("{nome}: {i}")
        ceder

func principal():
    tarefa contar("A")
    tarefa contar("B")
    para cada i em [1, 2, 3]:
        ceder
```

```saida
A: 1
B: 1
A: 2
B: 2
```

- **A função e os argumentos** são calculados na hora em que `tarefa` é executada; só a chamada fica para depois. Uma
  variável que mudar em seguida não muda o que a tarefa recebeu. Listas e `tipo`s continuam compartilhados.
- **A ordem é a de chegada.** Uma tarefa nova, a que executa `ceder` e a que deixa de esperar vão para o fim da mesma fila.
- **O programa termina com `principal`.** Ele não espera ninguém: as tarefas que ainda não acabaram são canceladas.
- **Não há paralelismo:** tarefas não usam mais de um núcleo do processador.

### Receber o resultado

A partir da v0.11, `tarefa f(x)` também é um valor, que pode ser guardado. O tipo dele é `Tarefa<T>`, em que `T` é o que a função devolve. `esperar(t)`
passa a vez até a tarefa terminar e dá o resultado dela:

```enlace
func total(itens: Lista<decimal>) -> decimal:
    var soma := 0.0
    para cada item em itens:
        soma = soma + item
        ceder
    retornar soma

func somar_todas(tarefas: Lista<Tarefa<decimal>>) -> decimal:
    var soma := 0.0
    para cada t em tarefas:
        soma = soma + esperar(t)
    retornar soma

func principal():
    var loja: Tarefa<decimal> = tarefa total([10.5, 20.0])
    var site := tarefa total([5.0])
    imprimir("Loja: {esperar(loja)}")
    imprimir("Total: {somar_todas([loja, site])}")
```

```saida
Loja: 30.5
Total: 35.5
```

- **Uma tarefa roda uma vez só.** Esperar de novo dá o mesmo resultado, na hora.
- **`Tarefa` é uma referência.** Copiar a variável, passar como argumento, guardar em uma lista ou usar `copiar(t)` dá a mesma tarefa. `==` diz se duas
  variáveis guardam a mesma. Por isso `var a, b: Tarefa<inteiro> = tarefa f()` é recusado: declare uma de cada vez.
- **O resultado é o próprio valor**, não uma cópia: se for uma lista, todos os que esperam recebem a mesma.
- **Função sem retorno:** `esperar` serve para saber que ela terminou. Escrito sem `<T>`, o tipo `Tarefa` aceita qualquer uma.
- **Como valor, `tarefa` precisa de uma chamada**, e vai só até o fim dela: em `tarefa f() == t`, a comparação fica de fora.
- **Espera em círculo é um erro**, que `tentar` captura: uma tarefa não pode esperar por ela mesma, nem por outra que, direta ou indiretamente, espera por ela.
- **`Tarefa`, `esperar` e `cancelar` não são palavras reservadas.** Se o seu programa já usa um desses nomes, vale o seu.

### Erros em tarefas

Um erro que sai da função não encerra o programa. Ele fica guardado na tarefa, e `esperar` o entrega:

```enlace
func dividir(a: inteiro, b: inteiro) -> inteiro:
    retornar a / b

func principal():
    var t := tarefa dividir(10, 0)
    tentar:
        imprimir(esperar(t))
    capturar erro:
        imprimir("Não deu: {erro}")
    imprimir("O programa continua.")
```

```saida
Não deu: linha 2: divisão por zero
O programa continua.
```

A mensagem tem a linha em que o erro aconteceu. Esperar de novo dá o mesmo erro.

**Um erro que ninguém recebeu não passa em silêncio.** Se nenhum `esperar` o entregou, ele aparece na saída de erros, com a linha que criou a tarefa,
e o código de saída do programa é 1:

```text
erro na tarefa da linha 12: linha 2: divisão por zero
```

- **Quando aparece:** se nenhuma variável guarda mais a tarefa, assim que a vez passa. Senão, no fim de `principal`, na ordem em que os erros ocorreram.
- **Cada erro aparece uma vez.** O que `esperar` entregou não é mostrado de novo. Se quem esperava também parar por causa dele, só o erro de quem
  esperava conta.
- **Devolver `Erro(...)` não é falhar:** é um resultado como outro, e fica com quem chamou `esperar`.
- **Encerram o programa inteiro**, como antes: chamadas demais umas dentro das outras e os [limites de memória e tempo](#limitar-memória-e-tempo).

### Cancelar

`cancelar(t)` impede que a tarefa continue. Se ela ainda não começou, nem começa; se está em `ceder` ou `esperar`, não volta de lá:

```enlace
func contar():
    para cada i em [1, 2, 3]:
        imprimir(i)
        ceder

func principal():
    var t := tarefa contar()
    ceder
    ceder
    cancelar(t)
    ceder
    tentar:
        esperar(t)
    capturar erro:
        imprimir(erro)
```

```saida
1
2
linha 13: a tarefa foi cancelada
```

- **Nada é interrompido no meio.** Só se cancela uma tarefa que não está com a vez. Uma que nunca cede não pode ser cancelada.
- **Nenhuma instrução dela roda depois**, nem a de um `capturar`. Se ela precisa desfazer algo, faça isso em quem cancela.
- **O que ela usava é liberado na hora**: variáveis, valores e pilha. As funções de arquivo abrem e fecham o arquivo na mesma chamada, então nenhum fica aberto.
- **Uma tarefa que já terminou** não muda: o resultado ou o erro continua lá. Cancelar de novo não faz nada.
- **Quem esperava por ela** recebe o erro "a tarefa foi cancelada". A tarefa que ela esperava continua.
- **Cancelar não é um erro:** não aparece na saída de erros, nem muda o código de saída. Uma tarefa que tenta cancelar a si mesma, sim, recebe um erro.

## Funções embutidas

Estão sempre disponíveis, sem importar nada. "Número" significa `inteiro` ou `decimal`.

### Funções gerais

| Função | O que faz |
|---|---|
| `imprimir(...)` | Mostra os valores, separados por espaço, e pula de linha |
| `tamanho(x)` | Quantidade de itens da lista ou de caracteres do texto |
| `argumentos()` | O que foi escrito depois do nome do programa, como `Lista<texto>`: ver [Argumentos e teclado](#argumentos-e-teclado) |
| `ler_linha()` | Uma linha digitada, como `Opcional<texto>`: ver [Argumentos e teclado](#argumentos-e-teclado) |
| `agora_ms()` | Milissegundos desde 1970, como `inteiro` |
| `esperar(tarefa)` | Passa a vez até a [tarefa](#receber-o-resultado) terminar, e dá o resultado ou o erro dela. Desde a v0.11 |
| `cancelar(tarefa)` | Impede que a [tarefa](#cancelar) continue. Desde a v0.11 |

### Funções de lista

Todas alteram a própria lista.

| Função | O que faz |
|---|---|
| `adicionar(lista, valor)` | Acrescenta o valor ao fim |
| `remover(lista, posicao)` | Retira o item da posição e o devolve |
| `ordenar(lista)` | Coloca em ordem crescente; só números, só textos ou só datas |
| `inverter(lista)` | Inverte a ordem |
| `copiar(x)` | Cópia completa de uma lista, de um `tipo` ou de qualquer outro valor. Desde a v0.10 |

### Funções de texto

Nenhuma altera o texto original: todas devolvem o resultado.

| Função | O que faz |
|---|---|
| `maiusculo(s)`, `minusculo(s)` | Troca maiúsculas e minúsculas, inclusive letras acentuadas do português |
| `aparar(s)` | Retira espaços e quebras de linha das pontas |
| `contem(s, trecho)` | Diz se o trecho aparece no texto |
| `substituir(s, de, para)` | Troca todas as ocorrências |
| `dividir_texto(s, separador)` | Separa o texto em uma lista |
| `unir_texto(lista, separador)` | Junta os itens em um texto |

```enlace
func principal():
    var partes := dividir_texto("maçã,pera,uva", ",")
    imprimir(partes, maiusculo(partes[0]))
    imprimir(unir_texto(partes, " e "))
    imprimir(substituir("banana", "a", "o"), contem("banana", "nan"))
```

```saida
[maçã, pera, uva] MAÇÃ
maçã e pera e uva
bonono verdadeiro
```

### Funções de números

| Função | O que faz | Devolve |
|---|---|---|
| `abs(x)` | Valor sem sinal | O tipo de `x` |
| `arredondar(x)` | O mais próximo; na metade, o que se afasta do zero | `inteiro` |
| `arredondar_par(x)` | O mais próximo; na metade, o que termina em dígito par | `inteiro` |
| `piso(x)`, `teto(x)` | O de baixo, o de cima | `inteiro` |
| `truncar(x)` | Descarta as casas | `inteiro` |
| `decimal(x)` | Converte um número em decimal | `decimal` |
| `raiz(x)` | Raiz quadrada, com até 38 dígitos | `decimal` |
| `potencia(base, expoente)` | Potência; exata, se couber, quando o expoente é inteiro | `decimal` |
| `minimo(a, b)`, `maximo(a, b)` | O menor, o maior | O tipo do escolhido |
| `seno(x)`, `cosseno(x)` | Ângulo em radianos | `decimal` |
| `log(x)`, `log10(x)` | Logaritmo natural e na base 10 | `decimal` |
| `aleatorio()` | Número de 0 até antes de 1 | `decimal` |
| `aleatorio_inteiro(min, max)` | Inteiro entre os dois, inclusive | `inteiro` |

```enlace
func principal():
    imprimir(arredondar(2.5), piso(-1.5), teto(1.2))
    imprimir(arredondar(2.345, 2), arredondar_par(2.345, 2), truncar(2.349, 2))
    imprimir(raiz(9.0), potencia(1.1, 2), maximo(3, 8))
```

```saida
3 -2 2
2.35 2.34 2.34
3 1.21 8
```

As cinco funções de arredondamento aceitam a quantidade de casas, de 0 a 38, como segundo argumento, e então devolvem `decimal`.
A diferença entre elas:

| | `2.5` | `3.5` | `-2.5` | `2.4` | `-2.6` |
|---|---|---|---|---|---|
| `arredondar` | 3 | 4 | -3 | 2 | -3 |
| `arredondar_par` | 2 | 4 | -2 | 2 | -3 |
| `piso` | 2 | 3 | -3 | 2 | -3 |
| `teto` | 3 | 4 | -2 | 3 | -2 |
| `truncar` | 2 | 3 | -2 | 2 | -2 |

`seno`, `cosseno`, `log`, `log10` e `potencia` com expoente que não é inteiro dão um valor aproximado, com 15 dígitos. Contas sem
resultado, como `raiz(-1)` e `log(0)`, são erros que `tentar` captura.

Os números aleatórios não servem para senhas nem para segurança.

### Texto e número

| Função | O que faz | Devolve |
|---|---|---|
| `inteiro_de_texto(s)` | Lê um inteiro, como `"-12"` | `Resultado<inteiro, texto>` |
| `decimal_de_texto(s)` | Lê um número, como `"12.50"` ou `"12"` | `Resultado<decimal, texto>` |
| `formatar(x, casas)` | Escreve com vírgula, pontos de milhar e exatamente essas casas | `texto` |
| `formatar(x, casas, decimal, milhar)` | O mesmo, com os sinais que você escolher; sem o último, não separa o milhar | `texto` |

```enlace
func dobro(escrito: texto) -> Resultado<decimal, texto>:
    var n := decimal_de_texto(escrito)?
    retornar Ok(n * 2.0)

func principal():
    imprimir(dobro("12.50"), dobro("doze"))
    imprimir(formatar(1234567.891, 2), formatar(5, 2))
    imprimir(formatar(1234.5, 2, "."), formatar(1234567, 0, ",", " "))
```

```saida
Ok(25) Erro('doze' não é um número)
1.234.567,89 5,00
1234.50 1 234 567
```

A leitura aceita só a forma usada no código: um `-` opcional, dígitos e um ponto. Espaços, `+` e vírgula são recusados, porque
`1.234` seria ambíguo. Para ler `12,50`, troque a vírgula antes: `substituir(s, ",", ".")`.

### Funções de data

| Função | O que faz | Devolve |
|---|---|---|
| `data(ano, mes, dia)` | Cria a data; se ela não existe, é erro | `data` |
| `hoje()` | A data de hoje, no fuso do computador | `data` |
| `somar_dias(d, n)` | `n` dias depois; antes, se negativo | `data` |
| `somar_meses(d, n)` | O mesmo dia, `n` meses depois; se o mês é mais curto, o último dia dele | `data` |
| `dias_entre(a, b)` | Quantos dias de `a` até `b`; negativo se `b` vem antes | `inteiro` |
| `data_de_texto(s)` | Lê uma data escrita como `"2026-12-28"` | `Resultado<data, texto>` |
| `formatar_data(d, modelo)` | Troca `aaaa`, `aa`, `mm` e `dd` do modelo pelas partes da data | `texto` |

### Funções de arquivo

| Função | O que faz |
|---|---|
| `ler_arquivo_texto(caminho)` | Devolve o conteúdo de um arquivo de texto |
| `escrever_arquivo_texto(caminho, conteudo)` | Grava o arquivo, substituindo o que havia |

```enlace
func principal():
    escrever_arquivo_texto("lista.txt", "café\npão")
    var linhas := dividir_texto(ler_arquivo_texto("lista.txt"), "\n")
    imprimir(tamanho(linhas), linhas[1])
    tentar:
        ler_arquivo_texto("outro.txt")
    capturar erro:
        imprimir("Esse arquivo não existe.")
```

```saida
2 pão
Esse arquivo não existe.
```

Sem outra indicação, um programa acessa os mesmos arquivos que você. Para autorizar só algumas pastas, veja
[Limitar o acesso a arquivos](#limitar-o-acesso-a-arquivos).

### Argumentos e teclado

Desde a v0.13. `argumentos()` dá o que foi escrito depois do nome do programa, e `ler_linha()` espera uma linha digitada:

```enlace
func principal():
    para cada nome em argumentos():
        imprimir("Olá, {nome}!")
    imprimir("Quantos anos você tem?")
    combinar ler_linha():
        caso Algo(linha):
            combinar inteiro_de_texto(linha):
                caso Ok(anos): imprimir("Daqui a dez anos, {anos + 10}.")
                caso Erro(motivo): imprimir(motivo)
        caso Nada:
            imprimir("Nada foi digitado.")
```

```text
./enlace programa.enlace "Ana Lúcia" João
32
```

```saida
Olá, Ana Lúcia!
Olá, João!
Quantos anos você tem?
Daqui a dez anos, 42.
```

- **Tudo chega como texto.** Para fazer contas, use `inteiro_de_texto` ou `decimal_de_texto`.
- **As opções do Enlace vêm antes do arquivo.** Depois dele, tudo é do programa: em `./enlace programa.enlace --tempo 5`, não há limite de tempo, e
  `argumentos()` dá `[--tempo, 5]`.
- **No Windows, um `*` chega como foi escrito.** No Linux e no macOS, o terminal o troca antes pelos nomes dos arquivos.
- **`ler_linha()` devolve a linha sem a quebra.** Uma linha vazia é `Algo("")`.
- **`Nada` quer dizer que a entrada acabou:** o arquivo redirecionado terminou, ou alguém digitou Ctrl+D no Linux e no macOS, ou Ctrl+Z e Enter no Windows. Daí em
  diante, é sempre `Nada`.
- **Redirecionar funciona:** `./enlace programa.enlace < dados.txt` lê o arquivo, que precisa estar em UTF-8. Uma linha em outra codificação é um erro, que
  `tentar` captura, e a leitura continua na seguinte.
- **Enquanto espera, o programa inteiro para**, inclusive as outras [tarefas](#tarefas). A espera conta para o limite de `--tempo`, mas o programa só
  termina por causa dele depois que a linha chega.

## O que é conferido antes de executar

O Enlace mostra todos os erros de tipo de uma vez, com o número da linha e, se o erro está em um módulo, o arquivo:

```enlace
tipo Conta(saldo: inteiro)

func principal():
    var c := Conta("dez")
    imprimir(c.sald)
    imprimir(1 + 2.5)
```

```saida
3 erro(s) de tipo -- o programa não foi executado:
  linha 4: 'saldo' de 'Conta' espera inteiro, recebeu texto
  linha 5: tipo 'Conta' não tem campo 'sald'. Você quis dizer 'saldo'?
  linha 6: '+' entre inteiro e decimal sem conversão explícita — use decimal(x) ou trate um dos dois
```

Ele recusa:

- nome que não existe, nome repetido e nomes que só diferem no acento;
- argumento a mais, a menos, com nome errado ou de outro tipo;
- valor de um tipo em variável, campo ou lista de outro;
- conta ou comparação entre tipos que não combinam, e condição que não é booleana;
- campo inexistente em um `tipo`;
- função com `->` que pode terminar sem devolver valor;
- `combinar` que esquece um caso de `Opcional` ou `Resultado`;
- `?` onde não há `Opcional` ou `Resultado`, e `relancar` fora de `capturar`.

Quando não tem certeza do tipo, como no conteúdo de uma lista criada com `[]` sem anotação, o Enlace aceita. Nesse
caso o erro, se houver, aparece durante a execução.

Erros de escrita, como um parêntese que falta, também aparecem todos de uma vez, no máximo um por linha. Enquanto houver algum, os
tipos não são conferidos:

```text
2 erros de escrita -- o programa não foi executado:
  linha 2: esperado ')'
  linha 7: esperado ':'
```

### Conferir sem executar

A partir da v0.8, `--verificar` confere o programa e **nunca o executa**:

```bash
./enlace --verificar vendas.enlace
```

Cada erro vem com o arquivo, a linha e um código fixo, inclusive quando está em um módulo importado:

```text
vendas.enlace:6: E3006: variável não definida: 'sald'
impostos.enlace:2: E4022: 'retornar' devolve texto, mas a função declara -> decimal
2 erro(s) encontrado(s).
```

| Opção | Para que serve |
|---|---|
| `--biblioteca` | Conferir um módulo, que não tem `principal` |
| `--formato json` | Entregar o resultado a outro programa, como um editor |

O programa termina com o código 0 se não há erros, 1 se há e 2 se o arquivo não pôde ser lido ou uma opção está errada. A
primeira letra e o primeiro número do código dizem o assunto: `E1` escrita do código, `E2` sintaxe, `E3` nomes, `E4` tipos,
`E5` chamadas e `E6` módulos. São mostrados até 256 erros.

Para quem faz um editor, `--analisar` acrescenta os nomes do programa e onde cada um é usado, e `--descrever-linguagem` lista palavras e
funções embutidas. O formato está em
[ARCHITECTURE.md](projeto/ferramentas/ARCHITECTURE.md).

### Arrumar o código

A partir da v0.8, `--formatar` arruma recuos, espaços e linhas em branco, e grava o arquivo. O programa continua o mesmo, com todos os
comentários:

```bash
./enlace --formatar vendas.enlace
```

São quatro espaços por nível, um espaço em volta dos operadores e no máximo uma linha em branco seguida. As quebras de linha ficam
onde você as colocou. Um arquivo com erro de escrita não é alterado. Com `--formatar --conferir`, nada é gravado: o Enlace só diz quais
arquivos estão fora do formato, e termina com o código 1 se houver algum.

### Limitar memória e tempo

A partir da v0.11, quem executa um programa pode dizer o máximo que ele gasta. É útil para um programa que você não escreveu, ou que
pode ter um laço sem fim:

```bash
./enlace --memoria 256 --tempo 10 vendas.enlace
```

| Opção | Limite |
|---|---|
| `--memoria` | Em MB, do que o programa guarda ao mesmo tempo |
| `--tempo` | Em segundos de relógio, desde que o Enlace começa a ler o arquivo |

As duas são opcionais, vêm antes do arquivo e aceitam números inteiros de 1 a 999999. Sem elas, não há limite. Ao passar de um deles, o
programa é encerrado na hora, com o código de saída 3:

```text
erro: linha 7: o programa passou do limite de 10 segundos
```

- **`tentar` não captura** esses erros: o limite é de quem executa, não do programa.
- **A linha** é a da instrução em andamento, que pode ser qualquer uma do laço. No limite de memória ela não aparece.
- **Ler e conferir o programa também conta.** Se o tempo acabar antes de ele começar, a mensagem termina com `ao carregar`, sem a linha.
- **O que já foi feito continua feito:** um arquivo gravado antes do limite fica como está.
- **O processo ocupa um pouco mais** do que o limite de memória, porque o próprio Enlace e a pilha de cada tarefa não entram na conta.
- **O tempo não interrompe a espera por um arquivo**, como um que está em uma rede sem resposta.

### Limitar o acesso a arquivos

A partir da v0.12, quem executa um programa pode dizer em que pastas ele lê e grava:

```bash
./enlace --ler dados --gravar relatorios vendas.enlace
```

| Opção | O que o programa pode fazer |
|---|---|
| `--ler PASTA` | Ler o que está na pasta e nas de dentro dela |
| `--gravar PASTA` | Criar e substituir arquivos na pasta e nas de dentro dela |
| `--restrito` | Nada além do que as outras duas autorizam |

`--ler` e `--gravar` podem ser repetidas, e basta uma delas para que todo o resto seja recusado. Para não autorizar nada, use só
`--restrito`. Sem nenhuma das três, o programa acessa tudo o que você acessa. A pasta precisa existir, e o caminho dela parte da pasta em que
você executa o Enlace.

Um acesso recusado é um erro que `tentar` captura:

```text
linha 3: sem permissão para ler '../senhas.txt'
```

- **Ler e gravar são separados.** Para fazer os dois na mesma pasta, autorize os dois.
- **Não há desvio pelo caminho:** `..`, atalhos e outros nomes do mesmo arquivo levam ao lugar de verdade, e é ele que precisa estar autorizado.
- **Nem outro programa abre um desvio:** se uma pasta for trocada por um atalho enquanto o arquivo é aberto, o acesso é recusado.
- **A pasta autorizada é a que existia no começo.** Se ela for movida, ou se outra tomar o lugar dela, os próximos acessos são recusados.
- **Ligações físicas** (*hard links*) não são percebidas: os dois nomes são o mesmo arquivo.
- **`importar`** funciona na pasta do programa, nas de dentro dela e nas de `--ler`. Fora delas, é erro antes de executar.
- **Não substitui o isolamento do sistema.** As permissões valem para o que a linguagem faz, e não protegem de um defeito do próprio Enlace. Para
  um programa em que você não confia, use também um usuário sem privilégios, um contêiner ou uma máquina virtual, e os limites de memória e
  de tempo.

### Usar em outro programa

A partir da v0.12, um sistema em C, Python, Lazarus ou outra linguagem pode carregar um programa em Enlace, chamar as funções dele e tratar os
erros. Nesse uso, nenhum arquivo é acessível até o sistema autorizar. O guia está em [Enlace dentro de outro programa](INTEGRACAO.md).

## Limitações

O que ainda não existe:

- herança: use interfaces e guarde um valor dentro do outro;
- hora e fuso junto com a data;
- rede, banco de dados e expressões regulares;
- uso de vários núcleos do processador;
- em uma tarefa cancelada, um bloco de limpeza que rode sempre.

O que pode surpreender:

- **Tarefa cancelada:** o `capturar` dela não roda. E `principal` não espera por ninguém: use `esperar` no que precisa terminar.
- **Memória:** valores que se referem em círculo, como uma lista que contém a si mesma, não são liberados na hora: o Enlace os
  procura de tempos em tempos.
- **Números escritos sem ponto são inteiros:** `var preco: decimal = 10` é recusado. Escreva `10.0`, ou converta com `decimal(x)`.

O que está previsto, e em que ordem, está em [Versões](ROADMAP.md).

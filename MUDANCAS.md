# O que mudou na linguagem

O que cada versão mudou para quem escreve programas, da mais nova para a mais antiga. Cada uma começa pelo que pode exigir
ajuste no seu código e depois mostra o que é novo. Os exemplos são executados pela versão atual a cada alteração do projeto.

Até a 1.0, uma versão pode mudar o que já existia, e a mudança aparece aqui. Um programa escrito para a 1.0 vai continuar
rodando em toda a série 1. O que vem a seguir está em [Versões](ROADMAP.md).

| Versão | O que é novo | Exige ajuste? |
|---|---|---|
| [0.13](#versão-013) | `parar` e `continuar`, argumentos, teclado, módulos que trocam valores | Sim, em alguns programas |
| [0.12](#versão-012) | Permissões por pasta, uso dentro de outros programas | Não |
| [0.11](#versão-011) | Tarefas com resultado, módulos isolados, limites de uso | Sim, em programas com módulos ou tarefas |
| [0.10](#versão-010) | Tipos com parâmetro, interfaces, valores fixos, `copiar` | Só se misturava tipos |
| [0.9](#versão-09) | `decimal` exato, datas, conversão de texto em número | Sim, em contas e na forma de mostrar valores |
| [0.8](#versão-08) | Parâmetros agrupados, formatador, conferir sem executar | Sim, em alguns nomes |
| [0.7](#versão-07) | Primeira versão pública | |

Para saber de antemão o que precisa de ajuste, use `./enlace --verificar programa.enlace`: ele aponta os erros sem executar.
Os que só aparecem com o programa rodando estão marcados aqui.

## Versão 0.13

### Ajustes para a 0.13

**Remover itens da lista que o laço percorre é erro.** Antes, `para cada` pulava itens em silêncio. Vale também para `ordenar` e
`inverter`. Este erro só aparece com o programa rodando.

```enlace
func principal():
    var numeros := [1, 2, 2, 3]
    para cada n em numeros:
        se n == 2: remover(numeros, 1)
    imprimir(numeros)
```

```saida
erro: linha 3: a lista percorrida por 'para cada' perdeu itens ou mudou de ordem durante o laço; percorra uma cópia dela, ou saia com 'parar'
```

Monte outra lista, como abaixo, percorra `copiar(numeros)`, ou saia com `parar` logo depois de remover. Acrescentar e trocar itens continua permitido.

```enlace
func principal():
    var numeros := [1, 2, 2, 3]
    var ficam: Lista<inteiro> = []
    para cada n em numeros:
        se n == 2: continuar
        adicionar(ficam, n)
    imprimir(ficam)
```

```saida
[1, 3]
```

**As opções do Enlace vêm antes do arquivo.** O que vem depois agora é entregue ao programa.

| Comando | O que acontece na 0.13 |
|---|---|
| `enlace --restrito programa.enlace` | O programa roda sem acesso a arquivos |
| `enlace programa.enlace --restrito` | O programa roda **sem a restrição**, e recebe `--restrito` como argumento |

**Outros ajustes:**

| Antes | Agora | O que fazer |
|---|---|---|
| `imprimir` mostrava `p.Produto(1)` | Mostra `Produto(1)`, sem o apelido do módulo | Ajustar quem compara esse texto |
| `==` entre valores iguais, obtidos por dois módulos que importam o mesmo arquivo, dava `falso` | Dá `verdadeiro` | Rever condições que dependiam disso |
| `tipo escopo Nome(...)` | É erro: a palavra não tinha efeito | Escrever `tipo Nome(...)` |
| Um módulo aberto por um atalho do sistema importava a partir da pasta do atalho | Importa a partir da pasta em que ele realmente está | Conferir os caminhos, se usar atalhos |

### Novo na 0.13

**Sair do laço e pular um item,** com [`parar` e `continuar`](LINGUAGEM.md#sair-do-laço-e-pular-um-item), e **receber dados de quem executa**, com
[`argumentos` e `ler_linha`](LINGUAGEM.md#argumentos-e-teclado). Nenhum desses nomes é reservado: quem já os usa não muda nada.

```enlace
func principal():
    var total := 0.0
    enquanto verdadeiro:
        combinar ler_linha():
            caso Nada: parar
            caso Algo(linha):
                se linha == "": continuar
                combinar decimal_de_texto(linha):
                    caso Ok(valor): total = total + valor
                    caso Erro(_): imprimir("Não é um número:", linha)
    imprimir("Caixa de", argumentos()[0], "com", formatar(total, 2))
```

```text
./enlace programa.enlace Conceição
12.50
doze
7.50
```

```saida
Não é um número: doze
Caixa de Conceição com 20,00
```

**Módulos que trocam valores.** Um arquivo importado por vários [módulos](LINGUAGEM.md#módulos) tem os mesmos tipos em todos eles. Antes, o `Produto` criado
em `estoque` não servia em `vendas`.

```enlace
// arquivo: produto.enlace
tipo Produto(nome: texto, preco: decimal)
```

```enlace
// arquivo: estoque.enlace
importar "produto.enlace" como p
func achar() -> p.Produto:
    retornar p.Produto("Café", 18.90)
```

```enlace
// arquivo: vendas.enlace
importar "produto.enlace" como prod
func vender(item: prod.Produto) -> texto:
    retornar "Vendido: {item.nome}"
```

```enlace
importar "estoque.enlace" como estoque
importar "vendas.enlace" como vendas
func principal():
    imprimir(vendas.vender(estoque.achar()))
```

```saida
Vendido: Café
```

**"Você quis dizer...?"** para qualquer engano de digitação, em nomes e nas palavras da linguagem.

```enlace
func principal():
    var saldo := 10
    imprimr(sald)
```

```saida
2 erro(s) de tipo -- o programa não foi executado:
  linha 3: variável não definida: 'sald'. Você quis dizer 'saldo'?
  linha 3: função ou variável não definida: 'imprimr'. Você quis dizer 'imprimir'?
```

## Versão 0.12

Nenhum ajuste: a linguagem não mudou, e sem as opções novas os programas rodam como antes.

| Novo | Como usar |
|---|---|
| [Permissões por pasta](LINGUAGEM.md#limitar-o-acesso-a-arquivos) | `./enlace --ler dados --gravar relatorios programa.enlace` |
| Nenhum acesso a arquivos | `./enlace --restrito programa.enlace` |
| [Regras em Enlace dentro de outro programa](INTEGRACAO.md) | Biblioteca em C, com exemplos em Python e Lazarus |

## Versão 0.11

### Ajustes para a 0.11

**Um módulo só enxerga o que declara e o que importa.** Antes, um nome que faltava nele funcionava por acaso, se existisse no programa que o importava.

```enlace
// arquivo: frete.enlace
func frete(peso: decimal) -> decimal:
    retornar peso * taxa()
```

```enlace
importar "frete.enlace" como f
func taxa() -> decimal:
    retornar 2.5
func principal():
    imprimir(f.frete(10.0))
```

```saida
1 erro(s) de tipo -- o programa não foi executado:
  frete.enlace, linha 3: função ou variável não definida: 'taxa'
```

Declare no módulo o que ele usa, importe ou receba por argumento:

```enlace
// arquivo: frete_certo.enlace
func frete(peso, taxa: decimal) -> decimal:
    retornar peso * taxa
```

```enlace
importar "frete_certo.enlace" como f
func principal():
    imprimir(f.frete(10.0, 2.5))
```

```saida
25
```

**Outros ajustes:**

| Antes | Agora | O que fazer |
|---|---|---|
| `privado` não tinha efeito em métodos | Um método privado só é chamado no próprio arquivo | Tirar o `privado`, ou usar outro método |
| O mesmo apelido em dois `importar` misturava os módulos | É erro | Dar um apelido a cada um |
| Um erro em uma tarefa parava o programa na hora | O programa segue até o fim, e termina com código 1 se ninguém recebeu o erro | Usar `esperar` para receber o erro |

### Novo na 0.11

**[Tarefas com resultado](LINGUAGEM.md#receber-o-resultado):** `esperar` dá o que a tarefa devolveu, e `cancelar` impede que ela continue.

```enlace
func soma(ate: inteiro) -> inteiro:
    var total := 0
    var i := 1
    enquanto i <= ate:
        total = total + i
        i = i + 1
    retornar total
func principal():
    var t := tarefa soma(100)
    imprimir("Calculando...")
    imprimir(esperar(t))
```

```saida
Calculando...
5050
```

| Novo | Como usar |
|---|---|
| [Limites de memória e de tempo](LINGUAGEM.md#limitar-memória-e-tempo) | `./enlace --memoria 256 --tempo 10 programa.enlace` |
| Comparar e imprimir estruturas com qualquer número de níveis | Nada a fazer: antes, o programa era encerrado |
| Valores que se referem em círculo são liberados durante a execução | Nada a fazer: antes, ocupavam memória até o fim |

## Versão 0.10

### Ajustes para a 0.10

**Misturar tipos em um `tipo` com parâmetro é erro.** Antes, passava sem aviso.

```enlace
tipo Pilha<T>(itens: Lista<T>)
func guardar(self: Pilha<T>, item: T) em Pilha:
    adicionar(self.itens, item)
func principal():
    var nomes: Pilha<texto> = Pilha([])
    nomes.guardar("Ana")
    nomes.guardar(42)
```

```saida
1 erro(s) de tipo -- o programa não foi executado:
  linha 7: 'item' de 'guardar' espera texto, recebeu inteiro
```

Se o seu programa já tem uma função chamada `copiar`, a sua continua valendo. `fixo` e `interface` também continuam servindo de nome.

### Novo na 0.10

```enlace
interface Forma:
    func area() -> decimal
tipo Quadrado(lado: decimal)
func area(self: Quadrado) -> decimal em Quadrado:
    retornar self.lado * self.lado
func maior<T: Forma>(a, b: T) -> T:
    se a.area() > b.area(): retornar a
    retornar b
func principal():
    fixo limite := 2.0
    var a, b: inteiro = 0
    a = 5
    var dobro: func(inteiro) -> inteiro = func(x: inteiro) -> inteiro: x * 2
    var notas := [7, 8]
    var outras := copiar(notas)
    adicionar(outras, 9)
    imprimir(maior(Quadrado(limite), Quadrado(3.0)))
    imprimir(a, b, dobro(21), notas, outras)
```

```saida
Quadrado(3)
5 0 42 [7, 8] [7, 8, 9]
```

| Novo | Na referência |
|---|---|
| `interface Forma:` lista os métodos que um tipo precisa ter | [Interfaces](LINGUAGEM.md#interfaces) |
| `func maior<T>(a, b: T) -> T` serve para vários tipos | [Funções com parâmetro de tipo](LINGUAGEM.md#funções-com-parâmetro-de-tipo) |
| `func(inteiro) -> inteiro` confere a função recebida | [Funções como valores](LINGUAGEM.md#funções-como-valores) |
| `fixo` declara um valor que não muda, nem por dentro | [Valores fixos](LINGUAGEM.md#valores-fixos) |
| `var a, b: inteiro = 0` dá o mesmo valor inicial a várias variáveis | [Várias variáveis com o mesmo valor](LINGUAGEM.md#várias-variáveis-com-o-mesmo-valor) |
| `copiar` copia uma lista ou um `tipo` com tudo o que há dentro | [Funções de lista](LINGUAGEM.md#funções-de-lista) |

## Versão 0.9

### Ajustes para a 0.9

Estas mudanças só aparecem com o programa rodando.

| Antes | Agora | O que fazer |
|---|---|---|
| `1.0 / 3.0` mostrava 15 casas | Mostra todas as que o `decimal` guarda, até 38 dígitos | Usar `arredondar` ou `formatar` |
| `decimal(10, 2)` e `inteiro32` aceitavam qualquer valor | Arredondam ao guardar, e recusam o que não cabe | Conferir os limites declarados |
| `raiz(-1)` e `log(0)` davam `nan` e `inf` | São erros, que `tentar` captura | Conferir o valor antes, ou usar `tentar` |
| Um número com mais de 38 dígitos no código era aceito | É erro | Escrever menos dígitos |

### Novo na 0.9

```enlace
func principal():
    imprimir(0.1 + 0.2 == 0.3)
    var preco: decimal(10, 2) = 19.999
    imprimir(preco, arredondar(2.345, 2), teto(2.341, 2), truncar(2.349, 2))
    combinar data_de_texto("2027-01-31"):
        caso Ok(vence): imprimir(formatar_data(somar_meses(vence, 1), "dd/mm/aaaa"))
        caso Erro(motivo): imprimir(motivo)
    imprimir(inteiro_de_texto("42"), formatar(1234.5, 2))
```

```saida
verdadeiro
20 2.35 2.35 2.34
28/02/2027
Ok(42) 1.234,50
```

| Novo | Na referência |
|---|---|
| `decimal` exato, com até 38 dígitos | [Decimal](LINGUAGEM.md#decimal) |
| Limites que valem de verdade | [Limite escrito no tipo](LINGUAGEM.md#limite-escrito-no-tipo) |
| Arredondamento à escolha, com a quantidade de casas | [Funções de números](LINGUAGEM.md#funções-de-números) |
| Tipo `data` e as funções dele | [Data](LINGUAGEM.md#data) |
| Converter texto em número, e escrever `1.234,50` | [Texto e número](LINGUAGEM.md#texto-e-número) |

## Versão 0.8

### Ajustes para a 0.8

| Antes | Agora | O que fazer |
|---|---|---|
| Uma variável podia ter o nome de um `tipo`, ou de `Algo`, `Nada`, `Ok` e `Erro` | É erro | Trocar o nome |
| `para cada` sobre algo que não é lista só falhava na execução | É erro antes de executar | Percorrer uma lista |
| Um arquivo fora de UTF-8 rodava com os textos estragados | É recusado, com a linha | Salvar em UTF-8 |
| O texto de alguns erros capturados por `tentar` não dizia a linha | Começa com `linha N:` | Ajustar quem compara esse texto |

### Novo na 0.8

Parâmetros e campos do mesmo tipo podem ser agrupados, e `caso` aceita número negativo.

```enlace
tipo Ponto(x, y: inteiro)
func lado(p: Ponto) -> texto:
    combinar p.x:
        caso -1: retornar "esquerda"
        caso _: retornar "outro"
func principal():
    imprimir(lado(Ponto(-1, 0)))
```

```saida
esquerda
```

| Novo | Como usar |
|---|---|
| [Conferir sem executar](LINGUAGEM.md#conferir-sem-executar) | `./enlace --verificar programa.enlace` |
| [Arrumar o código](LINGUAGEM.md#arrumar-o-código) | `./enlace --formatar programa.enlace` |
| Vários erros de escrita de uma vez | Nada a fazer: antes, aparecia só o primeiro |

## Versão 0.7

Primeira versão pública: tipos conferidos antes de executar, funções como valores, métodos, módulos, `Opcional` e `Resultado`,
tratamento de erros e tarefas.

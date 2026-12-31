# Mudanças

## 0.5.0

- Reconhece o Enlace 0.13.
- Cores de `parar` e `continuar`, só quando são instruções, e recuo da linha seguinte.
- `escopo` passa a ter a cor de um nome comum, e `argumentos` e `ler_linha`, a das funções embutidas.
- Ao executar um módulo, que não tem `principal`, pergunta qual dos programas que o importam deve rodar.

## 0.4.1

- Reconhece o Enlace 0.12.

## 0.4.0

- Reconhece o Enlace 0.11.
- Cores e sugestões do tipo `Tarefa<T>` e das funções `esperar` e `cancelar`.

## 0.3.0

- Reconhece o Enlace 0.10.
- Cores de funções com parâmetro de tipo: `func primeiro<T>(itens: Lista<T>) -> T`.
- Cores do tipo de função, `func(inteiro) -> texto`, e de `fixo`, que também aparece ao passar o mouse.
- Interfaces: cores, sugestões, ir para a declaração e estrutura do arquivo com os métodos que elas pedem.
- Cor da função `copiar` e de todas as variáveis de um grupo, como em `var a, b: inteiro = 0`.

## 0.2.1

- Cores do tipo `data` e das funções novas do Enlace 0.9.
- A assinatura de uma função embutida mostra entre colchetes o que pode ser omitido.

## 0.2.0

Com o Enlace 0.8 ou mais novo:

- erros enquanto você digita, no trecho exato, também nos módulos importados e com arquivos ainda não salvos;
- sugestões de nomes, campos, métodos, funções de módulos, funções embutidas e palavras da linguagem;
- tipo e parâmetros ao parar o mouse, ir para a definição, lista de usos e estrutura do arquivo;
- formatação do arquivo.

Com o Enlace 0.7, continuam as cores e a execução. Também reconhece as cores de parâmetros e campos agrupados: `func soma(a, b: inteiro64)`.

## 0.1.2

Explica a pasta de trabalho de acordo com a regra nova do Enlace: `importar` parte da pasta do arquivo que importa.

## 0.1.1

Corrige a execução de um arquivo aberto sem pasta: em vez de falhar, a extensão oferece abrir a pasta do programa.

## 0.1.0

Primeira versão, prévia: cores, indentação, comentários, escolha do interpretador, execução e interrupção de programas.

# Extensão para o VS Code

**Situação:** Fase 1A publicada com a v0.7, fora da loja do VS Code. Código em
[`tools/vscode-extension`](../../tools/vscode-extension); como montar, em [BUILD.md](BUILD.md).

## Identificação

| Campo | Valor |
|---|---|
| Identificador | `enlace-language.enlace-vscode` (proposto; o publicador ainda não foi criado) |
| Nome | Enlace for Visual Studio Code |
| Versão | 0.1.1, prévia |
| VS Code mínimo | 1.100 |
| Dependências no pacote | nenhuma |

## Cores

A gramática é `syntaxes/enlace.tmLanguage.json`. Decisões:

- As palavras-chave e as 31 funções embutidas são conferidas **contra o `enlace.c`** pelo teste. Uma
  palavra nova no núcleo sem cor correspondente faz o teste falhar.
- Nomes aceitam qualquer letra, como no analisador léxico: `não_é` é um nome, não a palavra `não`.
- `tamanho(x)` tem cor de função embutida; `p.tamanho` não, porque é um campo.
- Dentro de `{...}` num texto, o código tem as cores de código. Uma chave esquecida aberta não
  estraga as cores do resto do arquivo.
- `Funcao` e outros nomes de tipo só têm cor de tipo onde a gramática espera um tipo.

Limite conhecido: uma gramática TextMate lê linha a linha. Um cabeçalho de função quebrado antes da
`->` perde a cor do tipo de retorno. As cores por significado (Fase 2, item 2.5) resolvem isso.

## Arquivo aberto sem pasta

Sem pasta aberta, o VS Code recusa qualquer terminal que não comece na pasta pessoal do usuário. Executar ali quebraria
`importar` e gravaria arquivos no lugar errado. Por isso a extensão salva o arquivo e oferece abrir a pasta dele.
Como isso recarrega a janela, ela guarda o caminho e reabre o arquivo depois; `workspaceContains:*.enlace` faz a
extensão iniciar nesse momento.

## Interpretador

A extensão pergunta a versão com `enlace --versao`, sem shell e com limite de 5 segundos.

| Situação | O que o usuário vê |
|---|---|
| Não encontrado no `PATH` | Aviso, com o botão **Selecionar Interpretador** |
| Caminho configurado inexistente, relativo ou que não é um programa | Erro que cita o caminho |
| Programa que não responde como o Enlace | Erro que cita o caminho |
| 0.7.x | Versão, e a explicação de que os erros só aparecem ao executar |
| Outra versão | Versão, aviso de que não foi testada, e a execução continua liberada |

Pastas relativas do `PATH` são ignoradas: dependeriam da pasta aberta, e um projeto poderia plantar ali
um `enlace`. O caminho configurado só vale nas configurações do usuário (`scope: machine`), nunca nas
do projeto.

## Execução

- O arquivo é salvo e executado num terminal do VS Code, como `ProcessExecution`: programa e lista de
  argumentos, sem shell. Nomes com espaço, acento, `&`, `$` ou aspas não mudam o que é executado.
- O VS Code troca `${...}` por variáveis ao iniciar uma tarefa, e `${command:...}` executaria um comando
  do editor. Por isso caminhos com `${` são recusados.
- A saída aparece enquanto o programa roda, porque o destino é um terminal. O defeito B9 (saída retida)
  só afeta quem lê por um canal, como o Studio fará.
- O terminal mostra o interpretador e o arquivo. A barra de status mostra o código e a duração.
- Interromper envia Ctrl+C, que preserva a saída no terminal. Se o programa não parar em 2 segundos, ou
  no segundo pedido, a tarefa é encerrada à força e o terminal se fecha.
- Um programa por vez.
- A pasta de trabalho é a pasta aberta; `enlace.execucao.pastaDeTrabalho` troca pela pasta do arquivo.

Quando um programa falha em menos de meio segundo, mais ou menos, o próprio VS Code escreve no terminal
que o processo não conseguiu iniciar (`failed to launch`). O texto é do editor e não pode ser trocado
pela extensão; a mensagem do Enlace aparece logo acima, e o código certo, na barra de status.

## Pasta não confiável

Só cores e edição funcionam. Executar e selecionar o interpretador ficam desabilitados e a versão não é
consultada. Nesse modo o VS Code cerca toda letra acentuada; a extensão desliga isso para o Enlace. O
aviso de caracteres que se passam por outros, como o "а" cirílico, continua ligado.

## O que foi verificado

Em 27 de dezembro de 2026, no Windows 11, com o VS Code 1.151.1 e o interpretador 0.7.0 de `a2009a1`:

- 71 testes de cores, indentação e interpretador; 14 testes dentro do VS Code, um deles sem
  pasta aberta.
- Pacote instalado num perfil vazio, com a tela conferida: ícone, cores, saída ao vivo, erro com código,
  interrupção e pasta não confiável.

Na integração contínua, os mesmos testes passaram no Linux, no Windows, no macOS e no Linux com o VS Code
1.100.

**Ainda não verificado:** tema claro e de alto contraste; a janela de escolher o arquivo do interpretador;
Remote SSH, WSL e contêineres.

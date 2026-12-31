# Enlace for Visual Studio Code

Suporte à linguagem [Enlace](https://github.com/assisdantas/enlace) no VS Code. Versão prévia.

## O que faz

- Colore arquivos `.enlace`, com as palavras-chave nas grafias com e sem acento.
- Indenta com 4 espaços, abre o bloco depois de `:` e comenta linhas com `//`.
- Mostra os erros enquanto você digita, no trecho exato, inclusive os que estão em um módulo importado.
- Sugere nomes conforme o ponto do programa: depois de `cliente.`, só os campos e métodos de `Cliente`.
- Mostra o tipo e os parâmetros ao parar o mouse sobre um nome, leva à definição (`F12`) e lista os usos (`Shift+F12`).
- Lista as funções e os tipos do arquivo na Estrutura do Código.
- Formata o arquivo (`Shift+Alt+F`), sem mudar o programa nem perder comentários.
- Executa o arquivo aberto e mostra a saída, os erros e o código de término no terminal.
- Ao executar um módulo, pergunta qual dos programas que o importam deve rodar.
- Interrompe um programa em execução.

Erros, sugestões, navegação e formatação pedem o Enlace 0.8 ou mais novo. Com o 0.7, funcionam as cores e a execução. Ainda não renomeia nem depura.

Enquanto há um erro de escrita, só os erros de escrita aparecem; os de tipo voltam quando ele é corrigido. A lista de usos procura nos arquivos abertos e nos que eles importam. A falta da função `principal` só é apontada ao executar, porque um módulo não precisa dela.

## Como usar

1. Instale o [interpretador do Enlace](https://github.com/assisdantas/enlace).
2. Se ele não estiver no `PATH`, use o comando **Enlace: Selecionar Interpretador**.
3. Abra uma pasta com arquivos `.enlace` e clique em **Executar Arquivo**, no canto superior direito do editor.

O arquivo é salvo antes de ser executado.

## Configurações

| Configuração | Padrão | Para que serve |
|---|---|---|
| `enlace.interpretador.caminho` | vazio | Caminho completo do interpretador. Vazio: procura no `PATH`. Só vale nas configurações do usuário; um projeto não consegue trocá-lo. |
| `enlace.execucao.pastaDeTrabalho` | `projeto` | Pasta de onde o programa roda: a pasta aberta (`projeto`) ou a do arquivo (`arquivo`). Os arquivos que o programa lê ou grava partem dela. |

## Segurança e privacidade

Nenhum programa é executado sem o seu comando: para mostrar erros e sugestões, o interpretador só lê o programa. Em uma pasta não confiável, o interpretador não é chamado. A extensão não usa a rede e não coleta dados.

Licença: MPL 2.0.

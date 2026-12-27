# Enlace for Visual Studio Code

Suporte à linguagem [Enlace](https://github.com/assisdantas/enlace) no VS Code. Versão prévia.

## O que faz

- Colore arquivos `.enlace`, com as palavras-chave nas grafias com e sem acento.
- Indenta com 4 espaços, abre o bloco depois de `:` e comenta linhas com `//`.
- Executa o arquivo aberto e mostra a saída, os erros e o código de término no terminal.
- Interrompe um programa em execução.

Ainda não mostra erros enquanto você digita, não completa código e não depura: isso depende de recursos que o interpretador 0.7 não tem.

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

Nenhum programa é executado sem o seu comando. Em uma pasta não confiável, o interpretador não é chamado. A extensão não usa a rede e não coleta dados.

Licença: MPL 2.0.

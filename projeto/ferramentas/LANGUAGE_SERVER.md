# Enlace Language Server

**Situação:** desenho aprovado; adiado até haver um segundo editor ([D41](../DECISOES.md)). Enquanto isso, a extensão do VS Code chama o interpretador diretamente. Decisões e contrato em [ARCHITECTURE.md](ARCHITECTURE.md).

## Forma

- Pacote `enlace-language-server`, em TypeScript, em `tools/language-server`.
- O núcleo do servidor não usa Node. Recebe duas dependências: o **transporte** das mensagens e o
  **executor**, que chama o `enlace`. Assim o mesmo código roda como processo (VS Code e outros
  editores) e em Web Worker (Studio).
- Segue o LSP. A versão atual da especificação é a
  [3.18](https://microsoft.github.io/language-server-protocol/); o servidor usa o que o cliente
  declarar e não exige recursos novos.
- Posições em UTF-16, a
  [codificação padrão do protocolo](https://microsoft.github.io/language-server-protocol/specifications/lsp/3.17/specification/),
  convertidas a partir dos bytes informados pelo núcleo.

## Ciclo de análise

1. O editor envia só o trecho alterado; o servidor mantém o texto atual.
2. Depois de uma pausa na digitação (valor inicial: 200 ms, a calibrar), inicia `enlace --analisar`.
3. Uma alteração nova encerra a análise em andamento daquele arquivo.
4. Resultado de versão antiga do documento é descartado.
5. Durante a digitação, o último resultado bom continua servindo o autocomplete.
6. Salvar um módulo refaz só os arquivos abertos que dependem dele, pela lista `arquivos`.

"Incremental" significa, aqui, **analisar só os arquivos afetados**. Dentro de um arquivo a análise é
completa: custa cerca de 45 ms para 10 mil linhas (medido, com criação do processo). Uma árvore
incremental só se justifica se o critério de revisão da arquitetura for atingido.

Limites: uma análise por arquivo, no máximo duas simultâneas, 10 segundos por processo e tamanho
máximo de saída. Se o `enlace` cair, o servidor registra, avisa uma vez e tenta na próxima alteração.

## Recursos e lacunas

"Falta no núcleo" usa os identificadores N da [arquitetura](ARCHITECTURE.md#7-propostas-ao-núcleo).

| Recurso | O que existe hoje | Falta no núcleo | Fase |
|---|---|---|---|
| Erros de sintaxe | Um por execução, só linha | N1, N2, N3; N4 para vários | 1 |
| Erros de tipos e nomes | Até 256, só linha, sem arquivo | N1, N2, N3 | 1 |
| Argumentos e tipos incompatíveis | O checador já acusa | N1, N2, N3 | 1 |
| Variável não usada, código inalcançável | Nada; `sempre_termina` (`enlace.c:3071`) ajuda no segundo | N9 | 3 |
| Autocomplete de palavras e funções embutidas | Tabelas internas | N6 | 2 |
| Autocomplete de variáveis e funções | Escopos descartados | N4, N5 | 2 |
| Autocomplete de campos e métodos após `.` | O parser para em `.` sem nome | N4, N5 | 2 |
| Símbolos importados | Nome reescrito na árvore | N3, N5 | 2 |
| Ir para definição, referências | Sem posição nem arquivo | N3, N5 | 2 |
| Ir para implementação | Interfaces existem desde a v0.10; falta listar quem cumpre cada uma | – | A definir |
| Renomear | Sem ocorrências exatas | N3, N5 | 3 |
| Hover: tipo e assinatura | Tipos calculados e descartados | N5 | 2 |
| Hover: documentação | Comentários descartados; não há convenção de documentação | N8 e decisão sobre a convenção | 3 |
| Ajuda de assinatura | Declarações têm nomes e tipos dos parâmetros | N4, N5 | 3 |
| Semantic tokens, símbolos do documento | – | N5 | 2 |
| Folding | – | N5 (alcance dos blocos) | 2 |
| Símbolos do projeto | – | N1 (`--biblioteca`), N5 | 3 |
| Inlay hints de tipos | – | N5 | 3 |
| Code actions: corrigir nome | – | `sugestoes` de N2 | 3 |
| Code actions: importar módulo | – | N5 e varredura do projeto | 3 |
| Code lens | Só "Executar" sobre `principal` | N5 | 3 |
| Formatação | `enlace --formatar --entrada` | N8 | Quando N8 existir |

Limites da linguagem que o editor precisa respeitar, sem inventar resposta:

- Função guardada em variável não tem assinatura (`Funcao`): hover mostra o tipo, sem parâmetros.
- `T` de `tipo Pilha<T>` só é conhecido a partir da v0.10: antes, o autocomplete dos itens fica vazio.
- `[]` tem elemento desconhecido. "Desconhecido" aparece como tal, sem palpite.

## Pasta de trabalho e módulos

`importar` parte da pasta do arquivo que importa, então a análise não depende da pasta de trabalho. O servidor não
refaz essa regra: usa o caminho que o núcleo informar. A pasta de trabalho só importa na execução, para os arquivos que
o programa lê e grava.

## Testes

- **Contrato:** cada programa de `testes/analise` com o JSON esperado, conferido no núcleo.
- **Paridade:** para todos os programas de `examples` e `testes/casos`, os erros do servidor são os
  mesmos de `enlace --verificar`: mesma quantidade, linha e mensagem.
- **Protocolo:** sessões gravadas de abrir, alterar, cancelar e fechar.
- **Robustez:** cada exemplo cortado em posições variadas não pode derrubar nem travar a análise.
- **Desempenho:** percentil 95 do tempo entre alteração e diagnóstico, com 1 mil e 10 mil linhas.

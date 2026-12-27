# Depuração do Enlace

**Situação:** desenho aprovado, para a Fase 5. A 0.7.0 **não oferece depuração**. Este documento registra
o que falta e o desenho pretendido. Até lá, a extensão e o Studio não mostram botões de depuração.

## Decisões

- Um único depurador, pelo
  [Debug Adapter Protocol](https://microsoft.github.io/debug-adapter-protocol/specification), usado
  pelo VS Code e pelo Studio.
- Os ganchos ficam no avaliador, desligados por padrão, atrás de `enlace --depurar`.
- A saída do programa e as mensagens do depurador usam canais separados: `imprimir` escreve no
  stdout e corromperia o protocolo.

## O que o runtime tem e o que falta

| Recurso | Base existente | Falta |
|---|---|---|
| Breakpoint por linha | Toda instrução passa por `executar` (`enlace.c:2433`), com a linha no nó | Arquivo no nó (N3); tabela de breakpoints; ajuste para a próxima linha com instrução |
| Continuar, passo a passo | `Tarefa.profundidade` diz se entrou ou saiu de uma chamada | Estado de passo **por tarefa** |
| Pausar | – | Sinal conferido no gancho, vindo de outra thread que lê os comandos |
| Pilha de chamadas | `Tarefa` guarda pontos de salto e profundidade, sem função nem linha (`enlace.c:1502`) | Um registro por nível: declaração, linha atual e `Env` |
| Variáveis | `Env` guarda nomes e valores, com escopo pai (`enlace.c:1338`) | Leitura sem alterar contagens; separar locais, capturadas e globais; ocultar funções embutidas |
| Listas, `tipo`, `Algo`/`Ok` | Estrutura acessível em `Value` | Paginação e proteção contra ciclos |
| Tarefas | Fila de prontas (`enlace.c:3282`) | Identificador por tarefa; lista que inclua a atual |
| Parar em erro | Erros capturáveis passam por `lancar_valor` (`enlace.c:1571`), que sabe se há `tentar` | Gancho ali e em `erro_fatal`, para os demais |
| Watch e console | – | Avaliar expressão num `Env` sem encerrar o processo em caso de erro |

## Desenho

**Gancho.** Um teste no início de `executar`. Desligado, custa a leitura de uma variável; a meta é
perda de até 2% nos programas de medição. Se passar disso, o gancho vira opção de compilação.

**Pilha.** Um vetor paralelo a `pilha_retorno`, indexado por `profundidade`. Como `retornar`, `?` e
`capturar` já restauram a profundidade ao saltar, o vetor fica correto sem código extra nesses
caminhos. É a parte a testar com 80 repetições.

**Tarefas.** Cada tarefa cooperativa aparece como uma thread do DAP. Só uma executa por vez, então
toda parada informa `allThreadsStopped`. O passo a passo segue a tarefa em que começou: um `ceder`
não leva o usuário para outra tarefa sem aviso.

**Parada.** A tarefa espera comandos sem devolver o controle ao escalonador. Isso preserva a ordem de
execução e vale para os três mecanismos de troca (fiber, troca própria e pthread).

**Watch.** Primeira versão limitada a nomes, campos e índices. Chamadas podem alterar o programa e só
entram com indicação clara ao usuário.

## Decisões abertas para a Fase 5

| Questão | Opções | Depende de |
|---|---|---|
| Quem fala DAP | O próprio `enlace --depurar`, ou um adaptador em TypeScript com protocolo menor | Custo de ler JSON no núcleo |
| Canal | Pipe nomeado e socket Unix, ou TCP local com senha descartável | Teste nos três sistemas |

## Condições para começar

N3 (posições e arquivo) e o contexto sem variáveis globais, ambos da v0.8. Começar antes obrigaria a
refazer os ganchos durante a divisão do `enlace.c`.

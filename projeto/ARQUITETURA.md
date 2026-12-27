# Arquitetura do Enlace

Como o interpretador é hoje e para onde vai. O comportamento da linguagem está na
[referência](../LINGUAGEM.md); os motivos das escolhas, nas [decisões](DECISOES.md).

## Visão geral

O Enlace é um interpretador em C11, em um único arquivo (`enlace.c`), sem dependências além da
biblioteca padrão. Um programa passa por fases em ordem, e só chega à execução sem nenhum erro.

```text
arquivo .enlace
   |  leitura      UTF-8, com ou sem BOM; CRLF vira LF
   v
 lexador           texto -> tokens; indentação vira início e fim de bloco
   v
 parser            tokens -> árvore; resolve 'importar' e junta os módulos
   v
 checador          percorre a árvore inteira e reúne todos os erros
   |               se houver algum, nada é executado
   v
 avaliador         executa a árvore, dentro da tarefa principal
   |
 escalonador       reveza as tarefas em uma única thread
```

## Componentes

| Componente | Entrada principal | Responsabilidade |
|---|---|---|
| Leitura | `ler_arquivo`, `abrir_arquivo` | Arquivos de código e nomes Unicode em todos os sistemas |
| Lexador | `lexar` | Tokens, indentação, escapes e interpolação |
| Parser | `parse`, `mesclar_importado` | Árvore (`Node`) e junção dos módulos |
| Checador | `checar_programa` | Nomes, tipos, argumentos, exaustividade; escopos em `EscopoTipo` |
| Avaliador | `avaliar`, `executar`, `chamar_funcao` | Execução sobre `Value` e `Env` |
| Biblioteca | tabela `BUILTINS` | Funções embutidas, usadas pelo checador e pela execução |
| Memória | `value_retain`, `value_release` | Contagem de referências |
| Tarefas | `escalonador_rodar`, `trocar_para` | Troca de contexto cooperativa |

## Regras que sustentam o projeto

- **Tudo ou nada.** Com um erro de tipo, nenhuma instrução é executada.
- **Na dúvida, aceitar.** O checador não recusa o que não sabe, mas recusa o que sabe estar errado.
- **Posse dos valores.** Ler de um recipiente devolve uma referência nova; guardar consome a
  recebida. Todo código novo segue essa regra.
- **Erro não vaza recurso.** O que está em uso durante a execução de um bloco fica registrado na
  tarefa, para ser liberado quando um erro salta para o `capturar`.
- **Estado de chamada pertence à tarefa.** Nunca a uma variável global.
- **Uma só fonte da linguagem.** Nenhuma ferramenta reimplementa as regras do interpretador.

## Troca de tarefas

| Sistema | Mecanismo |
|---|---|
| Windows | Fibers |
| Linux e macOS, em x86-64 e ARM64 | Troca de pilha própria |
| Outros processadores | Threads que se alternam, uma por vez |

Os três são testados a cada alteração. Nenhum usa função obsoleta do sistema.

## Limites da arquitetura atual

| Limite | Consequência | Versão |
|---|---|---|
| Estado em variáveis globais e encerramento do processo em erros fatais | Não dá para embutir nem rodar duas instâncias | v0.8 |
| Um arquivo só | Difícil dividir trabalho e revisar | v0.8 |
| Erros só com a linha, e um erro de sintaxe por vez | Editores não conseguem apontar o trecho | v0.8 |
| Não há como verificar sem executar | Sem diagnóstico seguro em editores | v0.8 |
| Módulos juntados em uma árvore, com nomes prefixados | Caminho depende da pasta de execução | v0.11 |
| Ciclos indiretos não são liberados | Memória cresce em alguns programas | v0.11 |
| Sem permissões | Um programa acessa tudo o que o usuário acessa | v0.12 |

## Ferramentas

A extensão do VS Code e o Enlace Studio compartilham um servidor de linguagem, que pergunta ao próprio
interpretador. O servidor seleciona e apresenta; nunca decide se um programa está certo.

```text
enlace (C)  --análise em JSON-->  servidor de linguagem  -->  VS Code e Studio
```

Essa parte está em construção. A análise em JSON depende da v0.8. O desenho completo está em
[`ferramentas/ARCHITECTURE.md`](ferramentas/ARCHITECTURE.md).

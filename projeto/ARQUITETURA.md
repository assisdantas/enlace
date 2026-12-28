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

## Memória

Textos, listas, valores de `tipo` e escopos têm um contador de referências. Copiar uma lista copia o ponteiro para
o mesmo bloco, e por isso uma alteração aparece em todas as variáveis que a guardam.

- **Escopos de bloco** são criados e liberados a cada uso, para que um laço longo não acumule memória.
- **Saltos** (`retornar`, `?` e erros) abandonam blocos pela metade. O que eles seguravam fica na pilha `vivos`
  da tarefa, e quem recebe o salto libera.
- **A liberação usa uma fila**, não recursão, para suportar estruturas encadeadas longas.
- **Função guardada na própria variável do escopo que ela captura** formaria um ciclo. Esse elo é tratado à parte
  e não conta como referência.
- **O que ainda vaza:** ciclos indiretos, e os valores temporários de uma expressão interrompida no meio por erro
  ou `?`.

## Chamadas, saltos e erros

- `retornar` e `?` usam uma pilha de `setjmp`/`longjmp`; `tentar` usa outra. As duas pertencem à tarefa.
- **Limite de chamadas:** 512 por tarefa (`MAX_PROFUNDIDADE`). `checar_pilha` encerra o programa antes, com a mesma
  mensagem, se a pilha C de 8 MB da tarefa estiver no fim. Os argumentos ficam em `alloca`, para manter pequeno o
  quadro de `avaliar`.
- **`relancar`:** durante o `capturar`, o `tentar` continua na pilha, marcado como usado. Assim, um `tentar`
  aninhado não interfere no erro externo.
- **`executar` e `chamar_funcao` são compiladas em `-O0`.** Com otimização, o GCC/MinGW-w64 15.2 chegou a corromper
  memória em 20 a 30% das execuções. O desenho atual corrigiu defeitos que podem ter sido a causa, mas o atributo
  só sai depois de verificação própria.

## Escolhas do parser e do checador

- **Função criada no lugar é uma só expressão.** Dentro de parênteses o lexador não emite fim de linha, então não há
  como delimitar um bloco ali.
- **Apelidos** valem por arquivo (`inicio_aliases`) e são resolvidos depois de cada declaração lida, por `renomear_nos`,
  que sabe quais variáveis locais os escondem.
- **Diagnósticos:** erros anteriores à execução passam por `erro_fonte` (interrompe a leitura) ou `erro_tipo` (continua),
  sempre com um código. `arquivo_atual` diz o arquivo; cada nó guarda o seu. `--verificar` mostra a lista e encerra antes de
  criar a tarefa principal.
- **`tarefa`** calcula função, objeto e argumentos ao agendar (`agendar_tarefa`) e os guarda em um escopo da tarefa.
- **Módulos** são juntados na leitura: `apelido.nome` vira um único nome qualificado. Um nome `privado` recebe a
  forma interna `apelido::nome`, que não pode ser escrita no código. Cada `importar` faz a própria cópia.
- **Caminho de um módulo:** parte da pasta do arquivo que importa, que é o topo de `pilha_importacao`. `.` e `..` são
  resolvidos no texto, para que o mesmo arquivo tenha um nome só e uma importação em círculo seja sempre reconhecida.
- **Tipo desconhecido** (`TB_DESCONHECIDO`) é compatível com qualquer outro. É o caso do `T` de um `tipo` com
  parâmetro e dos itens de `[]` sem anotação.
- **O checador** para em 256 erros. Cada função é conferida separadamente, a partir das assinaturas das outras.

## Páginas do site geradas dos documentos

| Documento, que é a única fonte | Página |
|---|---|
| `LINGUAGEM.md` | `docs/referencia/` |
| `ROADMAP.md` | `docs/versoes/` |
| `projeto/AUDITORIA.md` | `docs/auditoria/` |

`testes/paginas.py` gera as três com o modelo `testes/pagina.modelo.html`. Ele também confere:

- os exemplos da referência, do README e da página inicial produzem a saída mostrada;
- toda palavra reservada e função embutida de `enlace.c` está documentada;
- a lista de versões da página inicial é igual à tabela de `ROADMAP.md`;
- a contagem de defeitos da auditoria é a das tabelas;
- os links entre documentos existem, e as páginas estão em dia.

## Limites da arquitetura atual

| Limite | Consequência | Versão |
|---|---|---|
| Estado em variáveis globais e encerramento do processo em erros fatais | Não dá para embutir nem rodar duas instâncias | v0.8 |
| Um arquivo só | Difícil dividir trabalho e revisar | v0.8 |
| Erros sem a coluna, e um erro de sintaxe por vez | Editores não conseguem apontar o trecho | v0.8 |
| Módulos juntados em uma árvore, com nomes prefixados | Um arquivo importado duas vezes vira duas cópias, com tipos diferentes | v0.11 |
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

# Decisões

Registro das escolhas que orientam o Enlace: o motivo, o que foi descartado e o que muda. Uma decisão
nova recebe o próximo número. Uma decisão revista não é apagada: ganha a situação "Substituída" e
aponta para a nova.

**Quem decidiu:** "Mantenedor" é o dono do projeto; "Coordenação técnica" são escolhas técnicas feitas
por delegação dele, que ele pode rever. O registro começou em 27 de dezembro de 2026; as decisões
anteriores foram reunidas nessa data. Os códigos D1 a D7 em `ferramentas/` são locais daquele documento.

## Índice

| Nº | Decisão | Situação |
|---|---|---|
| D01 | Interpretada, sem compilação nativa | Em vigor |
| D02 | Checagem completa antes de executar | Em vigor |
| D03 | Nenhuma função obsoleta | Em vigor |
| D04 | Contagem de referências | Em vigor |
| D05 | Sem herança de implementação | Em vigor |
| D06 | Decimal exato antes da 1.0 | Em vigor |
| D07 | Licença MPL 2.0 | Em vigor |
| D08 | Versões em ordem, sem datas | Em vigor |
| D09 | Acentos opcionais nas palavras da linguagem | Em vigor |
| D10 | Nomes que só diferem no acento são recusados | Em vigor |
| D11 | Arquivos em UTF-8, com ou sem BOM | Em vigor |
| D12 | Integração contínua sem custo | Em vigor |
| D13 | Um só motor de análise para todas as ferramentas | Em vigor |
| D14 | Análise por processo, em JSON | Em vigor |
| D15 | Ferramentas no mesmo repositório | Em vigor |
| D16 | Suporte a editores antes da 2.0 | Em vigor |
| D17 | Enlace Studio em Tauri com Monaco | Hipótese |
| D18 | Documentos internos em `projeto/` | Em vigor |
| D19 | v0.7 fechada para recursos novos | Em vigor |
| D20 | Empacotador próprio para a extensão | Em vigor |
| D21 | Referência no site, gerada de uma fonte só | Em vigor |
| D22 | Dividir o `enlace.c` só depois da v0.7 | Cumprida |
| D23 | Versões e auditoria também no site | Em vigor |
| D24 | A extensão do VS Code sai junto com a v0.7 | Em vigor |
| D25 | `importar` parte da pasta do arquivo que importa | Em vigor |
| D26 | Parâmetros e campos do mesmo tipo podem ser agrupados | Em vigor |
| D27 | Variáveis agrupadas com um valor inicial comum | Em vigor |
| D28 | Decisões do dia a dia ficam com a coordenação técnica | Em vigor |
| D29 | `tarefa` calcula os argumentos ao agendar | Em vigor |
| D30 | `enlace.c` congelado até a publicação da v0.7 | Cumprida |
| D31 | Todo defeito planejado tem versão | Em vigor |
| D32 | Lançamento da v0.7 antecipado para dezembro de 2026 | Em vigor |
| D33 | `--verificar` com códigos de erro fixos | Em vigor |
| D34 | Estado da instância passado a cada função | Em vigor |
| D35 | Interpretador em `src/`, um arquivo por fase | Em vigor |
| D36 | Gerador próprio de programas malformados | Em vigor |
| D37 | Vários erros de escrita, retomando na instrução seguinte | Em vigor |
| D38 | Nomes do programa para editores, em uma lista só | Em vigor |
| D39 | Cada `imprimir` é entregue na hora | Em vigor |
| D40 | Formatador com uma forma só, que mexe apenas nos espaços | Em vigor |
| D41 | A extensão chama o interpretador diretamente, sem servidor de linguagem por enquanto | Em vigor |
| D42 | Decimal com 38 dígitos, e um só arredondamento | Em vigor |
| D43 | `decimal(P, E)` e `inteiro32` limitam o lugar, não o valor | Em vigor |
| D44 | Data como tipo próprio, sem hora | Em vigor |
| D45 | Ler número de um texto devolve `Resultado` e não aceita vírgula | Em vigor |
| D46 | Versão em desenvolvimento fica em um ramo até ser publicada | Em vigor |
| D47 | No ERP Lab, o valor é conferido antes de ser guardado | Em vigor |
| D48 | O tamanho de `Value` e do quadro de `avaliar` é conferido a cada mudança | Em vigor |
| D49 | Tipo com parâmetro é conferido, e o primeiro uso define o que ficou em aberto | Em vigor |
| D50 | Funções e métodos também têm parâmetro de tipo | Aprovada, em vigor |
| D51 | O limite entre `<` e `>` pertence à lista ou ao valor, não à variável | Em vigor |
| D52 | O tipo de uma função se escreve como ela é declarada | Em vigor |
| D53 | `fixo` vale para o valor inteiro, não só para a variável | Em vigor |
| D54 | Um tipo cumpre uma interface por ter os métodos, sem declarar | Em vigor |
| D55 | `copiar(x)` faz uma cópia completa; atribuir continua compartilhando | Em vigor |
| D56 | Função anônima só guarda as variáveis em volta quando usa alguma | Em vigor |
| D57 | `fixo` e `interface` são palavras contextuais, não reservadas | Em vigor |
| D58 | Círculos são achados pela contagem de referências, sem procurar raízes | Em vigor |
| D59 | Uma expressão registra o que já calculou antes de avaliar o resto | Em vigor |
| D60 | Limites de memória e de tempo são de quem executa, e o programa não os captura | Em vigor |
| D61 | Estruturas em círculo são iguais se percorrê-las nunca mostra diferença | Em vigor |
| D62 | Tarefas guardadas em `Tarefa<T>`, com `esperar` e `cancelar` | Em vigor |
| D63 | Módulos isolados: cada arquivo só enxerga o que declara e importa | Em vigor; "O que não mudou" substituído pela D70 |
| D64 | Cada ponto do programa lembra onde achou o nome que usa | Em vigor |
| D65 | Permissões por pasta, dadas por quem executa, e conferidas no caminho real | Em vigor, com o item sobre a troca de pastas revisto pela D72 |
| D66 | API em C pequena, com instâncias e valores opacos, e nada permitido por padrão | Em vigor |
| D67 | Suporte ao Delphi adiado, sem versão marcada | Em vigor |
| D68 | A primeira aplicação real passa da v0.12 para a v1.0 | Em vigor |
| D69 | Últimas mudanças da linguagem antes de congelar, com uma v0.13 no caminho | Aprovada: as mudanças estão nas D70 a D75, e a v0.13 depende de revisão da candidata |
| D70 | Módulos: uma identidade por arquivo (revê a D63) | Em vigor |
| D71 | API em C na v1.0: caminhos, nome simples e `enlace_endereco` | Em vigor |
| D72 | Abertura segura de arquivos (revê a D65) | Em vigor |
| D73 | `parar` e `continuar` nos laços | Em vigor |
| D74 | Remover ou reordenar itens da lista percorrida é erro | Em vigor |
| D75 | `escopo` deixa de ser palavra reservada | Em vigor |
| D76 | `argumentos()` e `ler_linha()` | Em vigor |
| D77 | Sugestão para enganos de digitação, e módulo sem `principal` | Em vigor |
| D78 | O que entra na v0.13, e o ERP Lab sem contornos | Em vigor |

## D01 — Interpretada, sem compilação nativa

- **Quem decidiu:** Mantenedor.
- **Motivo:** O mesmo `.enlace` roda em qualquer sistema com o interpretador.
- **Descartado:** Gerar binário por plataforma.
- **Consequência:** Desempenho vem de melhorias no interpretador. Uma máquina virtual só entra se medições em programas reais justificarem.

## D02 — Checagem completa antes de executar

- **Quem decidiu:** Mantenedor.
- **Motivo:** Uma regra de negócio não pode parar no meio por um erro que já se sabia.
- **Descartado:** Avisar e executar; parar no primeiro erro.
- **Consequência:** Todos os erros de tipo saem juntos e nada é executado. Avisos futuros não podem impedir a execução.

## D03 — Nenhuma função obsoleta

- **Quem decidiu:** Mantenedor.
- **Motivo:** A linguagem não deve nascer com algo que os sistemas estão abandonando.
- **Descartado:** Manter `ucontext`.
- **Consequência:** Troca de tarefas com três mecanismos próprios, todos testados. A integração trata aviso como erro.

## D04 — Contagem de referências

- **Quem decidiu:** Coordenação técnica.
- **Motivo:** Liberação previsível e simples de embutir.
- **Descartado:** Coletor de lixo completo.
- **Consequência:** Ciclos indiretos vazam até a v0.11, que acrescenta um coletor só para eles.

## D05 — Sem herança de implementação

- **Quem decidiu:** Coordenação técnica.
- **Motivo:** Interfaces e composição atendem aos mesmos casos com menos acoplamento.
- **Descartado:** Classes com herança.
- **Consequência:** Interfaces entram na v0.10.

## D06 — Decimal exato antes da 1.0

- **Quem decidiu:** Mantenedor.
- **Motivo:** Valor monetário não pode depender de ponto flutuante.
- **Descartado:** Deixar para uma biblioteca.
- **Consequência:** Muda o resultado de programas atuais; por isso vem antes da promessa de estabilidade.

## D07 — Licença MPL 2.0

- **Quem decidiu:** Mantenedor.
- **Motivo:** Permitir o uso dentro de sistemas fechados, mantendo abertas as melhorias no próprio Enlace.
- **Descartado:** GPL 3.0, usada antes; licenças permissivas.
- **Consequência:** Todo código de terceiros precisa ser compatível. Vale também para site e ferramentas.

## D08 — Versões em ordem, sem datas

- **Quem decidiu:** Mantenedor.
- **Motivo:** Cada versão sai quando cumpre seus critérios.
- **Descartado:** Uma versão a cada dois meses.
- **Consequência:** Só a v0.7 teve data: janeiro de 2027, depois antecipada pela D32.

## D09 — Acentos opcionais nas palavras da linguagem

- **Quem decidiu:** Coordenação técnica.
- **Motivo:** Português correto é um diferencial, e nem todo teclado facilita.
- **Descartado:** Só com acento; só sem.
- **Consequência:** `não` e `nao`, `senão` e `senao`, `função` e `funcao` são equivalentes.

## D10 — Nomes que só diferem no acento são recusados

- **Quem decidiu:** Mantenedor.
- **Motivo:** `preço` e `preco` juntos confundem quem lê.
- **Descartado:** Proibir acentos; tratar os dois como o mesmo nome.
- **Consequência:** Declarar os dois no mesmo lugar é erro, e o uso trocado sugere o certo. Entrou antes da v0.7 para não quebrar programas depois.

## D11 — Arquivos em UTF-8, com ou sem BOM

- **Quem decidiu:** Coordenação técnica.
- **Motivo:** Editores do Windows gravam a marca sem o usuário saber.
- **Descartado:** Recusar com mensagem.
- **Consequência:** Nomes de arquivo com acento funcionam em todos os sistemas.

## D12 — Integração contínua sem custo

- **Quem decidiu:** Mantenedor.
- **Motivo:** O projeto não deve gerar cobrança.
- **Descartado:** Executores maiores ou pagos.
- **Consequência:** Só executores padrão, artefatos por poucos dias e trava caso o repositório volte a ser privado.

## D13 — Um só motor de análise para todas as ferramentas

- **Quem decidiu:** Mantenedor.
- **Motivo:** Dois analisadores acabam discordando.
- **Descartado:** Gramática própria em cada editor.
- **Consequência:** O interpretador fornece a análise; o servidor de linguagem só a apresenta. A gramática de cores é a única exceção.

## D14 — Análise por processo, em JSON

- **Quem decidiu:** Coordenação técnica.
- **Motivo:** Isola quedas e memória sem esperar a reorganização do interpretador.
- **Descartado:** Servidor em C; biblioteca; WebAssembly.
- **Consequência:** Depende do modo de verificar da v0.8. Rever se o diagnóstico passar de 300 ms em projetos de até 10 mil linhas.

## D15 — Ferramentas no mesmo repositório

- **Quem decidiu:** Coordenação técnica.
- **Motivo:** Contrato e testes mudam juntos.
- **Descartado:** Um repositório por ferramenta.
- **Consequência:** Ficam em `tools/`, com integração e versões próprias. O interpretador continua compilando com um só comando.

## D16 — Suporte a editores antes da 2.0

- **Quem decidiu:** Mantenedor, ao pedir as ferramentas em paralelo à linguagem.
- **Motivo:** Sem editor, a adoção depende de quem já conhece a linguagem.
- **Descartado:** Esperar a v2.0, como no roadmap anterior.
- **Consequência:** A extensão do VS Code vem primeiro; depois o Studio e o depurador. Nenhuma atrasa a linguagem.

## D17 — Enlace Studio em Tauri com Monaco

- **Quem decidiu:** Mantenedor.
- **Motivo:** Mais leve, com editor consolidado.
- **Descartado:** Electron, Qt, Eclipse Theia.
- **Consequência:** **Hipótese:** só se confirma depois de um teste no Linux, no macOS e no Windows.

## D18 — Documentos internos em `projeto/`

- **Quem decidiu:** Coordenação técnica.
- **Motivo:** `docs/` é publicada como site.
- **Descartado:** Tudo em `docs/`.
- **Consequência:** `docs/` fica só com o site e guias de uso.

## D19 — v0.7 fechada para recursos novos

- **Quem decidiu:** Coordenação técnica.
- **Motivo:** A primeira versão pública precisa ser estável.
- **Descartado:** Incluir o modo de verificar já na v0.7.
- **Consequência:** Até o lançamento, entram só correções com teste. O resto espera a v0.8.

## D20 — Empacotador próprio para a extensão

- **Quem decidiu:** Coordenação técnica, por proposta da frente de ferramentas.
- **Motivo:** O empacotador oficial traz mais de cem pacotes, um deles obsoleto, e vulnerabilidades conhecidas.
- **Descartado:** Usar o `vsce` já agora.
- **Consequência:** A extensão sai de um script curto, sem dependências no pacote. Rever se a publicação em loja for autorizada.

## D21 — Referência no site, gerada de uma fonte só

- **Quem decidiu:** Mantenedor (publicar no site e atualizar a cada mudança); coordenação técnica (a forma).
- **Motivo:** Quem usa a linguagem lê no site. O texto antigo tinha afirmações erradas que ninguém percebia.
- **Descartado:** Escrever a página à mão, o que criaria duas versões; usar um gerador pronto, que traria
  dependências.
- **Consequência:** `LINGUAGEM.md` é a fonte e descreve só o que o usuário percebe; os detalhes internos ficam em
  `ARQUITETURA.md`. Página desatualizada ou exemplo errado reprova o envio.

## D22 — Dividir o `enlace.c` só depois da v0.7

- **Quem decidiu:** Mantenedor.
- **Motivo:** A divisão facilita a revisão e o uso das partes em separado, mas mexe em tudo, e a v0.7 já está testada.
- **Descartado:** Dividir antes do lançamento.
- **Consequência:** O plano detalhado também fica para depois. A proposta é separar por responsabilidade, sem mudar o
  comportamento, e só então tirar as variáveis globais, com testes e medição de desempenho a cada passo.

## D23 — Versões e auditoria também no site

- **Quem decidiu:** Mantenedor (versões no site, atualizadas a cada mudança); coordenação técnica (incluir a auditoria).
- **Motivo:** Quem visita o site não deve precisar ir ao GitHub para saber o que está pronto e o que vem depois.
- **Descartado:** Manter os links para os arquivos do repositório.
- **Consequência:** Estende a D21 a `ROADMAP.md` e `projeto/AUDITORIA.md`. Os demais documentos internos seguem só no
  repositório.

## D24 — A extensão do VS Code sai junto com a v0.7

- **Quem decidiu:** Mantenedor.
- **Motivo:** Quem baixa o interpretador já encontra o editor preparado, sem depender de uma loja.
- **Descartado:** Publicar agora, separada; esperar a loja do VS Code, que exige criar uma conta de publicador.
- **Consequência:** Cada versão da linguagem leva o pacote `.vsix` atual, que mantém numeração própria. A loja segue como
  decisão futura.

## D25 — `importar` parte da pasta do arquivo que importa

- **Quem decidiu:** Mantenedor, por proposta da coordenação técnica.
- **Motivo:** O mesmo programa funcionava ou falhava conforme a pasta de onde era executado; no editor, isso aparecia
  logo no primeiro uso. Antes do primeiro lançamento, a mudança não quebra programas de ninguém.
- **Descartado:** Esperar a v0.11, como estava previsto; fazer a extensão adivinhar a pasta; procurar também na pasta de
  execução, o que deixaria dúvida sobre qual arquivo foi usado.
- **Consequência:** Exceção à D19. Corrige o defeito L9 da auditoria. Ler e gravar arquivos continua partindo da pasta
  de execução, como nas outras linguagens.

## D26 — Parâmetros e campos do mesmo tipo podem ser agrupados

- **Quem decidiu:** Mantenedor (a ideia e a versão); coordenação técnica (a forma).
- **Motivo:** Repetir o tipo em `a: inteiro64, b: inteiro64` não acrescenta informação.
- **Regra:** Nomes sem tipo recebem o próximo tipo escrito: em `a, b: inteiro64, c: booleano`, `a` e `b` são
  `inteiro64`. Vale para funções, métodos, funções anônimas e campos de `tipo`. O tipo continua obrigatório. Parâmetro
  com valor padrão ou `...` é declarado sozinho.
- **Descartado:** Separar os grupos com `;`, que criaria dois separadores para a mesma coisa; agrupar em `var`
  nesta mesma entrega, assunto da D27.
- **Consequência:** Nenhum programa existente muda, pois hoje essa escrita é recusada. Fica para a v0.8 por causa da
  D19. Parâmetros sem tipo, se um dia existirem, não poderão se misturar com grupos.

## D27 — Variáveis agrupadas com um valor inicial comum

- **Quem decidiu:** Mantenedor, em proposta com as ressalvas abaixo. Versão: v0.10, depois de definidas as
  regras de cópia, porque a regra 3 depende delas.
- **O que é:** Uma declaração com várias variáveis e um só valor inicial, que vale para todas, com qualquer tipo:

```text
var a, b: inteiro64 = 0
var nome, apelido: texto = "sem nome"
```

- **Motivo:** Quem escreve um valor para o grupo diz que ele vale para todas. Não há ambiguidade.

**Regras**

1. O valor inicial é avaliado uma única vez.
2. Cada variável recebe a própria inicialização, conforme as regras de cópia do tipo.
3. Tipos que podem ser alterados, como listas, mapas e objetos, têm estado independente em cada variável.
4. A declaração é atômica: uma falha não deixa o grupo declarado pela metade.
5. Valores iniciais diferentes são declarados separadamente.

**Ressalva principal:** repetir o valor inicial nunca pode virar compartilhar a referência. Isso afeta a memória, as
coleções, os objetos e a concorrência.

**Receber vários resultados é outro recurso.** `var a, b: T = valor` repete um valor comum. `var a, b := funcao()`, se
vier a existir, entrega um resultado a cada variável, com regras próprias de quantidade, ordem e compatibilidade. Segue em estudo, sem versão.

**Como ficou, na v0.10**

- **Cópia:** cada variável recebe uma cópia completa, a mesma de `copiar(x)` (D55), inclusive a primeira. Nenhuma fica ligada ao valor original.
- **Funções são recusadas**, também dentro de um `tipo`: a função guarda variáveis, e a cópia dela as dividiria. É erro antes de executar quando o
  tipo diz; quando só se sabe ao executar, é um erro que `tentar` captura.
- **O tipo é obrigatório, com `=`.** `var a, b := x` fica livre para receber vários resultados, se um dia existir.
- **Atômica:** o valor é calculado, limitado e copiado antes de a primeira variável existir.
- **`fixo a, b: T = x`** segue as mesmas regras.
- A linguagem não tem ponteiros nem mapas; quando houver mapas, a regra da cópia completa vale para eles.

## D28 — Decisões do dia a dia ficam com a coordenação técnica

- **Quem decidiu:** Mantenedor.
- **Motivo:** O trabalho parava à espera de confirmações que não dependiam dele.
- **Consequência:** A coordenação decide questões técnicas, prioridades e etapas, e registra aqui. Continuam com o
  mantenedor: publicar versões, custos, contas, licença e mudanças na proposta da linguagem.

## D29 — `tarefa` calcula os argumentos ao agendar

- **Quem decidiu:** Coordenação técnica.
- **Motivo:** Em um laço, todas as tarefas recebiam o último valor da variável, sem aviso. A referência não definia o
  comportamento.
- **Descartado:** Só documentar o comportamento antigo.
- **Consequência:** Erro ao calcular um argumento acontece em quem agenda, e pode ser capturado ali. Listas e `tipo`s
  continuam compartilhados.

## D30 — `enlace.c` congelado até a publicação da v0.7

- **Quem decidiu:** Coordenação técnica.
- **Motivo:** O [parecer](../enlace-erp-lab/RESULTADOS_VALIDACAO.md) aprovou a v0.7, com ressalvas, só para o `enlace.c`
  do commit `ac43711`.
- **Consequência:** Até a publicação, só entra correção de defeito crítico ou alto, e as duas suítes são repetidas em todos
  os ambientes. O resto espera a v0.8. As ressalvas do parecer vão para as notas da versão.

## D31 — Todo defeito planejado tem versão

- **Quem decidiu:** Coordenação técnica.
- **Motivo:** M15, M17, N13 e B4 estavam como "Planejado" sem aparecer em nenhuma versão do [planejamento](../ROADMAP.md).
- **Consequência:** A auditoria mostra a versão ao lado de cada defeito aberto, e `testes/paginas.py` recusa defeito sem
  versão. A ordem das versões não muda.

## D32 — Lançamento da v0.7 antecipado para dezembro de 2026

- **Quem decidiu:** Mantenedor, em 28 de dezembro de 2026.
- **Motivo:** O parecer aprovou a versão com ressalvas, e nada mais faltava para publicar.
- **Consequência:** A etiqueta `v0.7.0` montou os pacotes e um rascunho, que o mantenedor publicou no mesmo dia. O
  `enlace.c` é o mesmo que foi validado.

## D33 — `--verificar` com códigos de erro fixos

- **Quem decidiu:** Coordenação técnica.
- **Motivo:** Editores e integração contínua precisam dos erros sem executar o programa. A mensagem pode melhorar com o
  tempo; por isso, quem precisa reconhecer um erro usa o código.
- **Descartado:** Um código por grupo, que não distingue os erros; mudar a saída da execução, da qual testes e pessoas
  já dependem.
- **Consequência:** Um código não muda de sentido nem é reaproveitado. A lista, em
  [CODIGOS.md](ferramentas/CODIGOS.md), é gerada do interpretador. Colunas entram no JSON quando o lexador as guardar, sem
  mudar o `formato`. A execução continua mostrando só a linha. A única mudança nela: três mensagens que punham a linha no
  fim passam a começar por ela.

## D34 — Estado da instância passado a cada função

- **Quem decidiu:** Coordenação técnica.
- **Motivo:** Dois programas no mesmo processo não podem se encontrar, e um erro em um não pode encerrar o outro. A troca foi
  mecânica, feita por um script, e não mudou o desempenho.
- **Descartado:** Uma variável por thread com a instância atual. Mudaria menos linhas, mas no Windows exigiria outra biblioteca
  junto do `enlace.exe`.
- **Consequência:** Uma variável global nova é defeito. Toda a memória de uma instância volta ao sistema quando ela termina.
  A biblioteca pública continua na v0.12, depois das permissões.

## D35 — Interpretador em `src/`, um arquivo por fase

- **Quem decidiu:** Coordenação técnica, cumprindo a D22.
- **Motivo:** Com 4 mil linhas em um arquivo, era difícil revisar e trabalhar em paralelo.
- **Descartado:** Um cabeçalho por arquivo, que multiplicaria os arquivos sem ganho neste tamanho; CMake ou Makefile, porque um
  comando do compilador continua bastando; otimização na ligação, que não mudou o desempenho de forma relevante.
- **Consequência:** Compila-se com `src/*.c`. O código foi movido por um script, sem ser reescrito.

## D36 — Gerador próprio de programas malformados

- **Quem decidiu:** Coordenação técnica.
- **Motivo:** Estragar programas da própria suíte chega ao checador e à execução; texto ao acaso para no lexador. O mesmo teste
  roda em todos os sistemas, sem instalar nada.
- **Descartado:** libFuzzer e AFL, por enquanto. Guiam-se pela cobertura, mas exigem Clang ou ferramenta própria e não funcionam
  bem com a troca de pilha das tarefas. Voltam à mesa se os defeitos aparecerem por outro caminho.
- **Consequência:** Uma queda reprova o envio e mostra o programa e a semente. O defeito corrigido vira um caso em `testes/casos/`.

## D37 — Vários erros de escrita, retomando na instrução seguinte

- **Quem decidiu:** Coordenação técnica.
- **Motivo:** Corrigir um erro por vez é lento, e um editor precisa de todos. Depois de um erro, a leitura retoma na instrução
  seguinte, no `caso` seguinte ou na declaração seguinte.
- **Regras:** No máximo um erro por linha. Com qualquer erro de escrita, os tipos não são conferidos: metade dos erros seria falsa.
  Um `(` esquecido termina na primeira linha que começa por uma palavra que nunca aparece dentro de parênteses, como `var` ou `se`.
- **Descartado:** Adivinhar o sinal que falta e seguir como se estivesse lá: um palpite errado inventa erros.
- **Conferido:** Apagando um sinal por vez de programas válidos, 271 de 273 mostram exatamente um erro.

## D38 — Nomes do programa para editores, em uma lista só

- **Quem decidiu:** Coordenação técnica.
- **Motivo:** `--analisar` informa cada nome declarado e cada uso, com posição e tipo. Cada variável diz até que linha vale, e isso
  basta para saber o que sugerir em um ponto.
- **Descartado:** Uma árvore de blocos e o tipo de cada expressão, previstos no desenho inicial. O editor teria de recalcular o
  alcance de cada nome, e nada do que está planejado para ele precisa dos dois.
- **Consequência:** Quem resolve os nomes continua sendo só o checador. O contrato está em
  [ARCHITECTURE.md](ferramentas/ARCHITECTURE.md), e campo novo não o quebra.

## D39 — Cada `imprimir` é entregue na hora

- **Quem decidiu:** Coordenação técnica.
- **Motivo:** Outro programa precisa ver a saída durante a execução, e um programa interrompido não pode perder o que já mostrou.
- **Descartado:** Entregar na hora só fora de arquivos. Economiza cerca de 2 µs por linha gravada, em troca de uma regra a mais e de
  perder o fim de um registro justamente quando algo dá errado.

## D40 — Formatador com uma forma só, que mexe apenas nos espaços

- **Quem decidiu:** Coordenação técnica.
- **Motivo:** Uma forma única acaba com a discussão de estilo. Mexer só entre os tokens permite conferir, antes de gravar, que o
  programa continua o mesmo: a saída precisa ter os mesmos tokens e comentários.
- **Regra:** Quatro espaços por nível, um espaço em volta dos operadores e no máximo uma linha em branco seguida. Quem escreve
  escolhe onde quebrar a linha. O espaço antes de um comentário no fim da linha fica como está, para não desfazer alinhamentos.
- **Descartado:** Opções de estilo; quebrar ou juntar linhas; escolher entre `func` e `função`; formatar programa com erro de escrita.

## D41 — A extensão chama o interpretador diretamente, sem servidor de linguagem por enquanto

- **Quem decidiu:** Coordenação técnica.
- **Motivo:** O interpretador já entrega nomes, tipos e erros. Com um só editor, um servidor separado acrescentaria um protocolo e
  dependências sem dar nada a quem usa.
- **Regra:** O que conversa com o interpretador e escolhe o que mostrar fica em um arquivo que não conhece o VS Code, pronto para
  mudar de lugar. Continua valendo que as ferramentas selecionam e nunca deduzem tipos.
- **Rever:** Quando o Enlace Studio, ou outro editor, precisar do mesmo.

## D42 — Decimal com 38 dígitos, e um só arredondamento

- **Quem decidiu:** Coordenação técnica, dentro da D06.
- **Regra:** Um `decimal` é um inteiro de até 38 dígitos com 0 a 38 casas. O resultado exato que não cabe perde casas, arredondado uma
  única vez; se a parte inteira não cabe, é erro que se captura.
- **Por que 38:** É o limite do Oracle e do SQL Server, comuns em sistemas de gestão, então nenhum valor deles se perde. Cabe em 128 bits, sem
  reservar memória para cada número.
- **Arredondamento:** Na metade, afasta-se do zero, como `arredondar` já fazia e como fazem os bancos de dados. Quem precisa de outra
  regra a escolhe pelo nome da função: `arredondar_par`, `piso`, `teto` ou `truncar`.
- **Zeros no fim** não fazem parte do valor. Se fizessem, dois números iguais teriam textos diferentes. A quantidade de casas é
  assunto de `formatar`.
- **Descartado:** Ponto flutuante como segundo tipo, porque a escolha errada entre os dois é silenciosa; tamanho ilimitado,
  porque uma divisão não tem fim e um laço de multiplicações consumiria a memória; `__int128`, que não existe em 32 bits.
- **Custo medido:** Em 300 mil repetições no Windows, soma e multiplicação ficaram cerca de 0,03 µs mais lentas por conta; a divisão, 0,2 µs.

## D43 — `decimal(P, E)` e `inteiro32` limitam o lugar, não o valor

- **Quem decidiu:** Coordenação técnica.
- **Regra:** O limite é aplicado ao guardar em variável, parâmetro, campo ou resultado. As contas usam sempre o tamanho inteiro. Casas a
  mais são arredondadas; valor que não cabe é erro, e o anterior continua lá.
- **Motivo:** É como uma coluna de banco de dados se comporta. Levar a precisão dentro do valor obrigaria a definir a de cada conta, com
  regras que ninguém lembra, e misturar `inteiro32` com `inteiro` exigiria conversões.
- **Por enquanto:** Entre `<` e `>` é recusado antes de executar. Aceitar e ignorar foi o defeito N6. Volta com os tipos com parâmetro, na v0.10.

## D44 — Data como tipo próprio, sem hora

- **Quem decidiu:** Coordenação técnica.
- **Motivo:** Vencimento e emissão são dias, e um dia não depende de fuso. Um tipo próprio impede comparar data com texto ou número.
- **Regra:** Aparece e é lida como `aaaa-mm-dd`; `formatar_data` escreve de outro modo. Somar meses cai no último dia quando o mês é
  mais curto. A semana começa na segunda-feira, dia 1, como na norma ISO 8601.
- **Descartado:** Guardar em texto, que aceita dias que não existem; `data + 1`, que não diz se são dias ou meses; data com hora, que exige
  regras de fuso e fica para quando houver necessidade real.

## D45 — Ler número de um texto devolve `Resultado` e não aceita vírgula

- **Quem decidiu:** Coordenação técnica.
- **Motivo:** Texto que vem de fora falha com frequência, e o motivo interessa. `1.234` é mil e duzentos no Brasil e um e pouco no código:
  adivinhar erraria em silêncio. Quem sabe a origem troca a vírgula antes.
- **`formatar`**, ao contrário, escreve no formato brasileiro, porque o que ele produz é para pessoas.

## D46 — Versão em desenvolvimento fica em um ramo até ser publicada

- **Quem decidiu:** Coordenação técnica.
- **Motivo:** O site é publicado a cada envio à `main`. A v0.9 muda como os números funcionam, e a referência no ar precisa descrever a
  versão que as pessoas baixam.
- **Regra:** A v0.9 vive em `v0.9-numeros`, com os documentos já atualizados. Os testes no GitHub são disparados à mão para o ramo, e ele
  entra na `main` com a publicação.

## D47 — No ERP Lab, o valor é conferido antes de ser guardado

- **Quem decidiu:** Coordenação técnica.
- **Motivo:** `decimal(15, 2)` arredonda ao guardar (D43). Para um pagamento isso esconderia um erro de quem chamou.
- **Regra:** Parâmetros de dinheiro são `decimal`; `dinheiro.cabe` recusa fração de centavo e valor acima do limite; os campos são
  `decimal(15, 2)`. Totais e somas usam `decimal`, sem limite.
- **Arquivos:** A versão do formato passou de 1 para 2, sem leitura da anterior: só existiam dados de teste.

## D48 — O tamanho de `Value` e do quadro de `avaliar` é conferido a cada mudança

- **Quem decidiu:** Coordenação técnica.
- **Motivo:** O decimal de 24 bytes aumentou `Value`, que é copiado em cada nível de recursão, e um teste de 500 chamadas passou do limite
  de pilha na compilação com detectores de erro.
- **Regra:** Os dados que só um tipo usa dividem o mesmo espaço: função, função embutida, inteiro, data e decimal. `Value` tem 64 bytes,
  contra 72 na v0.8. Casos raros de `avaliar` ficam em funções próprias. O quadro dela passou de 960 para 752 bytes no Windows.
- **Descartado:** Aumentar a pilha ou diminuir o teste, que só esconderia o custo.

## D49 — Tipo com parâmetro é conferido, e o primeiro uso define o que ficou em aberto

- **Quem decidiu:** Coordenação técnica, dentro do que a v0.10 já previa.
- **Regra:** O `T` de `tipo Pilha<T>` é um tipo próprio nos campos e nos métodos. O construtor o descobre pelos argumentos. Em
  `Pilha([])` ele fica em aberto, e o primeiro argumento, atribuição ou `retornar` que diga qual é o define dali em diante.
- **Motivo:** Sem isso, a pilha vazia, que é o começo mais comum, aceitaria qualquer mistura. Exigir a anotação seria mais simples, mas
  recusaria programas corretos.
- **Comparar não define:** `p.topo() == 1` não diz o que a pilha guarda.
- **`Pilha` sem `<...>`** segue aceito e aceita qualquer uma. Assim nenhum programa anterior deixa de funcionar por falta de anotação.
- **O que muda:** misturar tipos em um mesmo `T`, tipos demais ou de menos entre `<` e `>`, e parâmetro repetido ou com nome de um tipo
  passam a ser erros antes de executar.
- **Listas `[]` sem anotação** continuam aceitando qualquer item, como antes. Mudar isso atingiria programas que já existem.
- **Limite:** um tipo que contém a si mesmo ou grande demais para conferir é aceito, em vez de acusado.
- **Descartado:** `Pilha<inteiro>([])` na chamada, que se confunde com as comparações `<` e `>`.

## D50 — Funções e métodos também têm parâmetro de tipo

- **Quem decidiu:** Mantenedor, por proposta da coordenação técnica.
- **Regra:** `func primeiro<T>(itens: Lista<T>) -> T`. O tipo é descoberto pelos argumentos em cada chamada. Um método pode ter os
  próprios parâmetros, com nomes diferentes dos do tipo.
- **Motivo:** Sem isso, uma função que serve a qualquer tipo perde a conferência do resultado. O tipo de função, da mesma versão, também
  depende disso para conferir funções como `mapear`.
- **Dentro da função, `T` só pode ser guardado, passado adiante, comparado com `==` e mostrado.** Exigir mais, como somar ou ordenar, é o papel das interfaces (D54).
- **Descartado:** Escrever o tipo na chamada, `primeiro<inteiro>(...)`, que se confunde com comparações.

## D51 — O limite entre `<` e `>` pertence à lista ou ao valor, não à variável

- **Quem decidiu:** Coordenação técnica.
- **Regra:** Uma lista que passa por uma anotação como `Lista<decimal(10, 2)>` guarda o limite, e tudo que entra nela o respeita.
  Se algum valor não couber, nada muda. `Lista<decimal>` não é aceita onde se pede limite, a não ser que seja nova (escrita ali, ou uma
  fatia); o contrário é aceito.
- **Motivo:** Listas são compartilhadas. Conferir só pelo tipo da variável deixaria entrar um valor sem limite por outra variável, e
  arredondar a lista de quem chamou mudaria valores em silêncio.
- **Descartado:** Conferir só ao ler; copiar a lista a cada anotação, o que separaria variáveis que deviam ver a mesma lista.

## D52 — O tipo de uma função se escreve como ela é declarada

- **Quem decidiu:** Coordenação técnica.
- **Regra:** `func(inteiro, texto) -> booleano`, sem nomes. `Funcao` continua aceitando qualquer uma, sem conferir. Sem `->`, o que
  a função devolve não importa.
- **Função guardada em `var` sem tipo escrito é `Funcao`:** a variável pode receber depois outra com parâmetros diferentes, o que
  sempre funcionou. Escrever o tipo, ou usar `fixo`, liga a conferência.
- **Descartado:** `Funcao<inteiro, texto>`, em que não se sabe qual é o resultado; nomes no tipo, que não mudam nada na chamada.
- **Consequência:** Corrige o T14 da auditoria.

## D53 — `fixo` vale para o valor inteiro, não só para a variável

- **Quem decidiu:** Coordenação técnica.
- **Regra:** Nem a variável nem o que ela guarda, em qualquer nível, pode mudar. Mudar pelo próprio nome é erro antes de
  executar; por outro caminho, erro que `tentar` captura. Um valor já usado por outra variável é copiado.
- **Motivo:** Fixar só o nome deixaria a lista mudar por dentro, e quem lê `fixo` não espera isso. Congelar a lista original
  impediria quem já a usava de alterá-la.
- **`fixo` não é palavra reservada:** só vale antes de outro nome, escrita que antes era sempre erro. Nenhum programa muda.
- **Limite conhecido:** as variáveis que uma função guardada usa continuam podendo mudar.
- **Descartado:** `constante`, longa para uso frequente; campos e parâmetros fixos, sem demanda por enquanto.

## D54 — Um tipo cumpre uma interface por ter os métodos, sem declarar

- **Quem decidiu:** Coordenação técnica.
- **Regra:** `interface Nome:` lista métodos como são chamados, sem a instância. A conferência acontece onde o valor é usado, antes de
  executar, e a mensagem diz o método que falta ou como ele devia ser. `T: Interface` exige isso de um parâmetro de tipo.
- **Motivo:** Funciona com tipos de outro arquivo, que não podem ser alterados, e não cria mais uma lista a manter em dia.
- **`Lista<Produto>` não serve onde se pede `Lista<Cobravel>`:** as duas variáveis seriam a mesma lista, e por uma delas entraria
  outro tipo. `Opcional` e `Resultado` servem, porque não mudam por dentro.
- **O tipo esperado chega à lista escrita ali:** em `var xs: Lista<Cobravel> = [produto, servico]`, cada item é conferido com `Cobravel`.
- **Não muda a execução:** a interface só existe na conferência; a chamada já encontrava o método pelo tipo do valor.
- **`interface` não é palavra reservada:** só vale antes de outro nome, como `fixo`.
- **Descartado:** herança de implementação; método com corpo na interface; `caso` por tipo, porque um método no contrato
  resolve e continua funcionando com um tipo novo.

## D55 — `copiar(x)` faz uma cópia completa; atribuir continua compartilhando

- **Quem decidiu:** Coordenação técnica. É a definição de cópia que a D27 pedia.
- **Regra:** A cópia não divide com a original nada que possa ser alterado, em nenhum nível. O que a original repete, ou contém em
  círculo, fica igual na cópia. Os limites vão junto; `fixo`, não. Uma função copiada é a mesma, com as mesmas variáveis.
- **Atribuir e passar a uma função não mudam:** copiar sempre deixaria lento o que hoje é imediato e quebraria programas que contam com a lista
  compartilhada.
- **`lista[:]` continua copiando só o primeiro nível:** é uma fatia, e vale a mesma regra de `lista[1:3]`.
- **Descartado:** um método `copiar` em cada tipo, que cada programa teria de escrever e manter.

## D56 — Função anônima só guarda as variáveis em volta quando usa alguma

- **Quem decidiu:** Coordenação técnica, a partir de um vazamento encontrado pelo ERP Lab.
- **O problema:** `var i := Indice(itens, func(x: inteiro): x)` formava um círculo: a função guardava o lugar onde nasceu, e a variável `i`,
  que está nesse lugar, guardava a função. Cada chamada perdia a lista inteira (defeito M14).
- **Regra:** O checador anota se a função usa alguma variável de fora. Se não usa, ela não guarda nada, e o círculo não se forma.
- **Continua aberto:** o círculo de uma função que usa variáveis de fora, e o de listas e `tipo`s que se referem uns aos outros. É a parte
  da M14 que fica para a v0.11.

## D57 — `fixo` e `interface` são palavras contextuais, não reservadas

- **Quem decidiu:** O responsável pelo projeto, em 29 de dezembro de 2026, a partir de um parecer da coordenação técnica.
- **Regra:** As duas só abrem uma declaração quando vêm antes de outro nome: `fixo prazo := 30`, `interface Cobravel:`. Em qualquer outro
  lugar são nomes comuns: campos, parâmetros, variáveis, funções, métodos, tipos, interfaces e apelidos de módulos.
- **Motivo:** "custo fixo" e "valor fixo" são nomes comuns em sistemas empresariais, e reservar pararia programas da v0.9.
- **Não há ambiguidade:** dois nomes seguidos sempre foram erro no Enlace, e o interpretador só precisa olhar o nome seguinte.
- **`fixo fixo := 5` é válido:** é uma questão de legibilidade, e não um erro. A variável chamada `fixo` fica protegida como qualquer outra.
- **Quando falta o nome, a mensagem diz isso:** `fixo := 5` e `fixo: inteiro = 5` (`E2014`), `interface:` e `interface<T>:` (`E2015`). Essas formas
  já eram recusadas, com mensagens que não ajudavam.
- **`tipo` continua reservada** em qualquer lugar, como antes.
- **Descartado:** reservar as duas, que impediria `tipo Custo(fixo, variavel: decimal)`; reservar só `interface`, que deixaria duas regras.

## D58 — Círculos são achados pela contagem de referências, sem procurar raízes

- **Quem decidiu:** Coordenação técnica, dentro do que a v0.11 já previa.
- **O problema:** Dois valores que se referem um ao outro nunca chegam a zero referências (M14). Um programa que os cria sem parar crescia sem limite.
- **Regra:** De tempos em tempos, o interpretador desconta de cada contador as referências que vêm de outros valores acompanhados. O que
  ainda tem alguma está em uso, com tudo o que alcança. O resto só existe para si mesmo, e é liberado.
- **Motivo:** O interpretador guarda valores na pilha do C, em cada tarefa. Partir dessas raízes exigiria registrar todas, e uma esquecida
  liberaria um valor em uso. Aqui, o que falta registrar apenas mantém o valor vivo.
- **Quando:** Entre duas instruções, depois de o programa pedir 16 MB desde a última procura, ou mais, se houver muitos valores em uso.
- **O que não paga por isso:** Listas de números ou de textos, `tipo`s só com esses campos, e escopos que nenhuma função guarda ficam fora da procura.
- **Consequência:** O momento da liberação de um círculo não é previsível. O Enlace não tem nada que dependa dele, como código que roda ao
  liberar um valor; se um dia tiver, esta decisão precisa ser revista.
- **Descartado:** Marcar a partir das raízes, pelo motivo acima; referências fracas escritas por quem programa, que são fáceis de esquecer.

## D59 — Uma expressão registra o que já calculou antes de avaliar o resto

- **Quem decidiu:** Coordenação técnica, dentro do que a v0.11 já previa.
- **O problema:** Um erro ou `?` sai da expressão com `longjmp`, e o que ela já tinha calculado ficava sem dono até o fim do programa (M15).
- **Regra:** Esses valores passam pela pilha que os blocos já usavam, e quem recebe o salto solta tudo o que está acima da sua marca.
- **Custo:** Só paga quem ocupa memória própria: textos, listas, `tipo`s e funções que guardam variáveis. Contas com números não mudam.
- **Descartado:** Devolver o erro por retorno, no lugar de `longjmp`, que mudaria todas as funções do avaliador e custaria um teste em cada nível;
  deixar para a procura de círculos, que não sabe quais valores a pilha do C abandonou.

## D60 — Limites de memória e de tempo são de quem executa, e o programa não os captura

- **Quem decidiu:** Coordenação técnica, dentro do que a v0.11 já previa.
- **O que muda:** `--memoria MB` e `--tempo SEGUNDOS`, antes do arquivo. Nada muda na linguagem. Sem as opções, não há limite.
- **Por que `tentar` não captura:** Um programa que captura o próprio limite continua rodando, e o limite deixa de proteger quem o pôs.
- **Código de saída 3:** Separa "o programa falhou" (1) de "passou do que eu permiti". O 2 já era de opção errada.
- **Memória:** Conta o que o programa pediu e ainda guarda, e não o que o sistema mostra, que muda de um para outro. Perto do limite, a procura de
  círculos fica mais frequente, para que lixo não conte como uso.
- **Tempo:** De relógio, e não de processador, porque quem espera o resultado conta assim. É conferido também dentro de comparações,
  impressões, ordenação e buscas em texto, que podem demorar muito em uma só instrução.
- **Custo:** Menos de 1% sem limites, medido com o mesmo alinhamento de código.
- **`ordenar`:** Deixou o `qsort` do sistema, que não pode ser interrompido e deixa valores iguais em ordem diferente em cada sistema.
- **Descartado:** Limites do sistema operacional, que valem para o processo todo e não servem a várias instâncias; uma linha de execução só
  para o relógio, que traria concorrência real ao interpretador; um limite por padrão, que quebraria programas que hoje funcionam.

## D61 — Estruturas em círculo são iguais se percorrê-las nunca mostra diferença

- **Quem decidiu:** Coordenação técnica, dentro do que a v0.11 já previa (M17).
- **O problema:** Comparar ou imprimir era recursivo: uma corrente longa encerrava o programa, e comparar dois círculos também.
- **Regra:** `==` compara o conteúdo, como sempre. Em um círculo, dois valores são iguais se nenhum caminho pelos campos e itens chega a uma
  diferença. Assim, um anel de três itens iguais é igual a um de cinco. Nenhum programa que funcionava muda de resultado.
- **Como:** A pilha do que falta comparar fica na memória comum. Depois de mil pares, os já vistos são anotados em grupos, e nenhum é
  comparado duas vezes: isso encerra os círculos, e evita repetir partes que aparecem muitas vezes.
- **Descartado:** Comparar círculos pela identidade, que faria uma cópia ser diferente do original; dar um erro ao encontrar um círculo, que
  obrigaria a saber de antemão se existe um.

## D62 — Tarefas guardadas em `Tarefa<T>`, com `esperar` e `cancelar`

- **Quem decidiu:** Responsável pelo projeto, que aprovou a proposta com regras adicionais e, depois, o projeto abaixo.
- **O que muda:** `tarefa f(x)` também vale como expressão, do tipo `Tarefa<T>`, em que `T` é o que `f` devolve. `esperar(t)` devolve o resultado ou
  repete o erro, e `cancelar(t)` impede que a tarefa continue. A concorrência continua cooperativa. Nenhum nome novo é reservado.

**Estados**

| Estado | Sai quando | Vai para |
|---|---|---|
| Agendada | Chega a vez dela | Rodando |
| Rodando | Executa `ceder` | Suspensa |
| Rodando | Executa `esperar` em uma tarefa que não terminou | Esperando |
| Rodando | A função termina | Concluída |
| Rodando | Um erro sai da função | Falhou |
| Suspensa | Chega a vez dela | Rodando |
| Esperando | A tarefa esperada termina, falha ou é cancelada | Suspensa |
| Agendada, Suspensa, Esperando | Outra tarefa a cancela, ou `principal` termina | Cancelada |

Concluída, Falhou e Cancelada são finais. Só uma tarefa está em Rodando por vez.

**Escalonamento**

- Uma fila única, na ordem de chegada. Entram no fim dela a tarefa agendada, a que executa `ceder` e a que deixa de esperar.
- `esperar` em uma tarefa já final responde na hora, sem passar a vez. Quem espera fica fora da fila e não gasta tempo.
- Quando uma tarefa termina, quem a esperava volta para a fila na ordem em que começou a esperar.
- Cada tarefa espera por no máximo uma. Antes de esperar, segue-se essa corrente; se ela chega a quem está chamando, é um erro capturável.
  Como nenhum círculo se forma, sempre há uma tarefa pronta.

**Resultado e identidade**

- A referência aponta para um registro pequeno, com contador, estado e resultado ou erro. A pilha e o escopo da execução ficam fora dele, e são
  liberados assim que a tarefa chega a um estado final.
- Copiar a variável, passar como argumento, guardar em lista ou usar `copiar(t)` dá a mesma execução. `==` compara a identidade.
- `esperar` devolve sempre o mesmo valor. Uma lista devolvida é a mesma em todas as esperas, como em qualquer variável.
- O registro entra na procura de círculos, porque um resultado pode conter a própria tarefa.
- `var a, b: Tarefa<T> = tarefa f()` é recusado: seriam duas variáveis para uma execução só, e a declaração múltipla promete valores separados (D27).

**Erros**

- Um erro que sai da função fica no registro, com a linha original. `esperar` o lança de novo em quem espera.
- **A falha passa a ser observada** quando `esperar` a entrega, mesmo que ninguém a capture. Se quem esperava também falhar por isso, a falha a
  relatar é a dele. Assim cada erro aparece uma vez.
- **Relato:** a falha não observada é relatada quando não há mais nenhuma referência à tarefa, na próxima troca de tarefa, ou no fim de
  `principal`, na ordem em que ocorreram. O texto é `erro na tarefa da linha 12: linha 3: ...`, na saída de erros.
- **Código de saída:** 1 se alguma falha não foi observada, mesmo que `principal` termine bem. O 3, dos limites de uso, tem prioridade.
- Devolver `Erro(...)` não é falhar: é um resultado como outro.
- Recursão profunda demais e limites de uso continuam encerrando o programa inteiro.

**Cancelamento**

- Só alcança uma tarefa que não está rodando, e por isso nunca interrompe uma instrução. Em tarefa final, não faz nada.
- Uma tarefa que cancela a si mesma recebe um erro capturável.
- Nenhuma instrução dela roda depois, nem `capturar`. Quem a esperava recebe o erro "a tarefa foi cancelada". A tarefa que ela esperava continua.
- Ser cancelada não é falhar: não há relato, e o código de saída não muda.
- **Liberação:** na hora, por um único ponto do interpretador, que solta os valores em uso, do mais novo ao mais antigo, e depois o escopo e a pilha.
  O fim de `principal` cancela as que sobraram pelo mesmo ponto.
- **Limpeza garantida, no futuro:** um bloco de limpeza da linguagem seria chamado a partir desse mesmo ponto, e não poderia executar `ceder` nem
  `esperar`. A palavra não é reservada agora: pode ser contextual, como em D57.

**Tipos**

- Medido antes do projeto: `Lista<Opcional<T>>`, parâmetros, campos e funções com parâmetro de tipo já são conferidos. `Tarefa<T>` usa o mesmo caminho.
- `Tarefa` só é o tipo embutido se o programa não declarar outro com esse nome, inclusive com parâmetro. Quem decide é o checador.
- **Lacunas que já existem, e não mudam agora:** o checador não sabe o que devolve uma função guardada em variável, nem acusa o uso do valor de uma
  função sem retorno. Nesses casos `esperar` se comporta como a chamada direta.
- **Limite dentro de `Tarefa`:** `Tarefa<decimal(10, 2)>` só aceita uma função que já declara esse limite, porque o resultado ainda não existe para ser ajustado.

**Ajustes feitos ao implementar**

- **O escopo de quem cria:** a tarefa o mantinha vivo até terminar, sem usá-lo. Agora fica só com os argumentos. Sem isso, a falha de uma tarefa guardada
  ali só seria relatada muito depois de ninguém mais alcançá-la.
- **`principal` que termina com erro:** as falhas que ocorreram antes são relatadas antes do erro dela. Em um limite de uso, saem depois da mensagem do limite.
- **`tarefa` em mais de uma linha:** dentro de parênteses ou colchetes, uma linha que começa com `tarefa` não indica mais um parêntese esquecido, porque pode ser um item.
- **Conferência:** `testes/tarefas.py` sorteia programas e compara saída, relatos e código de saída com um modelo escrito à parte.
- **Lacuna encontrada:** uma função do programa com nome de função embutida vale também dentro dos módulos que ele importa. Já era assim com as outras
  funções; `esperar` e `cancelar` tornam o encontro mais provável. Corrigida em D63.

## D63 — Módulos isolados: cada arquivo só enxerga o que declara e importa

- **Contexto:** a junção dos módulos na leitura deixava visível, dentro de um módulo, tudo o que o programa e os arquivos no meio do caminho declaravam.
  Um nome que faltava funcionava por acaso, e o mesmo módulo dava erro em outro programa. Uma função do programa com nome de embutida
  trocava a embutida dentro dos módulos, sem aviso.
- **Decisão:**
  - Um nome simples vale só no arquivo que o declara; `apelido.nome`, só no arquivo que faz o `importar`. As embutidas valem em todos.
  - `privado` vale também para métodos. Ele era aceito neles sem efeito. Um método privado não cumpre interface, porque ela pode estar em qualquer arquivo.
    Se o tipo do valor não é conhecido antes, a recusa é um erro capturável na execução.
  - Dois `importar` com o mesmo apelido no mesmo arquivo são erro.
  - `em` só aceita um tipo do próprio arquivo. A sintaxe já não permitia `em apelido.Tipo`; faltava recusar o tipo de quem importa.
- **O que não mudou** (substituído pela [D70](#d70--módulos-uma-identidade-por-arquivo)): cada `importar` continua fazendo a própria cópia, e os tipos de duas cópias são diferentes. Compartilhar uma cópia mudaria a
  linguagem, e não é preciso para isolar.
- **Compatibilidade:** só deixa de funcionar o programa que dependia do vazamento, de um método privado ou de um apelido repetido. A mensagem diz o arquivo,
  a linha e o nome.
- **Alternativa recusada:** uma tabela de nomes por módulo na execução. Custaria uma busca a mais em cada chamada; a conferência antes de executar dá a mesma garantia sem custo.

## D64 — Cada ponto do programa lembra onde achou o nome que usa

- **Contexto:** a comparação de velocidade da v0.11 mostrou o ERP até 18% mais lento. A linguagem custava uns 3%; o resto vinha do ERP ter
  mais funções, mesmo sem chamá-las. Toda chamada percorria a lista de todas as funções, de todos os métodos ou de todos os tipos.
- **Decisão:** o nó da árvore guarda a posição em que achou a função, o método ou o tipo. A posição de funções e métodos é só um palpite: o nome é
  conferido antes do uso, e se não bate, a procura é refeita. A do tipo não muda, porque as declarações estão completas antes de executar.
- **Resultado:** o custo de uma chamada não cresce mais com o tamanho do programa. Os nomes locais continuam sendo procurados em cada escopo.
- **Alternativa recusada:** resolver todos os nomes antes de executar. Seria mais rápido, mas muda muito para uma versão pronta para sair.

## D65 — Permissões por pasta, dadas por quem executa, e conferidas no caminho real

- **Quem decidiu:** Coordenação técnica, dentro do que a v0.12 já previa.
- **O que muda:** `--ler PASTA`, `--gravar PASTA` e `--restrito`, antes do arquivo. Nada muda na linguagem.
- **Livre por padrão na linha de comando:** quem digita `enlace programa.enlace` já escolheu o programa, e uma restrição por padrão quebraria os
  que gravam arquivos. Na API para outros programas será o contrário: nada é permitido até ser autorizado.
- **`tentar` captura a recusa**, ao contrário dos limites (D60): quem captura não ganha o acesso, e um programa pode seguir sem o arquivo.
- **Caminho real:** a conferência usa o caminho que o sistema devolve, sem `..`, atalhos nem nomes curtos, e é esse caminho que é aberto. Um atalho
  quebrado é recusado, porque gravar nele criaria o arquivo no destino.
- **Windows:** dispositivos (`NUL`), fluxos (`a.txt:oculto`) e nomes que terminam em ponto ou espaço são recusados. Uma pasta `livre `, com espaço no
  fim, era lida de dois jeitos e deixava gravar fora; o teste com caminhos sorteados achou antes do lançamento. Um caminho de rede fora das pastas autorizadas é recusado sem ser
  tocado, porque a simples tentativa envia credenciais do usuário ao servidor.
- **A recusa não diz se o arquivo existe:** a mensagem é a mesma nos dois casos.
- **`importar`:** vale a pasta do programa e as de `--ler`. Sem isso, a mensagem de erro de um arquivo qualquer mostraria um pedaço dele.
- **Troca de pastas durante a abertura** (revisto pela [D72](#d72--abertura-segura-de-arquivos)): o arquivo lido ou gravado é o que foi autorizado, mesmo que outro
  processo troque ou mova pastas nesse instante. Se a pasta autorizada sair do lugar, o acesso é recusado.
- **O que não garante:** ligações físicas não são detectadas, porque os dois nomes são o mesmo arquivo. Também não protege de um defeito de memória no
  interpretador: para isso, o isolamento é do sistema.
- **Alternativa recusada:** comparar o texto do caminho, depois de tirar os `..`. É mais simples, e qualquer atalho o contorna.

## D66 — API em C pequena, com instâncias e valores opacos, e nada permitido por padrão

- **Quem decidiu:** Coordenação técnica, dentro do que a v0.12 já previa.
- **Formato:** ponteiros opacos, inteiros e textos UTF-8. Sem estruturas por valor, funções de retorno nem argumentos variáveis, que Python e Pascal chamam com
  dificuldade. Assim o interior pode mudar sem quebrar quem usa.
- **Nada permitido por padrão:** ao contrário da linha de comando (D65). Quem embute executa regras escritas por outra pessoa. O arquivo do programa foi escolhido pelo
  sistema, e por isso ele e os módulos na pasta dele abrem.
- **Um erro na regra não encerra a instância**, para que o sistema não precise recarregar a cada erro. Limite, falta de memória e pilha esgotada encerram: param no meio de
  qualquer operação, e o que ficou não é confiável.
- **Argumentos conferidos por inteiro** contra os tipos declarados, inclusive o conteúdo de listas. O interpretador conta com o que o checador garantiu, e o checador não vê o que
  vem de fora. Um inteiro onde se espera decimal é recusado, como na linguagem.
- **Decimal passa como texto.** Uma versão com `double` seria cômoda e perderia a exatidão, que é a razão de usar o Enlace.
- **Listas só aumentam de fora enquanto são montadas.** Depois de usadas, podem ter limite ou ser `fixo`, e só a linguagem sabe conferir isso.
- **Tarefas não passam de uma chamada para outra.** Se passassem, uma regra continuaria rodando dentro da chamada seguinte, sem relação com ela.
- **Uma unidade Pascal para o Lazarus**, com interfaces contadas, para que ninguém precise soltar valores à mão.
- **Fica para depois:** a regra chamar funções do sistema. Exige decidir o que acontece com erros e tarefas que atravessam os dois lados.

## D67 — Suporte ao Delphi adiado

- **Quem decidiu:** o autor do projeto.
- **O que muda:** a v0.12 sai com C, Python e Lazarus. O exemplo em Delphi e os trechos só dele em `enlace.pas` foram retirados, e o site não o promete mais.
- **Situação:** não há compilador do Delphi nos testes, e o exemplo só tinha sido conferido pelo Free Pascal.
- **Quando voltar:** sem versão marcada. A API em C não depende disso. O que foi escrito está no histórico do repositório, até o commit `6332881`.

## D68 — A primeira aplicação real passa para a v1.0

- **Quem decidiu:** Coordenação técnica.
- **Por quê:** uma aplicação real depende de alguém usar a linguagem no trabalho, e a API que torna isso possível só chega aos usuários com a v0.12. Exigi-la antes
  prenderia a versão a algo que ela mesma precisa permitir.
- **O que continua valendo:** o critério de aceitação da v0.12 não muda: um programa em C e outro em Lazarus executam uma regra e tratam seus erros. A loja em Python do ERP Lab é uma
  demonstração, e não conta como aplicação real.

## D69 — Últimas mudanças da linguagem antes de congelar

- **Quem decidiu:** Mantenedor, em 31 de dezembro de 2026, sobre a proposta da Coordenação técnica: a identidade dos módulos na D70, e as outras três nas D73, D74 e D75.
- **O que a aprovação não inclui:** a v0.13, que exige revisão da candidata, e o congelamento e a v1.0, que exigem aprovação própria.
- **O que propõe:** `parar` e `continuar` em laços; os mesmos tipos quando dois módulos importam um arquivo; erro ao remover itens da lista que está sendo percorrida;
  `escopo` deixa de ser reservada. E lançar uma v0.13 com isso, para a primeira aplicação real usar antes da 1.0.
- **Por quê:** depois da 1.0, o que quebra programas não pode mais mudar. Detalhes, medições e etapas em [Plano da v1.0](V1_0.md).

## D70 — Módulos: uma identidade por arquivo

- **Quem decidiu:** Mantenedor, em 31 de dezembro de 2026. Revê a D63, da qual só o item "O que não mudou" deixa de valer.
- **Situação:** em vigor, na v0.13. Conferida por `testes/modulos.sh` e pelos casos `modulo_unico`.
- **Isolamento:** um nome simples vale só no arquivo que o declara; `apelido.nome`, só no arquivo que faz o `importar`. As embutidas valem em todos.
- **`privado`** vale para funções, tipos, interfaces e métodos. Um método privado não cumpre interface. Se o tipo do valor não é conhecido antes, a
  recusa é um erro capturável na execução.
- **Apelidos:** repetir um no mesmo arquivo é erro. O apelido é um nome local: não faz parte da identidade nem aparece como nome do tipo.
- **`em`** só aceita um tipo do próprio arquivo.
- **Identidade:** em um programa carregado, um módulo é identificado pelo caminho real do arquivo, sem `.`, `..` nem atalhos, conferido no momento em que ele
  é aberto. O mesmo caminho real é o mesmo módulo, lido uma vez, com os mesmos tipos e funções para todos. Caminhos reais diferentes são módulos
  diferentes, mesmo com conteúdo igual ou ligados ao mesmo arquivo físico.
- **Alcance:** cada instância tem um só programa e o próprio registro de módulos, descartado com ela. Nada é compartilhado entre instâncias nem guardado no
  processo. Um módulo contém só declarações, e não tem estado.
- **Pasta-base:** as importações de um módulo partem da pasta do caminho real dele. As do programa principal partem da pasta pela qual ele foi chamado, que é
  a autorizada.
- **Código em texto:** o programa principal carregado de um texto tem identidade própria, diferente da de qualquer arquivo. A parte de pasta do nome dado a
  ele é a pasta-base; sem ela, vale a pasta atual do processo. Módulos fornecidos em texto não existem, e não são necessários para a v1.0.
- **Autorização:** quando há restrição, cada módulo precisa estar em uma pasta autorizada (D65). A autorização, a identidade e a leitura usam o mesmo arquivo
  aberto (D72).
- **Funções:** duas são iguais quando vêm da mesma declaração **e** têm o mesmo ambiente de captura, que é o próprio conjunto de variáveis em volta, e não os
  valores que elas têm. Por isso:
  - a mesma função por dois apelidos é igual, porque a declaração passa a ser uma só;
  - duas funções de corpo idêntico, em declarações diferentes, são diferentes;
  - `soma(1) == soma(1)` é `falso`: cada chamada cria um ambiente, mesmo com valores iguais;
  - uma função continua igual à própria cópia depois que uma variável capturada muda, porque as duas veem a mesma variável;
  - uma função anônima que não captura nada não tem ambiente próprio, e é igual a outra criada pela mesma declaração.

  O operador não muda. Tipos seguem uma regra mais simples: só a declaração conta.
- **Representação:** `imprimir` mostra só o nome do tipo. Um diagnóstico acrescenta o caminho relativo à pasta-base do programa quando ele tem outro tipo com
  o mesmo nome. Se não houver caminho relativo, mostra o final que distingue os arquivos. O resultado não depende da ordem das importações.
- **Ciclos** são erro.
- **Compatibilidade:** valores passam entre módulos que importam o mesmo arquivo, e `==` entre eles compara o conteúdo. A saída deixa de mostrar apelidos. Um
  módulo aberto por atalho passa a importar a partir da pasta real.
- **Alternativas recusadas:** uma cópia por importação, que gera tipos incompatíveis e leituras que crescem sem controle com os níveis; identidade pelo número
  do arquivo no sistema, que não define uma pasta-base; tabela de nomes consultada na execução, que custaria uma busca por chamada.

## D71 — API em C na v1.0: caminhos, nome simples e `enlace_endereco`

- **Quem decidiu:** Mantenedor, em 31 de dezembro de 2026. Completa a D66. Em vigor, na v0.13, e conferida por `testes/api.sh`
  e `testes/integracao.sh`.
- **Caminhos:** `enlace_chamar` e `enlace_novo_tipo` aceitam `apelido.nome` e `apelido.apelido.nome`, em qualquer profundidade. Cada apelido é procurado no
  arquivo em que foi escrito, e por isso não há ambiguidade. O que é `privado` em um módulo é recusado.
- **`enlace_nome` muda:** devolve o nome simples, `Produto`, e não mais `p.Produto`. **Quem usava esse texto para devolver o valor ao Enlace, com
  `enlace_novo_tipo`, passa a usar `enlace_endereco`.** `enlace_texto` mostra o mesmo que `imprimir`.
- **Função nova:**

  ```c
  int enlace_endereco(EnlaceValor *valor, const char **endereco);
  ```

  Põe em `*endereco` um caminho que `enlace_novo_tipo` aceita na mesma instância, como `vendas.p.Produto`. O texto é da biblioteca e vale até o valor ser
  solto. Em qualquer outro resultado, `*endereco` recebe `NULL`; nunca um texto vazio.

  | Resultado | Quando |
  |---|---|
  | `ENLACE_OK` | Há endereço |
  | `ENLACE_SEM_ENDERECO` (novo) | O valor não é de um `tipo` declarado: número, texto, lista, `Algo`, `Ok`, função... |
  | `ENLACE_PRIVADO` (novo) | O `tipo` é `privado` em um módulo, e de fora não pode ser criado |
  | `ENLACE_SEM_MEMORIA` (novo) | Faltou memória. A instância terminou, como em toda falta de memória |
  | `ENLACE_LIMITE` | Passou do limite de memória dado por quem usa. A instância terminou |
  | `ENLACE_ENCERRADA` | A instância já tinha terminado antes |
  | `ENLACE_USO` | `valor` ou `endereco` é `NULL` |

  Os três códigos novos vêm depois dos atuais, que não mudam de número, e só esta função os devolve.
- **Que caminho, se houver mais de um:** o que passa por menos apelidos. Entre os de mesma quantidade, o primeiro na ordem dos bytes do texto em UTF-8. A ordem
  das importações no arquivo não influi, nem o idioma do sistema.
- **O endereço não é para guardar:** depende dos apelidos do programa, e vale para o programa carregado. Em um banco de dados, grave o que o sistema precisa, não o endereço.
- **Compatibilidade na série 1.x:** assinaturas e valores numéricos não mudam, e só há acréscimos: quem usa deve aceitar códigos que não conhece. O formato de
  `enlace_nome`, `enlace_texto` e `enlace_endereco` é estável; o texto de `enlace_erro`, não. O que for desaconselhado continua funcionando até a 2.0.
- **Alternativa recusada:** devolver o texto direto, com `""` quando não houver. Quem usa não saberia se o valor não tem endereço, se o tipo é privado ou se
  faltou memória.

## D72 — Abertura segura de arquivos

- **Quem decidiu:** Mantenedor, em 31 de dezembro de 2026. Revê a D65, da qual só o item "O que não garante" muda.
- **Situação:** em vigor, na v0.13. Comprovada em Windows, Linux e macOS por `testes/trocas.sh`, que falha com a v0.12.0.
- **Problema:** o caminho era conferido, e o arquivo, aberto depois pelo nome. Outro processo que trocasse uma pasta por um atalho nesse intervalo fazia o programa
  ler e criar arquivos fora das pastas autorizadas. Demonstrado no Linux e no Windows.
- **Regra:** a autorização, a identidade e a leitura ou gravação usam o mesmo arquivo aberto. Nada é criado nem apagado antes da conferência.
- **Pasta autorizada:** é a que existia quando o programa começou, reconhecida pela identidade que o sistema dá a ela, e não só pelo nome. Se ela sair do lugar,
  ou outra tomar o nome dela, o acesso é recusado. Um arquivo que já estava aberto continua sendo o mesmo.
- **O que não garante:**
  - ligações físicas não são detectadas;
  - uma pasta autorizada que seja **apagada e criada de novo** no mesmo lugar pode receber do sistema a mesma identidade, e aí é aceita;
  - uma pasta **de dentro** da autorizada que seja movida para fora no instante da abertura continua sendo a que foi autorizada, e o arquivo dela pode ser gravado;
  - no Windows, se outro processo puser um atalho para um servidor nesse instante, o servidor pode ser contatado antes da recusa.
- **Custo:** só com restrição. No Windows, abrir, ler e fechar um arquivo pequeno passou de 0,06 para 0,14 milésimo de segundo. Sem as opções, nada muda.
- **Alternativas recusadas:** conferir o caminho outra vez depois de abrir pelo nome, porque na gravação o arquivo de fora já teria sido criado; impedir que outros
  mexam nas pastas durante todo o programa, porque atrapalharia quem usa o computador, e nem todo sistema permite.

## D73 — `parar` e `continuar` nos laços

- **Quem decidiu:** Mantenedor, em 31 de dezembro de 2026, sobre a proposta da D69. Em vigor, na v0.13.
- **Regra:** `parar` encerra o `enquanto` ou `para cada` mais próximo; `continuar` passa à próxima volta dele. Fora de um laço da própria função, são erro
  antes de executar (`E4038`): uma função, com nome ou anônima, não alcança o laço de quem a chama, e uma tarefa, o de quem a criou.
- **Palavras contextuais** (D57): só têm função sozinhas na linha, ou sozinhas depois de `:`. Uma linha só com o nome de uma variável já não fazia nada.
- **Término da função:** `enquanto verdadeiro` só dispensa o `retornar` no fim se nenhum `parar` dele puder ser alcançado. A conta diferencia "segue para a próxima
  instrução" de "sai do laço", e ignora o que vem depois de um `retornar`.
- **Como funciona:** cada instrução devolve como terminou, e os blocos no caminho soltam o que é deles. Não usa o salto de `retornar` e dos erros.
- **Alternativas recusadas:** palavras reservadas, que quebrariam nomes em uso; sair de vários laços com um rótulo, que uma função com `retornar` já resolve.

## D74 — Remover ou reordenar itens da lista percorrida é erro

- **Quem decidiu:** Mantenedor, em 31 de dezembro de 2026, sobre a proposta da D69, com a exigência de detectar a mudança estrutural, e não o tamanho. `ordenar` e
  `inverter`, que ele pediu para definir, foram decididos pela Coordenação técnica. Em vigor, na v0.13.
- **Problema:** `para cada` percorre posições. Se os itens saem do lugar, ele pula uns e repete outros, em silêncio.
- **Regra:** se um item sair da lista ou mudar de posição durante uma volta, a volta termina em erro, que `tentar` captura. Vale para `remover`, `ordenar` e `inverter`,
  em qualquer função ou tarefa, e também na última volta.
- **Permitido:** acrescentar no fim e trocar um item, que não mudam a posição de nenhum; mexer em uma cópia; e mudar a lista na volta que sai do laço, com `parar`,
  `retornar`, `?` ou um erro. Um `remover` recusado, com posição inválida, não muda nada.
- **`ordenar` e `inverter`** contam sempre, mesmo se a lista já estava em ordem: o erro não pode depender dos dados.
- **Como funciona:** cada lista conta as mudanças de posição, e o laço compara o contador no fim de cada volta. Tirar um item e pôr outro no lugar deixa o tamanho igual,
  e a comparação de tamanhos não veria. O contador é da lista, e não da variável: vale por qualquer nome que aponte para ela.
- **Uma função embutida nova** que tire itens ou os mude de posição precisa aumentar o contador (`RcList.mudancas`).
- **Alternativas recusadas:** erro no próprio `remover`, que impediria remover e sair do laço; percorrer uma cópia escondida, que custaria memória em todo laço.

## D75 — `escopo` deixa de ser palavra reservada

- **Quem decidiu:** Mantenedor, em 31 de dezembro de 2026, sobre a proposta da D69. Em vigor, na v0.13.
- **Motivo:** a palavra só era aceita em `tipo escopo Nome(...)`, sem efeito nenhum, e impedia o uso do nome. Depois da 1.0, retirá-la quebraria programas.
- **Regra:** é um nome como qualquer outro, em toda posição que aceita um. `tipo escopo(...)` declara um tipo chamado `escopo`, e `tipo escopo Nome(...)` é o erro `E2017`,
  que diz o que escrever.

## D76 — `argumentos()` e `ler_linha()`

- **Quem decidiu:** Mantenedor aprovou as duas funções em 31 de dezembro de 2026; os detalhes são da Coordenação técnica. Em vigor, na v0.13.
- **Depois do arquivo, tudo é do programa**, como em Python e Node, mesmo o que tem nome de opção do Enlace. Recusar `--tempo` ali impediria um programa de ter a própria
  opção `--tempo`. O preço: `enlace p.enlace --restrito` roda sem restrição, e a referência avisa.
- **`ler_linha()` dá `Opcional<texto>`:** o fim da entrada é esperado em qualquer programa que lê linhas, e não é um erro. Depois do primeiro `Nada`, é sempre `Nada`.
- **Uma linha fora de UTF-8, ou com o caractere zero, é um erro que `tentar` captura**, em vez de virar um texto estragado. A leitura segue na próxima linha. Um argumento fora de
  UTF-8, possível só no Linux e no macOS, chega como veio, porque pode ser o nome de um arquivo.
- **No Windows**, os argumentos e o console são lidos em UTF-16 e convertidos: pela página de código, letras se perdem. A libc do MinGW não expande mais `*`, que antes
  também desligava essa conversão; `--formatar *.enlace` continua funcionando, por conta própria. A entrada redirecionada é lida byte a byte, igual em todo sistema.
- **Na biblioteca não há entrada nem argumentos:** a do processo é do sistema que usa a regra.
- **`--restrito` não impede a leitura:** ele trata de arquivos, e a entrada é escolhida por quem executa.
- **Limite conhecido:** `--tempo` só interrompe depois que a linha chega. Interromper a espera exigiria outra forma de ler em cada sistema, e o risco é só o de um programa parado.
- **Teste:** `testes/entrada.py` digita em um console do Windows e em um pseudoterminal do Linux e do macOS.

## D77 — Sugestão para enganos de digitação, e módulo sem `principal`

- **Quem decidiu:** Mantenedor aprovou os dois em 31 de dezembro de 2026; os detalhes são da Coordenação técnica. Em vigor, na v0.13.
- **Quando sugerir:** letras a mais, a menos, trocadas ou invertidas: nenhuma em nomes de até 3 letras, uma até 7, duas a partir de 8. Acento e maiúsculas não contam. Uma sugestão
  errada atrapalha mais que nenhuma, e por isso os limites são baixos.
- **Números contam como diferença grande:** `valor1` e `valor2`, ou `log` e `log10`, são nomes diferentes de propósito.
- **Entre vários**, vale o mais parecido; no empate, o mais próximo: bloco, função, arquivo, embutidas. O que não pode ser usado ali, como o `privado` de um módulo, nunca é sugerido.
- **Palavras da linguagem:** só quando o erro de escrita já existe, no começo da linha. O programa certo nunca é recusado nem avisado.
- **Os códigos dos erros não mudam**; a sugestão é parte da mensagem. O `E2018` é novo: apelido que não existe em `apelido.Tipo`, que antes dizia "esperado ')'".
- **Módulo sem `principal`:** a mensagem do `E6005` diz que é um módulo, aponta uma função quase chamada `principal`, ou mostra como começar um arquivo vazio. Só a extensão procura
  o programa que importa o módulo: o interpretador teria de ler arquivos que ninguém pediu.
- **Teste:** `testes/sugestoes.py` erra uma letra em cada nome e confere a sugestão, e confere que nomes reais diferentes quase nunca recebem uma.

## D78 — O que entra na v0.13, e o ERP Lab sem contornos

- **Quem decidiu:** Coordenação técnica. A publicação depende da aprovação do mantenedor.
- **Conteúdo:** as decisões D70 a D77, sem mais nada. Especificação, tutorial e congelamento ficam para depois do uso real.
- **Extensão 0.5.0**, e não 0.4.2: ela ganhou um recurso, a escolha do programa ao executar um módulo.
- **O ERP Lab usa os recursos**, em vez de só testá-los: um balcão atende pelo teclado, os laços usam `parar` e `continuar`, e os módulos trocam tipos sem intermediário.
- **Exemplo da página inicial:** passa a ser um programa que lê o teclado. `testes/paginas.py` o executa. O exemplo em Python continua no guia de integração, conferido por
  `testes/integracao.sh`.

## D79 — Uma página para o que mudou na linguagem

- **Quem decidiu:** o mantenedor pediu a seção; a forma é da coordenação técnica.
- **Motivo:** as mudanças estavam nas notas de cada versão, no GitHub, e no histórico, misturadas a assuntos internos. Quem atualizava não tinha um lugar único para consultar.
- **Forma:** `MUDANCAS.md` gera `docs/mudancas/`. Uma seção por versão, a mais nova primeiro, com o que exige ajuste antes do que é novo. Os exemplos são executados pela versão atual.
- **Fica de fora** o que não muda um programa: velocidade, extensão e correções internas, que continuam nas notas e no histórico.
- **Garantia:** `testes/paginas.py` reprova uma versão sem a sua seção.

## Em aberto

- **Paralelismo:** trava global ou instâncias isoladas. Depende de medições, depois da v0.8.
- **Comentários de documentação:** que forma teriam, para aparecer nos editores.

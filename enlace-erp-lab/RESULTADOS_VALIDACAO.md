# Resultados da validação da v0.7

**Parecer: APROVADO COM RESSALVAS.** O código validado pode ser publicado como v0.7, desde que as notas da versão tragam as
ressalvas da [seção G](#g-parecer-de-liberação).

- **A favor:** nenhum teste reprovado em oito ambientes, com 80 repetições em sete deles, e nenhuma falha nos detectores
  de erro de memória. Os 54 defeitos marcados como corrigidos têm teste de regressão.
- **As ressalvas:** 20 defeitos conhecidos continuam abertos, sete deles de nível alto. Estão planejados para outras
  versões e pesam no uso em sistemas reais.
- **O que o parecer não diz:** que a linguagem não tem outros defeitos. Esta validação encontrou 13 que a suíte do projeto
  não mostrava, um deles alto.

Validação feita em 27 de dezembro de 2026. O parecer vale só para o `enlace.c` indicado abaixo: qualquer mudança nele pede
nova execução.

**Verificado depois do parecer, com o mesmo `enlace.c`:**

- **Troca de pilha própria com o UBSan:** 613 aprovados no Linux x64, com 3 repetições e nenhuma ocorrência
  ([execução 52165313614](https://github.com/assisdantas/enlace/actions/runs/52165313614)). Com o AddressSanitizer, ela
  continua sem verificação.
- **Pacotes para baixar:** montados na [execução 52165346581](https://github.com/assisdantas/enlace/actions/runs/52165346581).
  Os de Windows x64 e Linux x64 foram extraídos e passaram nas duas suítes, uma vez. Os de macOS e Linux ARM64 não foram
  extraídos; o interpretador que levam passou na suíte do projeto antes de ser empacotado.
- **Pacotes do lançamento:** montados pela etiqueta `v0.7.0` na
  [execução 52325464568](https://github.com/assisdantas/enlace/actions/runs/52325464568), depois de a suíte do projeto passar
  nos oito ambientes. Os cinco foram extraídos e trazem o programa do sistema certo. Os de Windows x64 e Linux x64 passaram
  nas duas suítes; os de macOS e Linux ARM64 não foram executados depois de empacotados.
- **Medida de memória no Linux:** `memoria_recusas` reprovou uma vez no pacote do Linux. A causa era o executor de testes, que
  somava a memória do Python à do programa, o que também podia esconder um vazamento pequeno. Com a medida corrigida, a
  memória ficou em 5,0 MB de 300 a 4.800 voltas, e a suíte passou no pacote. Os números de memória do
  Linux anteriores a esta correção não servem para comparação. O teste de tarefas, medido do mesmo jeito,
  ficou em cerca de 8 MB de 300 a 19.200 voltas. Sob o AddressSanitizer, a memória cresce cerca de 200 bytes por tarefa
  criada, registro do próprio detector: sem ele, o mesmo programa não cresce. Só nesse ambiente, há uma folga de 3 MB.

## A. Identificação

| Item | Valor |
|---|---|
| Interpretador validado | `enlace.c` do commit `ac43711` |
| Commit executado nas plataformas | `9f731fe`, com o mesmo `enlace.c` |
| Versão | `Enlace 0.7.0` |
| Compilação | `-std=c11 -Wall -Wextra -Werror -O2`, sem avisos |
| Execução nas plataformas | [52162398326](https://github.com/assisdantas/enlace/actions/runs/52162398326), pelo fluxo `.github/workflows/erp-lab.yml` |

| Ambiente | Sistema | Compilador |
|---|---|---|
| linux-x64 | Ubuntu 26.04, x86_64 | GCC 15.2.0 |
| linux-arm64 | Ubuntu 24.04, aarch64 | GCC 13.3.0 |
| linux-clang | Ubuntu 26.04, x86_64 | Clang 21.1.8 |
| linux-pthread | Ubuntu 26.04, x86_64 | GCC 15.2.0, tarefas com threads |
| linux-sanitizadores | Ubuntu 26.04, x86_64 | GCC 15.2.0, AddressSanitizer e UBSan, tarefas com threads |
| macos-x64 | macOS 15.8.3, Intel | Apple Clang 17.0.0 |
| macos-arm64 | macOS 26.7.3, Apple Silicon | Apple Clang 21.0.0 |
| windows-x64 | Windows Server 2025 | GCC 15.2.0, MinGW-w64 |
| Máquina local | Windows 11 x64, Intel i7-13650HX | GCC 15.2.0, MSYS2 |

## B. Aplicação

O ERP foi escrito inteiramente em Enlace, sem mudar o interpretador. Os módulos são `clientes`, `produtos` (com estoque),
`pedidos`, `financeiro`, `relatorios`, `persistencia` e `sistema`, que os reúne, mais textos, datas e índice em `comum/`.

| Critério de aceitação | Resultado | Evidência |
|---|---|---|
| Cadastrar e consultar clientes e produtos | Atendido | Testes `clientes_*` e `produtos_*` |
| Movimentar o estoque | Atendido | Entradas, saídas e ajustes; saldo conferido com os movimentos |
| Pedidos com vários itens e totais corretos | Atendido | Totais calculados à parte, inclusive com desconto e nos limites do inteiro |
| Finalizar sem duplicar operações | Atendido | A segunda finalização é recusada, e o estoque não muda |
| Contas, pagamentos parciais e integrais, inadimplência | Atendido | Pagamento acima do saldo é recusado; o vencimento usa a data informada |
| Relatórios coerentes | Atendido | Dez relatórios; os totais batem entre si |
| Gravar e recuperar | Atendido | O sistema lido é igual ao gravado; arquivos danificados são recusados |
| Erros de negócio sem derrubar o programa | Atendido | Toda operação devolve `Resultado`; se falha, nada muda |
| Tarefas previsíveis | Atendido | Cenário com pedidos em lotes e tarefas que se revezam |
| Módulos sem interferência | Atendido depois da correção do P11 | Seção D |

Na demonstração, por exemplo, o faturamento esperado é a soma 390,00 + 577,80 + 105,13 = R$ 1.072,93. Desse valor foram
recebidos R$ 595,13 e faltam R$ 477,80. O programa mostra os mesmos números.

**Qualidade dos testes.** Doze erros de regra foram introduzidos de propósito em cópias do ERP. Os testes pegaram 11; o
que escapou levou ao reforço de um teste, que passou a pegá-lo.

**Exceção.** Nos quatro testes de cenário completo, a saída esperada foi gravada depois da execução, e só os valores
principais foram conferidos à mão. Eles protegem contra mudanças, mas são evidência mais fraca que os demais.

## C. Cobertura da linguagem

| Categoria | Testes |
|---|---|
| Léxico | 41 |
| Tipos | 82 |
| Funções | 28 |
| Coleções | 34 |
| `Resultado`, `Opcional` e `combinar` | 27 |
| Exceções | 24 |
| Módulos | 30 |
| Funções embutidas (as 31) | 63 |
| Números e limites | 28 |
| Memória | 28 |
| **Linguagem** | **385** |
| Recursos combinados | 61 |
| Programas inválidos | 45 |
| Regressão dos 54 defeitos corrigidos | 68 |
| Integração do ERP | 66 |
| **Total** | **625** |

Fora da conta, há 20 programas de desempenho e 10.000 programas estragados ao acaso.

**Recursos que a v0.7 não tem**, e que por isso não foram testados: decimal exato, conversão de texto em número,
formatação de números, datas, mapas, leitura do teclado, saída de laço, espera e cancelamento de tarefas, permissões e uso
dentro de outros programas. A referência da linguagem declara a maior parte deles.

**Não verificado:**

- Troca de pilha própria, o mecanismo padrão das tarefas no Linux e no macOS, com qualquer dos detectores. Os dois rodaram
  no Linux com a alternativa de threads, e o UBSan, também no Windows, que usa as fibras do sistema. A troca própria passou
  pelas 80 repetições, em cinco ambientes.
- Vazamentos pelo detector próprio, desligado por causa dos ciclos conhecidos (M14). Em seu lugar, a memória foi medida
  com N e com 8N repetições.
- Programas estragados ao acaso fora do Windows, e com AddressSanitizer.
- Desempenho fora da máquina local.
- Saída direta em uma janela de terminal: os testes sempre leem a saída redirecionada.
- Os pacotes prontos para baixar. A suíte rodou com o interpretador compilado em cada ambiente.
- Windows em ARM64, sistemas de 32 bits e versões mais antigas dos sistemas.
- Queda de energia ou interrupção forçada durante uma gravação.
- Disco cheio no macOS e no Windows, e dispositivo sem tamanho definido no Windows: são os testes ignorados.

## D. Qualidade

| Ambiente | Repetições | Aprovados | Reprovados | Ignorados | Limitações conhecidas |
|---|---|---|---|---|---|
| linux-x64 | 80 | 613 | 0 | 0 | 12 |
| linux-arm64 | 80 | 613 | 0 | 0 | 12 |
| linux-clang | 80 | 613 | 0 | 0 | 12 |
| linux-pthread | 80 | 613 | 0 | 0 | 12 |
| linux-sanitizadores | 3 | 613 | 0 | 0 | 12 |
| macos-x64 | 80 | 612 | 0 | 1 | 12 |
| macos-arm64 | 80 | 612 | 0 | 1 | 12 |
| windows-x64 | 80 | 611 | 0 | 2 | 12 |

São 351.555 execuções. Um teste de limitação registra um defeito conhecido e não conta como aprovado.

A suíte do projeto, com os exemplos oficiais, também passou nos
[oito ambientes](https://github.com/assisdantas/enlace/actions/runs/52159847118), com o mesmo `enlace.c`. **Nenhuma
regressão foi encontrada.**

### Defeitos encontrados

| Aqui | Auditoria | Nível | Defeito | Situação |
|---|---|---|---|---|
| P11 | L10 | **ALTO** | O apelido de uma importação valia em outros arquivos e podia chamar a função errada, sem aviso | Corrigido |
| P1 | B10 | MÉDIO | Argumento errado em função embutida encerrava o programa dentro de `tentar` | Corrigido |
| P2 | T15 | MÉDIO | A mensagem não mostrava a diferença entre tipos com parâmetro | Corrigido |
| P8 | T16 | MÉDIO | `+` juntava número e texto sem avisar | Corrigido |
| P9 | T17 | MÉDIO | `?` não conferia o tipo do erro | Corrigido |
| P12 | B12 | MÉDIO | Tarefas criadas em um laço recebiam todas o último valor | Corrigido |
| P3 | N14 | MÉDIO | `raiz(-1)`, `log(0)` e potências enormes devolvem `nan` ou `inf`, sem erro | Planejado |
| P4 | T18 | BAIXO | `para cada` sobre um texto só é recusado ao executar | Planejado |
| P5 | L11 | BAIXO | `caso` não aceita número negativo | Planejado |
| P6 | L12 | BAIXO | Arquivo de código fora de UTF-8 é aceito | Planejado |
| P7 | M17 | BAIXO | Comparar ou imprimir uma estrutura com centenas de milhares de níveis encerra o programa | Planejado |
| P10 | N13 | BAIXO | Comparar `inteiro` com `decimal` perde exatidão acima de 2^53 | Planejado |
| P13 | L13 | BAIXO | Variável com o nome de um `tipo` não o esconde quando é chamada | Planejado |

As correções foram feitas pelo projeto e conferidas aqui com variações. Os programas mínimos estão citados no
[plano](PLANO.md). Na [auditoria](../projeto/AUDITORIA.md), são 74 defeitos: 54 corrigidos e 20 planejados.

### Falhas durante a validação

Nenhuma destas veio do interpretador:

| Falha | Causa | Solução |
|---|---|---|
| Dois testes de memória do ERP reprovaram na passagem local de 80 repetições | O executor copiava o programa para outra pasta e perdia os módulos | Executor corrigido, com um caso no autoteste; os dois foram repetidos 80 vezes |
| `negativos/byte_nulo` reprovou no Windows do GitHub | A mensagem saía certa, mas com o caminho escrito com `\` | O executor passou a usar `/` |
| Autoteste reprovou com o AddressSanitizer | Ele segura a memória já liberada, o que parecia vazamento | Essa retenção foi desligada só nos testes de memória, o que reduz ali a chance de ver uso de memória liberada |
| `cenario_grande_volume` passou de 30 s com o AddressSanitizer | O detector deixa a execução mais lenta | Limite de 240 s para esse teste, em todos os ambientes |
| Uma [segunda execução](https://github.com/assisdantas/enlace/actions/runs/52162389907) do mesmo commit aparece como falha | Não houve máquina macOS ARM disponível; os outros sete ambientes passaram | A execução usada neste documento cobriu o macOS ARM |

## E. Memória e desempenho

| Verificação | Resultado |
|---|---|
| AddressSanitizer e UBSan, Linux, 3 repetições | Nenhuma ocorrência |
| UBSan, Windows, tarefas com as fibras do sistema, 3 repetições | Nenhuma ocorrência |
| Compilação de depuração (`-O0 -g`), Windows, 3 repetições | Mesmo resultado da otimizada |
| Tarefas e exceções à parte, Windows, 200 repetições | Nenhuma falha |
| 10.000 programas estragados, Windows, com UBSan | 9.391 recusados com mensagem, 599 executados, nenhuma queda. Dez não terminaram, porque a alteração criou uma repetição sem fim no próprio programa |
| Memória com N e 8N repetições | Estável, menos nos casos dos defeitos M14 e M15 |

- **Velocidade:** 1 milhão de chamadas de função em cerca de 1,1 s. Um programa mínimo abre em 8 ms.
- **ERP com 10.000 clientes:** cadastrar, buscar, gravar e ler leva 3,7 s e usa 50 MB. Com 100.000, 48 s e 397 MB.
- **Em relação à versão auditada:** tempos equivalentes, com bem menos memória em recursão, exceções e `Resultado`.

As medidas completas estão em [DESEMPENHO.md](DESEMPENHO.md).

## F. Compatibilidade

- **Sistemas:** os mesmos programas e resultados esperados valem para Linux, macOS e Windows, sem exceção por plataforma
  além dos testes ignorados.
- **Compiladores:** GCC 13 e 15, Clang 21 e Apple Clang 17 e 21 compilam sem avisos e dão o mesmo resultado.
- **Diferença de sistema observada:** no Windows, `agora_ms()` avança em saltos de até 16 ms.

## G. Parecer de liberação

| Critério | Situação | Evidência |
|---|---|---|
| Regressão de todos os defeitos corrigidos | Atendido | 54 de 54 com teste; 2 dos 68 testes dependem do sistema |
| Nenhuma regressão nos exemplos oficiais | Atendido | Suíte do projeto nos oito ambientes |
| Nenhum defeito crítico ou alto novo | Atendido depois de correção | O P11, alto, foi corrigido, e a suíte inteira foi repetida. Nenhum outro crítico ou alto apareceu |
| 80 repetições nos ambientes definidos | Atendido | Sete ambientes; nos sanitizadores, 3 repetições |
| Execução sob sanitizadores | Atendido com limite | A troca de pilha própria, usada no Linux e no macOS, não passou por nenhum detector |
| Segundo compilador | Atendido | Clang e Apple Clang |
| Testes negativos controlados | Atendido | 45 programas e 10.000 estragados ao acaso, sem queda |
| Resultados iguais entre plataformas | Atendido | Seção D |
| Nenhum recurso futuro apresentado como disponível | Atendido com ressalva | A linguagem aceita `decimal(10, 2)` e `inteiro32` sem aplicar precisão nem limite. A referência avisa; o interpretador, não |

**Por que não "aprovado":** há sete defeitos altos abertos. São conhecidos e planejados, mas quem usar a v0.7 precisa saber
deles antes.

**Por que não "reprovado":** nenhum deles é regressão nem contraria uma promessa da versão, que se apresenta como protótipo
não recomendado para produção.

### Ressalvas para as notas da versão

1. **Dinheiro:** `decimal` é ponto flutuante, e a precisão declarada é ignorada. Use centavos em `inteiro`. `inteiro32`
   aceita valores de 64 bits (N6, N12).
2. **Segurança:** não há permissões nem limites. Um programa acessa todos os arquivos de quem o executa; não rode código de
   terceiros sem ler (B6).
3. **Tarefas:** um erro não capturado em uma tarefa encerra o programa inteiro. Não há como esperar, cancelar ou receber o
   resultado de uma tarefa (B4, B5).
4. **Memória em programas de longa duração:** valores que se referem em círculo não são liberados. Um erro no meio de uma
   expressão retém os valores já calculados, de 50 a 320 bytes por vez nos casos medidos (M14, M15). Falta de memória
   encerra o programa (M16).
5. **Tipos:** genéricos criados pelo usuário e argumentos de uma `Funcao` não são conferidos antes de executar (T9, T14).
6. **Saída redirecionada:** pode se perder se o programa for interrompido (B9).
7. **Matemática:** `raiz(-1)`, `log(0)` e potências enormes devolvem `nan` ou `inf`, sem erro (N14).
8. **Uso dentro de outros programas:** ainda não é possível (B7).

As ressalvas 3 (o encerramento do programa), 4 (o M15), 6 e 7 não estão hoje na seção de limitações da referência da
linguagem. Vale incluí-las.

### Condições

- Publicar o `enlace.c` validado. Se ele mudar, repetir as duas suítes nos oito ambientes.
- Conferir os pacotes prontos para baixar em cada sistema: eles não fizeram parte desta validação.

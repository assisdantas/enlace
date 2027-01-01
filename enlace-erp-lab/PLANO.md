# Enlace ERP Lab: diagnóstico e plano

**Situação:** aprovado em 27 de dezembro de 2026, com os três pontos da seção 8.3 aceitos como propostos. As nove etapas estão
concluídas. O parecer está em [RESULTADOS_VALIDACAO.md](RESULTADOS_VALIDACAO.md), e o andamento, na seção 9.

O ERP Lab é uma aplicação empresarial escrita em Enlace e uma suíte independente que valida a linguagem. Juntos, eles
devem mostrar, com evidências, se a v0.7 está pronta para ser publicada.

| O que foi avaliado | Valor |
|---|---|
| Commit em validação | `ac43711`, com P1, P2, P8, P9, P11 e P12 corrigidos. O diagnóstico partiu de `6eb84cf` |
| Versão | `Enlace 0.7.0` |
| Compilador | GCC 15.2.0 (MSYS2, MinGW-w64), `-std=c11 -Wall -Wextra -Werror -O2` |
| Sistema | Windows 11 x64, Intel i7-13650HX, 32 GB |
| Data | 27 de dezembro de 2026 |

## Resumo

- A v0.7 passa em toda a suíte atual, também com 80 repetições. Nenhuma sonda desta fase derrubou o interpretador.
- O ERP é viável em Enlace puro. Um esboço com clientes, pedidos e módulos já funciona.
- **A estrutura sugerida precisa mudar em um ponto:** um `modelos.enlace` importado por vários módulos não funciona,
  porque cada importação cria tipos diferentes (até a v0.12). A seção 5 propõe outra divisão, já testada.
- O diagnóstico teve sete achados, nenhum crítico ou alto; os dois de nível médio foram corrigidos (seção 1.3). A
  construção da suíte e do ERP trouxe mais seis, um deles alto, o P11. O P11 e os três médios foram corrigidos (seção 9.2).
- Nesta máquina só deu para validar Windows com GCC. Linux, macOS, Clang e AddressSanitizer foram validados na integração
  contínua do projeto.

## 1. Diagnóstico do estado atual

### 1.1 O que foi executado

Em `6eb84cf`:

| Verificação | Resultado |
|---|---|
| Compilação com `-Werror` | Sem avisos |
| `testes/rodar.sh` | 50 de 50 programas |
| `testes/rodar.sh -n 80` | 50 de 50, em 4.000 execuções e 1min27s |
| `testes/comando.sh` | 14 de 14. Os 3 testes exclusivos do Linux não rodam aqui |
| `testes/paginas.py --conferir` | 36 exemplos, 33 palavras e 31 funções conferidas |
| Suíte em compilação de depuração (`-O0`) | 50 de 50 |
| Suíte com detector de comportamento indefinido (`-O1`), 3 repetições | 50 de 50 |
| 2.000 programas malformados, com o mesmo detector | Nenhuma queda: 1.905 recusados com mensagem, 94 executados, 1 em laço infinito |

O laço infinito é correto: a mutação trocou um limite do próprio programa, que passou a esperar para sempre.

O detector usado foi `-fsanitize=undefined -fsanitize-undefined-trap-on-error`, que interrompe o programa e não
precisa de biblioteca. Ele cobre a troca de tarefas do Windows, mas **não** detecta uso de memória já liberada. Isso
exige o AddressSanitizer, que não existe no MinGW instalado.

Repetido em `df02f35`: a suíte tem agora 52 programas e passou inteira, com 80 repetições e com o detector. Também
passaram os testes da linha de comando, as páginas e outras 2.000 mutações.

### 1.2 O que a suíte atual cobre e o que falta

A suíte tem 15 exemplos e 35 casos. Protege bem os defeitos já corrigidos, mas quase sempre com um recurso por
programa. Falta:

- aplicação com vários módulos e estado compartilhado;
- cobertura individual das 31 funções embutidas, com limites e argumentos errados;
- medição de memória e de tempo, que hoje não é feita por nenhum teste;
- combinações entre tarefas, closures, `Resultado` e exceções.

### 1.3 Achados desta fase

O interpretador não é alterado por este projeto. P1 e P2 foram corrigidos pelo núcleo em `df02f35` e conferidos aqui com os
programas mínimos e com variações. P3 a P7 continuam como estão e contam como limitações conhecidas.

| ID | Nível | Achado | Programa mínimo |
|---|---|---|---|
| P1 | MÉDIO, corrigido (B10) | Função embutida que recebe um valor de tipo errado, vindo de lista sem anotação, encerra o programa mesmo dentro de `tentar`. A referência só prevê isso para argumentos de uma `Funcao` | `var l := []`, `adicionar(l, 5)` e, dentro de `tentar`, `tamanho(l[0])` |
| P2 | MÉDIO, corrigido (T15) | A mensagem não diz qual é a diferença entre tipos com parâmetro: `devolve Lista<...>, mas a função declara -> Lista<...>` | `func f() -> Lista<texto>:` com `retornar [1]` |
| P3 | MÉDIO, planejado (N14) | `raiz(-1)`, `log(0)` e `potencia(10, 400)` devolvem `nan`, `-inf` e `inf` sem erro, embora a divisão decimal por zero seja erro | `imprimir(raiz(-1), log(0), potencia(10, 400))` |
| P4 | BAIXO, corrigido na v0.8 (T18) | `para cada` sobre um texto conhecido passa pela checagem e só falha na execução | `para cada c em "abc":` |
| P5 | BAIXO, corrigido na v0.8 (L11) | Padrão com número negativo é recusado, e a referência não avisa | `combinar 5:` com `caso -5:` |
| P6 | BAIXO, corrigido na v0.8 (L12) | Arquivo de código com bytes que não são UTF-8 é aceito, e os bytes saem como estão. A referência exige UTF-8 | Texto com o byte `FF` |
| P7 | BAIXO, planejado (M17) | Comparar com `==`, ou imprimir, uma estrutura encadeada de 200 mil níveis encerra o programa com "pilha de chamadas excedida". O fim é controlado, mas não pode ser capturado | Duas cadeias de 200 mil `No`, comparadas com `==` |

**Limitação conhecida que afeta o ERP.** O defeito planejado M15 foi medido: um erro no meio da construção de um valor,
como em `Ok(l[5])`, retém cerca de 50 bytes por ocorrência; em `Ok(P("t{i}", l[5]))`, cerca de 130. Buscar o valor antes
de construir evita o vazamento. Sem erro, 800 mil chamadas ficaram em 6,6 MB.

Os erros que a correção de P1 tornou capturáveis também retêm os argumentos: cerca de 60 bytes por ocorrência com um
texto, e 320 com um texto e uma lista. É o mesmo defeito: `remover([1, 2], 9)` já retinha cerca de 290. Só pesa em programa que repita esse erro muitas vezes.

## 2. Recursos da v0.7 que serão exercitados

| Área | Recursos | Onde aparecem no ERP |
|---|---|---|
| Tipos | `inteiro`, `texto`, `booleano`, `tipo`, campos, métodos, `Lista<T>`, inferência e anotação | Todos os módulos |
| Falhas esperadas | `Opcional`, `Resultado`, `combinar`, guardas, `?` | Consultas, validações e regras |
| Falhas de execução | `tentar`, `capturar`, `relancar` | Arquivos, estouro de inteiro, lotes |
| Funções | Padrão, nomeados, variáveis (`...`), recursão, closures, `Funcao` | Filtros e somas dos relatórios |
| Coleções | Fatias, `adicionar`, `remover`, `ordenar`, `inverter`, compartilhamento | Índices, itens e relatórios |
| Módulos | `importar`, apelido, `privado`, tipos em anotações, pastas | Toda a estrutura |
| Tarefas | `tarefa`, `ceder` | Processamento em lotes |
| Biblioteca | As 31 funções: texto e arquivos no ERP, todas na suíte | Persistência, relatórios e suíte |

`decimal` fica fora do ERP e entra só na suíte da linguagem. Todo dinheiro é `inteiro`, em centavos.

## 3. Recursos que não poderão ser usados

| Não existe na v0.7 | O que o ERP fará |
|---|---|
| Decimal exato | Centavos em `inteiro` |
| Tipos iguais entre módulos que importam o mesmo arquivo | Cada tipo tem um só dono (seção 5) |
| Conversão de texto em número e acesso a um caractere do texto | Função em Enlace que separa os dígitos com `substituir` e `dividir_texto`. Testada com os dois limites do inteiro |
| Formatação de números | Função própria: `12590` vira `R$ 125,90`. Testada com os dois limites |
| Datas | Inteiro no formato `AAAAMMDD`, com validação de dias e anos bissextos. "Hoje" é sempre um parâmetro, para o resultado não mudar com o dia |
| Mapas | Listas divididas em grupos pelo código (seção 5.4) |
| Lançar um erro com mensagem própria | Regras de negócio devolvem `Resultado`; `tentar` fica para falhas de execução |
| Sair de um laço | Função com `retornar` |
| Teclado e argumentos da linha de comando | Cada cenário é um programa |
| Criar pasta, renomear, apagar ou acrescentar a um arquivo | As pastas já existem, e o arquivo é regravado inteiro |
| Esperar, cancelar ou receber o resultado de uma tarefa | Resultado em lista compartilhada, e `ceder` até terminar |
| Isolar o erro de uma tarefa (B4) | Cada tarefa tem o próprio `tentar` |
| Genéricos conferidos e tipo de função (T9, T14) | Só `Lista`, `Opcional` e `Resultado`; toda `Funcao` tem teste de execução |
| Declarações agrupadas, `inteiro32` real, permissões, coleta de ciclos | Não são usados. O ERP não cria ciclos: pedidos guardam o código do cliente, não o cliente |

## 4. Matriz de testes

Cada teste é um programa `.enlace` com a saída esperada ao lado, no formato que o projeto já usa: saída, erros e código.
O cabeçalho do programa informa identificador, recurso e origem do valor esperado.

**Regra principal:** o valor esperado é escrito antes da primeira execução, a partir da referência ou de conta feita à
parte. A saída do interpretador nunca é gravada como esperada. Quando os dois divergem, a causa é investigada.

### 4.1 Categorias

| Categoria | Testes | Pontos principais |
|---|---|---|
| 11.1 Léxico e sintaxe | 40 | palavras, acentos, escapes, interpolação, indentação, arquivo vazio, literais nos limites |
| 11.2 Tipos | 72 | 18 funcionalidades, cada uma com caso positivo, negativo, limite e combinado |
| 11.3 Funções e escopos | 26 | 511, 512 e 513 chamadas; 1000 argumentos; captura; sombra; retorno em cada tipo de bloco |
| 11.4 Coleções | 34 | Vazia, um, 100 mil itens; fatias; compartilhamento; alteração durante o laço |
| 11.5 `Opcional` e `Resultado` | 26 | Exaustividade, guardas, subpadrões, `?` em cadeia |
| 11.6 Exceções | 24 | Retorno em `tentar` e `capturar`, aninhamento, `relancar`, erro em método e em laço |
| 11.7 Módulos | 28 | Privados, nomes iguais, ciclos, acentos, pastas, tipos de importações diferentes |
| 11.8 Biblioteca | 62 | Um teste de uso e limites e um de recusa para cada uma das 31 funções |
| 11.9 Números | 28 | Os dois limites, estouro em cada operação, divisão e resto por zero, comparação exata |
| 11.10 Memória | 28 | Cada caso roda com N e 8N repetições; a memória máxima não pode acompanhar N. Se crescer, roda também com 16N: um vazamento cresce de novo, e uma reserva única do sistema, não |
| Combinatórios | 60 | Seção 4.3 |
| Negativos escritos à mão | 45 | Seção 4.4 |
| Regressão da auditoria | 50 | Seção 4.2 |
| Integração do ERP | 60 | Seção 4.5 |
| Desempenho | 20 | Medidos à parte, sem aprovar nem reprovar por tempo |
| **Total** | **603** | |

Todo programa com erro de tipo começa imprimindo `MARCADOR`. O teste reprova se essa palavra aparecer na saída.

### 4.2 Defeitos corrigidos

Um teste por defeito: 50. O nome do arquivo leva o código da auditoria. O programa é novo, sem copiar o da suíte atual.

| Grupo | Teste de regressão |
|---|---|
| M1, M2 | `retornar` em `tentar` e em `capturar`, seguido de outro erro; `tentar` dentro de `capturar` com `relancar` |
| M3, M4 | Trocar e redeclarar variável com closure; `privado` com o mesmo nome em dois módulos |
| M5, M6 | Remover itens no meio do laço; `Algo()` e excesso de subpadrões |
| M7, M8 | `tarefa f()?`; 300 funções, 100 importações e 10 parâmetros de tipo |
| M9, M10 | Aninhamento extremo no código; cadeia de 200 mil valores liberada, lista que contém a si mesma |
| M11 | Ler de canal sem tamanho definido (só Linux e macOS) |
| M12, M13 | Memória estável com retorno antecipado e com criação de `tipo`, `Algo`, `Ok` e `Erro` |
| N1, N4 | `1_000` vale mil; literal acima do limite é recusado |
| N2, N3 | Menor inteiro por -1; sorteio na faixa completa; estouro em soma, subtração e multiplicação |
| N5, N7 | 2^53 e 2^53+1 são diferentes; `decimal` sem precisão em anotação |
| N8, N9, N10 | `1234567890.45` impresso inteiro; resto entre decimais; divisão decimal por zero |
| N11 | Sorteio passa de 32.768 no Windows |
| T1, T2, T3 | `caso Nada` primeiro; atribuição de outro tipo; função que termina sem devolver |
| T4, T5, T6 | `?` fora de lugar; condição não booleana; `<` entre textos e entre tipos diferentes |
| T7, T8 | Igualdade de listas, `tipo`s e `Algo`; argumento errado em função embutida |
| T10, T11 | 100 variáveis no mesmo bloco; lista com tipos misturados e índice de texto |
| T12, T13 | Tipo inexistente em anotação; método com padrão e argumento nomeado |
| L1, L2 | Palavras com acento; todos os escapes |
| L3, L4, L8 | Variável local com nome de função do módulo; tipo de módulo em anotação; `privado` por fora e por dentro |
| L5, L6, L7 | Texto sem fechar; linha certa após texto de várias linhas; sobra dentro de `{...}` |
| L9 | Mesmo resultado a partir de três pastas |
| B1, B2 | `tamanho` e maiúsculas com acento; falha de gravação (disco cheio só no Linux) |
| T15, B10 | Tipos completos nas mensagens; argumento errado em função embutida e em `Funcao`, com e sem `tentar` |
| B3, B8 | `agora_ms` conta desde 1970; nomes de arquivo com acento |

Os 13 defeitos planejados (M14, M15, M16, N6, N12, T9, T14, B4, B5, B6, B7, B9 e B11) aparecem no relatório como limitação
conhecida. Onde for possível observar, um programa registra o comportamento de hoje, fora da conta de aprovados.

### 4.3 Cenários combinatórios

| Nº | Cenário |
|---|---|
| C01 | Closure em lista, executada depois que o escopo original terminou |
| C02 | Função anônima que captura variáveis e devolve lista |
| C03 | `Resultado` devolvido por função recursiva, com `?` em cada nível |
| C04 | `tentar` dentro de laço com `combinar` |
| C05 | Módulo que exporta tipo com métodos que usam funções embutidas |
| C06 | Lista de `tipo` com métodos que alteram campos |
| C07 | Tarefa que percorre lista e cede a cada item |
| C08 | `retornar` dentro de `combinar`, dentro de `para cada` |
| C09 | `?` dentro de função chamada por closure |
| C10 | Arquivo com acentos e emoji processado por dois módulos |
| C11 | Remoção durante o laço, feita por método: erro no fim da volta |
| C12 | Troca de variável com closure enquanto outra closure a usa |
| C13 | Funções de mesmo nome em três módulos, passadas como valor |
| C14 | Recursão com `tentar` em cada nível |
| C15 | Limites do inteiro em listas: ordenar, comparar e somar |
| C16 | Closure que altera, por método, um `tipo` capturado |
| C17 | Closure que acompanha variável alterada depois da criação |
| C18 | Closures criadas em laço, cada uma com a própria variável |
| C19 | `ceder` dentro de função chamada por closure |
| C20 | `ceder` em `capturar`, com erro em outra tarefa no intervalo |
| C21 | Tarefa criada dentro de `capturar`, que usa a mensagem do erro |
| C22 | Duas tarefas: uma percorre a lista, a outra a esvazia, e a primeira recebe o erro |
| C23 | `relancar` depois de `ceder` |
| C24 | `retornar` de `tentar`, dentro de `combinar`, dentro de laço |
| C25 | `?` dentro de `tentar`, seguido de novo erro na função que chamou |
| C26 | Erro na condição de um `caso` com guarda |
| C27 | Erro no valor padrão de um parâmetro |
| C28 | Erro dentro de `{...}` em texto, em método de módulo |
| C29 | Erro no segundo argumento, com o primeiro já criado |
| C30 | Fatia de lista de `tipo`s: lista nova com itens compartilhados |
| C31 | Lista dentro de `tipo` dentro de lista, com atribuição em cadeia |
| C32 | `==` entre estruturas com `Opcional`, lista e `tipo` |
| C33 | `==` entre valores de um tipo cujo arquivo foi importado duas vezes |
| C34 | `Opcional<Resultado<Lista<T>, texto>>` desmontado em um só `combinar` |
| C35 | Argumentos variáveis que recebem closures e as executam |
| C36 | Argumentos nomeados fora de ordem que alteram estado: ordem de avaliação |
| C37 | `e` e `ou` com chamadas que falham: o lado direito não executa |
| C38 | Método chamado sobre o resultado de `remover` |
| C39 | `remover` do próprio item em uso no laço |
| C40 | Ordenar lista enquanto outra tarefa a percorre: erro na que percorre |
| C41 | 1.000 tarefas que falham e capturam o próprio erro |
| C42 | Recursão de 400 chamadas em várias tarefas, com erro no fundo |
| C43 | Closure de módulo que usa função `privado` do módulo |
| C44 | Tipo `privado` devolvido por função pública e usado por método |
| C45 | Módulo com acento no nome, em pasta com acento, que lê arquivo com acento |
| C46 | Sombra de variável em cada tipo de bloco, com closure de fora |
| C47 | Redeclaração com outro tipo no meio do laço |
| C48 | `combinar` sobre o resultado de função embutida |
| C49 | `ordenar` com erro dentro de `tentar`: a lista continua íntegra |
| C50 | `adicionar` da lista nela mesma, impressão e liberação |
| C51 | Texto de várias linhas com interpolação de chamada recursiva |
| C52 | Estouro de inteiro dentro de método, com o campo intacto depois |
| C53 | Gravação que falha dentro de tarefa, com as outras seguindo |
| C54 | Ler, dividir, converter, somar e gravar em cadeia, com `?` em cada passo |
| C55 | Função guardada em campo de `tipo` e chamada por closure |
| C56 | Lista de listas de closures, com troca de itens |
| C57 | `Nada` e `Algo` como valores padrão e dentro de listas |
| C58 | `enquanto` cuja condição chama método que altera estado |
| C59 | Função recursiva que devolve closure sobre a closure anterior |
| C60 | Fila entre produtor e consumidor com `Resultado` em cada item |
| C61 | `parar` e `continuar` dentro de `combinar`, em `tentar`, em laço de tarefa que cede |
| C62 | Lista de um campo mudada por closure, em laços um dentro do outro sobre a mesma lista |

Cenários com tarefas e exceções também rodam em separado, com 80 repetições próprias.

### 4.4 Negativos e resistência

- **45 programas escritos à mão**, com a mensagem e a linha esperadas: parênteses, aspas, colchetes, indentação, nomes,
  tipos, argumentos, módulos, bytes nulos e fora de UTF-8.
- **10.000 mutações** dos exemplos e do ERP, geradas por ferramenta auxiliar com semente registrada. Aprovado significa:
  código 0 ou 1, alguma mensagem quando o código é 1, e fim dentro do tempo. Uma execução que passa do tempo é analisada,
  nunca descartada.

### 4.5 Aplicação

60 testes de integração cobrem os 14 critérios de aceitação, as 10 regras de pedidos, as 6 do financeiro, os 10 relatórios
e as falhas de arquivo. Cada relatório roda com lista vazia, um registro, muitos registros e valores extremos.

Exemplo de conferência independente: um pedido com 3 × R$ 125,90 e 2 × R$ 10,05, com desconto de R$ 7,80, soma
37.770 + 2.010 − 780 = 39.000 centavos. A conta é feita à mão e escrita no teste.

## 5. Arquitetura do ERP

### 5.1 O ponto que muda

Na estrutura sugerida, `clientes` e `pedidos` importariam `modelos.enlace`. Na v0.7, isso não passa na checagem:

```text
linha 6: 'c' de 'b.ver' espera b.m.Cli, recebeu a.m.Cli
```

A referência documenta esse comportamento, e a mudança está prevista para a v0.11. A proposta é:

1. **Cada tipo tem um dono.** `Cliente` pertence a `clientes`, `Pedido` a `pedidos`. Não há `modelos.enlace`.
2. **Módulos de negócio não se conhecem.** Um pedido guarda o código do cliente e o do produto.
3. **`sistema.enlace` é o único que reúne todos.** As regras que cruzam módulos ficam nele: cliente ativo, estoque e conta
   a receber.
4. **Funções de apoio podem ser importadas por todos**, desde que só troquem textos, números, `Opcional` e `Resultado`.
5. **Falhas são `Resultado<T, texto>`**, com um código no começo: `EST-002: saldo insuficiente do produto 7`. Um `tipo` para
   falhas teria o mesmo problema de `modelos`.

Um esboço com cinco arquivos nessa forma funcionou, com a mesma saída a partir de duas pastas. A profundidade é de três
níveis, porque importações em losango dobram a cada nível: com 10 níveis, 0,4 s; com 12, 3,4 s. Já 200 módulos lado a
lado levam 0,04 s.

### 5.2 Estrutura

```text
enlace-erp-lab/
  PLANO.md  README.md  EXECUCAO.md  RESULTADOS_VALIDACAO.md
  app/
    principal.enlace       demonstração completa, do cadastro ao relatório
    sistema.enlace         reúne os módulos e aplica as regras que os cruzam
    clientes.enlace        tipos e regras de clientes
    produtos.enlace        tipos e regras de produtos, saldo e movimentações
    pedidos.enlace         tipos, situações, itens, desconto e total
    financeiro.enlace      contas a receber e pagamentos
    relatorios.enlace      filtros, somas e montagem de linhas
    persistencia.enlace    formato do arquivo, escape e conferência
    comum/textos.enlace    número, moeda e alinhamento
    comum/datas.enlace     validação e comparação de AAAAMMDD
  dados/                   arquivos de exemplo
  cenarios/                operacao_normal, dados_invalidos, grande_volume, processamento_tarefas
  testes/
    linguagem/             uma pasta para cada categoria, de 11.1 a 11.10
    combinatorios/  negativos/  regressao/  integracao/  desempenho/
  ferramentas/             executar.sh, validar.sh, validar.py, mutar.py
```

Diferenças em relação à sugestão:

| Arquivo sugerido | Situação | Motivo |
|---|---|---|
| `modelos` | Retirado | Seção 5.1 |
| `estoque` | Dentro de `produtos` | O saldo é um campo do produto; separados, os dois teriam de trocar tipos |
| `pagamentos` | Dentro de `financeiro` | O pagamento altera a conta; mesmo motivo |
| `validacoes` | Em `comum/` e no módulo dono da regra | Só as validações genéricas são compartilhadas |
| `configuracao` | Parâmetros de `sistema` | Não há variáveis globais: limite de desconto, pasta de dados e data entram na criação |
| `processamento` | Cenário e `sistema` | Uma tarefa precisa do estado completo |

### 5.3 Regras de construção

- **Nada pela metade.** Cada operação valida tudo, calcula em cópias e só então atribui. Nenhum passo que possa falhar vem
  depois da primeira alteração. A forma foi testada com um item válido seguido de um sem saldo.
- **Sem `ceder` no meio de uma operação.** Tarefas só se alternam em `ceder`; por isso cada operação é indivisível para as
  demais.
- **Estouro é erro de negócio.** Quantidade × preço roda em `tentar` e devolve `Erro`.
- **Buscar antes de construir**, por causa do M15.

Situações do pedido: `aberto` → `finalizado` → `cancelado`, e `aberto` → `cancelado`. Finalizar baixa o estoque e gera a
conta. Cancelar um pedido finalizado devolve o estoque e cancela a conta, **desde que nada tenha sido recebido**.

### 5.4 Volume

Buscar em lista simples custa caro: impedir códigos repetidos em 4.000 registros levou 2,8 s, e o tempo quadruplica
quando a quantidade dobra. Com os registros divididos em 1.009 grupos pelo código, 10.000 levaram 0,08 s, e 100.000, 2,8 s.
O ERP usará grupos por código e por documento.

### 5.5 Persistência

Um arquivo de texto por cadastro, um registro por linha, campos separados por `|`.

- **Cabeçalho e rodapé:** `ENLACE-ERP|1|clientes` e `FIM|quantidade`. Arquivo cortado é reconhecido pela falta do rodapé.
- **Escape:** `\` vira `\\`, `|` vira `\p`, e quebras de linha viram `\n` e `\r`. Ida e volta foram testadas com 11
  textos difíceis.
- **Conferência ao ler:** quantidade de campos, números, situações, códigos repetidos, referências entre arquivos e
  valor original = recebido + saldo. O erro informa o arquivo e a linha.
- **Sem transação.** A linguagem não renomeia arquivos, então uma interrupção durante a gravação pode deixar arquivos de
  momentos diferentes. Antes de gravar, o conteúdo anterior é copiado para `.anterior`. A leitura detecta o problema, e a
  volta à cópia é uma escolha de quem opera. A limitação será documentada.
- **Caminhos:** módulos partem da pasta do arquivo; dados, da pasta de execução. A pasta de dados é um parâmetro.

## 6. Plano por etapas

Cada etapa termina com testes aprovados e commit próprio. Um defeito encontrado vira programa mínimo e relato, sem
correção aqui.

| Etapa | Entrega | Pronta quando |
|---|---|---|
| 1. Executor | `validar.sh`, relatório, medição de memória | Reconhece de propósito uma falha de saída, de código, de tempo e um `MARCADOR` executado |
| 2. Regressão | 50 testes | Todos executados ou marcados como não aplicáveis ao sistema |
| 3. Linguagem | Categorias 11.1 a 11.10 | 368 testes, com as 33 palavras e as 31 funções cobertas |
| 4. Combinações e negativos | 60 cenários, 45 negativos e 10.000 mutações | Nenhuma queda sem explicação |
| 5. ERP, cadastros | `comum`, clientes, produtos e estoque | Regras das seções 4 e 5 da especificação |
| 6. ERP, operação | Pedidos, financeiro e `sistema` | As 10 regras de pedidos e as 6 do financeiro |
| 7. ERP, dados e relatórios | Persistência, 10 relatórios, tarefas e cenários | Grava, encerra, lê e chega ao mesmo relatório |
| 8. Medição | Desempenho, memória e 80 repetições | Três medidas por cenário, sem contar a primeira abertura dos arquivos |
| 9. Plataformas e parecer | `RESULTADOS_VALIDACAO.md` | Cada ambiente com execução real ou declarado como não validado |

A regressão e a linguagem vêm antes do ERP. Assim, uma falha no ERP não se confunde com um defeito ainda não procurado.

## 7. Riscos

| Risco | Tratamento |
|---|---|
| Testes que só confirmam o comportamento atual | Valor esperado escrito antes; origem no cabeçalho; revisão de toda divergência |
| Erro no próprio ERP parecer defeito da linguagem, ou o contrário | Todo caso é reduzido a um programa mínimo antes do relato. Já ocorreu aqui: a primeira conversão de texto em número aceitava `1x` como 1, por erro do esboço |
| Falhas que só aparecem em parte das execuções | 80 repetições; tarefas e exceções também em separado |
| AddressSanitizer não acompanha a troca de tarefas padrão | Ele roda com a alternativa de threads; a troca de pilha própria recebe só as 80 repetições |
| Vazamentos escondidos: o detector de vazamentos fica desligado por causa dos ciclos conhecidos | Medir a memória com N e 8N repetições |
| Suíte grande demais para o limite de 10 minutos por ambiente na integração contínua | Fluxo próprio, dividido em partes, nos executores gratuitos |
| Achado que exija mudar o interpretador perto do lançamento | Relato com nível proposto; a decisão é do projeto |
| Medidas de tempo instáveis | A primeira abertura de 200 arquivos levou 1,8 s, contra 0,04 s nas seguintes. Ela é descartada, e o tempo não reprova testes |

## 8. Volume e pontos a decidir

### 8.1 Volume

| Item | Quantidade |
|---|---|
| Testes | 603 |
| Execuções nas 80 repetições (583 testes, sem os de desempenho) | 46.640 |
| Mutações | 10.000 |
| Tempo estimado das 80 repetições nesta máquina | De 17 a 30 minutos |

O tempo parte dos 22 ms por execução medidos na suíte atual, com 15 processos ao mesmo tempo. A faixa maior reserva
espaço para os testes de memória, que são mais longos.

### 8.2 Conflitos com a especificação

| A especificação pede | Situação | Proposta |
|---|---|---|
| `modelos.enlace` compartilhado | A linguagem não permite | Um dono por tipo (5.1) |
| Caso negativo para cada recurso de tipos | Genéricos do usuário e argumentos de `Funcao` não são conferidos antes (T9, T14) | Registrar como limitação conhecida, com erro na execução quando houver |
| Avaliar antes de usar `-Werror` | O projeto já o usa em todos os ambientes, sem avisos | Manter |
| Caminhos de dados relativos aos módulos | Só `importar` funciona assim | Pasta de dados como parâmetro |
| Faturamento por período com datas | Não há datas | `AAAAMMDD` |
| Sanitizadores e segundo compilador | Não disponíveis nesta máquina | Seção 8.3 |
| Todo defeito vira teste permanente | A suíte do projeto não é alterada aqui | O teste fica no ERP Lab e é indicado para a suíte principal |
| Informar defeitos corrigidos | Este projeto não corrige o interpretador | Informar só os corrigidos pelo projeto durante a validação |

### 8.3 O que precisa de decisão

1. **Arquitetura:** aprovar a divisão da seção 5, sem `modelos.enlace` e com `sistema.enlace` no centro.
2. **Cancelamento:** recusar o cancelamento de pedido que já teve recebimento. A alternativa, estorno, exigiria regras que
   a especificação não traz.
3. **CNPJ com letras:** aceitar o formato novo, com letras nas 12 primeiras posições. A validação fica em tamanho e
   caracteres, sem conferir os dígitos verificadores.
4. **Linux nesta máquina:** há um Ubuntu instalado, sem compilador. Instalar `gcc` e `clang` nele exige a senha de
   administrador e permitiria rodar AddressSanitizer, Clang e Linux x64 localmente. Sem isso, dependem da integração
   contínua, como macOS e ARM64.

## 9. Andamento

### 9.1 Etapas

| Etapa | Situação | Resultado |
|---|---|---|
| 1. Executor | Concluída | Autoteste de 18 situações. `validar.py` reuniu o relatório e a medição de memória, que seriam ferramentas separadas |
| 2. Regressão | Concluída | 68 testes: 66 aprovados, 2 ignorados por serem de outros sistemas |
| 3. Linguagem | Concluída | 385 testes nas 10 categorias |
| 4. Combinações e negativos | Concluída | 61 cenários, 45 negativos e 10.000 mutações sem nenhuma queda |
| 5 a 7. ERP | Concluídas | Aplicação completa, 4 cenários e 66 testes de integração |
| 8. Medição | Concluída no Windows com GCC | Seção 9.3 e [DESEMPENHO.md](DESEMPENHO.md) |
| 9. Plataformas e parecer | Concluída | Oito ambientes sem nenhum reprovado. [Parecer](RESULTADOS_VALIDACAO.md): aprovado com ressalvas |

Doze falhas de regra foram introduzidas de propósito em cópias do ERP. Os testes de integração pegaram 11; a que escapou
mostrou um teste fraco, que foi reforçado e passou a pegá-la.

Nos quatro testes de cenário completo, a saída esperada foi gravada depois da execução, e só os valores principais
foram conferidos à mão: totais, saldos, vencimentos e quantidade de registros. É uma exceção à regra da seção 4.

### 9.2 Achados da construção

| ID | Nível | Achado | Programa mínimo |
|---|---|---|---|
| P8 | MÉDIO, corrigido (T16) | Com um valor de tipo não conhecido na checagem, `+` entre número e texto junta os dois em vez de dar erro. A referência diz que `+` só junta texto com texto | `linguagem/11_02_tipos/soma_texto_numero` |
| P9 | MÉDIO, corrigido (T17) | `?` não confere o tipo do erro: uma função `-> Resultado<inteiro, texto>` pode devolver `Erro(1)` | `linguagem/11_02_tipos/resultado_negativo` |
| P10 | BAIXO, planejado (N13) | Comparar `inteiro` com `decimal` perde exatidão acima de 2^53: `9007199254740993 == 9007199254740992.0` é verdadeiro | `linguagem/11_09_numeros/comparacao_inteiro_decimal` |
| **P11** | **ALTO**, corrigido (L10) | **O apelido de uma importação vale também dentro dos outros arquivos e passa na frente das variáveis locais.** Se quem importa usa o apelido `c`, um módulo importado que tenha uma variável `c` deixa de funcionar. Quase sempre aparece um erro de tipo sem sentido, mas `c.nome` ou `c.rotulo()` pode usar **a função de outro módulo, sem aviso** | `linguagem/11_07_modulos/apelido_troca_funcao`, `apelido_como_variavel` e `apelido_invade_modulo` |
| P12 | MÉDIO, corrigido (B12) | Os argumentos de `tarefa f(i)` só são calculados quando a tarefa começa. Tarefas criadas em um laço recebem todas o último valor de `i`. A referência não diz qual é o comportamento | `combinatorios/tarefa_argumento_em_laco` |
| P13 | BAIXO, corrigido na v0.8 (L13) | Uma variável com o nome de um `tipo`, ou de `Algo`, `Ok` e `Erro`, não o esconde quando é chamada: `Q(1)` cria o tipo. Com o nome de uma função, vale a variável | `linguagem/11_03_funcoes/sombra_de_tipo` |

A tabela descreve o comportamento de antes das correções, feitas pelo núcleo em `ac43711`. Elas foram atacadas aqui com 14
testes novos em `regressao/` e cerca de 20 programas avulsos, sem nenhuma falha. No interpretador anterior, 11 dos 14
testes reprovam; os outros três medem memória ou confirmam o que já funcionava. P10 e P13 contam como limitações
conhecidas.

### 9.3 Resultado da medição

Windows 11 x64 com GCC 15.2.0, interpretador do commit `ac43711`.

| Verificação | Resultado |
|---|---|
| Suíte com 80 repetições | 625 testes, 49.840 execuções: 611 aprovados, 12 limitações conhecidas, 2 ignorados, 0 reprovados |
| Tarefas e exceções, à parte, com 200 repetições | Nenhuma falha |
| Suíte com o detector de comportamento indefinido, 3 repetições | Mesmo resultado |
| 10.000 mutações, com o detector | 9.391 recusadas com mensagem, 599 executadas, 10 sem fim e nenhuma queda |
| Desempenho | 20 programas com resultado certo |
| Compilação de depuração (`-O0 -g`), 3 repetições | Mesmo resultado |

**Dois testes foram repetidos à parte.** Na passagem completa, `integracao/memoria_leitura` e `memoria_recusas` reprovaram por
defeito do executor: ele copiava o programa para outra pasta, e o `importar` não achava o módulo. O executor foi
corrigido, ganhou uma situação no autoteste, e os dois passaram com 80 repetições e com o detector.

**As 10 mutações sem fim** foram lidas uma a uma. Em nove, a mutação apagou o avanço do contador; na outra, apagou o
`ceder` que deixava as tarefas andarem. A repetição é do próprio programa.

**O M15 continua medido** por dois testes de memória, um para valores em construção e outro para argumentos de funções.

## 10. Adaptação à v0.8

| Recurso da v0.8 | Como é exercitado |
|---|---|
| Parâmetros e campos agrupados | O ERP inteiro passou a usá-los: 91 tipos repetidos a menos. Mais quatro testes de tipos e dois negativos |
| Arquivo nos erros de um módulo | `integracao/erro_dentro_do_modulo`: um erro em `relatorios.enlace`, capturado e não capturado |
| Vários erros de escrita | `linguagem/11_01_lexico/varios_erros` |
| Vários programas no mesmo processo | `testes/instancias.sh` passou a rodar também os testes do ERP Lab que não usam o disco, em 8 threads |
| `--verificar`, `--analisar` e `--formatar` | `ferramentas/conferir_comandos.py`, com o ERP: declarações e usos conferidos com o texto, módulo ainda não salvo, programa pela metade e ERP bagunçado que volta ao original |
| Saída na hora | O mesmo script lê a primeira linha de um relatório enquanto o programa ainda roda |

Os valores esperados dos testes novos foram escritos antes da primeira execução, como na seção 4. O resultado está em
[RESULTADOS_V0_8.md](RESULTADOS_V0_8.md).

## 11. Adaptação à v0.9

A seção 3 descreve o que faltava na v0.7. Três daquelas soluções próprias deixaram de ser necessárias:

| Antes | Agora |
|---|---|
| Centavos em `inteiro` | `decimal(15, 2)` nos campos e `decimal` nas somas e nos parâmetros |
| `AAAAMMDD` em `inteiro`, com calendário próprio em `comum/datas.enlace` | `data`, e o arquivo saiu do ERP |
| Conversão de texto em número feita com `substituir` e `dividir_texto` | `inteiro_de_texto` e `decimal_de_texto` |
| Moeda montada dígito a dígito | `formatar` |

**O que muda nas regras:**

- Um parâmetro `decimal(15, 2)` arredondaria em silêncio um valor com fração de centavo. Por isso os parâmetros são `decimal`, a
  função `dinheiro.cabe` confere, e só então o campo guarda. Saem daí os erros `PRO-011`, `PED-017` e `FIN-019`.
- Uma data que não existe não chega mais ao ERP: a recusa vem de `data` ou da leitura do arquivo. Os erros `EST-001`, `PED-007`, `FIN-003`
  e `FIN-006` deixaram de existir. Entrou `SIS-013`, para o vencimento depois do ano 9999.
- As somas dos relatórios não passam mais do limite: um `decimal` tem 38 dígitos, e cada conta usa no máximo 15. Os avisos
  "acima do limite", `FIN-014` e `REL-001` saíram.
- Os arquivos passaram para a versão 2, com `2027-01-31` e `125.90`.

**Testes:**

| O que | Como |
|---|---|
| Os testes do ERP | Os mesmos casos nos tipos novos. Cada diferença na saída foi lida e conferida com o valor antigo; os totais em reais dos relatórios não mudaram |
| Limites | Fração de centavo, maior valor aceito e um centavo além, em preço, desconto, pagamento e total |
| As 12 funções novas | Um teste de uso e um de recusa para cada uma, com o esperado escrito antes da execução |
| `decimal(P, E)` | `linguagem/11_09_numeros/decimal_limites`: variável, campo, parâmetro e resultado |
| Recursos combinados | `combinatorios/parcelas`: 200 parcelamentos em tarefas, com soma sempre igual ao total e vencimentos no fim do mês |

Quinze falhas de regra foram introduzidas de propósito em cópias do ERP, todas de dinheiro ou de data: os testes pegaram as quinze.

O resultado está em [RESULTADOS_V0_9.md](RESULTADOS_V0_9.md).

## 12. Adaptação à v0.10

| Recurso | Onde o ERP usa |
|---|---|
| `tipo` com parâmetro | `Indice<T>` guarda a lista, a função que dá a chave e as chaves já calculadas. Substitui os seis laços de busca dos cadastros |
| Função com parâmetro de tipo | `filtrar`, `mapear` e `exigir` em `comum/colecoes.enlace`; `restaurar` na leitura dos arquivos, no lugar de seis laços iguais |
| Tipo de função | A chave do índice, os filtros, a leitura de cada registro e as operações de `tudo_ou_nada` |
| Interfaces | `Gravavel` e `ComDetalhes`, em `persistencia.enlace`, cumpridas por registros de quatro módulos que não a conhecem |
| `copiar` | `tudo_ou_nada`: as operações são feitas em uma cópia de todo o estado |
| `fixo` | As regras do sistema, a lista de estados e o leitor de campos |
| Limite dentro de lista | Valores de pedidos, contas e pagamentos nos relatórios: `Lista<decimal(15, 2)>` |
| Variáveis agrupadas | Totais do resumo financeiro e contadores da leitura |

**O que muda:** o desconto máximo e o prazo não podem mais ser alterados depois de criado o sistema. Os arquivos, os relatórios e os códigos de
erro são os mesmos: a demonstração grava exatamente o que gravava antes.

**Testes:** 24 novos, com o esperado escrito antes da primeira execução, menos as mensagens de quatro recusas, lidas e conferidas depois. Quinze falhas
foram introduzidas de propósito em cópias do ERP. Duas escaparam, por lacunas que já existiam: documentos que só diferem nas letras, e
item ou pagamento sem dono no arquivo. Dois testes novos passaram a percebê-las.

**Achado na linguagem:** uma função anônima guardada em um `tipo` prendia a memória do lugar onde nascia, mesmo sem usar nada dele. O teste
`integracao/memoria_recusas` cresceu 387 MB e revelou o defeito, corrigido na mesma etapa (decisão D56).

O resultado está em [RESULTADOS_V0_10.md](RESULTADOS_V0_10.md).

## 13. Adaptação à v0.11

| Recurso | Onde o ERP usa |
|---|---|
| `Tarefa<T>` e `esperar` | `finalizar_em_lotes`: uma tarefa por lote de pedidos, em `comum/lotes.enlace`. Cada uma devolve quantos fez e o que foi recusado |
| Erro de uma tarefa | Um lote que para no meio é anotado em `quebras`, e os outros continuam valendo |
| `cancelar` | `cancelar_todas`, e o vigia do estoque no cenário `processamento_tarefas` |
| Muitos níveis | `estrutura.enlace`: de que um produto é feito, em quantos níveis for preciso. `produzir` baixa todos, e `custo` os soma |
| Valores em círculo | `plano.enlace`: cada conta conhece a de cima e as de baixo. É a base do balancete, o relatório novo |
| Módulos isolados | O ERP já não dependia de nomes de quem o importa. Os métodos `privado` dos cadastros agora são mesmo inacessíveis |
| `--memoria` e `--tempo` | `// limites:` no cabeçalho de um teste. Com repetições, as pares rodam com limites folgados, e nada pode mudar |

**O que muda:** nada do que existia. A demonstração imprime os mesmos relatórios, mais o balancete, e grava exatamente os mesmos arquivos. O
cenário de tarefas deixou de contar quantas estão ativas em um tipo compartilhado: quem precisa do fim de uma tarefa a espera.

**Decisões do ERP:**

- `sistema.parte` cria as partes de uma estrutura. Uma parte criada por outra importação de `estrutura.enlace` teria um tipo diferente.
- A estrutura e o plano de contas são percorridos sem recursão, porque uma função só pode chamar outra até 512 níveis.
- O plano é montado a partir do estado, e a estrutura é informada por quem produz. Nenhum dos dois é gravado, e os arquivos continuam na versão 2.
- `finalizar_em_lotes` passa a vez entre um pedido e outro. Por isso não deve ser usada dentro de `tudo_ou_nada`.

**Testes:** 34 novos. O esperado foi escrito antes da primeira execução, menos o texto exato das recusas e o de `balancete`, lidos e conferidos depois.
Alguns esperados tinham enganos, como o alinhamento de uma coluna, e foram corrigidos depois de conferir a conta; nenhum revelou defeito.
Vinte e uma falhas foram introduzidas de propósito em cópias do ERP. Uma escapou, porque nenhum teste repetia um produto em ramos vizinhos da
estrutura. O teste `producao_repetida` passou a percebê-la.

O resultado está em [RESULTADOS_V0_11.md](RESULTADOS_V0_11.md).

## 14. Adaptação à v0.12

| Recurso | Onde o ERP usa |
|---|---|
| Biblioteca em C | `app/servico.enlace` reúne o que outro sistema chama. `integracao/loja.py` é uma loja em Python, com SQLite, que usa o estoque, os descontos e as contas do ERP. `integracao/caixa.c` é um caixa em C, que vende, recebe e fatura |
| Tarefas pela biblioteca | `servico.faturar` fatura pedidos em lotes, e todas as tarefas terminam dentro da chamada |
| `--ler` e `--gravar` | `executar.sh` autoriza só o que cada programa usa. Com repetições, as pares rodam só com a pasta do teste e a do laboratório, e nada pode mudar |
| Instância com limites | A loja abre o ERP com 64 MB e 10 segundos por chamada |

**O que muda:** gravar em uma pasta que não se pode ler agora é recusado antes de alterar qualquer arquivo. Sem ler, o ERP concluía que não havia gravação
anterior e escrevia por cima da única cópia. Os arquivos e os relatórios são os mesmos.

**Decisões do ERP:**

- O sistema que chama guarda o `Sistema` e o devolve a cada chamada. Ele não é copiado para fora.
- `servico.vender` faz o pedido, a baixa e a conta com `tudo_ou_nada`: uma venda recusada não deixa pedido aberto.
- Recusas da regra são `Erro`, como no resto do ERP. Só engano de quem chama e limite chegam como erro da biblioteca.

**Testes:** 20 programas novos:

- dez das permissões na linguagem: leitura e escrita separadas, caminhos que saem da pasta, importação, erro não tratado, dentro de tarefa, com limite de tempo e pasta que não existe;
- cinco do que outros sistemas chamam: venda, recusas, faturamento em lotes, gravação e memória estável;
- cinco do ERP com permissões, entre elas uma gravação recusada no meio de `tudo_ou_nada` e um lote que usa um arquivo sem autorização.

E `ferramentas/conferir_biblioteca.py`, com 42 conferências:

- a loja, com valores calculados à mão;
- a demonstração, com a mesma saída e os mesmos arquivos pelo interpretador e pela biblioteca;
- vinte e quatro sorteios de vendas e recebimentos em quatro threads, com estoque, contas e caixa refeitos em Python;
- falta de autorização, limites de memória e de tempo, e muitas chamadas sem acumular memória;
- faturamento em lotes e valores do tipo errado dentro de listas, recusados sem mudar nada.

O caixa em C também roda com os detectores de erros de memória, que não funcionam dentro do Python. O esperado dele foi calculado à mão, e a base fica em
uma pasta com acento.

Vinte e três falhas foram introduzidas de propósito em cópias do ERP, das permissões e do módulo Python, e todas foram percebidas.

**Achado na integração:** o módulo `enlace.py` só sabia copiar valores, e o estado do ERP não pode ser copiado. Ele ganhou `guardar`, que devolve o próprio valor.
Uma chamada custa o mesmo com 1 ou com 5.000 clientes. No
caixa em C, um caminho com acento não abria no Windows, porque os argumentos de `main` não vêm em UTF-8. O programa os converte, e o guia agora avisa.

O resultado está em [RESULTADOS_V0_12.md](RESULTADOS_V0_12.md).

## 15. Adaptação à v0.13

| Recurso | Onde o ERP usa |
|---|---|
| `argumentos()` e `ler_linha()` | `app/balcao.enlace` recebe a pasta e a data, e atende um comando por linha até `sair` ou o fim da entrada |
| Um arquivo, os mesmos tipos | O balcão importa `sistema.enlace` e `servico.enlace` e passa o `Sistema` de um ao outro. Uma estrutura montada por quem importa `estrutura.enlace` serve em `produzir`, sem passar por `sistema.parte` |
| `parar` e `continuar` | Resumo financeiro, balancete, faturamento, plano de contas, vigia do estoque e balcão |
| Lista mudada durante o laço | O ERP nunca fazia isso. A regra é conferida nos testes de coleções |
| Sugestões e módulo sem `principal` | `conferir_comandos.py` executa um módulo do ERP e erra o nome de um método |

**O que não muda:** os arquivos gravados e os relatórios são os mesmos. Todos os testes antigos do ERP passaram sem alteração com o código adaptado.

**Testes novos nesta adaptação:** nove do balcão e da estrutura, um das contas puladas pelos laços, e seis conferências em `conferir_comandos.py`, com pasta e comprovante com acento
e uma linha fora de UTF-8.

**Falhas de propósito:** dezesseis alterações no balcão e nos laços. Duas não mudavam nada no resultado. Das outras catorze, quatro só foram percebidas depois de mais dois testes,
um deles com contas canceladas e pagas antes das abertas.

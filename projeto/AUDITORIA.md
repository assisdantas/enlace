# Auditoria técnica do Enlace

**Data:** 26 de dezembro de 2026. **Código auditado:** commit `8c12699`, `enlace.c` com 3.080 linhas.

Este documento descreve o que o interpretador faz de fato, inclusive onde isso contraria a
documentação. Cada defeito listado foi reproduzido com um programa pequeno.

## Como foi feita

- Leitura integral do `enlace.c`, da referência, dos testes e do fluxo de integração.
- 66 programas de sondagem, um por suspeita levantada na leitura.
- 4.221 programas malformados, gerados por mutação dos exemplos, em um binário com detector de
  comportamento indefinido.
- Medição de memória e tempo em 10 programas, no Windows.

**Limites:** a auditoria usou só o detector de comportamento indefinido; o AddressSanitizer entrou
depois, na integração contínua. Não houve auditoria por terceiros.

**Situação atual:** os 80 defeitos encontrados estão corrigidos. A auditoria encontrou 60; os outros 20 (M17, M18, N13, N14,
T15 a T18, L10 a L15 e B10 a B15) vieram depois, da validação da v0.7 e do desenvolvimento das seguintes.

## Conclusão

A linguagem tem boa base: sintaxe coerente, checagem antes da execução, seis ambientes testados e
nenhuma dependência. Mas **não estava pronta para a v0.7**. Programas curtos e válidos derrubavam o
interpretador ou produziam resultado errado sem aviso. A suíte passava porque cobria os exemplos, e
não as combinações entre recursos.

Classificação: **CRÍTICO** impede confiabilidade ou segurança; **ALTO** compromete a evolução ou a
qualidade; **MÉDIO** precisa ser resolvido antes da 1.0; **BAIXO** é melhoria desejável.

## Defeitos encontrados

A descrição registra o que foi encontrado; a coluna "Situação", o estado atual. Cada defeito
planejado traz a versão em que será corrigido; as etapas estão no fim do documento.

### Memória e execução

| ID | Nível | Defeito | Situação |
|---|---|---|---|
| M1 | CRÍTICO | `retornar` dentro de `tentar` ou `capturar` deixa um tratador de erro inválido; o erro seguinte derruba o programa | Corrigido |
| M2 | CRÍTICO | `tentar` dentro de `capturar`, seguido de `relancar`, corrompe a memória | Corrigido |
| M3 | CRÍTICO | Reatribuir ou redeclarar uma variável que guarda função anônima libera o escopo ainda em uso | Corrigido |
| M4 | CRÍTICO | Duas funções com o mesmo nome corrompem a memória, inclusive funções `privado` de módulos diferentes | Corrigido |
| M5 | CRÍTICO | Remover itens da lista durante `para cada` lê memória já liberada | Corrigido |
| M6 | CRÍTICO | `caso Algo(x)` sobre `Algo` sem valor, ou com subpadrões demais, lê fora dos limites | Corrigido |
| M7 | CRÍTICO | `tarefa f()?` escreve fora da pilha de retorno | Corrigido |
| M8 | CRÍTICO | Mais de 256 funções, tipos ou métodos, 64 importações ou 8 parâmetros genéricos estouram vetores fixos | Corrigido |
| M9 | CRÍTICO | Aninhamento profundo no código-fonte estoura a pilha do parser e do checador | Corrigido |
| M10 | CRÍTICO | Liberar uma estrutura encadeada longa, ou imprimir uma lista que contém a si mesma, estoura a pilha | Corrigido |
| M11 | CRÍTICO | Ler de um canal ou dispositivo sem tamanho definido pode gravar além do espaço reservado (só por leitura do código) | Corrigido |
| M12 | ALTO | `retornar` de dentro de `se`, `para cada` ou `combinar` vaza escopo e valores: cerca de 500 MB em 300 mil chamadas | Corrigido |
| M13 | ALTO | Cada `tipo`, `Algo`, `Ok` ou `Erro` criado vaza o próprio nome | Corrigido |
| M14 | ALTO | Ciclos indiretos de referência nunca são liberados | Corrigido |
| M15 | MÉDIO | Valores temporários de uma expressão interrompida por erro ou `?` vazam, inclusive argumentos de funções | Corrigido |
| M16 | MÉDIO | Falta de memória encerra o processo; não há limite configurável | Corrigido |
| M17 | BAIXO | Comparar ou imprimir uma estrutura com centenas de milhares de níveis encerra o programa, mesmo dentro de `tentar` | Corrigido |
| M18 | MÉDIO | Em 32 bits, um bloco de memória que encolhe faz o limite de memória ser acusado sem motivo | Corrigido |

### Números

| ID | Nível | Defeito | Situação |
|---|---|---|---|
| N1 | CRÍTICO | `1_000` vale 1, embora o separador esteja documentado | Corrigido |
| N2 | CRÍTICO | O menor inteiro dividido por -1, e `aleatorio_inteiro` com a faixa completa, derrubam o programa | Corrigido |
| N3 | CRÍTICO | Soma, subtração e multiplicação que passam do limite dão a volta sem aviso | Corrigido |
| N4 | ALTO | Literal inteiro grande demais é trocado pelo valor máximo | Corrigido |
| N5 | ALTO | Inteiros grandes são comparados como ponto flutuante: 9007199254740993 é "igual" a 9007199254740992 | Corrigido |
| N6 | ALTO | `decimal` é ponto flutuante binário; precisão e escala são ignoradas | Corrigido |
| N7 | ALTO | `decimal` sem precisão não é reconhecido como tipo | Corrigido |
| N8 | ALTO | `1234567890.45` é impresso como `1.23457e+09` | Corrigido |
| N9 | MÉDIO | `%` entre decimais sempre acusa divisão por zero | Corrigido |
| N10 | MÉDIO | Divisão decimal por zero devolve `inf` | Corrigido |
| N11 | MÉDIO | No Windows, `aleatorio_inteiro` nunca passa de 32.768 valores | Corrigido |
| N12 | MÉDIO | `inteiro32` tem 64 bits | Corrigido |
| N13 | BAIXO | Comparar `inteiro` com `decimal` perde exatidão acima de 2^53 | Corrigido |
| N14 | MÉDIO | `raiz(-1)`, `log(0)` e potências enormes devolvem `nan` ou `inf`, em vez de erro | Corrigido |

### Sistema de tipos

| ID | Nível | Defeito | Situação |
|---|---|---|---|
| T1 | CRÍTICO | `caso Nada:` é lido como variável e casa com qualquer valor | Corrigido |
| T2 | CRÍTICO | Atribuição não confere o tipo: `x = "texto"` é aceito para `x: inteiro64` | Corrigido |
| T3 | CRÍTICO | Função com tipo de retorno pode terminar sem `retornar`, ou com `retornar` vazio, e devolver `nulo` | Corrigido |
| T4 | ALTO | `?` em função que não devolve `Opcional` nem `Resultado` é aceito | Corrigido |
| T5 | ALTO | Condição que não é booleana é aceita e vale sempre falso | Corrigido |
| T6 | ALTO | `<` e `>` entre textos dão sempre falso; comparar tipos diferentes é aceito | Corrigido |
| T7 | ALTO | Listas, `tipo`s e `Algo(1) == Algo(1)` nunca são iguais, nem a si mesmos | Corrigido |
| T8 | ALTO | Funções embutidas não têm argumentos conferidos antes da execução | Corrigido |
| T9 | ALTO | Genéricos definidos pelo usuário não são checados | Corrigido |
| T10 | ALTO | Função com mais de 64 variáveis no mesmo bloco acusa variável não definida | Corrigido |
| T11 | MÉDIO | Lista com elementos de tipos diferentes é aceita; índice de texto vale 0 | Corrigido |
| T12 | MÉDIO | Nome de tipo inexistente é aceito em anotações | Corrigido |
| T13 | MÉDIO | Métodos recusam valores padrão, argumentos nomeados e variáveis | Corrigido |
| T14 | MÉDIO | Função passada como valor não tem tipo | Corrigido |
| T15 | MÉDIO | A mensagem de tipos diferentes não mostra a diferença: `Lista<...>` contra `Lista<...>` | Corrigido |
| T16 | MÉDIO | `+` junta texto com número quando o tipo só é conhecido ao executar | Corrigido |
| T17 | MÉDIO | `?` não confere o tipo do erro que pode devolver | Corrigido |
| T18 | BAIXO | `para cada` sobre um texto só é recusado ao executar | Corrigido |

### Léxico, sintaxe e módulos

| ID | Nível | Defeito | Situação |
|---|---|---|---|
| L1 | ALTO | `não`, `senão` e `função`, com acento, não são reconhecidos | Corrigido |
| L2 | ALTO | `\"` aparece com a barra, e não há quebra de linha nem `{` literal em textos | Corrigido |
| L3 | ALTO | Em módulos, uma variável local com o nome de uma função do arquivo é confundida com ela | Corrigido |
| L4 | ALTO | Tipo de módulo não pode ser usado em anotação (`v: geo.Vetor`) | Corrigido |
| L5 | MÉDIO | Texto sem aspas de fechamento engole o resto do arquivo | Corrigido |
| L6 | MÉDIO | Erro dentro de `{...}` ou depois de texto com várias linhas aponta a linha errada | Corrigido |
| L7 | MÉDIO | O que sobra dentro de `{1 2 3}` é ignorado | Corrigido |
| L8 | MÉDIO | Declaração `privado` é visível para quem importa, e método de `tipo` privado não funciona | Corrigido |
| L9 | MÉDIO | Caminho de `importar` depende da pasta de onde o programa é executado | Corrigido |
| L10 | ALTO | O apelido de um módulo vale dentro de outros arquivos e passa na frente de variáveis: pode chamar a função errada, sem aviso | Corrigido |
| L11 | BAIXO | Número negativo não é aceito como padrão em `caso` | Corrigido |
| L12 | BAIXO | Arquivo que não está em UTF-8 é aceito, e os textos saem estragados | Corrigido |
| L13 | BAIXO | Variável com o nome de um `tipo` não o esconde ao ser chamada: `Q(1)` cria o tipo | Corrigido |
| L14 | ALTO | Um módulo enxerga funções e tipos de quem o importa: o que falta nele funciona por acaso, e uma função do programa troca a embutida que ele usa | Corrigido |
| L15 | MÉDIO | `privado` em um método não tem efeito | Corrigido |

### Biblioteca, tarefas e segurança

| ID | Nível | Defeito | Situação |
|---|---|---|---|
| B1 | MÉDIO | `tamanho("ação")` dá 6 e `maiusculo("ação")` dá `AçãO` | Corrigido |
| B2 | MÉDIO | Falha ao gravar (disco cheio) passa em silêncio | Corrigido |
| B3 | MÉDIO | `agora_ms` tem origens diferentes no Windows e nos demais sistemas | Corrigido |
| B4 | ALTO | Erro não capturado em uma tarefa encerra o programa inteiro | Corrigido |
| B5 | ALTO | Não há como esperar, cancelar ou receber o resultado de uma tarefa | Corrigido |
| B6 | ALTO | Todo programa tem acesso irrestrito a arquivos; não há permissões (os limites de memória e de tempo vieram na v0.11) | Corrigido |
| B7 | ALTO | Estado global e encerramento do processo em erros fatais impedem embutir o Enlace em outro sistema | Corrigido |
| B8 | ALTO | No Windows, `importar` não acha arquivos com acento no nome, e `relatório.txt` é gravado como `relatÃ³rio.txt` | Corrigido |
| B9 | MÉDIO | A saída que não vai para um terminal fica retida e se perde se o programa for interrompido | Corrigido |
| B10 | MÉDIO | Argumento de tipo errado em função embutida, percebido só ao executar, encerra o programa mesmo dentro de `tentar` | Corrigido |
| B11 | BAIXO | Erro vindo de função embutida ou dos argumentos de uma `Funcao` não informa a linha | Corrigido |
| B13 | MÉDIO | Erro de execução dentro de um módulo informa a linha, mas não o arquivo | Corrigido |
| B12 | MÉDIO | Os argumentos de `tarefa f(i)` só são calculados quando a tarefa começa: em um laço, todas recebem o último valor | Corrigido |
| B14 | MÉDIO | O limite de tempo não vale enquanto o programa é lido e conferido: um arquivo grande, ou módulos que importam módulos, passam dele sem parar | Corrigido |
| B15 | ALTO | Com as pastas limitadas, outro processo que troque uma pasta por um atalho no instante da abertura faz o programa ler ou criar um arquivo de fora | Corrigido |

## Avaliação por área

**Arquitetura.** As fases (léxico, sintaxe, tipos, execução) estão bem separadas em ordem, mas
dividem um arquivo e variáveis globais. O arquivo único ajudou a chegar até aqui; com o crescimento
previsto, vira obstáculo.

**Lexer, parser e árvore.** Simples e legíveis. Param no primeiro erro de sintaxe. A árvore atual
basta para as próximas versões: não há evidência que justifique uma representação intermediária.

**Tipos.** É o maior diferencial prometido e a área mais distante da promessa. A regra "na dúvida,
aceitar" é correta para o que não se sabe, mas estava sendo aplicada ao que se sabe.

**Memória.** Contagem de referências é uma escolha adequada, com regra de posse documentada. Os
defeitos se concentram onde `longjmp` salta sobre a limpeza.

**Execução.** Cada operação compara o nome do operador como texto e cada variável é procurada por
nome. Em um cálculo recursivo, `fib(25)`, o tempo
foi cerca de 80 vezes o do Python na mesma máquina. Há ganho barato antes de pensar em máquina virtual.

**Concorrência.** A troca de tarefas é sólida nos seis ambientes. Na data da auditoria, faltava o essencial para uso
real: esperar, receber resultado e cancelar. A v0.11 acrescentou os três.

**Segurança.** Não há isolamento. Hoje, executar um programa Enlace equivale a executar qualquer
programa com as permissões do usuário.

**Biblioteca.** 31 funções, sem mapas, datas ou JSON. Consistente nos nomes.

**Testes.** Boa repetição contra falhas intermitentes. Faltavam casos negativos, sanitizadores,
fuzzing e um segundo compilador na integração contínua.

## O que preservar

- Português como sintaxe, incluindo mensagens de erro.
- "Se há erro de tipo, nada é executado", com todos os erros de uma vez.
- `Opcional` e `Resultado` em vez de valores nulos.
- Nenhuma dependência além da biblioteca padrão, e nenhuma função obsoleta.
- Programas atuais que são corretos.

## O que redesenhar

- Números: tipo decimal exato, com precisão, escala, arredondamento e limite definidos.
- Genéricos e tipo de função, com parâmetros de verdade.
- Estado do interpretador, reunido em um contexto por instância.
- Módulos, com espaço de nomes próprio e caminho relativo ao arquivo.

## Riscos

| Risco | Efeito | Tratamento |
|---|---|---|
| Decimal exato muda programas existentes | Quebra de compatibilidade | Entra antes da 1.0 |
| Coletor de ciclos com raiz esquecida | Uso de memória liberada | Só depois de sanitizadores na integração |
| Dividir o arquivo junto com mudanças de comportamento | Regressão difícil de localizar | Divisão em commits sem mudança de comportamento |
| Paralelismo com trava global | Ganho pequeno por muita complexidade | Medir e comparar com instâncias isoladas |
| Checador mais rígido recusa programa válido | Perda de confiança | Todo caso novo tem teste positivo e negativo |

## Plano priorizado

| Etapa | Conteúdo | Critério de aceitação |
|---|---|---|
| **v0.7 Confiança** | Defeitos marcados como "Corrigido" | Cada correção com teste de regressão; suíte repetida 80 vezes nos seis ambientes; sanitizadores e segundo compilador na integração |
| **v0.8 Base** | Fuzzing contínuo, contexto sem estado global, código em arquivos separados | Duas instâncias no mesmo processo sem interferência; nenhuma queda em uma hora de fuzzing |
| **v0.9 Números** | Decimal exato e larguras de inteiro | `0.1 + 0.2 == 0.3`; regras de arredondamento e limite especificadas e testadas |
| **v0.10 Tipos** | Genéricos reais, interfaces, tipo de função, imutabilidade | Misturar tipos em `Pilha<T>` é erro antes da execução |
| **v0.11 Memória** | Ciclos, limites, falhas de alocação, módulos isolados | Memória estável em programa que cria ciclos sem parar |
| **v0.12 Incorporação** | API em C e permissões | Um programa em C e outro em Lazarus executam uma regra e tratam seus erros |
| **v0.13 Dia a dia** | Identidade dos módulos, laços, argumentos e teclado | Cada regra testada nos três sistemas; ERP Lab sem os contornos anteriores |
| **v1.0 Estabilidade** | Especificação independente do interpretador e compromisso de compatibilidade | Especificação completa, conferida por testes próprios |

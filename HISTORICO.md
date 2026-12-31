# Histórico do Enlace

O que foi construído em cada fase até aqui. Para o que vem depois, veja as [versões](https://assisdantas.github.io/enlace/versoes/).

## Base: checador de tipos e listas multilinha

### 1. Checador de tipos estático

Antes de executar qualquer instrução, o interpretador roda uma passada
completa de checagem de tipos sobre a árvore sintática inteira. Se
encontrar problema, **nada é executado** — todos os erros são reportados
de uma vez, com número de linha, e o programa sai com código 1.

O que é pego hoje:
- variável ou função usada sem ter sido definida (typo em nome);
- número de argumentos errado em chamada de função ou construtor de `tipo`;
- `inteiro` operado com `decimal` sem conversão explícita (`+`, `-`, `*`,
  `/`, `%`);
- acesso a campo que não existe num `tipo` (struct);
- `combinar` não exaustivo sobre `Opcional`/`Resultado` (falta `Algo`/`Nada`
  ou `Ok`/`Erro`, sem curinga `_` cobrindo o resto);
- operador `?` usado em algo que não é `Opcional`/`Resultado`.

Veja `examples/07_com_erros.enlace` — um programa com 6 erros de propósito
diferentes. Rodando:

```bash
./enlace examples/07_com_erros.enlace
```

produz os 6 erros com linha exata, e código de saída 1, **sem imprimir
nada** — nenhuma instrução chega a rodar. É a demonstração concreta da
promessa da especificação: "mecanismos que previnem falhas críticas antes
mesmo do programa rodar".

**Limitações conscientes desta primeira versão do checador**: compatibilidade
de tipo é "frouxa" quando a inferência não tem certeza (evita bloquear
código válido por falso positivo); não há checagem de ownership/uso-após-
-mover ainda; genéricos aninhados profundos (`Lista<Opcional<Lista<T>>>`)
são checados só estruturalmente, sem unificação completa.

### 2. Lexador aceita listas multi-linha

Antes, `[...]` precisava caber numa linha só (mesma limitação do
tokenizador do Python). Agora o lexador rastreia a profundidade de `()` e
`[]` abertos: enquanto profundidade > 0, quebras de linha não fecham a
linha lógica nem dependem de indentação — exatamente como Python/JS fazem
dentro de parênteses. Veja `examples/06_lista_multilinha.enlace`.

## Gerenciamento de memória e listas mutáveis (Fase 1 do roadmap)

- **Reference counting**: `Value`/`Env` deixaram de vazar tudo. Strings e o bloco
  compartilhado de lista/struct/tagged (`RcList`) são refcontados; escopos de bloco
  (`se`/`enquanto`/`para cada`/`combinar`) são liberados a cada iteração, não só no fim
  da função — um laço de milhões de iterações roda com memória estável. Duas lacunas
  conscientes (ciclos de referência, e blocos ativos no momento de um `retornar`
  antecipado) estão documentadas em `projeto/ARQUITETURA.md`.
- **Listas agora mutam**: `adicionar(lista, valor)`, `remover(lista, indice)`,
  `lista[i] = valor`, `ordenar(lista)`, `inverter(lista)` — todas in-place, visíveis em
  qualquer alias da mesma lista (mutação por referência compartilhada).
- **Stdlib básica**: builtins de texto (`maiusculo`, `minusculo`, `aparar`, `contem`,
  `substituir`, `dividir_texto`, `unir_texto`) e matemática (`abs`, `piso`, `teto`,
  `arredondar`, `raiz`, `potencia`, `minimo`, `maximo`), registrados numa tabela central
  (`BUILTINS[]` em `enlace.c`) — adicionar um builtin novo é uma linha só.
- **Bug corrigido**: `inteiro / inteiro` agora produz `inteiro` truncado tanto em tempo
  de execução quanto no checador de tipos (antes o valor real era `decimal` mas o tipo
  inferido dizia `inteiro`).

Isso é a Fase 1 de um roadmap maior; as Fases 2 a 7 estão descritas a seguir.

## Funções de primeira classe (Fase 2 do roadmap)

- **Closures de verdade**: `func(x: inteiro64) -> inteiro64: x + base` como expressão
  fecha sobre o `Env` vivo do escopo onde aparece — captura variável local, sobrevive ao
  retorno da função que a criou. Corpo é sempre uma única expressão com retorno
  implícito (sem forma de bloco — ver `projeto/ARQUITETURA.md` pro porquê).
- **Ciclo de auto-captura resolvido**: guardar um fecho na própria variável do escopo que
  ele fecha (o padrão mais comum) não vaza mais — tratado como caso especial na
  contagem de referência (ciclos indiretos entre dois fechos continuam não detectados).
- **Argumentos nomeados, valores default e varargs**: tanto em chamada de função quanto
  em construção de `tipo` (campos nomeados, inclusive fora de ordem).

Ver `examples/09_closures.enlace`.

## Métodos e generics de usuário (Fase 3 do roadmap)

- **Métodos em `tipo`**: `func nome(self: TipoDono, ...) em TipoDono:` — chamado como
  `instancia.nome(args)`, reaproveitando a sintaxe `em` que antes era só aceita e
  descartada. `self` é um parâmetro explícito comum, não palavra reservada.
- **`tipo` genérico**: `tipo Pilha<T>(itens: Lista<T>)` — `T` vira compatível com
  qualquer tipo dentro dos campos desse `tipo`; não há unificação real nem propagação
  do parâmetro genérico pra métodos declarados separadamente (ver "Tipos com
  parâmetro" em `LINGUAGEM.md`).

Ver `examples/10_metodos_e_generics.enlace`.

## Módulos (Fase 4 do roadmap)

- `importar "caminho/arquivo.enlace" como apelido` no topo do arquivo — funções e `tipo`s
  do arquivo importado ficam acessíveis como `apelido.nome`. Caminho resolvido relativo
  ao diretório de trabalho do processo. Importação cíclica é erro fatal de parse.

Ver `examples/11_modulos.enlace` + `examples/lib_geometria.enlace`.

## Tratamento de erro genérico (Fase 5 do roadmap)

- `tentar: bloco capturar erro: bloco` — captura exceções lançadas dentro do `tentar`,
  mesmo vindas de várias chamadas de função abaixo. Convertidos de fatal (`exit(1)`) pra
  capturável: índice fora dos limites, campo/método inexistente, `combinar` não
  exaustivo, `'para cada'` sobre não-lista, valor não chamável, e divisão/módulo inteiro
  por zero (bug novo corrigido — antes disso podia derrubar o processo com `SIGFPE`).
  Erros de contrato de builtin e do próprio interpretador continuam sempre fatais.
  O vazamento de `Env` por chamada atravessada, que existia nesta fase, foi corrigido na
  Fase 7.

Ver `examples/12_tentar_capturar.enlace`.

## Concorrência cooperativa (Fase 6 do roadmap)

- `tarefa expr` enfileira uma nova tarefa (corrotina com pilha C própria) sem rodar na hora; `ceder` devolve o processador pro
  escalonador round-robin, que retoma a próxima tarefa pronta exatamente de onde ela
  parou. `principal()` roda como só mais uma tarefa — quando termina, o processo sai na
  hora e tarefas pendentes são abandonadas (igual goroutine em Go sem `WaitGroup`).
- Cooperativo numa única thread, não paralelismo real — por isso o reference counting da
  Fase 1 continua seguro sem operações atômicas: só uma tarefa roda por vez, o mundo só
  muda entre um `ceder` e o próximo.
- A primeira versão usava `ucontext.h` em Linux e macOS. Por estar obsoleto, foi trocado
  antes da v0.7 por uma troca de pilha própria.

Ver `examples/13_tarefas.enlace`.

## Fase 7 — correções e lacunas de baixo risco

- **Vazamento do `tentar/capturar` corrigido**: de ~350MB pra ~21MB no mesmo teste de 200
  mil lançamentos através de 3 níveis de chamada.
- **`relancar`**: propaga o erro capturado pro `tentar` externo seguinte, só dentro de um
  bloco `capturar`.
- **Slicing de lista**: `lista[ini:fim]`, `lista[:fim]`, `lista[ini:]`, `lista[:]` — cria
  lista nova, índices fora dos limites são recortados em vez de erro.
- **Stdlib maior**: `ler_arquivo_texto`/`escrever_arquivo_texto`, `agora_ms`,
  `aleatorio`/`aleatorio_inteiro`, `seno`/`cosseno`/`log`/`log10`.
- **`privado`**: `privado func`/`privado tipo` não é exportado por `importar` (continua
  chamável por nome comum dentro do próprio arquivo).

Ver `examples/14_fase7.enlace` + `examples/lib_privado.enlace`.

## Auditoria e correções da v0.7

A [auditoria](https://assisdantas.github.io/enlace/auditoria/) encontrou falhas que os exemplos não revelavam. Principais
mudanças para quem escreve programas:

- **`caso Nada:`** agora é o construtor. Antes, em primeiro lugar, casava com qualquer valor.
- **Checador mais completo**: atribuições, condições, comparações, listas, funções embutidas e
  retorno em todos os caminhos. Alguns programas que rodavam com um erro escondido agora são
  recusados.
- **Inteiros não dão mais a volta**: passar do limite é erro capturável. `1_000` vale mil.
- **`==` compara o conteúdo** de listas e `tipo`s; `<` e `>` também ordenam textos.
- **Acentos nas palavras-chave** (`não`, `senão`, `função`), em `maiusculo` e em `tamanho`.
- **Nomes que só diferem no acento** (`preço` e `preco`) no mesmo lugar são recusados, e o erro
  sugere o nome certo.
- **Nomes de arquivo com acento no Windows**, em `importar` e ao ler ou gravar arquivos.
- **`importar` parte da pasta do arquivo que importa**, e não mais da pasta em que o programa é executado.
  Quem escrevia o caminho desde a raiz do projeto precisa ajustá-lo. Ler e gravar arquivos não mudou.
- **Argumentos errados percebidos só ao executar**, em funções embutidas e em `Funcao`, agora podem ser capturados com
  `tentar`. Antes, encerravam o programa.
- **O apelido de um módulo** vale só no arquivo que o declara. Antes, podia trocar uma chamada dentro de outro módulo.
- **`tarefa f(i)` calcula os argumentos ao agendar.** Antes, tarefas criadas em um laço recebiam todas o último valor.
- **`+` entre texto e número** é erro também quando o tipo só é conhecido ao executar, e `?` confere o tipo do erro.
- **Mensagens de tipo completas**: `Lista<inteiro>` contra `Lista<texto>`, em vez de `Lista<...>` nos dois lados.
- **Escapes em textos**: `\n`, `\t`, `\"`, `\\`, `\{` e `\}`.
- **`privado` de verdade**, e tipos de módulos em anotações (`geo.Vetor`).
- **Memória**: sair de um bloco com `retornar`, `?` ou erro não vaza mais. O teste que chegava a
  600 MB fica em 1,1 MB.
- **Referência refeita** e publicada no [site](https://assisdantas.github.io/enlace/referencia/). Todos os exemplos
  são executados a cada alteração. Ela dizia, por engano, que `+` juntava texto com número: só junta
  texto com texto; para o resto, use `"{valor}"`.
- **Licença**: de GPL 3.0 para Mozilla Public License 2.0, para que o Enlace possa ser usado dentro de
  sistemas fechados.

## v0.8: base para editores e para outros programas

- **`enlace --verificar`** confere um programa sem executá-lo. Cada erro vem com arquivo, linha e um código fixo, e
  `--formato json` entrega o resultado a outros programas.
- **Erros de funções embutidas** e dos argumentos de uma `Funcao` também informam a linha. Quem compara o texto capturado
  por `tentar` precisa considerar o começo `linha N:`.
- **Erros percebidos antes de executar:** `para cada` sobre algo que não é lista, e variável com o nome de um `tipo` ou de
  `Algo`, `Nada`, `Ok` e `Erro`. O programa que fazia isso precisa trocar o nome.
- **Arquivo que não está em UTF-8** é recusado, com a linha. Antes, os textos saíam estragados.
- **Número negativo em `caso`**: `caso -1:`.
- **Vários programas no mesmo processo**, em sequência ou em threads diferentes, sem um interferir no outro. O erro de um não
  encerra os outros, e toda a memória é devolvida no fim. Por enquanto é interno: a biblioteca para outros sistemas vem na v0.12.
- **Extensão do VS Code** com erros enquanto se digita, sugestões, navegação e formatação.
- **Chamadas de função de 2 a 3 vezes mais rápidas no Windows.** No Linux, a v0.8 ficou de 4% a 14% mais lenta que a v0.7. A mesma correção eliminou a causa de um defeito intermitente
  de memória que antes era só contornado.
- **Interpretador dividido em partes**, na pasta `src/`. O comando para compilar mudou: `gcc -std=c11 -O2 -o enlace src/*.c -lm`.
- **`--formatar`:** arruma recuos, espaços e linhas em branco de um programa, sem mudar o que ele faz nem perder comentários.
- **Parâmetros e campos agrupados:** `func soma(a, b: inteiro64)` e `tipo Ponto(x, y: decimal)`, com o tipo escrito uma vez.
- **Saída na hora:** cada `imprimir` chega a quem lê a saída enquanto o programa ainda roda, e não se perde se ele for interrompido.
- **`--analisar` e `--descrever-linguagem`**, para editores: cada nome do programa, onde é declarado e usado, e o tipo; funciona com o
  programa incompleto e com arquivos não salvos. Os erros de `--verificar --formato json` ganharam a coluna.
- **Vários erros de escrita de uma vez**, no programa e nos módulos, sem repetir os que são só consequência de outro.
- **Arquivo nos erros de módulos:** todo erro que nasce em um arquivo importado diz o arquivo antes da linha.
- **Teste contínuo com programas malformados**, aos milhares, e com falta de memória em cada ponto dos programas da suíte.
- **Mensagens de indentação e de caractere inesperado** começam pela linha, como as outras.

## v0.9: números

- **`decimal` exato:** `0.1 + 0.2 == 0.3`. Guarda até 38 dígitos, e o que passa disso é arredondado ou, na parte inteira, é erro. Os
  resultados mostram todos os dígitos: `1.0 / 3.0` aparece com 38 casas, onde antes eram 15.
- **`decimal(P, E)` e `inteiro32` valem de verdade:** arredondam ou recusam ao guardar em variável, parâmetro, campo ou resultado.
  Entre `<` e `>` são recusados por enquanto; o programa que os usava ali precisa trocar por `decimal` ou `inteiro`.
- **Arredondamento à escolha:** `arredondar`, `piso` e `teto` aceitam a quantidade de casas, e chegaram `arredondar_par` e `truncar`.
- **Tipo `data`**, com `hoje`, `somar_dias`, `somar_meses`, `dias_entre`, `data_de_texto` e `formatar_data`.
- **Texto e número:** `inteiro_de_texto`, `decimal_de_texto` e `formatar`, que escreve `1.234,50`.
- **Contas sem resultado** são erros: `raiz(-1)`, `log(0)`, potências enormes. `nan` e `inf` deixaram de existir.
- **`raiz`** e **`potencia`** com expoente inteiro também são exatas, até 38 dígitos.
- **Inteiro com decimal** são comparados sem perda.
- **Número com mais de 38 dígitos** no código é recusado.
- **Recursão mais econômica:** cada nível usa cerca de 20% menos memória de pilha que na v0.8.
- **O ERP Lab usa `decimal` e `data`**, e deixou de precisar de calendário, moeda e leitura de números próprios.
- **`testes/numeros.py`** confere contas e datas sorteadas com as do Python.

## v0.10: tipos

- **Tipos com parâmetro conferidos:** o `T` de `tipo Pilha<T>(...)` vale nos campos e nos métodos, e misturar tipos é erro antes de executar.
  Em `Pilha([])`, o primeiro uso define o que ela guarda.
- **Funções e métodos com parâmetro de tipo:** `func primeiro<T>(itens: Lista<T>) -> T`.
- **Limites dentro de listas e tipos:** `Lista<decimal(10, 2)>` e `Pilha<inteiro32>`. O limite acompanha a lista por qualquer variável.
- **Tipo de função:** `func(inteiro) -> texto` confere a função passada e cada chamada dela. `Funcao` continua aceitando qualquer uma.
- **Valores fixos:** `fixo x := ...` declara um valor que não muda, nem por dentro.
- **Interfaces:** `interface Nome:` lista métodos, e qualquer `tipo` que os tenha serve onde ela é pedida. `func f<T: Nome>(x: T)`
  exige isso de um parâmetro de tipo. Quando um tipo não serve, a mensagem diz qual método falta.
- **Cópia completa:** `copiar(x)` copia uma lista ou um `tipo` com tudo o que há dentro.
- **Variáveis agrupadas:** `var a, b: inteiro64 = 0` dá o mesmo valor inicial a várias variáveis, e cada uma tem o seu.
- **Memória:** uma função anônima que não usa variáveis de fora não prende mais o lugar onde foi criada. Guardá-la em um `tipo` podia
  deixar memória presa até o fim do programa.
- **`fixo` e `interface` continuam servindo de nome,** como em `tipo Custo(fixo, variavel: decimal)`. Se faltar o nome depois delas, a mensagem diz.
- **Editor:** os parâmetros dos métodos de uma interface não aparecem mais nas sugestões do resto do arquivo.
- **Mensagens:** ao criar um valor com o tipo já declarado, como em `var c: Caixa<texto> = Caixa(1)`, o erro aponta o argumento.

## v0.11: memória

- **Valores em círculo são liberados** com o programa rodando. Criar um milhão de pares que se referem um ao outro ocupava 1,1 GB; agora
  ocupa 20 MB, no mesmo tempo.
- **Um erro não deixa mais memória para trás:** o que uma expressão já tinha calculado é liberado quando um erro ou `?` a interrompe.
- **Textos com valores dentro**, como `"{nome}: {total}"`, são montados com menos cópias.
- **Limites de uso:** `enlace --memoria 256 --tempo 10 programa.enlace` encerra o programa que passar de 256 MB ou de 10 segundos, com o código 3.
- **Estruturas com qualquer número de níveis** podem ser comparadas e impressas, e antes encerravam o programa. Isso inclui comparar listas que contêm a
  si mesmas. Quando as mesmas partes aparecem muitas vezes, a comparação passou de anos a milissegundos.
- **Tarefas com resultado:** `var t := tarefa f(x)` guarda uma `Tarefa<T>`, `esperar(t)` dá o resultado e `cancelar(t)` impede que ela continue. Uma
  tarefa pode ir em listas, campos e argumentos, e várias podem esperar a mesma. Uma espera em círculo é um erro, e não um programa parado.
- **Um erro em uma tarefa não encerra mais o programa.** Ele chega a quem usar `esperar`. Se ninguém o recebeu, aparece como
  `erro na tarefa da linha 12: ...`, e o código de saída continua sendo 1.
- **Uma tarefa não prende mais as variáveis de quem a criou**, só os próprios argumentos.
- **Módulos isolados:** um módulo não enxerga mais as funções e os tipos de quem o importa. Antes, um nome que faltava nele funcionava por acaso, se
  existisse no programa. Agora é erro antes de executar, e o módulo precisa declarar, importar ou receber por argumento o que usa.
- **Uma função sua com nome de embutida**, como `tamanho`, não muda mais o que os módulos importados chamam.
- **`privado` vale para métodos:** antes não tinha efeito neles. Um método privado só é chamado no próprio arquivo, e não conta para uma interface.
- **Apelido repetido** no mesmo arquivo é erro: os dois módulos se misturavam.
- **Programas grandes ficam mais rápidos:** o custo de uma chamada não cresce mais com a quantidade de funções, métodos e tipos do programa.
- **`ordenar` igual em todos os sistemas**, inclusive na posição de valores que empatam.

## v0.12: integração

- **Permissões:** `enlace --ler dados --gravar relatorios programa.enlace` só deixa o programa ler e gravar nessas pastas. `--restrito`
  não deixa mexer em nenhum arquivo. Sem essas opções, nada muda.
- **Enlace dentro de outros programas:** uma biblioteca em C carrega um programa, chama as funções dele com valores e devolve o resultado ou a mensagem de erro.
  Um erro na regra não derruba o sistema, e nenhum arquivo é acessível sem autorização. O guia está em [INTEGRACAO.md](INTEGRACAO.md).
- **Exemplos de integração** em C, Python e Lazarus, com uma unidade Pascal e um módulo Python prontos para copiar.
- **O ERP Lab dentro de outro programa:** uma loja em Python e um caixa em C usam as regras dele, e a demonstração roda só com as permissões de que precisa.
- **Corrigido:** compilado para 32 bits e com `--memoria`, o Enlace podia dizer que o limite tinha sido passado sem que fosse verdade. Os pacotes, de 64 bits, não
  tinham o defeito.

## v0.13: dia a dia

- **`--tempo` vale também antes de o programa começar:** a leitura, os módulos e a conferência param no limite, com o mesmo código 3. Antes, só a execução
  parava. O mesmo vale para `enlace_limitar`, na biblioteca.
- **Pastas autorizadas à prova de trocas:** com `--ler`, `--gravar` ou `--restrito`, outro processo que trocasse uma pasta por um atalho no instante da abertura
  fazia o programa ler ou criar arquivos fora dali. Agora o acesso é recusado, e nada é criado. Se a própria pasta autorizada for movida,
  ou se outra tomar o lugar dela, os acessos seguintes também são recusados.
- **Módulos por atalhos:** um módulo aberto por um atalho do sistema importa a partir da pasta em que ele realmente está, e um círculo que passe por atalhos é
  reconhecido. Cada arquivo é lido uma vez, por mais que seja importado.
- **Um arquivo é um módulo só:** dois arquivos que importam o mesmo recebem os mesmos tipos e funções, por qualquer caminho e com qualquer apelido. Antes, cada
  importação criava tipos incompatíveis, e o programa crescia a cada nível. Com isso, `==` entre valores iguais, ou entre a mesma função, obtidos por apelidos
  diferentes passa de `falso` a `verdadeiro`. Cem módulos em dez camadas, que antes não terminavam de carregar, carregam em menos de um décimo de segundo.
- **O nome de um tipo não leva mais o apelido:** `imprimir` mostra `Produto(1)`, e não `p.Produto(1)`, e as mensagens de erro também. Se o programa tiver dois tipos com
  o mesmo nome, a mensagem diz o arquivo de cada um: `Produto (vendas/produto.enlace)`. A ordem das importações não muda a saída nem os erros, e um círculo é
  mostrado em todos os `importar` que fazem parte dele.
- **Módulos na [biblioteca](INTEGRACAO.md#tipos-de-módulos):** `enlace_chamar` e `enlace_novo_tipo` aceitam vários apelidos, como `vendas.p.Produto`. A função nova
  `enlace_endereco` diz como criar outro valor do mesmo `tipo` de um que foi recebido, e as classes em Python e em Lazarus também a têm.
- **`enlace_nome` devolve o nome sem o apelido:** `Produto`, e não `p.Produto`. Quem passava esse texto a `enlace_novo_tipo` deve usar `enlace_endereco`.
- **`parar` e `continuar`:** sair de um laço ou passar à próxima volta, em `enquanto` e `para cada`. Não são palavras reservadas: quem já usa os nomes não muda nada.
- **Remover itens da lista que está sendo percorrida é erro.** Antes, `para cada` pulava itens em silêncio. Vale também para `ordenar` e `inverter`, para mudanças feitas
  em funções chamadas pelo laço ou por outra tarefa, e quando a lista termina com o mesmo tamanho. `tentar` captura o erro. **Muda programas que faziam isso:**
  percorra `copiar(lista)`, ou saia do laço com `parar` logo depois de remover. Acrescentar e trocar itens continua permitido.
- **`escopo` deixa de ser palavra reservada** e pode dar nome a variáveis, funções, campos e tipos. A forma antiga `tipo escopo Nome(...)`, que não tinha efeito, passa a
  ser erro: escreva `tipo Nome(...)`.
- **`argumentos()` e `ler_linha()`:** o programa recebe o que foi escrito depois do nome dele, e lê o que é digitado ou redirecionado, com qualquer acento no Windows, no
  Linux e no macOS. Antes, escrever algo depois do arquivo mostrava a ajuda; agora isso vai para o programa, e as opções do Enlace precisam vir antes.
- **"Você quis dizer...?" para qualquer engano de digitação**, e não só de acento: em variáveis, funções, campos, tipos, módulos e nas palavras da linguagem.
- **Executar um módulo explica o que fazer:** a mensagem diz que o arquivo não tem `principal` e é usado por outro programa. No VS Code, a extensão oferece os programas
  que o importam.

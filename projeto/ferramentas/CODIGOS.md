# Códigos de erro

Gerado de `src/` por `testes/paginas.py`; não edite. `…` é a parte que muda.

Um código não muda de sentido nem é reaproveitado; a mensagem pode melhorar ([D33](../DECISOES.md)).

| Código | Mensagem |
|---|---|
| `E1001` | `indentação profunda demais` |
| `E1002` | `indentação inconsistente` |
| `E1003` | `texto sem aspas de fechamento` |
| `E1004` | `caractere inesperado '…'` |
| `E1005` | `'\…' não é um escape conhecido (use \\ para uma barra invertida)` |
| `E1006` | `falta '}' no texto (use \{ para uma chave literal)` |
| `E1007` | `'{}' vazio no texto (use \{ para uma chave literal)` |
| `E1008` | `só uma expressão é aceita entre '{' e '}'` |
| `E1009` | `número grande demais para inteiro64: …` |
| `E1010` | `número com mais de … dígitos: …` |
| `E1011` | `o arquivo precisa ser salvo em UTF-8` |
| `E2001` | `código aninhado demais` |
| `E2002` | `esperado …` |
| `E2003` | `parâmetro '...' variádico precisa ser o último` |
| `E2004` | `declaração de topo inesperada…` |
| `E2005` | `expressão inesperada` |
| `E2006` | `chamada com mais de … argumentos` |
| `E2007` | `parâmetro com '...' ou valor padrão precisa ser declarado sozinho, com o próprio tipo` |
| `E2008` | `decimal(P, E) precisa de P entre 1 e …, e de E entre 0 e P` |
| `E2009` | `uma interface só tem métodos sem corpo, como 'func nome() -> texto'` |
| `E2010` | `um método de interface não tem '...' nem valor padrão` |
| `E2011` | `um método de interface não tem corpo: ele é escrito em cada tipo` |
| `E2012` | `para dar o mesmo valor a várias variáveis, declare o tipo, como em 'var a, b: inteiro = 0'` |
| `E2013` | `para dar o mesmo valor a várias variáveis, use '=' depois do tipo, e não ':='` |
| `E2014` | `falta o nome da variável, como em 'fixo x := 1'` |
| `E2015` | `falta o nome da interface, como em 'interface Nome:'` |
| `E2016` | `para guardar uma tarefa, 'tarefa' precisa de uma chamada, como em 'tarefa f(x)'` |
| `E2017` | `'escopo' não é mais aceita antes do nome; escreva 'tipo …(...)'` |
| `E2018` | `não há um módulo com o apelido '…' neste arquivo…` |
| `E3001` | `já existe '…'; '…' só muda o acento` |
| `E3002` | `tipo não existe: '…'…` |
| `E3003` | `… '…' não tem '…'…` |
| `E3004` | `tipo '…' não tem campo nem método '…'…` |
| `E3005` | `função ou variável não definida: '…'…` |
| `E3006` | `variável não definida: '…'…` |
| `E3007` | `tipo '…' não tem campo '…'…` |
| `E3008` | `… não tem campo '…'…` |
| `E3009` | `'…' não pode ser usado como padrão; os construtores são Algo, Nada, Ok e Erro` |
| `E3010` | `'…' é uma função e não pode ser trocada` |
| `E3011` | `parâmetro repetido: '…'` |
| `E3012` | `… '…' repete o nome usado na linha …` |
| `E3013` | `… '…' só muda o acento de '…', da linha …` |
| `E3014` | `campo repetido em '…': '…'` |
| `E3015` | `campos de '…' só diferem no acento: '…' e '…'` |
| `E3016` | `método '…' declarado 'em …', mas '…' não é um tipo conhecido` |
| `E3017` | `'…' é o nome de um tipo; escolha outro nome para a variável` |
| `E3018` | `'…' é um construtor da linguagem; escolha outro nome para a variável` |
| `E3019` | `'…' já é o nome de um tipo; escolha outro para o parâmetro` |
| `E3020` | `parâmetro de tipo repetido em '…': '…'` |
| `E3021` | `'…' só vale na declaração de '…' e nos métodos dele` |
| `E3022` | `'…' já é um parâmetro de '…', e vale neste método sem ser declarado` |
| `E3023` | `'…' é uma interface, e não recebe métodos com 'em'` |
| `E3024` | `método repetido em '…': '…'` |
| `E3025` | `variável repetida na mesma declaração: '…'` |
| `E3026` | `o método '…' de '…' é privado: só pode ser usado no arquivo dele` |
| `E4001` | `… precisa ser booleano, mas é …` |
| `E4002` | `… precisa ser inteiro, mas é …` |
| `E4003` | `a lista guarda …, mas recebeu ……` |
| `E4004` | `'…' entre … e …: os tipos são diferentes` |
| `E4005` | `'…' só compara números, textos ou datas entre si, não … e …` |
| `E4006` | `'…' entre … e … sem conversão explícita — use decimal(x) ou trate um dos dois` |
| `E4007` | `operador '…' não se aplica entre … e …` |
| `E4008` | `'-' não se aplica a …` |
| `E4009` | `lista de … com um item ……` |
| `E4010` | `… não aceita índice, só lista` |
| `E4011` | `… não aceita fatia, só lista` |
| `E4012` | `operador '?' requer Opcional/Resultado, mas expressão é do tipo …` |
| `E4013` | `'?' não pode ser usado direto em 'tarefa': não há função de onde retornar` |
| `E4014` | `'?' exige que a função devolva Opcional ou Resultado, mas ela declara -> …` |
| `E4015` | `'?' sobre … numa função que devolve …` |
| `E4016` | `caso … nunca casa com …` |
| `E4017` | `caso '…' nunca casa com …` |
| `E4018` | `'combinar' não exaustivo: faltam os casos '…' e/ou '…' (ou um curinga '_')` |
| `E4019` | `'…' declarada como …, mas recebeu ……` |
| `E4020` | `só é possível atribuir a uma variável, um campo ou um item de lista` |
| `E4021` | `……… é …, mas recebeu ……` |
| `E4022` | `'retornar' devolve …, mas a função declara -> ……` |
| `E4023` | `'retornar' sem valor, mas a função declara -> …` |
| `E4024` | `'relancar' só pode ser usado dentro de um bloco 'capturar'` |
| `E4025` | `valor padrão de '…' deveria ser …, mas é …` |
| `E4026` | `função '…' declara -> …, mas pode terminar sem 'retornar'` |
| `E4027` | `'para cada' percorre uma lista, mas recebeu …` |
| `E4028` | `… não pode ser usado em um tipo de função; use …` |
| `E4029` | `uma data não pode ser alterada; crie outra com data(ano, mes, dia)` |
| `E4030` | `'…' recebe … tipo(s) entre '<' e '>', mas há …` |
| `E4031` | `'…' não recebe tipos entre '<' e '>'` |
| `E4032` | `'…' é fixo e não pode receber outro valor` |
| `E4033` | `'…' é fixo, e o que ele guarda não pode ser alterado; copiar(…) cria outro, que pode` |
| `E4034` | `'…' de '…' precisa cumprir …, e … não cumpre…` |
| `E4035` | `'…' só pode exigir uma interface, e … não é uma` |
| `E4036` | `… não pode ser usado em uma interface: o limite é de cada tipo que a cumpre` |
| `E4037` | `… pode guardar uma …, que não pode ser copiada para cada variável; declare uma de cada vez` |
| `E4038` | `'…' só pode ser usado dentro de um laço, 'enquanto' ou 'para cada'` |
| `E5001` | `'…' de '…' informado duas vezes` |
| `E5002` | `'…' de '…' espera …, recebeu ……` |
| `E5003` | `falta '…' na chamada de '…'` |
| `E5004` | `… '…' espera pelo menos … argumento(s), recebeu …` |
| `E5005` | `… '…' espera … argumento(s), recebeu …` |
| `E5006` | `… '…' espera entre … e … argumentos, recebeu …` |
| `E5007` | `'…' não aceita argumento nomeado` |
| `E5008` | `função '…' espera … argumento(s), recebeu …` |
| `E5009` | `argumento … de '…' espera …, recebeu …` |
| `E5010` | `'…' precisa de dois números do mesmo tipo — use decimal(x)` |
| `E5011` | `'…' aceita no máximo … valor(es), recebeu …` |
| `E5012` | `valor do tipo … não pode ser chamado como função` |
| `E5013` | `caso '…' recebeu … nome(s) entre parênteses` |
| `E5014` | `'principal' não recebe parâmetros` |
| `E5015` | `método '…' precisa receber a instância como primeiro parâmetro` |
| `E5016` | `função '…' espera entre … e … argumentos, recebeu …` |
| `E5017` | `método '…' é só de …, não de …` |
| `E5018` | `… não pode ser chamada com … argumento(s)` |
| `E5019` | `o argumento … de … recebeu …` |
| `E5020` | `uma função guardada como … não aceita argumento nomeado` |
| `E5021` | `'…' é chamado pela interface '…', e não aceita argumento nomeado` |
| `E5022` | `'…' é uma interface, e não cria valores: chame um tipo que a cumpra` |
| `E6001` | `importação cíclica envolvendo '…'` |
| `E6002` | `não foi possível abrir '…'` |
| `E6003` | `falha ao ler '…'` |
| `E6004` | `'…' não é um arquivo de texto` |
| `E6005` | `função 'principal' não encontrada` |
| `E6006` | `não foi possível abrir '…' para gravar` |
| `E6007` | `falha ao gravar '…'` |
| `E6008` | `já existe um módulo com o apelido '…' neste arquivo` |
| `E6009` | `sem permissão para ler '…'` |

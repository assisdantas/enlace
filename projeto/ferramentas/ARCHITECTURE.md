# Arquitetura do Enlace Developer Tools

**Situação:** aprovada pela coordenação em 27 de dezembro de 2026, com D6 aceita só como hipótese. O
contrato da seção 5 continua sendo proposta e depende de revisão própria.
**Base:** auditoria feita no commit `0acbd92`, versão 0.7.0. As referências `enlace.c:N` foram
atualizadas para o commit `a2009a1`, com 3.613 linhas. Na v0.8, o arquivo foi dividido em `src/`; as funções têm o
mesmo nome.

Rótulos usados nestes documentos: **medido** (executado nesta auditoria), **código** (lido no
`enlace.c`), **fonte** (documentação externa, com link) e **estimativa** (julgamento, sem medição).

## 1. Resumo das decisões

| # | Decisão | Motivo principal |
|---|---|---|
| D1 | O núcleo em C é o único dono da semântica | Regra do projeto: nenhuma segunda implementação |
| D2 | O núcleo entrega a análise em JSON versionado, um processo por análise | Contorna `exit(1)`, estado global e memória não devolvida sem reescrever o núcleo |
| D3 | Um servidor LSP fino, em TypeScript, para VS Code e Studio | Cuida só de protocolo; roda em Node e em Web Worker |
| D4 | Diagnósticos no editor exigem o futuro `enlace --verificar` | Hoje não há como checar um programa sem executá-lo |
| D5 | Depuração por DAP, com ganchos no avaliador, depois da v0.8 | O runtime ainda não guarda pilha de chamadas legível |
| D6 | **Hipótese:** Studio em Tauri 2 com Monaco, decidido só depois do teste 4.1 | Preferência inicial mantida, com critério para mudar |
| D7 | Monorepo, em `tools/`, sem mover o núcleo | Contrato e testes mudam no mesmo commit |

## 2. O que existe hoje

### 2.1 Linha de comando

`main` aceita exatamente um argumento (`enlace.c:3568`): um arquivo, `--versao` ou `--versão`.

| Pergunta | Resposta | Evidência |
|---|---|---|
| Existe modo de só verificar? | **Não.** Programa correto é sempre executado | código: `main`, `enlace.c:3603` em diante |
| Lê o programa da entrada padrão? | Não; `-` é tratado como nome de arquivo | medido |
| Repassa argumentos ao programa? | Não; um segundo argumento mostra a ajuda de uso | medido |
| O programa lê argumentos, ambiente ou teclado? | Não há função embutida para isso, entre as 31 | código: `BUILTINS`, `enlace.c:2388` |
| Códigos de saída | 0 em sucesso; **1 para tudo o mais**: uso errado, sintaxe, tipos e falha na execução | medido |
| Onde saem os erros | stderr, em UTF-8; no Windows, com CRLF | medido |
| Como `importar` acha o arquivo | A partir da pasta do arquivo que importa | medido; era o defeito L9 da auditoria |

### 2.2 Diagnósticos

| Fase | Quantos por vez | Formato | Posição |
|---|---|---|---|
| Léxico e sintaxe | **Só o primeiro**, com `exit(1)` | `erro: linha 4: esperado ')'` | Linha |
| Falta de `principal` | Um, antes da checagem de tipos | `erro: função 'principal' não encontrada` | Nenhuma |
| Tipos | Todos, até 256 | Cabeçalho e linhas `  linha N: mensagem` | Linha |
| Execução | Um | `erro: linha 4: índice fora dos limites` | Linha, ou nenhuma |

Não há coluna, nome de arquivo, código nem severidade em nenhuma fase. Desde `a2009a1`, a mensagem
traz uma sugestão, em texto, quando o nome só difere no acento.

Pontos que afetam as ferramentas, todos **medidos** na 0.7.0. O `--verificar` resolveu o arquivo, a biblioteca e o formato:

- **Erro em módulo importado não diz o arquivo.** Um erro na linha 2 de `sub/lib.enlace` aparece
  como `linha 2`, igual a um erro na linha 2 do arquivo principal. O mesmo ocorre na execução.
- **Nomes internos aparecem nas mensagens.** Uma função `privado` importada é citada como `m::p`,
  grafia que não existe na linguagem.
- **Biblioteca não pode ser verificada sozinha.** Sem `principal`, o processo termina antes da
  checagem de tipos (`enlace.c:3601`), e os erros reais ficam escondidos.
- **O formato varia.** Alguns erros léxicos põem a linha no fim (`caractere inesperado '@' na linha
  2`), e há erros de execução sem linha, como argumentos demais numa função guardada em variável.
- **Aviso não existe.** Variável não usada e código inalcançável passam em silêncio.
- **O erro é apontado onde o parser desistiu.** Um `(` aberto na linha 2 é acusado na linha 4.

### 2.3 Dois defeitos encontrados

1. **Corrigido em `0456a3a`:** no Windows, `importar "módulo.enlace"` falhava com acento no caminho.
2. **Em aberto (N7):** a saída fica retida quando não vai para um terminal. Um programa que imprime
   uma linha e trabalha por 3 segundos entregou 0 bytes ao pipe depois de 1,5 segundo. Encerrado no
   meio, a linha se perdeu. `imprimir` não descarrega a saída (`enlace.c:2059`).

### 2.4 Reuso da árvore e do checador

| Aspecto | Situação | Consequência |
|---|---|---|
| Posição no `Token` e no `Node` | Só `linha` (`enlace.c:126`, `enlace.c:334`) | Sem sublinhado preciso, hover ou renomeação |
| Arquivo de origem no `Node` | Não existe | Sem navegação entre módulos |
| Nomes importados | O parser troca `nome` por `apelido.nome` na própria árvore (`enlace.c:645`) | O nome original se perde; renomear exige guardá-lo |
| Comentários | Descartados pelo lexador; só o formatador os vê | Sem documentação de símbolos |
| Texto interpolado | Reanalisado de uma cópia sem escapes e sem espaços iniciais (`enlace.c:1100`) | Coluna precisa de mapa de volta ao original |
| Tolerância a código incompleto | Nenhuma: todo erro de sintaxe chama `erro_fatal` | Sem autocomplete em `cliente.`, o caso mais comum |
| Tipos das expressões | Calculados por `checar_expr` e descartados (`enlace.c:2903`) | Hover precisa registrá-los |
| Escopos do checador | Criados e abandonados durante a checagem (`enlace.c:2597`) | Autocomplete precisa registrá-los com seu alcance |
| Estado | Mais de 20 variáveis globais | Uma análise por processo |
| Memória | Árvore, tokens e tipos nunca são devolvidos | Vazamento contínuo em processo de vida longa |

O que ajuda: a checagem é uma passagem separada, sem efeitos; a tabela `BUILTINS` já reúne nome,
parâmetros e tipo de retorno; e a contagem de erros não depende da execução.

### 2.5 Custo de uma análise completa

Medido no Windows 11, GCC 15.2, `-O2`, 15 execuções por arquivo gerado. O tempo inclui criar o
processo, analisar e executar um `principal` de uma linha.

| Linhas | Tempo mediano | Pico de memória |
|---|---|---|
| 100 | 7 ms | 4 MB |
| 1.000 | 8 ms | 6 MB |
| 5.000 | 25 ms | 13 MB |
| 10.000 | 45 ms | 21 MB |
| 50.000 | 778 ms | 91 MB |

Analisar o arquivo inteiro num processo novo é barato até 10 mil linhas. Acima disso o tempo cresce
mais do que o tamanho; a causa provável é a busca linear por nome (estimativa, sem perfilamento). São
programas sintéticos: a emissão do JSON e projetos com muitos módulos ainda não foram medidos.

## 3. Como integrar o núcleo

| Opção | Vantagens | Problemas | Decisão |
|---|---|---|---|
| **A. Análise em JSON pela CLI, servidor fino em TypeScript** | Queda ou `exit(1)` só perde uma análise; cancelar é encerrar o processo; estado global e vazamento deixam de importar; o mesmo contrato serve para CI | Um processo por análise; contrato a manter | **Escolhida** |
| B. Servidor LSP em C, no próprio interpretador | Um só binário para qualquer editor, sem Node | Exige antes contexto sem globais, erros sem `exit` e memória devolvida; JSON e protocolo escritos à mão num processo que recebe dados externos | Reavaliar depois da v0.8 |
| C. Biblioteca (`libenlace`) chamada pelo servidor | Sem custo de processo | Mesmos bloqueios de B; uma falha derruba o servidor; binário nativo por plataforma dentro da extensão | Descartada agora |
| D. Núcleo em WebAssembly | Um pacote para todas as plataformas; útil para um site interativo | Nova cadeia de compilação; nenhum dos três mecanismos de tarefa atende WebAssembly; pode divergir do interpretador instalado | Futuro, só para análise |
| E. Gramática própria no servidor (Tree-sitter ou parser em TypeScript) | Tolerante a erros desde o início | É uma segunda implementação da linguagem | **Proibida** |
| F. Interpretar o texto atual do stderr | Funciona com a 0.7.0 | Só linha; confunde módulos; sobretudo, **executa** o programa correto | Descartada |

Variação de F avaliada: anexar a uma cópia temporária uma função com erro proposital, para que o
checador sempre recuse a execução. Funcionou no teste, mas grava código do usuário em disco e depende
de um efeito colateral. Com `--verificar` planejado, não vale adotá-la.

**Quando rever a opção A:** se o tempo entre a digitação e o diagnóstico passar de 300 ms no
percentil 95, em projetos reais de até 10 mil linhas. O contrato JSON continua valendo na opção B.

## 4. Desenho

```text
        enlace (C) — léxico, sintaxe, tipos, execução
          |                 |                  |
   --descrever-linguagem  --analisar        execução / --depurar
          |                 |                  |
          +---- JSON -------+                  |
                  |                            |
        tools/language-server (TypeScript)     |
          núcleo do servidor, sem Node         |
          /                      \             |
   processo Node            Web Worker         |
        |                        |             |
   tools/vscode-extension   tools/studio ------+
```

Regra de fronteira: **o servidor seleciona, nunca infere.** Ele pode filtrar os símbolos visíveis
numa posição, porque o núcleo informou escopos e tipos. Não pode decidir se dois tipos são
compatíveis, quais palavras são reservadas ou como um nome é resolvido.

A gramática TextMate é a exceção aceita: colore, não analisa. As palavras-chave dela são conferidas
por teste contra `enlace --descrever-linguagem`.

## 5. Contratos propostos

Os três existem a partir da v0.8.

### 5.1 `enlace --verificar <arquivo>`

Analisa e nunca executa. Texto no stderr, como hoje. Com `--formato json`, um documento no stdout.

```json
{"formato": 1, "versao": "0.8.0", "arquivos": ["vendas.enlace", "impostos.enlace"],
 "diagnosticos": [{"codigo": "E3006", "severidade": "erro", "arquivo": 0, "linha": 6,
                   "inicio": [6, 13], "fim": [6, 17], "mensagem": "variável não definida: 'sald'"}]}
```

`arquivo` é a posição em `arquivos`, cujos caminhos partem da pasta de execução. Os diagnósticos vêm por arquivo e linha, sem
repetição, e são no máximo 256. `inicio` e `fim` apontam o nome ou o sinal com problema, sempre em uma linha só. Um arquivo principal que não pode
ser lido é código 2, com a mensagem no stderr e nada no stdout. Os códigos estão em [CODIGOS.md](CODIGOS.md).

| Código | Significado |
|---|---|
| 0 | Sem erros (pode haver avisos) |
| 1 | Há erros no programa |
| 2 | Uso incorreto ou arquivo inacessível |

Arquivo sem `principal` é aceito quando `--biblioteca` for informado.

### 5.2 `enlace --analisar [--biblioteca] [--abertos] <arquivo>`

O documento de `--verificar --formato json`, com os nomes do programa. Nunca executa. Com erro de escrita, mostra só os erros de
escrita, mas ainda informa os nomes de tudo o que conseguiu ler: é assim que há sugestões enquanto alguém digita.

Com `--abertos`, a entrada padrão traz os arquivos abertos e ainda não salvos, que valem no lugar dos que estão no disco. Para cada
um: o tamanho em bytes, um espaço, o caminho e uma quebra de linha; depois o conteúdo e outra quebra de linha.

```text
214 C:/projeto/vendas.enlace
<214 bytes>
97 C:/projeto/lib/impostos.enlace
<97 bytes>
```

O caminho precisa ser o que `arquivos` mostra: o do arquivo principal como foi pedido, e os importados a partir dele, sempre com `/`.
Esse formato dispensa um leitor de JSON no núcleo.

```json
{
  "formato": 1, "versao": "0.8.0",
  "arquivos": ["C:/projeto/vendas.enlace", "C:/projeto/lib/impostos.enlace"],
  "diagnosticos": [],
  "simbolos": [{"id": 7, "classe": "variavel", "nome": "saldo", "arquivo": 0, "inicio": [3, 8], "fim": [3, 13],
                "tipo": "inteiro", "ate": 9}],
  "ocorrencias": [{"simbolo": 7, "arquivo": 0, "inicio": [4, 4], "fim": [4, 9]}]
}
```

| Campo do símbolo | Significado |
|---|---|
| `classe` | `funcao`, `metodo`, `tipo`, `interface`, `campo`, `parametro`, `variavel` ou `modulo` (o apelido de `importar`) |
| `tipo` | Tipo da variável, do campo ou do parâmetro, ou o que a função devolve; ausente se não se sabe |
| `simboloDoTipo` | O `tipo` do programa que `tipo` nomeia: os campos e métodos dele são os que têm esse `dono` |
| `dono` | De campo e método, o tipo; de parâmetro, a função, que também o usa como argumento com nome |
| `ate` | A variável vale da declaração até antes desta linha; ausente se vale no arquivo todo |
| `modulo` | O arquivo que o apelido representa, ou ausente se ele não pôde ser lido |
| `privado`, `opcional`, `variadico`, `fixo` | Presentes, com `true`, quando se aplicam |

Regras do contrato:

- **Posição é linha (a partir de 1) e coluna em bytes UTF-8 (a partir de 0).** A marca BOM e o `\r` do fim da linha não contam. O
  servidor converte para UTF-16, a codificação padrão do LSP.
- `codigo` é estável; a mensagem pode mudar. É também a chave para traduções futuras.
- Campo novo não muda `formato`; remover ou mudar o sentido de um campo muda.
- Os nomes mostrados são os da declaração, sem o apelido. Em `tipo`, se houver dois tipos com o mesmo nome, o arquivo vem junto: `Conta (comum/conta.enlace)`.
- Um arquivo importado por dois caminhos aparece uma vez só.
- Funções embutidas não são símbolos: vêm de `--descrever-linguagem`.

Os casos do contrato ficam em `testes/analise/`; `testes/analise.py` confere, em todos os programas do repositório, que cada trecho
informado contém mesmo aquele nome.

### 5.3 `enlace --formatar`

Para editores, `enlace --formatar --entrada` recebe o programa pela entrada padrão e devolve o formatado pela saída, em UTF-8. Com
erro de escrita, a saída fica vazia, os erros vão para a saída de erros e o código é 1: o editor não deve mudar nada.
`enlace --formatar --conferir <arquivos>` não grava e termina com 1 se algum arquivo estiver fora do formato.

### 5.4 `enlace --descrever-linguagem`

JSON com `versao`, `palavras`, `tipos`, `construtores` e `funcoes` embutidas (`nome`, `parametros`, e `tipo` do que devolve; `livre` se
aceita qualquer quantidade; `opcionais`, quantos dos últimos parâmetros podem faltar).
Alimenta autocomplete, documentação e o teste da gramática. A fonte é o próprio núcleo.

### 5.5 Compatibilidade de versões

| Interpretador | O que as ferramentas oferecem |
|---|---|
| Ausente | Cores e snippets; aviso com a opção "Selecionar Interpretador" |
| 0.7.x | Cores, snippets e execução; diagnósticos desligados, com explicação |
| 0.8 com `--analisar` | Tudo o que o `formato` informado permitir |
| `formato` mais novo que o conhecido | Execução e cores; pede atualização da extensão |

A versão vem de `enlace --versao`, chamado só depois que a pasta for confiável.

## 6. Repositório

**Monorepo**, sem mover nada do que existe:

```text
src/                   o interpretador, um arquivo por fase
examples/  testes/     continuam sendo a suíte do núcleo
testes/analise/        casos do contrato: programa + JSON esperado   (Fase 1)
tools/language-server/                                               (Fase 1)
tools/vscode-extension/                                              (Fase 1)
tools/studio/                                                        (Fase 4)
projeto/ferramentas/
```

| Critério | Monorepo | Vários repositórios |
|---|---|---|
| Mudar contrato, servidor e testes juntos | Um commit | Versões coordenadas |
| Testar com o interpretador do mesmo commit | Direto | Exige pacote publicado |
| Histórico e permissões separados | Não | Sim |
| Núcleo "só um `gcc`, zero dependências" | Preservado: npm fica em `tools/` | Preservado |

As pastas `core/` e `shared/` da proposta inicial ficam de fora: a primeira exigiria migração que a
v0.8 já vai discutir; a segunda não tem conteúdo, porque o contrato é o próprio JSON do núcleo. O
adaptador de depuração ganha pasta quando a Fase 5 definir se ele é um programa separado.

Cuidados com o que já existe:

- `testes.yml` dispara em qualquer mudança fora de `docs/**` e `**.md`. Ao criar `tools/`, incluir
  `tools/**` em `paths-ignore` e dar às ferramentas um fluxo próprio, filtrado por caminho.
- Tags `v*` abrem release do interpretador, e o padrão também casa com `vscode-…`. As ferramentas
  usam `extensao-X.Y.Z` e `studio-X.Y.Z`.
- Só executores padrão, artefatos por poucos dias e a mesma trava para repositório privado. Custo zero.
- `docs/` é o site público. Estes documentos ficam em `projeto/ferramentas/`; em `docs/` entram só
  guias de uso, quando houver o que usar.

## 7. Propostas ao núcleo

Nenhuma muda a semântica, salvo N12. A ordem abaixo foi decidida pela coordenação, que também executa
as mudanças e ajusta o [roadmap da linguagem](../../ROADMAP.md).

| ID | Proposta | Versão | Necessária para |
|---|---|---|---|
| N0 | Abrir caminhos com acento no Windows | **Feito** (`0456a3a`) | Projetos com nomes acentuados |
| N1 | `--verificar`, `--biblioteca` e códigos de saída 0, 1 e 2 | **Feito**, na v0.8 | Diagnósticos |
| N2 | Diagnóstico como estrutura: código, severidade, arquivo, linha | **Feito**, na v0.8 | Diagnósticos |
| N3 | Início e fim em `Token` e `Node`, arquivo de origem e nome original | **Feito**, na v0.8 | Quase todo o LSP |
| N4 | Parser que se recupera e segue após um erro | **Feito**, na v0.8 | Autocomplete, vários erros por vez |
| N5 | `--analisar`: conteúdo pela entrada padrão, símbolos, escopos e tipos | **Feito**, na v0.8 | LSP |
| N6 | `--descrever-linguagem` | **Feito**, na v0.8 | Autocomplete, documentação |
| N7 | Entregar a saída sem atraso quando ela vai para um pipe | **Feito**, na v0.8 | Console do Studio e da extensão |
| N8 | Formatador oficial, com o lexador preservando comentários | **Feito**, na v0.8 | Formatação |
| N9 | Avisos: variável não usada, código inalcançável | Depois da v0.8 | Avisos no editor |
| N10 | `importar` relativo ao arquivo | **Feito**, na v0.7 | Projetos com subpastas |
| N11 | Ganchos de depuração | Depois da v0.8 | [DAP](DEBUGGER.md) |
| N12 | Argumentos para o programa | Em aberto: é mudança na linguagem | "Executar com argumentos" |

**Aviso só pode ser aviso:** N9 não pode impedir a execução, ou programas hoje válidos deixariam de
rodar.

## 8. O que não foi verificado

- Compilação e testes nesta auditoria: só Windows x64, com GCC 15.2. A suíte passou, com uma
  repetição por programa. Linux e macOS dependem da integração contínua.
- Desempenho do JSON, do servidor e de qualquer interface: não existem ainda.
- Tauri, Electron, Qt, Theia, Monaco e CodeMirror: comparados por documentação, sem protótipo.

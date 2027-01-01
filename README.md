# Enlace

**Uma linguagem em português para regras de negócio, automação e aplicações profissionais.**

[Site](https://assisdantas.github.io/enlace/) · [Exemplos](#a-linguagem-em-exemplos) · [Começar](#começar) · [O que já funciona](#o-que-já-funciona) · [Versões](https://assisdantas.github.io/enlace/versoes/) · [Referência da linguagem](https://assisdantas.github.io/enlace/referencia/) · [O que mudou](https://assisdantas.github.io/enlace/mudancas/)

```enlace
func principal():
    var nome := "mundo"
    imprimir("Olá, {nome}!")
```

Enlace é uma linguagem interpretada com palavras-chave, mensagens de erro e documentação em
português. O interpretador é escrito em C11, sem dependências além da biblioteca padrão.

> **Estado atual: protótipo público, versão 0.13.** A sintaxe ainda pode mudar.
> Bom para aprender, experimentar e contribuir; ainda não recomendado para produção.

## Propósito

Regras de negócio são discutidas em português e escritas em outra língua. No caminho, quem
conhece a regra deixa de conseguir lê-la. O Enlace quer que o código continue legível para as duas
partes, sem abrir mão do que se espera de uma linguagem profissional.

Três diferenciais guiam o projeto:

- **Programação empresarial em português.** Das palavras-chave às mensagens de erro, uma regra
  pode ser lida e conferida por quem a definiu.
- **Segurança e previsibilidade.** Tipos conferidos antes da execução, erros explícitos,
  decimal exato, valores fixos, interfaces e permissões por pasta.
- **Integração com sistemas existentes.** Regras em Enlace rodam [dentro de sistemas](https://assisdantas.github.io/enlace/integracao/)
  em C, Python e Lazarus, sem reescrevê-los.

## A linguagem em exemplos

### Falhas fazem parte do tipo

Uma função que pode falhar devolve `Resultado`, e `combinar` obriga a tratar os dois casos.

```enlace
tipo Fatura(numero: inteiro64, valor: decimal(10, 2), vencida: booleano)

func total_vencido(faturas: Lista<Fatura>) -> Resultado<decimal, texto>:
    var total := 0.0
    para cada f em faturas:
        se f.valor < 0.0:
            retornar Erro("fatura {f.numero} com valor negativo")
        se f.vencida:
            total = total + f.valor
    retornar Ok(total)

func principal():
    var faturas := [Fatura(1, 150.90, verdadeiro), Fatura(2, 90.0, falso)]
    combinar total_vencido(faturas):
        caso Ok(total):
            imprimir("Total vencido:", formatar(total, 2))
        caso Erro(motivo):
            imprimir("Falhou: {motivo}")
```

```text
Total vencido: 150,90
```

### O checador avisa antes de rodar

```enlace
tipo Cliente(codigo: inteiro64, nome: texto)

func principal():
    var c := Cliente(1, "Ana")
    imprimir("Começando...")
    imprimir(c.endereco)
    imprimir(sald)
```

```text
2 erro(s) de tipo -- o programa não foi executado:
  linha 6: tipo 'Cliente' não tem campo 'endereco'
  linha 7: variável não definida: 'sald'
```

O `Começando...` não aparece: o programa nem chegou a iniciar.

### Métodos e funções como valores

```enlace
tipo Ponto(x: inteiro64, y: inteiro64)

func somar(self: Ponto, outro: Ponto) -> Ponto em Ponto:
    retornar Ponto(self.x + outro.x, self.y + outro.y)

func mapear(itens: Lista<inteiro64>, f: Funcao) -> Lista<inteiro64>:
    var saida := []
    para cada item em itens:
        adicionar(saida, f(item))
    retornar saida

func principal():
    var p := Ponto(1, 2).somar(Ponto(x: 3, y: 4))
    imprimir("({p.x}, {p.y})")

    var fator := 10
    imprimir(mapear([1, 2, 3], func(n: inteiro64) -> inteiro64: n * fator))
```

```text
(4, 6)
[10, 20, 30]
```

### Tratamento de exceções

```enlace
func principal():
    var precos := [100, 200, 300]
    tentar:
        imprimir(precos[10])
    capturar erro:
        imprimir("Capturado: {erro}")
    imprimir("O programa continua.")
```

```text
Capturado: linha 4: índice fora dos limites
O programa continua.
```

### Tarefas cooperativas

`tarefa` agenda uma execução e `ceder` passa a vez para a próxima.

```enlace
func contar(nome: texto):
    para cada i em [1, 2]:
        imprimir("{nome}: {i}")
        ceder

func principal():
    tarefa contar("A")
    tarefa contar("B")
    para cada i em [1, 2, 3]:
        ceder
```

```text
A: 1
B: 1
A: 2
B: 2
```

A tarefa também pode ser guardada. `esperar(t)` dá o resultado ou o erro dela, e `cancelar(t)` impede que continue:

```enlace
func dobro(n: inteiro) -> inteiro:
    ceder
    retornar n * 2

func principal():
    var t: Tarefa<inteiro> = tarefa dobro(21)
    imprimir(esperar(t))
```

```text
42
```

Há mais programas na pasta [`examples`](examples).

## Começar

### Baixar pronto

Na [página da versão mais recente](https://github.com/assisdantas/enlace/releases/latest), baixe o
pacote do seu sistema:

| Sistema | Pacote terminado em |
|---|---|
| Windows (x64) | `windows-x64.zip` |
| Linux (Intel ou AMD) | `linux-x64.tar.gz` |
| Linux (ARM) | `linux-arm64.tar.gz` |
| macOS 11 ou mais novo (Apple Silicon) | `macos-arm64.tar.gz` |
| macOS 11 ou mais novo (Intel) | `macos-x64.tar.gz` |

Extraia, abra um terminal dentro da pasta e rode o primeiro exemplo:

```bash
./enlace examples/01_ola.enlace
```

No Windows, o comando é `.\enlace.exe examples\01_ola.enlace`. O Enlace é um programa de terminal:
com dois cliques, a janela abre e fecha em seguida.

**Se o sistema avisar que não reconhece o programa:** os binários ainda não têm assinatura digital
paga. Só prossiga se você baixou o pacote da página acima.

- **Windows:** no aviso do SmartScreen, escolha "Mais informações" e "Executar assim mesmo".
- **macOS:** depois da primeira tentativa, vá em Ajustes do Sistema, "Privacidade e Segurança", e
  clique em "Abrir Mesmo Assim" ([orientação da Apple](https://support.apple.com/pt-br/102445)).

Se preferir não liberar o aviso, compile você mesmo.

### Usar no VS Code

A extensão mostra os erros enquanto você digita, sugere nomes, leva à definição de cada um, formata e executa o programa.
A extensão 0.5.0 acompanha o Enlace 0.13 e também funciona com as versões anteriores. É uma versão prévia, que ainda não está na loja do VS Code.

1. Na [página da versão mais recente](https://github.com/assisdantas/enlace/releases/latest), baixe o arquivo que começa com `enlace-vscode`.
2. No VS Code, abra Extensões, clique nos três pontos e escolha **Instalar do VSIX...**
3. Pressione `Ctrl+Shift+P` (no macOS, `Cmd+Shift+P`), escolha **Enlace: Selecionar Interpretador** e indique o
   `enlace` que você extraiu.
4. Abra a pasta do seu programa e clique em **Executar Arquivo**, no canto superior direito.

### Compilar

Você precisa apenas de um compilador C.

```bash
git clone https://github.com/assisdantas/enlace.git
cd enlace
gcc -std=c11 -Wall -Wextra -O2 -o enlace src/*.c -lm
./enlace examples/01_ola.enlace
```

No Windows, com MinGW/MSYS2, o binário se chama `enlace.exe`:

```powershell
gcc -std=c11 -Wall -Wextra -O2 -o enlace.exe src/*.c
.\enlace.exe examples\01_ola.enlace
```

| Plataforma | Situação |
|---|---|
| Linux (x64 e ARM64) | Testado a cada alteração |
| macOS (Intel e Apple Silicon) | Testado a cada alteração |
| Windows (x64, MinGW-w64) | Testado a cada alteração |
| Linux em outros processadores | Deve funcionar, sem teste; compile com `-pthread` |

## O que já funciona

| Área | Recursos |
|---|---|
| **Números** | `decimal` exato com até 38 dígitos, limites como `decimal(10, 2)`, cinco regras de arredondamento, tipo `data` |
| **Tipos** | Checagem estática com inferência, `tipo` com campos e métodos, `Lista`, `Opcional`, `Resultado`, tipos e funções com parâmetro (`Pilha<T>`), interfaces |
| **Valores** | `fixo` para o que não pode mudar, `copiar(x)` para uma cópia completa, `var a, b: inteiro64 = 0` |
| **Ferramentas** | `--verificar`, `--formatar` e extensão do VS Code com erros, sugestões e navegação |
| **Funções** | Closures, funções anônimas, argumentos nomeados, valores padrão, argumentos variáveis |
| **Controle de fluxo** | `se`, `enquanto`, `para cada`, `parar`, `continuar`, `combinar` com guardas, propagação de erro com `?` |
| **Listas** | Alteração no lugar, ordenação, fatias (`lista[1:3]`) |
| **Erros** | `tentar`, `capturar`, `relancar` |
| **Módulos** | `importar "arquivo.enlace" como apelido`, declarações e métodos `privado`; um módulo só enxerga o que declara e importa |
| **Concorrência** | Tarefas cooperativas com `tarefa` e `ceder`; `esperar` dá o resultado ou o erro, e `cancelar` interrompe |
| **Funções embutidas** | 48, entre texto, matemática, listas, arquivos, datas e números aleatórios |
| **Memória** | Liberada automaticamente, inclusive a de valores que se referem em círculo |
| **Limites** | `--memoria` e `--tempo` encerram um programa que passa do que você permitiu |
| **Permissões** | `--ler` e `--gravar` dizem em que pastas o programa mexe |
| **Integração** | Regras em Enlace [dentro de sistemas](https://assisdantas.github.io/enlace/integracao/) em C, Python e Lazarus |

### Limitações de hoje

- As tarefas se revezam em uma única thread; não há paralelismo.
- Não há herança, rede, banco de dados nem expressões regulares.
- Sem `--ler`, `--gravar` ou `--restrito`, um programa acessa os mesmos arquivos que você. Não execute código de
  terceiros sem ler.

A lista completa está na [referência da linguagem](https://assisdantas.github.io/enlace/referencia/#limitações).

## Aplicações

**Onde já faz sentido usar**

- Aprender e ensinar lógica de programação em português.
- Escrever pequenos scripts de texto, listas e arquivos.
- Prototipar regras de negócio, como a das faturas acima.
- Estudar como um interpretador funciona, do lexador ao escalonador.

**Onde queremos chegar**

- Regras de finanças, impostos e faturamento em sistemas de produção.
- Regras de ERP que a área responsável consiga ler e alterar.
- Serviços e APIs.
- Automação industrial e de processos.
- Linguagem de regras embutida em sistemas que já existem.

## Próximos passos

As próximas versões não têm data: saem quando cumprem seus critérios.

| Versão | Entrega principal |
|---|---|
| **v0.7** | Primeira versão pública, com os defeitos críticos da [auditoria](https://assisdantas.github.io/enlace/auditoria/) corrigidos |
| **v0.8** | Formatador, erros e sugestões no editor, e interpretador pronto para viver dentro de outros programas |
| **v0.9** | Decimal exato, limites de valor, datas e conversão entre texto e número |
| **v0.10** | Genéricos conferidos, interfaces, tipo de função, valores fixos e cópia completa |
| **v0.11** | Tarefas com resultado, limites de memória e de tempo, valores em círculo e módulos isolados |
| **v0.12** | Uso embutido em outros sistemas, com permissões |
| **v0.13** (atual) | Argumentos e teclado, `parar` e `continuar`, e módulos que trocam valores |
| **v1.0** | Linguagem estável, com especificação formal |

O detalhe de cada versão e a visão para a 2.0 e a 3.0 estão em
[Versões](https://assisdantas.github.io/enlace/versoes/).

## Arquivos

- [`src/`](src) — o interpretador: lexador, parser, checador de tipos, avaliador, funções embutidas e tarefas
  ([mapa](projeto/ARQUITETURA.md#componentes)).
- [`LINGUAGEM.md`](LINGUAGEM.md) — referência do que o interpretador faz hoje, publicada [no site](https://assisdantas.github.io/enlace/referencia/).
- [`MUDANCAS.md`](MUDANCAS.md) — o que cada versão mudou na linguagem, e o que exige ajuste, publicado [no site](https://assisdantas.github.io/enlace/mudancas/).
- [`INTEGRACAO.md`](INTEGRACAO.md) — como usar o Enlace dentro de outro programa, publicado [no site](https://assisdantas.github.io/enlace/integracao/).
- [`ROADMAP.md`](ROADMAP.md) — versões planejadas, publicadas [no site](https://assisdantas.github.io/enlace/versoes/).
- [`projeto/`](projeto) — documentos do projeto: [escopo](projeto/ESCOPO.md),
  [arquitetura](projeto/ARQUITETURA.md), [decisões](projeto/DECISOES.md),
  [tarefas](projeto/TRABALHO.md) e [auditoria](projeto/AUDITORIA.md).
- [`HISTORICO.md`](HISTORICO.md) — o que foi construído em cada fase.
- [`tools/vscode-extension`](tools/vscode-extension) — extensão do VS Code, em versão prévia ([como instalar](#usar-no-vs-code)).
- `testes/` — suíte automatizada e casos de teste.
- [`enlace-erp-lab/`](enlace-erp-lab) — pequeno sistema de gestão escrito em Enlace, com uma suíte que valida a linguagem.
- `examples/*.enlace`:
  - `01_ola.enlace` — interpolação de texto básica.
  - `02_opcional.enlace` — `Opcional` (`Algo`/`Nada`) buscando num registro.
  - `03_resultado.enlace` — `Resultado` com propagação de erro via `?`.
  - `04_lacos.enlace` — `para cada` / `enquanto`, `parar` e `continuar`.
  - `05_faturas.enlace` — `tipo` + `Resultado` + `combinar` + `para cada`.
  - `06_lista_multilinha.enlace` — mesmo cenário de `05`, mas com a lista
    literal quebrada em várias linhas.
  - `07_com_erros.enlace` — 6 erros de tipo propositais, pra ver o
    checador em ação.
  - `08_listas_mutaveis.enlace` — `adicionar`/`remover`/atribuição por índice/
    `ordenar`/`inverter`, aliasing de lista compartilhada, e a stdlib básica de
    texto/matemática (ver "Funções embutidas" em `LINGUAGEM.md`).
  - `09_closures.enlace` — funções anônimas (`func(x): ...`) fechando sobre variável
    local, `map` com callback inline, argumentos nomeados, valores default e varargs
    (ver "Funções" em `LINGUAGEM.md`).
  - `10_metodos_e_generics.enlace` — métodos em `tipo` (`func nome(self: T, ...) em T:`)
    e `tipo Pilha<T>(...)` genérico (ver "Tipos próprios" em `LINGUAGEM.md`).
  - `11_modulos.enlace` + `lib_geometria.enlace` — `importar "..." como apelido`, chamada
    de função e construção de `tipo` qualificadas (`apelido.nome`).
  - `12_tentar_capturar.enlace` — `tentar/capturar` sobre índice fora dos limites e
    divisão por zero, continuando a execução normalmente depois.
  - `13_tarefas.enlace` — produtor/consumidor cooperativo com `tarefa`/`ceder`.
  - `14_fase7.enlace` + `lib_privado.enlace` — slicing de lista, `relancar`, módulo com
    declaração `privado`, e a stdlib nova (arquivo, aleatório, log10).
  - `15_recursao.enlace` — recursão de 500 níveis com expressão aninhada, e erro capturado
    através de 500 chamadas.
  - `16_dinheiro.enlace` — decimal exato, parcelas que somam o total, datas e valores no formato
    brasileiro.
  - `17_interfaces.enlace` — `interface`, lista com tipos diferentes e exigência em parâmetro de tipo (`<T: Comparavel<T>>`).
  - `18_tarefas_com_resultado.enlace` — `Tarefa<T>`, `esperar`, erro de uma tarefa e `cancelar`.
- [`examples/integracao/`](examples/integracao) — as mesmas regras executadas por programas em C, Python e Lazarus.

## Contribuir

Relatos de erro, dúvidas e sugestões são bem-vindos nas
[issues](https://github.com/assisdantas/enlace/issues). Num relato de erro, inclua o menor programa
`.enlace` que reproduz o problema, a saída obtida e a esperada, o resultado de
`enlace --versao` e o sistema operacional.

Ao alterar o interpretador, rode os testes. Mudanças em tarefas, exceções ou memória pedem
repetição, porque falhas nessas áreas podem ser intermitentes:

```bash
testes/rodar.sh          # uma vez
testes/rodar.sh -n 80    # 80 vezes cada programa
testes/comando.sh        # opções da linha de comando
python testes/entrada.py # argumentos e teclado, com acentos
python testes/sugestoes.py # "Você quis dizer...?" em nomes com uma letra errada
testes/api.sh            # a biblioteca para outros programas
testes/integracao.sh     # os exemplos em C, Python e Pascal
python testes/permissoes.py   # tentativas de escapar das pastas autorizadas
python testes/verificar.py   # --verificar aponta os mesmos erros da execução
python testes/analise.py     # o que os editores recebem do programa
python testes/formatador.py  # o formatador não muda o programa
```

No Windows, use o Git Bash. Um teste novo é um programa em `testes/casos`, com a saída gravada por
`testes/rodar.sh -g`.

## Licença

O Enlace usa a [Mozilla Public License 2.0](LICENSE), que vale para todos os arquivos deste
repositório. O código-fonte está em <https://github.com/assisdantas/enlace>. Em resumo, sem substituir
o texto da licença:

- Os programas que você escreve em Enlace são seus, sob a licença que quiser.
- O Enlace pode fazer parte de um sistema fechado, inclusive comercial.
- Quem distribuir o Enlace com arquivos modificados precisa oferecer o código desses arquivos sob a
  mesma licença.

O [site](https://assisdantas.github.io/enlace/) usa as fontes
[Gabarito](https://github.com/naipefoundry/gabarito) e
[Red Hat Mono](https://github.com/RedHatOfficial/RedHatFont), ambas sob a
[SIL Open Font License 1.1](https://openfontlicense.org). O gerador de números aleatórios segue o
[SplitMix64](https://prng.di.unimi.it/splitmix64.c), de Sebastiano Vigna, em domínio público.

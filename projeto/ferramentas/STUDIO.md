# Enlace Studio: escolha tecnológica

**Situação:** hipótese, a confirmar no teste 4.1. Só a Fase 4 implementa o Studio, e ela começa com o teste descrito no
fim. Nada foi prototipado: a comparação usa documentação de dezembro de 2026.

## Recomendação

**Tauri 2, TypeScript e Monaco Editor**, a preferência inicial, com uma condição: o teste no Linux
precisa passar. Se falhar por causa do Monaco, troca-se o editor por CodeMirror 6. Se falhar por
causa do motor web do sistema, troca-se Tauri por Electron. A interface em TypeScript é aproveitada
nos dois casos.

## Plataforma

| Critério | Tauri 2 | Electron | Qt 6 | Eclipse Theia |
|---|---|---|---|---|
| Motor da interface | O do sistema: [WebView2, WKWebView ou WebKitGTK](https://v2.tauri.app/reference/webview-versions/) | Chromium incluído | Nativo | Chromium, [via Electron](https://theia-ide.org/) |
| Instalador | Pequeno: [8,6 MiB num teste de terceiros](https://dev.to/gethopp/tauri-vs-electron-performance-bundle-size-and-the-real-trade-offs-1el4) | Grande: 244 MiB no mesmo teste | Médio (estimativa) | Grande (estimativa) |
| Memória | [172 MB com seis janelas](https://dev.to/gethopp/tauri-vs-electron-performance-bundle-size-and-the-real-trade-offs-1el4); no Windows [há relato de empate](https://github.com/tauri-apps/tauri/issues/5889) | 409 MB no mesmo teste | A menor (estimativa) | A maior (estimativa) |
| Mesmo comportamento nos três sistemas | **Ponto fraco:** três motores; [falhas gráficas conhecidas no Linux](https://v2.tauri.app/develop/debug/linux-graphics/) | **Ponto forte** | Bom | Bom |
| Acesso ao sistema | Rust, com permissões declaradas | Node; [isolamento e sandbox ativos por padrão](https://www.electronjs.org/docs/latest/tutorial/security) | C++ direto | Node |
| Uso sem internet | No Windows antigo, incluir o WebView2 soma [cerca de 127 MB](https://v2.tauri.app/distribute/windows-installer/) | Completo | Completo | Completo |
| Manutenção | TypeScript e um pouco de Rust | Só TypeScript; atualizar Chromium com frequência | C++ e outra base de interface | Acompanhar uma plataforma grande |
| Licença | MIT/Apache (a confirmar na adoção) | MIT (a confirmar na adoção) | [LGPLv3 com obrigações, ou comercial](https://www.qt.io/development/open-source-lgpl-obligations) | [EPL-2.0](https://github.com/eclipse-theia/theia) |
| Reuso do que a extensão já terá | Servidor, gramática e temas | Idem | Só o servidor | Quase toda a extensão |

Os números de tamanho e memória são de terceiros e divergem entre si: outro teste mediu
[57 MB contra 323 MB](https://betterstack.com/community/guides/scaling-nodejs/tauri-vs-electron-vs-deno-vs-electrobun/).
Servem de indicação; a decisão final usa medições próprias.

**Theia é a alternativa séria.** Já traz explorador, abas, terminal, painel de problemas e interface
de depuração, e aceita extensões do VS Code. Seria o caminho mais curto até uma IDE completa. Pesa
contra ela o consumo, a aparência próxima do VS Code e a dependência de uma plataforma muito maior
que o próprio Enlace. Se prazo e quantidade de recursos passarem a valer mais que leveza e identidade
própria, é a opção a escolher.

**Qt fica de fora** porque não aproveita a interface web e, com QScintilla, traz um problema de
licença (abaixo).

## Editor de código

| Critério | Monaco | CodeMirror 6 | QScintilla |
|---|---|---|---|
| Recursos de IDE prontos | Muitos: minimapa, comparação, renomear, sugestões | Por módulos, a montar | Básicos |
| Cliente LSP | [Incluído desde a 0.55](https://github.com/microsoft/monaco-editor/blob/main/CHANGELOG.md) | [Pacote oficial](https://codemirror.net/docs/ref/#lsp-client) | Não |
| Gramática TextMate | [Não incluída](https://github.com/microsoft/monaco-editor); exige componente extra | Não; usa gramática própria | Não |
| Tamanho | Maior | Menor | Nativo |
| Celular | [Não atendido](https://github.com/microsoft/monaco-editor) | Atendido | Não |
| Licença | [MIT](https://github.com/microsoft/monaco-editor) | [MIT](https://github.com/codemirror/lsp-client) | [GPLv3 ou comercial](https://riverbankcomputing.com/software/qscintilla/) |

Monaco vence pelo que já vem pronto; o Studio é só para desktop, então a falta de suporte a celular
não pesa. O cliente LSP dele é recente e precisa ser avaliado no teste inicial. GPLv3 obrigaria o
Studio a adotar essa licença, o que não combina com a MPL 2.0 do projeto.

Para não manter duas gramáticas, o Studio usa a mesma TextMate da extensão, por meio de um componente
que a leia, com os semantic tokens do servidor por cima.

## Desenho inicial

- **Interface** em TypeScript: Monaco, explorador, abas, problemas, saída, terminal, barra de status.
- **Parte nativa** em Rust: arquivos, processos e janelas. Não conhece a linguagem.
- **Language Server** em Web Worker, o mesmo pacote da extensão. Para chamar o `enlace`, pede à parte
  nativa. Não é preciso embutir Node.
- **Interpretador** incluído como
  [binário auxiliar](https://v2.tauri.app/develop/sidecar/), com a opção de usar outro instalado.
- **Projeto** é uma pasta. Não há formato próprio: preferências do Studio ficam no perfil do usuário.
  Um manifesto só existirá se a linguagem o definir.
- **Extensões** ficam para depois da primeira versão. O preparo se resume a registrar comandos e
  painéis internos por uma interface única.

"Executar com argumentos" fica desativado até que a linguagem permita lê-los. O console depende de N7
para mostrar a saída enquanto o programa roda.

## Identidade

Parte do [site](https://assisdantas.github.io/enlace/): azul `#1b45c2`, anil `#0f1f5c`, amarelo
`#ffc53d` para destaque, Gabarito na interface e Red Hat Mono no código, embutidas para uso sem
internet. Tema escuro, contraste (mínimo AA da WCAG 2.2) e componentes são definidos na Fase 4.

## Teste que confirma a escolha

Primeiro item da Fase 4: uma janela com Monaco, o servidor e um arquivo de 10 mil linhas, no Windows
11, no macOS e em duas distribuições Linux.

| Medida | Limite para aprovar |
|---|---|
| Abrir até poder digitar | 2 s |
| Atraso percebido ao digitar, percentil 95 | 50 ms |
| Memória com um projeto pequeno | 400 MB, somando os processos do motor web |
| Acentos por tecla morta, `ç` e `~` | Sem perda nem repetição |
| Leitor de tela | Lê a linha atual e os diagnósticos |

Os limites são metas propostas, não resultados. O acento por tecla morta entra porque não encontrei
fonte sobre o Monaco nesse motor do Linux, e ele é indispensável em português.

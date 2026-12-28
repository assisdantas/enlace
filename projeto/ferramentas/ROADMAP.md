# Roadmap do Enlace Developer Tools

**Situação:** aprovado. Fase 1A (itens 1.1 a 1.4 e 1.8) revisada e integrada; o que falta
verificar está em [VSCODE_EXTENSION.md](VSCODE_EXTENSION.md#o-que-foi-verificado). As fases são uma
ordem, sem datas. Uma fase termina quando cumpre seus critérios. Decisões em [ARCHITECTURE.md](ARCHITECTURE.md); os códigos N são as
[propostas ao núcleo](ARCHITECTURE.md#7-propostas-ao-núcleo).

## Dependência do núcleo

```text
v0.7                    ->  Fase 1A: cores, execução, estrutura
v0.8: N1, N2            ->  Fase 1B: diagnósticos
v0.8: N3, N4, N5, N6    ->  Fases 2 e 3
v0.8: N7                ->  Fase 4
v0.8 completa           ->  Fase 5: depuração
```

A Fase 1A não toca no núcleo e pode seguir durante a estabilização da v0.7. A Fase 1B só começa depois
da release, para não disputar o `enlace.c`.

## Fase 1 — Fundação

| # | Item | Depende de | Aceite |
|---|---|---|---|
| 1.1 | Gramática TextMate e teste dela | – | Todos os `examples` coloridos conforme gabarito; palavras com e sem acento |
| 1.2 | Extensão mínima: linguagem, ícone, indentação, comentários | – | VSIX instala em perfil limpo do VS Code |
| 1.3 | Selecionar interpretador e detectar versão | – | Ausente, 0.7 e versão desconhecida têm mensagem própria |
| 1.4 | Executar arquivo e interromper | – | Saída, erros e código visíveis; caminhos com espaço e acento; nada roda sem comando |
| 1.5 | Contrato JSON fechado, com casos em `testes/analise` | Revisão da coordenação, na v0.8 | Casos cobrem cada fase de erro e um módulo |
| 1.6 | N1 e N2 no núcleo | v0.7 publicada | Suíte com 80 repetições; saída em texto inalterada |
| 1.7 | Protótipo do servidor: abrir, alterar, diagnosticar | 1.5, 1.6 | Paridade com `--verificar` em `examples` e `testes/casos` |
| 1.8 | Integração contínua de `tools/`, separada e gratuita | 1.1 | Mudança em `tools/` não dispara a suíte do núcleo |

O protótipo do editor é a própria extensão. O do Studio fica para a Fase 4, para validar antes a
arquitetura comum. Documentos: [VSCODE_EXTENSION.md](VSCODE_EXTENSION.md),
[BUILD.md](BUILD.md) e [CONTRIBUTING.md](CONTRIBUTING.md).

## Fase 2 — Extensão VS Code

**Feito na 0.2.0 da extensão:** 1.7 (sem servidor, pela [D41](../DECISOES.md)), 2.1, 2.2, 2.3, 2.8 e, de 2.4, tudo menos o recolhimento de
blocos, que continua pelo recuo. Faltam 2.5, 2.6 e 2.7.

| # | Item | Depende de | Aceite |
|---|---|---|---|
| 2.1 | Sublinhado exato, com arquivo certo em módulos | N3 | Erro em módulo abre o módulo |
| 2.2 | Vários erros de sintaxe por vez | N4 | Dois erros independentes aparecem juntos |
| 2.3 | Autocomplete por contexto | N4, N5, N6 | `cliente.` lista campos e métodos; variável fora do escopo não aparece |
| 2.4 | Definição, referências, hover, símbolos, folding | N3, N5 | Funciona através de `importar ... como` |
| 2.5 | Semantic tokens | N5 | Respeita o tema do usuário |
| 2.6 | Snippets | – | Cada um, preenchido, passa em `--verificar` |
| 2.7 | Comandos e configurações restantes | 1.4 | Argumentos e variáveis só aparecem quando a linguagem puder lê-los |
| 2.8 | Formatar | N8 | Formatar duas vezes não muda nada; comentários preservados |
| 2.9 | VSIX pronto: README, changelog, licença, guia do usuário | 2.1 a 2.7 | Instalado no Windows, Linux e macOS |

Ao fim, os critérios da primeira entrega estão atendidos. O item 10 (formatar) depende de N8.
"Criar Projeto" gera pasta e arquivo principal, sem formato próprio. Snippet de testes fica de fora: a
linguagem não tem recurso de testes.

## Fase 3 — Language Server completo

| # | Item | Depende de | Aceite |
|---|---|---|---|
| 3.1 | Renomear | N3, N5 | Recusa nome inválido ou em conflito; o resultado passa em `--verificar` |
| 3.2 | Ajuda de assinatura e inlay hints | N4, N5 | Inclui argumento nomeado e valor padrão |
| 3.3 | Avisos | N9 | Nenhum aviso em `examples`, salvo os propositais |
| 3.4 | Code actions e símbolos do projeto | N2, N5 | Corrigir um nome resolve o diagnóstico |
| 3.5 | Desempenho e recuperação | – | Percentil 95 até 300 ms com 10 mil linhas; servidor sobrevive à queda da análise |

## Fase 4 — Enlace Studio

| # | Item | Depende de | Aceite |
|---|---|---|---|
| 4.1 | Teste de Tauri e Monaco | Fase 2 | Limites de [STUDIO.md](STUDIO.md); escolha confirmada pelo usuário |
| 4.2 | Janela, explorador, abas, salvar e recuperar | 4.1 | Nenhuma perda de texto ao fechar ou cair |
| 4.3 | Servidor, problemas e navegação | 4.1 | Mesmos diagnósticos do VS Code |
| 4.4 | Execução, saída e terminal | N7 | Saída aparece durante a execução; interromper funciona |
| 4.5 | Temas, preferências, atalhos, criar projeto | 4.2 | Contraste AA; tudo acessível por teclado |
| 4.6 | Instaladores de teste | 4.2 a 4.5 | Instala, abre e desinstala nos três sistemas |

## Fase 5 — Depuração

| # | Item | Depende de | Aceite |
|---|---|---|---|
| 5.1 | N11: ganchos, pilha e variáveis | v0.8 | Perda de até 2% com a depuração desligada; 80 repetições sem falha |
| 5.2 | DAP: breakpoints, passos, pausa, variáveis | 5.1 | Sessões gravadas com exceções e tarefas |
| 5.3 | Tarefas, watch, parar em erro | 5.2 | Passo a passo não troca de tarefa sozinho |
| 5.4 | Interface no VS Code e no Studio | 5.2 | Mesmo adaptador nos dois |

## Fase 6 — Maturidade

Acessibilidade revisada, instaladores finais, atualização assinada, documentação completa e
publicação. **Exigem decisão do usuário:** publicar no
[Marketplace](https://code.visualstudio.com/api/working-with-extensions/publishing-extension) e no
[Open VSX](https://github.com/eclipse/openvsx/wiki/Publishing-Extensions), que pedem contas próprias, e
pagar por assinatura de código. O identificador `enlace-language.enlace-vscode` depende de o nome
`enlace-language` estar livre, o que não foi verificado.

## Riscos

| Risco | Tratamento |
|---|---|
| A v0.8 acumula contexto, divisão, fuzzing e N1 a N8 | N1 e N2 primeiro; N3 a N5 só depois da divisão do arquivo |
| Recuperação de erros no parser gera erros em cascata | Testes com programas cortados; limite de erros por região |
| Contrato JSON muda a cada versão | Campo `formato` e casos versionados |
| Linux reprova o Tauri | Teste 4.1 antes de qualquer tela; alternativas já definidas |
| Ferramentas atrasam a linguagem | Mudança no núcleo só pela coordenação; Fase 1A independe disso |

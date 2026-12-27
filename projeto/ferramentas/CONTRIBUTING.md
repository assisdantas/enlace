# Como contribuir com as ferramentas

**Situação:** em vigor para `tools/`.

- Textos, nomes e commits em português do Brasil. Commits pequenos, um assunto cada.
- A linguagem é definida pelo núcleo. Se uma ferramenta precisa de informação que ele não dá, a mudança
  é proposta à coordenação ([ARCHITECTURE.md](ARCHITECTURE.md#7-propostas-ao-núcleo)), não contornada
  com um segundo analisador.
- Antes de enviar: `npm run testar` e, se mexeu em execução ou configuração, `npm run testar:vscode`
  ([BUILD.md](BUILD.md)).
- Dependência nova só com motivo escrito: versão exata, licença compatível com a MPL 2.0 e pacote mantido.
- Nada executa código do usuário sem comando dele, usa shell para montar comando ou acessa a rede
  ([SECURITY.md](SECURITY.md)).

## Mudar as cores

1. Edite `syntaxes/enlace.tmLanguage.json`.
2. Acrescente o caso à lista `CASOS` de `test/gramatica.test.ts`.
3. Rode o teste com a variável `GRAVAR=1` para regravar os gabaritos.
4. Leia a diferença com `git diff test/gabaritos` antes de confirmar. Gabarito regravado sem leitura não
   testa nada.

Palavra-chave ou função embutida nova no `enlace.c`, assim como exemplo novo ou alterado em `examples/`,
exige esses passos: o teste falha até a gramática acompanhar.

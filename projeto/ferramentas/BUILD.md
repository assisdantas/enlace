# Como montar as ferramentas

**Situação:** vale para a extensão do VS Code. O servidor e o Studio entram quando existirem.

Precisa de Node 24.5 ou mais novo e do interpretador compilado na raiz do repositório
([README](../../README.md)). O núcleo da linguagem não precisa de nada disto.

Na pasta `tools/vscode-extension`:

| Comando | O que faz |
|---|---|
| `npm ci --ignore-scripts` | Instala as versões travadas, sem rodar scripts dos pacotes |
| `npm run testar` | Compila e testa cores, indentação e interpretador |
| `npm run testar:vscode` | Baixa um VS Code e testa a extensão dentro dele |
| `npm run empacotar` | Gera `enlace-vscode-X.Y.Z.vsix` |

O teste dentro do VS Code abre uma janela por alguns segundos. Ele usa perfil, extensões e pasta pessoal
temporários: só `--user-data-dir` não basta, porque o VS Code também grava em `~/.vscode/argv.json`.

Trocar a pasta pessoal tem um efeito no macOS: o VS Code procura as Chaves (Keychain) nela, não acha, e o
sistema abre um diálogo que ninguém responde. A consulta é feita no processo principal, que fica parado,
e nem as mensagens dos testes aparecem. Por isso os testes usam `--use-inmemory-secretstorage`, que não
consulta as Chaves. Medido em 27 de dezembro de 2026, no `macos-latest`, com o VS Code 1.151.1:

| Pasta pessoal | Opção | Resultado |
|---|---|---|
| Temporária | nenhuma | Parado; o último registro é `Checking if encryption is available...` |
| Do usuário | nenhuma | 13 testes passam |
| Temporária | `--use-inmemory-secretstorage` | 13 testes passam |

Variáveis aceitas:

| Variável | Para que serve |
|---|---|
| `ENLACE` | Interpretador a usar, no lugar do da raiz |
| `VSCODE` | VS Code já instalado, no lugar de baixar um |
| `VERSAO_VSCODE` | Versão a baixar |

Para experimentar o pacote: no VS Code, **Extensões: Instalar do VSIX...**

O pacote é reproduzível: o mesmo código gera o mesmo arquivo. Ele contém só o que
`scripts/empacotar.mjs` lista. O pacote sai junto com as
versões da linguagem: `testes.yml` o monta e anexa à versão, que é publicada só depois de revisada. Publicar em loja
exige autorização explícita.

## Dependências

Todas são só de desenvolvimento; nenhuma vai no pacote. Versões exatas em `package-lock.json`.

| Pacote | Licença | Para que serve |
|---|---|---|
| `typescript` 7.1.2 | Apache-2.0 | Compilar |
| `@types/vscode` 1.100.0 | MIT | Tipos da API; a versão acompanha o VS Code mínimo |
| `@types/node` 20.19.43 | MIT | Tipos do Node |
| `vscode-textmate` 9.4.1 | MIT | Testar as cores com o motor do VS Code |
| `vscode-oniguruma` 2.0.1 | MIT | Expressões regulares desse motor |
| `@vscode/test-electron` 4.0.0 | MIT | Abrir o VS Code nos testes |
| `jszip` 3.10.2 | MIT ou GPL-3.0; usada sob a MIT | Montar o pacote |

As indiretas são MIT, ISC ou MIT e Zlib. O `vsce`, empacotador oficial, ficou de fora: traz mais de cem
pacotes, um deles obsoleto, e duas vulnerabilidades moderadas conhecidas em dezembro de 2026. Será
reavaliado se a publicação no Marketplace for autorizada.

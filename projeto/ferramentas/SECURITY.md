# Segurança das ferramentas

**Situação:** aprovado. São regras que valem desde a primeira linha de código. Não descreve controles existentes.

## Ponto de partida

Um programa Enlace executado pela extensão tem os mesmos acessos do usuário: ela não usa as permissões do Enlace.
Por isso, **executar é sempre uma decisão explícita**, e analisar nunca pode executar.

## Regras

| Risco | Regra |
|---|---|
| Executar ao abrir ou verificar | A análise usa só opções que não executam. Interpretador sem `--verificar` fica sem diagnósticos; não há alternativa que rode o programa |
| Projeto que aponta para um interpretador malicioso | Caminho do executável, argumentos e ambiente não são aceitos de pasta não confiável |
| Injeção de comandos | Processo iniciado com lista de argumentos, sem shell. Nada de montar comando em texto |
| Arquivo chamado `--algo` | Caminhos sempre absolutos ao chamar o `enlace` |
| Caminho fora do projeto | Criar, renomear e excluir só dentro da pasta aberta, com o caminho real resolvido. Excluir vai para a lixeira |
| Entrada que trava a análise | Limites de tempo, processos simultâneos e tamanho de saída |
| Conteúdo de projeto exibido como página | Documentação de símbolos é tratada como texto não confiável; nada de HTML ou links de comando |
| Código enviado para fora | Nenhuma telemetria e nenhuma chamada de rede. Os logs não gravam conteúdo de arquivos |
| Credenciais | As ferramentas não as pedem nem guardam |
| Depurador aberto a outros processos | Canal local, com senha descartável se for TCP |

No VS Code, a extensão declara suporte limitado a
[pastas não confiáveis](https://code.visualstudio.com/api/extension-guides/workspace-trust): cores e
snippets funcionam; chamar o interpretador, não. As configurações que definem o que é executado entram
em `restrictedConfigurations`.

No Studio, a interface não acessa arquivos nem processos diretamente. Pede à parte nativa, que valida
cada operação e só inicia o interpretador escolhido.

## Execução visível

Antes de rodar, o usuário vê o interpretador, o arquivo e a pasta de trabalho. Interromper encerra o
processo. Tarefas do Enlace não criam outros processos, então não sobra nada em execução.

## Dependências e distribuição

- O núcleo continua sem dependências. npm e Rust ficam restritos a `tools/`.
- Versões travadas em arquivo de lock, instalação que o respeita (`npm ci`) e revisão a cada inclusão.
- Pacotes com SHA-256 publicado junto.
- Atualização automática do Studio só com assinatura verificada. Até lá, aviso com link.
- Assinatura de código no Windows e no macOS envolve serviços pagos. Fica registrada como **decisão do
  usuário** na Fase 6; os preços não foram confirmados nesta pesquisa.
- Nada é publicado em loja sem autorização explícita.

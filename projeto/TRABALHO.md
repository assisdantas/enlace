# Organização do trabalho

Quem cuida de quê, como uma mudança entra e o que está em andamento.

**Atualizado em:** 27 de dezembro de 2026.

## Frentes

| Frente | Cuida de | Onde altera |
|---|---|---|
| **Coordenação e núcleo** | Linguagem, interpretador, testes, versões, documentos e integração | Tudo, exceto trabalho em andamento de outra frente |
| **Ferramentas** | Extensão do VS Code, servidor de linguagem, Enlace Studio e depurador | `tools/` e `projeto/ferramentas/` |

A frente de ferramentas trabalha em um ramo próprio. Quando precisa de algo do interpretador, pede; não
altera. Só a coordenação integra na `main`.

## Como uma mudança entra

1. Necessidade descrita com um exemplo.
2. Se muda a linguagem, um contrato ou a estrutura, uma [decisão](DECISOES.md) registrada.
3. Implementação com teste. Correção de defeito sempre ganha teste de regressão.
4. Revisão e testes pela coordenação.
5. Documentos atualizados na mesma entrega.
6. Integração na `main` e conferência em todos os ambientes.

### Critérios de qualidade

- Compila sem avisos, com GCC e Clang.
- A suíte passa nos oito ambientes. Mudança em tarefas, exceções ou memória passa com 80 repetições.
- Regra nova do checador tem um caso recusado e um aceito.
- Nenhuma dependência nova no interpretador e nenhuma função obsoleta.
- Licença de terceiros conferida antes de incluir.
- O que não foi verificado é dito na entrega.

### Que documento atualizar

| Mudou | Atualize |
|---|---|
| Comportamento da linguagem | [LINGUAGEM.md](../LINGUAGEM.md), a página do site gerada dela e [HISTORICO.md](../HISTORICO.md) |
| O que o visitante precisa saber: versão, instalação, recursos, planos | [Site](../docs/index.html) e [README](../README.md) |
| Estrutura interna ou contrato | [ARQUITETURA.md](ARQUITETURA.md) |
| Uma escolha entre alternativas | [DECISOES.md](DECISOES.md) |
| O que o projeto faz ou deixa de fazer | [ESCOPO.md](ESCOPO.md) e [ROADMAP.md](../ROADMAP.md) |
| Defeito encontrado ou corrigido | [AUDITORIA.md](AUDITORIA.md) |
| Andamento de uma tarefa | Este arquivo |

### Referência e site

Toda correção ou mudança que alguém possa perceber ao usar a linguagem atualiza a referência e, se couber, o site, na
mesma entrega. Depois de editar `LINGUAGEM.md`, gere a página e envie os dois arquivos juntos:

```bash
python testes/referencia.py ./enlace
```

O GitHub confere isso a cada envio. Ele acusa página desatualizada, exemplo com saída diferente e palavra ou função
sem documentação. Uma mudança que nenhum exemplo mostra só é percebida na revisão: acrescente um exemplo.

## Tarefas

Situações: na fila, em andamento, em revisão, bloqueada, concluída. "Concluída" exige comprovação.

| ID | Tarefa | Frente | Situação | Pronta quando |
|---|---|---|---|---|
| E1 | Lançar a v0.7 | Núcleo | Bloqueada até janeiro e pela aprovação do mantenedor | Release revisada e publicada |
| E2 | Plano das ferramentas | Ferramentas | Concluída | Documentos em [`projeto/ferramentas/`](ferramentas) |
| E3 | Extensão do VS Code, primeira parte: cores, execução, escolha do interpretador | Ferramentas | Concluída para Windows e Linux; macOS em E9 | 71 testes fora do editor e 13 dentro dele; pacote montado a partir de cópia limpa |
| E4 | `enlace --verificar`, com erros estruturados | Núcleo | Na fila, primeiro item da v0.8 | Verifica sem executar; saída em texto não muda |
| E5 | Diagnósticos no editor | Ferramentas | Bloqueada por E4 | Mesmos erros do interpretador em toda a suíte |
| E6 | Contexto sem variáveis globais e divisão do `enlace.c` | Núcleo | Na fila, v0.8 | Duas instâncias no mesmo processo; comportamento igual |
| E7 | Posições exatas, vários erros de sintaxe e análise para editores | Núcleo | Na fila, depois de E6 | Sugestões de código funcionam em programa incompleto |
| E8 | Saída entregue sem atraso a outros programas (B9) | Núcleo | Na fila, v0.8 | Editor mostra a saída durante a execução |
| E9 | Testar a extensão dentro do VS Code no macOS | Ferramentas | Em andamento | Os 13 testes passam no macOS, ou a causa está documentada |
| E10 | Referência da linguagem no site, com exemplos executados | Núcleo | Concluída | Página publicada e conferida a cada envio |

## Riscos acompanhados

| Risco | Tratamento |
|---|---|
| A v0.8 crescer demais | Ordem fixa: E4, E6, E7. O que não couber passa para a versão seguinte |
| Ferramentas atrasarem a linguagem | Só a coordenação altera o interpretador |
| Quem escreve é quem revisa | Testes automáticos em oito ambientes e revisão separada antes de integrar |

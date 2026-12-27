# Roadmap do Enlace

O Enlace quer ser uma linguagem moderna, em português, para regras de negócio, automação e
aplicações profissionais: legível para quem conhece a regra, conferida antes de executar e capaz de
viver dentro de sistemas que já existem.

Só a v0.7 tem data. As outras versões são uma **ordem**, não um calendário: cada uma sai quando
cumpre seus critérios.

## Visão geral

| Versão | Tema | Depende de |
|---|---|---|
| v0.7 | Confiança: primeira release pública, em janeiro de 2027 | – |
| v0.8 | Base interna | v0.7 |
| v0.9 | Números exatos | v0.7 |
| v0.10 | Tipos | v0.8 |
| v0.11 | Memória e módulos | v0.8 |
| v0.12 | Incorporação e permissões | v0.8, v0.9 |
| v1.0 | Linguagem estável | todas |
| v2.0 | Uso profissional | v1.0 |
| v3.0 | Ecossistema | v2.0 |

O diagnóstico que embasa esta ordem está na [auditoria técnica](projeto/AUDITORIA.md). As Fases 1 a
7, já concluídas, estão no [histórico](HISTORICO.md). Veja também o [escopo](projeto/ESCOPO.md), as
[decisões](projeto/DECISOES.md) e as [tarefas em andamento](projeto/TRABALHO.md).

## v0.7 — Confiança

- [x] Memória, closures, métodos, módulos, exceções e tarefas cooperativas
- [x] Testes automatizados em Linux, macOS e Windows, com repetição para falhas intermitentes
- [x] Troca de tarefas sem funções obsoletas do sistema
- [x] Auditoria completa do interpretador
- [x] Correção dos defeitos marcados para esta versão, cada um com teste de regressão
- [x] Sanitizadores e um segundo compilador na integração contínua
- [ ] Binários prontos para baixar (geração automática pronta; saem com a primeira release)

## v0.8 — Base interna

Nesta ordem:

- [ ] Verificar sem executar (`enlace --verificar`), com erros estruturados: código, arquivo e linha
- [ ] Estado do interpretador reunido em um contexto, sem variáveis globais
- [ ] Código dividido em componentes, sem mudar o comportamento
- [ ] Fuzzing contínuo do lexador e do parser, e testes de falta de memória
- [ ] Erros internos devolvidos a quem chamou, em vez de encerrar o processo
- [ ] Vários erros de sintaxe por vez, e análise do programa em JSON para editores
- [ ] Saída entregue sem atraso a outros programas
- [ ] Formatador

**Pronta quando:** duas instâncias rodarem no mesmo processo sem interferência, e uma hora de
fuzzing não produzir nenhuma queda.

## v0.9 — Números exatos

- [ ] `decimal(P, E)` exato, com precisão, escala, arredondamento e limite definidos
- [ ] Larguras de inteiro de verdade
- [ ] Datas e formatação de valores

**Pronta quando:** `0.1 + 0.2 == 0.3`, e cada regra de arredondamento estiver especificada e
testada.

## v0.10 — Tipos

- [ ] `tipo Pilha<T>(...)` com `T` conferido em cada uso, inclusive nos métodos
- [ ] Interfaces: declarar um contrato e conferir quem o cumpre
- [ ] Tipo de função com assinatura, e valores imutáveis

Herança de implementação não está prevista: interfaces e composição atendem aos mesmos casos com
menos acoplamento.

**Pronta quando:** misturar tipos na mesma `Pilha<T>` for erro antes da execução, sem recusar
programas corretos.

## v0.11 — Memória e módulos

- [ ] Liberar estruturas que se referenciam em círculo
- [ ] Limites de memória e de tempo configuráveis
- [ ] Módulos com espaço de nomes próprio e caminho relativo ao arquivo
- [ ] Esperar uma tarefa, receber seu resultado e cancelá-la

**Pronta quando:** um programa que cria ciclos sem parar mantiver a memória estável.

## v0.12 — Incorporação e permissões

- [ ] API em C para executar regras em Enlace dentro de outros programas
- [ ] Permissões: um programa só acessa o que foi autorizado
- [ ] Primeira aplicação real, com exemplos em C, Python, Delphi e Lazarus

**Pronta quando:** um programa em C e outro em Lazarus executarem uma regra e tratarem seus erros
sem que uma falha na regra derrube o sistema.

## Ferramentas, em paralelo

Têm versões próprias e não seguram as da linguagem.

- [x] Extensão do VS Code: cores e execução (prévia, ainda não publicada; falta testar no macOS)
- [ ] Extensão do VS Code: erros, sugestões e navegação (depende da v0.8)
- [ ] Enlace Studio, um ambiente de desenvolvimento próprio
- [ ] Depurador, no VS Code e no Studio (depois da v0.8)

## v1.0 — Linguagem estável

- [ ] Especificação da linguagem, independente deste interpretador
- [ ] Sintaxe congelada: programas da 1.0 continuam rodando em toda a série 1.x
- [ ] Tutorial para iniciantes e guia para quem vem de outras linguagens
- [ ] Mensagens de erro com sugestão para qualquer engano de digitação (hoje, só para acentos)

**Pronta quando:** a especificação estiver completa e conferida por testes próprios, com memória e
sistema de tipos validados.

## v2.0 — Uso profissional

Biblioteca padrão madura (JSON, texto, rede, bancos de dados), medição de desempenho e execução
mais rápida, se as medições justificarem.

## v3.0 — Ecossistema

Pacotes, integração com bibliotecas de outras linguagens, execução isolada e aplicações
empresariais consolidadas.

## Projetos que orientam as decisões

Cada recurso precisa servir a pelo menos um destes: sistema financeiro, serviço de API, automação
industrial, regras de ERP e linguagem embutida em outro produto.

## Decisões em estudo

- **Paralelismo.** Uma trava global é simples, mas limita o ganho. A alternativa são instâncias
  isoladas, uma por thread, trocando mensagens. A escolha depende de medições, depois da v0.8.
- **Máquina virtual.** Só se a velocidade for um limite medido em programas reais.

## O que não está nos planos

Compilar cada programa para um binário nativo. O Enlace é interpretado por decisão de projeto: o
mesmo arquivo `.enlace` deve rodar em qualquer sistema que tenha o interpretador.

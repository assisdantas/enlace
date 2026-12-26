# Roadmap do Enlace

O plano é uma versão a cada dois meses, até a 1.0 em novembro de 2027. As datas são **metas**: uma
versão só sai quando cumpre seus critérios de conclusão, mesmo que atrase.

## Visão geral

| Versão | Meta | Tema | Depende de |
|---|---|---|---|
| v0.7 | janeiro de 2027 | Primeira release pública | – |
| v0.8 | março de 2027 | Genéricos reais | v0.7 |
| v0.9 | maio de 2027 | Coletor de ciclos | v0.7 |
| v0.10 | julho de 2027 | Paralelismo real | v0.9 |
| v0.11 | setembro de 2027 | Interfaces e herança | v0.8 |
| v1.0 | novembro de 2027 | Estabilidade | todas |

As Fases 1 a 7, já concluídas, formam a base da v0.7 e estão descritas no [histórico](HISTORICO.md).

## v0.7 — Primeira release pública

- [x] Memória, closures, métodos, módulos, exceções e tarefas cooperativas (Fases 1 a 7)
- [x] Erro claro quando a recursão passa do limite
- [x] Conversão `decimal(x)`
- [x] Aceitar arquivos com quebra de linha do Windows (CRLF)
- [x] Testes automatizados, com repetição para falhas intermitentes
- [x] Validação em Linux e macOS
- [x] Troca de tarefas sem funções obsoletas do sistema
- [ ] Binários prontos para baixar (geração automática pronta; saem com a primeira release)

**Pronta quando:** todos os exemplos passarem nos três sistemas, automaticamente.

## v0.8 — Genéricos reais (Fase 8)

- [ ] `tipo Pilha<T>(...)` com `T` checado em cada uso
- [ ] `T` disponível também nos métodos do tipo

**Pronta quando:** misturar tipos na mesma `Pilha<T>` for erro antes da execução, sem recusar
programas que hoje são válidos.

## v0.9 — Coletor de ciclos (Fase 9)

- [ ] Detectar e liberar estruturas que se referenciam em círculo

**Pronta quando:** um programa que cria ciclos sem parar mantiver a memória estável.

## v0.10 — Paralelismo real (Fase 10)

- [ ] Execução em threads do sistema operacional
- [ ] Esperar uma tarefa, receber seu resultado e cancelá-la

O desenho previsto usa uma trava global do interpretador. Ela mantém o acesso à memória seguro, mas
limita o ganho em cálculos puros; o benefício maior é em operações de espera.

**Pronta quando:** os testes de estresse passarem repetidamente sem falhas intermitentes.

## v0.11 — Interfaces e herança (Fase 11)

- [ ] Declarar um contrato e checar quem o implementa
- [ ] Reaproveitar campos e métodos entre tipos

**Pronta quando:** uma função puder receber qualquer tipo que cumpra uma interface, com checagem
antes da execução.

## v1.0 — Estabilidade

- [ ] Sintaxe congelada: programas da 1.0 continuam rodando em toda a série 1.x
- [ ] Referência completa e um tutorial para iniciantes
- [ ] Isolamento completo de nomes entre módulos
- [ ] Mensagens de erro com sugestão ("você quis dizer `imprimir`?")

## Depois da 1.0

Ideias que orientam o projeto, sem data nem ordem definida:

- **Desempenho:** bytecode com máquina virtual, se a velocidade virar um limite real.
- **Biblioteca padrão:** expressões regulares, rede, datas, JSON e decimal exato.
- **Ferramentas:** extensão para editores, formatador de código e modo interativo.
- **Ecossistema:** gerenciador de pacotes e uso embutido em outros programas.
- **Segurança:** checagem de uso de valores depois de transferidos.

## O que não está nos planos

Compilar cada programa para um binário nativo. O Enlace é interpretado por decisão de projeto: o
mesmo arquivo `.enlace` deve rodar em qualquer sistema que tenha o interpretador.

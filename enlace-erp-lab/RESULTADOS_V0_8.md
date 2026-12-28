# Resultados da validação da v0.8

**Parecer: aprovada para publicação, com ressalvas.** Nenhum teste reprovou em nenhum dos ambientes, e uma hora de programas
malformados não produziu nenhuma queda. As ressalvas são os defeitos já conhecidos, listados no fim.

| Item | Valor |
|---|---|
| Candidato | `src/` do commit `b4f929c`, versão `0.8.0-dev` |
| Máquina local | Windows 11 x64, Intel i7-13650HX, GCC 15.2.0 |
| Data | 28 de dezembro de 2026 |

O que mudou no ERP e nos testes está na [seção 10 do plano](PLANO.md#10-adaptação-à-v08). O parecer da versão anterior está em
[RESULTADOS_VALIDACAO.md](RESULTADOS_VALIDACAO.md).

## Nesta máquina

| Verificação | Resultado |
|---|---|
| Testes do ERP Lab | 633: 623 aprovados, 8 limitações conhecidas, 2 de outros sistemas, nenhum reprovado |
| Os mesmos, com o detector de comportamento indefinido, 3 repetições | Mesmo resultado |
| Comandos para editores, conferidos com o ERP | 30 de 30 |
| Suíte do projeto, 80 repetições | Nenhuma falha |
| 625 programas, inclusive o ERP, no mesmo processo | 1.875 execuções em sequência e 15.000 em 8 threads, sem interferência e com toda a memória devolvida |
| 10.000 programas estragados, com o detector | 9.535 recusados com mensagem, 455 executados e nenhuma queda. Dez não terminaram, porque a alteração criou uma repetição sem fim no próprio programa |
| Formatador | 767 programas; 2.085 versões com os espaços bagunçados voltaram à mesma forma |

As limitações conhecidas eram 12 na v0.7. Quatro foram corrigidas: `para cada` sobre texto, número negativo em `caso`, arquivo fora de
UTF-8 e variável com nome de `tipo`.

## Desempenho em relação à v0.7

No Windows, na máquina local. Mediana de cinco medidas, nas duas versões, uma em seguida da outra.

| Programa | v0.7 (ms) | v0.8 (ms) | v0.7 (MB) | v0.8 (MB) |
|---|---|---|---|---|
| `D02_checagem` | 224 | 339 | 33,5 | 45,9 |
| `D07_lista_extensa` | 441 | 454 | 106,5 | 121,9 |
| `D08_ordenar` | 240 | 298 | 49,7 | 57,5 |
| `D11_recursao` | 255 | 98 | 7,2 | 7,1 |
| `D13_chamadas` | 1.099 | 540 | 7,1 | 7,1 |
| `D15_dividir_e_unir` | 142 | 151 | 73,1 | 89,2 |
| `D16_arquivo` | 151 | 173 | 58,9 | 65,1 |
| `D17_closures_e_metodos` | 551 | 222 | 7,1 | 7,1 |
| `D18_excecoes` | 338 | 183 | 7,1 | 7,1 |
| `D19_resultado` | 762 | 381 | 11,8 | 12,9 |

- **Chamadas de função, métodos, exceções e `Resultado`** levam cerca de metade do tempo, ou menos. O ganho vem de uma correção que só
  afeta o Windows.
- **A checagem de programas muito grandes** ficou cerca de 50% mais lenta, e a memória subiu até 37%. A v0.8 guarda a posição de cada
  trecho do código e a lista da memória de cada programa.
- `D01`, `D03`, `D14` e `D20` ficaram iguais.
- O ERP adaptado não roda na v0.7. Em relação às medidas de [DESEMPENHO.md](DESEMPENHO.md), do dia anterior, 10.000 clientes levam
  3,4 s, contra 3,7 s, e usam 61 MB, contra 50 MB; 5.000 pedidos levam 8,4 s, contra 9,5 s, e usam 156 MB, contra 128 MB.

No Linux x64, em uma máquina do GitHub, com o mesmo método:

| Programa | v0.7 (ms) | v0.8 (ms) | Diferença |
|---|---|---|---|
| `D02_checagem` | 378 | 417 | +10% |
| `D08_ordenar` | 245 | 279 | +14% |
| `D11_recursao` | 77 | 81 | +5% |
| `D13_chamadas` | 429 | 447 | +4% |
| `D17_closures_e_metodos` | 161 | 174 | +8% |
| `D18_excecoes` | 120 | 133 | +11% |
| `D19_resultado` | 291 | 302 | +4% |

Ali não havia o custo que foi corrigido no Windows, e aparece só o do controle de memória por programa.

No macOS, Intel e ARM64, as medidas variaram demais para comparar as chamadas de função: a mesma versão mudou até 40% entre uma rodada e
outra. Só `D08_ordenar` ficou mais lento em todas, de 12% a 25%. Nas duas versões, as chamadas ali levam de 3 a 10 vezes o tempo do
Linux; a causa provável está na tarefa E19 de [TRABALHO.md](../projeto/TRABALHO.md).

## Todas as plataformas

Execução no GitHub, com os mesmos 633 testes.

| Ambiente | Repetições | Aprovados | Limitações conhecidas | De outros sistemas | Reprovados |
|---|---|---|---|---|---|
| Linux x64 | 80 | 625 | 8 | 0 | 0 |
| Linux ARM64 | 80 | 625 | 8 | 0 | 0 |
| Linux x64, Clang | 80 | 625 | 8 | 0 | 0 |
| Linux x64, tarefas com pthread | 80 | 625 | 8 | 0 | 0 |
| Linux x64, detector de erros de memória | 3 | 625 | 8 | 0 | 0 |
| Linux x64, detector de comportamento indefinido | 3 | 625 | 8 | 0 | 0 |
| macOS x64 | 80 | 624 | 8 | 1 | 0 |
| macOS ARM64 | 80 | 624 | 8 | 1 | 0 |
| Windows x64 | 80 | 623 | 8 | 2 | 0 |

Na primeira tentativa, o Clang recusou uma linha do formatador por estilo, sem defeito de funcionamento. Ela foi reescrita, e a
validação foi refeita.

## Uma hora de programas malformados

Programas estragados de propósito, durante uma hora em cada ambiente, no commit `7052630`. Ele difere do candidato só na linha do
formatador reescrita para o Clang.

| Ambiente | Programas | Pontos de falta de memória | Quedas |
|---|---|---|---|
| Linux ARM64 | 3.658.050 | 40.802 | 0 |
| Linux x64, detector de comportamento indefinido | 2.991.150 | 41.082 | 0 |
| Windows x64 | 2.086.550 | 41.038 | 0 |
| Linux x64, detector de erros de memória | 401.500 | 40.827 | 0 |

São 9.137.250 programas, sem nenhuma queda.

## Defeitos encontrados

Nenhum defeito novo do interpretador. Seguem abertos 13 defeitos da [auditoria](../projeto/AUDITORIA.md), todos com versão
marcada. Seis são altos, e são as ressalvas deste parecer:

| Defeito | Consequência | Correção |
|---|---|---|
| N6 | `decimal` não é exato: não serve para dinheiro. O ERP guarda os valores em centavos, com `inteiro64` | v0.9 |
| T9 | Genéricos definidos pelo usuário não são conferidos | v0.10 |
| M14 | Estruturas que apontam umas para as outras em círculo não são liberadas | v0.11 |
| B4 | Erro não capturado em uma tarefa encerra o programa inteiro | v0.11 |
| B5 | Não há como esperar, cancelar ou receber o resultado de uma tarefa | v0.11 |
| B6 | Todo programa tem acesso irrestrito a arquivos: não execute programas em que não confia | v0.12 |

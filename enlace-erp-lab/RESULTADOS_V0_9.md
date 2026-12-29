# Resultados da validação da v0.9

**Parecer: aprovada com ressalvas.** Nenhum teste do ERP Lab foi reprovado nos nove ambientes, e uma hora de programas malformados em
cada um de quatro ambientes não produziu nenhuma queda. As ressalvas são os defeitos já conhecidos, listados no fim.

| Item | Valor |
|---|---|
| Candidato | `src/` do commit `7e69b8b`, versão `0.9.0-dev`. O commit `bfee888` só muda o número para `0.9.0`, e o ERP Lab foi repetido nele, com o mesmo resultado |
| Máquina local | Windows 11 x64, Intel i7-13650HX, GCC 15.2.0 |
| Data | 28 de dezembro de 2026 |

O que mudou no ERP e nos testes está na [seção 11 do plano](PLANO.md#11-adaptação-à-v09). O parecer da versão anterior está em
[RESULTADOS_V0_8.md](RESULTADOS_V0_8.md).

## Nesta máquina

| Verificação | Resultado |
|---|---|
| Testes do ERP Lab | 659: 654 aprovados, 3 limitações conhecidas, 2 de outros sistemas, nenhum reprovado |
| Os mesmos, com o detector de comportamento indefinido, 3 repetições | Mesmo resultado |
| 15 falhas de dinheiro e de data introduzidas de propósito no ERP | As 15 percebidas pelos testes |
| Comandos para editores, conferidos com o ERP | 30 de 30 |
| Suíte do projeto, 80 repetições | Nenhuma falha |
| Contas e datas sorteadas, comparadas com o Python | 100.000 certas nesta versão, e mais de 1,5 milhão antes dela |
| 658 programas, inclusive o ERP, no mesmo processo | 1.974 execuções em sequência e 15.792 em 8 threads, sem interferência e com toda a memória devolvida |
| Programas malformados, 45 segundos | 38.450 programas e 49.087 pontos de falta de memória, sem nenhuma queda |

As limitações conhecidas eram 8 na v0.8. As cinco de números foram corrigidas; as três que restam são de memória: M14 e M15.

## Desempenho em relação à v0.8

No Windows, na máquina local. Mediana de três medidas, com cada versão executando o ERP da sua época.

| Programa | v0.8 (ms) | v0.9 (ms) | v0.8 (MB) | v0.9 (MB) |
|---|---|---|---|---|
| `D04_clientes_1000` | 393 | 200 | 18,1 | 16,9 |
| `D05_clientes_10000` | 3.168 | 1.335 | 61,1 | 55,4 |
| `D06_clientes_100000` | 41.043 | 22.156 | 488,9 | 440,2 |
| `D09_muitos_pedidos` | 7.791 | 4.002 | 155,8 | 141,2 |
| `D10_muitos_itens` | 1.141 | 1.090 | 28,1 | 25,4 |
| `D12_lotes` | 146 | 127 | 21,9 | 20,3 |
| `D07_lista_extensa` | 447 | 407 | 121,9 | 106,2 |
| `D08_ordenar` | 290 | 271 | 57,5 | 51,3 |
| `D11_recursao` | 96 | 105 | 7,1 | 7,1 |
| `D13_chamadas` | 512 | 529 | 7,1 | 7,1 |

- **O ERP leva cerca de metade do tempo** com muitos cadastros e pedidos. O ganho vem de `inteiro_de_texto`, no lugar da conversão que
  o ERP fazia dígito a dígito: ler e conferir 5.000 pedidos passou de 5,3 s para 1,6 s.
- **Listas grandes usam até 13% menos memória**, porque cada valor ficou menor.
- **Recursão e chamadas** ficaram de 3% a 9% mais lentas.
- Os outros programas ficaram praticamente iguais.

## Todas as plataformas

Execução no GitHub, com os mesmos 659 testes.

| Ambiente | Repetições | Aprovados | Limitações conhecidas | De outros sistemas | Reprovados |
|---|---|---|---|---|---|
| Linux x64 | 80 | 656 | 3 | 0 | 0 |
| Linux ARM64 | 80 | 656 | 3 | 0 | 0 |
| Linux x64, Clang | 80 | 656 | 3 | 0 | 0 |
| Linux x64, tarefas com pthread | 80 | 656 | 3 | 0 | 0 |
| Linux x64, detector de erros de memória | 3 | 656 | 3 | 0 | 0 |
| Linux x64, detector de comportamento indefinido | 3 | 656 | 3 | 0 | 0 |
| Windows x64 | 80 | 654 | 3 | 2 | 0 |
| macOS x64 | 80 | 655 | 3 | 1 | 0 |
| macOS ARM64 | 80 | 655 | 3 | 1 | 0 |

## Uma hora de programas malformados

Programas estragados de propósito, durante uma hora em cada ambiente.

| Ambiente | Programas | Pontos de falta de memória | Quedas |
|---|---|---|---|
| Linux ARM64 | 4.025.750 | 48.828 | 0 |
| Windows x64 | 3.602.900 | 49.089 | 0 |
| Linux x64, detector de comportamento indefinido | 2.932.550 | 49.133 | 0 |
| Linux x64, detector de erros de memória | 486.000 | 48.876 | 0 |

## Defeitos encontrados

Um, corrigido antes deste parecer: o decimal novo aumentou a memória de pilha de cada nível de recursão, e na compilação com o detector de
erros de memória 500 chamadas seguidas passavam do limite. Cada nível usa agora menos pilha que na v0.8 (decisão D48).

Seguem abertos os defeitos da [auditoria](../projeto/AUDITORIA.md) já marcados para outras versões. Cinco são altos, e são as
ressalvas:

| Defeito | Consequência | Correção |
|---|---|---|
| T9 | Genéricos definidos pelo usuário não são conferidos | v0.10 |
| M14 | Estruturas que apontam umas para as outras em círculo não são liberadas | v0.11 |
| B4 | Erro não capturado em uma tarefa encerra o programa inteiro | v0.11 |
| B5 | Não há como esperar, cancelar ou receber o resultado de uma tarefa | v0.11 |
| B6 | Todo programa tem acesso irrestrito a arquivos: não execute programas em que não confia | v0.12 |

# Resultados da validação da v0.10

**Parecer: aprovada com ressalvas.** O ERP Lab usa todos os recursos da v0.10, nenhum teste foi reprovado nos nove ambientes, e uma hora de
programas malformados em cada um de quatro ambientes não produziu nenhuma queda. As ressalvas são os defeitos já conhecidos, listados no fim.

| Item | Valor |
|---|---|
| Candidato | Commit `4b15feb`, versão `0.10.0` |
| Máquina local | Windows 11 x64, Intel i7-13650HX, GCC 15.2.0 |
| Data | 29 de dezembro de 2026 |

O que mudou no ERP e nos testes está na [seção 12 do plano](PLANO.md#12-adaptação-à-v010). O parecer da versão anterior está em
[RESULTADOS_V0_9.md](RESULTADOS_V0_9.md).

## Nesta máquina

| Verificação | Resultado |
|---|---|
| Testes do ERP Lab, com o detector de comportamento indefinido | 683: 678 aprovados, 3 limitações conhecidas, 2 de outros sistemas, nenhum reprovado |
| Demonstração comparada com a da versão anterior | Mesmos relatórios e mesmos arquivos gravados |
| 15 falhas introduzidas de propósito no código novo do ERP | 13 percebidas na primeira vez; com dois testes novos, as 15 |
| Suíte do projeto, 80 repetições | Nenhuma falha |
| Comandos para editores, conferidos com o ERP | 32 de 32 |
| Contas e datas sorteadas, comparadas com o Python | 100.000 certas |
| Programas malformados | 42.900 programas, sem nenhuma queda |

## Todas as plataformas

Execução no GitHub, com os mesmos 683 testes.

| Ambiente | Repetições | Aprovados | Limitações conhecidas | De outros sistemas | Reprovados |
|---|---|---|---|---|---|
| Linux x64 | 80 | 680 | 3 | 0 | 0 |
| Linux ARM64 | 80 | 680 | 3 | 0 | 0 |
| Linux x64, Clang | 80 | 680 | 3 | 0 | 0 |
| Linux x64, tarefas com pthread | 80 | 680 | 3 | 0 | 0 |
| Linux x64, detector de erros de memória | 3 | 680 | 3 | 0 | 0 |
| Linux x64, detector de comportamento indefinido | 3 | 680 | 3 | 0 | 0 |
| Windows x64 | 80 | 678 | 3 | 2 | 0 |
| macOS x64 | 80 | 679 | 3 | 1 | 0 |
| macOS ARM64 | 80 | 679 | 3 | 1 | 0 |

Os testes do projeto passaram em 8 ambientes, e os da extensão do VS Code em 4, em Windows, Linux e macOS.

## Uma hora de programas malformados

Programas estragados de propósito, durante uma hora em cada ambiente.

| Ambiente | Programas | Pontos de falta de memória | Quedas |
|---|---|---|---|
| Linux ARM64 | 4.675.900 | 73.497 | 0 |
| Linux x64, detector de comportamento indefinido | 4.191.000 | 73.801 | 0 |
| Windows x64 | 3.348.500 | 73.782 | 0 |
| Linux x64, detector de erros de memória | 416.650 | 73.546 | 0 |
| **Total** | **12.632.050** | **294.626** | **0** |

## Em relação ao candidato anterior

O candidato anterior, `33242aa`, não tinha as mensagens de quando falta o nome depois de `fixo` e de `interface`
([D57](../projeto/DECISOES.md)).

| Verificação | Candidato anterior | Este candidato |
|---|---|---|
| Uma hora de programas malformados em quatro ambientes | 11.322.900 programas, nenhuma queda | 12.632.050 programas, nenhuma queda |
| Pontos de falta de memória | 283.552, em 97 programas | 294.626, em 106 programas |
| 13.134 programas gerados, executados nos dois | | Os mesmos aceitos e recusados; em 137, só a mensagem mudou |

A quantidade de programas em uma hora depende da máquina que o GitHub empresta, e não mede velocidade. Os pontos de falta de memória
aumentaram porque há nove programas de teste a mais.

## Desempenho em relação à v0.9

No Windows, na máquina local, na tomada e nos núcleos rápidos do processador. As duas versões rodaram alternadas, cada uma com o ERP da sua
época, e a tabela traz a mediana, com o menor tempo entre parênteses.

| Programa | Medidas | v0.9 (ms) | v0.10 (ms) | v0.9 (MB) | v0.10 (MB) |
|---|---|---|---|---|---|
| `D05_clientes_10000` | 7 | 1.721 (1.404) | 2.035 (1.464) | 54,9 | 60,4 |
| `D06_clientes_100000` | 3 | 24.485 (23.872) | 22.030 (20.993) | 439,5 | 485,5 |
| `D07_lista_extensa` | 7 | 452 (434) | 472 (444) | 106,0 | 106,1 |
| `D09_muitos_pedidos` | 5 | 5.041 (4.156) | 5.600 (4.448) | 140,2 | 147,8 |
| `D10_muitos_itens` | 7 | 1.288 (1.234) | 1.373 (1.262) | 24,9 | 27,0 |
| `D11_recursao` | 9 | 110 (104) | 109 (105) | 6,5 | 6,6 |
| `D13_chamadas` | 9 | 676 (638) | 647 (584) | 6,5 | 6,5 |

- **Com 100 mil clientes, o ERP leva 10% menos tempo,** porque o índice novo guarda a chave de cada registro. Ele usa 10% mais memória.
- **Com muitos pedidos, leva cerca de 10% mais.** Com o mesmo ERP nas duas versões, `D09` levou 2% menos: a diferença vem das funções
  genéricas no lugar de laços escritos à mão.
- **`D05` variou demais para uma conclusão:** o maior tempo foi o dobro do menor nas duas versões. Pelos menores tempos, a v0.10 leva 4% mais.
- **Copiar o estado inteiro** do ERP, com 10.000 clientes e 1.000 pedidos, leva cerca de 17 ms. É o custo de cada `tudo_ou_nada`.
- Nos programas que não usam o ERP, as diferenças ficaram dentro da variação entre medidas.

## Defeitos encontrados

| O quê | Onde | Situação |
|---|---|---|
| Função anônima guardada em um `tipo` prendia a memória do lugar onde nascia, mesmo sem usar nada dele: 387 MB em `memoria_recusas` | Linguagem | Corrigido (D56) |
| A primeira versão do índice novo chamava uma função por candidato, e a busca em 100 mil clientes ficou duas vezes mais lenta | ERP | Corrigido |

Seguem abertos os defeitos da [auditoria](../projeto/AUDITORIA.md) já marcados para outras versões. Os altos são M14, B4 e B5 (v0.11) e B6 (v0.12). O T9, que era
ressalva na v0.9, foi corrigido.

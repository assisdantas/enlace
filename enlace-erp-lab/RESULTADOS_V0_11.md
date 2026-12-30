# Resultados da validação da v0.11

**Parecer: aprovada com ressalvas.** O ERP Lab usa todos os recursos da v0.11, nenhum teste foi reprovado nos nove ambientes, e uma hora de
programas malformados em cada um de quatro ambientes não produziu nenhuma queda. As ressalvas são o defeito que segue aberto, no fim, e os
programas que ficaram de 3% a 4% mais lentos.

| Item | Valor |
|---|---|
| Candidato | Commit `d2144f6`, versão `0.11.0` |
| Máquina local | Windows 11 x64, Intel i7-13650HX, GCC 15.2.0 |
| Data | 30 de dezembro de 2026 |

O que mudou no ERP e nos testes está na [seção 13 do plano](PLANO.md#13-adaptação-à-v011). O parecer da versão anterior está em
[RESULTADOS_V0_10.md](RESULTADOS_V0_10.md).

## Nesta máquina

| Verificação | Resultado |
|---|---|
| Testes do ERP Lab, com o detector de comportamento indefinido | 721: 719 aprovados, 2 de outros sistemas, nenhum reprovado |
| Demonstração comparada com a da versão anterior | Mesmos relatórios, mais o balancete, e mesmos arquivos gravados |
| 21 falhas introduzidas de propósito no código novo do ERP | 20 percebidas na primeira vez; com um teste novo, as 21 |
| Suíte do projeto, 80 repetições | Nenhuma falha |
| Os 683 testes do ERP da v0.10 no interpretador novo | 677 aprovados, 2 de outros sistemas, 3 vazamentos conhecidos que deixaram de existir e 1 mensagem de erro que mudou |
| Programas de tarefas sorteados, comparados com um modelo em Python | 1.500 iguais no Windows e 1.200 no Linux |
| Detector de erros de memória, com a procura de círculos a cada instrução | Nenhum erro |
| Comandos para editores, conferidos com o ERP | 35 de 35 |
| Contas e datas sorteadas, comparadas com o Python | 100.000 certas |
| Programas malformados | 33.550 programas, sem nenhuma queda |

## Todas as plataformas

Execução no GitHub, com os mesmos 721 testes.

| Ambiente | Repetições | Aprovados | De outros sistemas | Reprovados |
|---|---|---|---|---|
| Linux x64 | 80 | 721 | 0 | 0 |
| Linux ARM64 | 80 | 721 | 0 | 0 |
| Linux x64, Clang | 80 | 721 | 0 | 0 |
| Linux x64, tarefas com pthread | 80 | 721 | 0 | 0 |
| Linux x64, detector de erros de memória | 3 | 721 | 0 | 0 |
| Linux x64, detector de comportamento indefinido | 3 | 721 | 0 | 0 |
| Windows x64 | 80 | 719 | 2 | 0 |
| macOS x64 | 80 | 720 | 1 | 0 |
| macOS ARM64 | 80 | 720 | 1 | 0 |

Os testes do projeto passaram em 8 ambientes, e os da extensão do VS Code em 4, em Windows, Linux e macOS. Os do projeto rodaram no commit
`022ddfe`, que só muda os testes: o interpretador é o mesmo do candidato.

## Uma hora de programas malformados

Programas estragados de propósito, durante uma hora em cada ambiente.

| Ambiente | Programas | Pontos de falta de memória | Quedas |
|---|---|---|---|
| Linux ARM64 | 4.958.600 | 93.918 | 0 |
| Linux x64, detector de comportamento indefinido | 3.800.250 | 94.040 | 0 |
| Windows x64 | 3.447.450 | 94.037 | 0 |
| Linux x64, detector de erros de memória | 425.650 | 93.938 | 0 |
| **Total** | **12.631.950** | **375.933** | **0** |

## Desempenho em relação à v0.10

No Windows, na máquina local, na tomada e nos núcleos rápidos do processador. As duas versões rodaram alternadas, cada uma com o ERP da sua
época, e a tabela traz a mediana, com o menor tempo entre parênteses.

| Programa | Medidas | v0.10 (ms) | v0.11 (ms) | v0.10 (MB) | v0.11 (MB) |
|---|---|---|---|---|---|
| `D05_clientes_10000` | 7 | 1.449 (1.368) | 1.039 (1.019) | 60,7 | 62,4 |
| `D06_clientes_100000` | 3 | 20.147 (19.227) | 19.574 (19.110) | 485,6 | 492,4 |
| `D07_lista_extensa` | 7 | 428 (421) | 441 (435) | 106,2 | 106,2 |
| `D09_muitos_pedidos` | 5 | 4.604 (4.552) | 3.432 (3.330) | 148,4 | 151,8 |
| `D10_muitos_itens` | 7 | 1.228 (1.196) | 1.171 (1.125) | 27,1 | 28,1 |
| `D11_recursao` | 9 | 107 (103) | 89 (88) | 6,6 | 6,6 |
| `D13_chamadas` | 9 | 541 (528) | 448 (439) | 6,6 | 6,6 |
| `D20_tarefas_pendentes` | 5 | 169 (166) | 176 (175) | 184,9 | 187,5 |
| Um milhão de pares em círculo | 3 | 2.043 (2.009) | 1.923 (1.861) | 1.170,7 | 20,4 |

- **Chamadas de função e recursão levam 17% menos tempo.** O ERP leva de 5% a 28% menos, exceto com 100 mil clientes: ali, a diferença fica perto da
  variação entre medidas.
- **Percorrer uma lista longa e criar tarefas leva de 3% a 4% mais.**
- **No Linux,** medido na mesma máquina em uma máquina virtual, os mesmos programas levaram de 9% a 36% menos tempo, exceto `D07`, que levou 4% mais.
- **Memória:** a dos programas do ERP cresceu de 1% a 4%. Valores em círculo, que antes não eram liberados, passaram de 1.171 MB para 20 MB.

## Defeitos encontrados

| O quê | Onde | Situação |
|---|---|---|
| O custo de cada chamada crescia com a quantidade de funções, métodos e tipos do programa. Com as funções novas do ERP, lançar pedidos com muitos itens ficou 18% mais lento | Linguagem | Corrigido (D64) |
| `testes/instancias.sh` rodava os testes de limite sem o limite, e a memória crescia até derrubar a máquina do GitHub | Testes | Corrigido |
| A folga de memória para o detector de erros era menor que a reserva dele | Testes | Corrigido |

Segue aberto um defeito da [auditoria](../projeto/AUDITORIA.md), o B6: um programa acessa tudo o que o usuário acessa. As permissões estão previstas para a v0.12.

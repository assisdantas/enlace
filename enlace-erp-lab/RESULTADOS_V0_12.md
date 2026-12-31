# Resultados da validação da v0.12

**Parecer: aprovada com ressalvas.** O ERP Lab usa todos os recursos da v0.12, nenhum teste foi reprovado nos nove ambientes, e uma hora de
programas malformados em cada um de quatro ambientes não produziu nenhuma queda. A velocidade é a mesma da v0.11. As ressalvas são os limites
do que a versão oferece, no fim.

| Item | Valor |
|---|---|
| Candidato | Commit `fe76155`, versão `0.12.0` |
| Máquina local | Windows 11 x64, Intel i7-13650HX, GCC 15.2.0 |
| Data | 30 de dezembro de 2026 |

O que mudou no ERP e nos testes está na [seção 14 do plano](PLANO.md#14-adaptação-à-v012). O parecer da versão anterior está em
[RESULTADOS_V0_11.md](RESULTADOS_V0_11.md).

## Nesta máquina

| Verificação | Resultado |
|---|---|
| Testes do ERP Lab, 40 repetições | 741: 739 aprovados, 2 de outros sistemas, nenhum reprovado |
| ERP usado pela biblioteca, em Python | 42 conferências certas, com os mesmos relatórios e arquivos do interpretador |
| ERP usado pela biblioteca, em C | Igual ao calculado à mão, sem erros de memória nem memória esquecida |
| 23 falhas introduzidas de propósito no ERP, nas permissões e no módulo Python | Todas percebidas |
| Os 721 testes do ERP da v0.11 no interpretador novo | 719 aprovados, 2 de outros sistemas |
| Suíte do projeto, 80 repetições | Nenhuma falha |
| Caminhos sorteados contra as permissões | 6.000 no Windows e 90.000 no Linux, sem nenhum acesso indevido |
| Usos sorteados da biblioteca | 4.469, sem falha |
| Programas de tarefas sorteados, comparados com um modelo em Python | 1.500 iguais |
| Exemplos em C, Python e Lazarus | Certos; em C e Lazarus, também em 32 bits |
| Contas e datas sorteadas, comparadas com o Python | 100.000 certas |
| Extensão 0.4.1 | 103 testes, e outros 20 dentro do VS Code |

## Todas as plataformas

Execução no GitHub, com os mesmos 741 testes, o caixa em C e o ERP dentro do Python.

| Ambiente | Repetições | Aprovados | De outros sistemas | Reprovados |
|---|---|---|---|---|
| Linux x64 | 80 | 741 | 0 | 0 |
| Linux ARM64 | 80 | 741 | 0 | 0 |
| Linux x64, Clang | 80 | 741 | 0 | 0 |
| Linux x64, tarefas com pthread | 80 | 741 | 0 | 0 |
| Linux x64, detector de erros de memória | 3 | 741 | 0 | 0 |
| Linux x64, detector de comportamento indefinido | 3 | 741 | 0 | 0 |
| Windows x64 | 80 | 739 | 2 | 0 |
| macOS x64 | 80 | 740 | 1 | 0 |
| macOS ARM64 | 80 | 740 | 1 | 0 |

O ERP dentro do Python não roda com o detector de erros de memória, que não funciona ali. O caixa em C roda. Os testes do projeto passaram em 8 ambientes, e os da
extensão, em Windows, Linux e macOS. O ERP rodou no commit `3ebb95d`, que só muda o ERP, os testes e o guia: o interpretador é o mesmo do candidato.

## Uma hora de programas malformados

Programas estragados de propósito, durante uma hora em cada ambiente.

| Ambiente | Programas | Pontos de falta de memória | Quedas |
|---|---|---|---|
| Linux ARM64 | 4.910.100 | 95.300 | 0 |
| Linux x64, detector de comportamento indefinido | 3.477.250 | 95.420 | 0 |
| Windows x64 | 2.807.750 | 97.265 | 0 |
| Linux x64, detector de erros de memória | 502.300 | 95.316 | 0 |
| **Total** | **11.697.400** | **383.301** | **0** |

## Desempenho em relação à v0.11

No Windows, na máquina local, na tomada e nos núcleos rápidos do processador. As duas versões rodaram alternadas, cada uma com o ERP da sua
época, e a tabela traz a mediana, com o menor tempo entre parênteses.

| Programa | Medidas | v0.11 (ms) | v0.12 (ms) | v0.11 (MB) | v0.12 (MB) |
|---|---|---|---|---|---|
| `D05_clientes_10000` | 7 | 1.037 (945) | 1.008 (931) | 62,6 | 62,5 |
| `D06_clientes_100000` | 3 | 20.073 (19.356) | 20.416 (18.799) | 492,4 | 492,7 |
| `D07_lista_extensa` | 7 | 431 (423) | 432 (420) | 106,2 | 106,2 |
| `D09_muitos_pedidos` | 5 | 3.630 (3.403) | 3.654 (3.522) | 151,9 | 151,7 |
| `D10_muitos_itens` | 7 | 1.108 (1.062) | 1.094 (1.047) | 28,0 | 28,1 |
| `D11_recursao` | 9 | 90 (87) | 92 (89) | 6,6 | 6,7 |
| `D13_chamadas` | 9 | 446 (436) | 448 (437) | 6,6 | 6,6 |
| `D20_tarefas_pendentes` | 5 | 170 (157) | 160 (156) | 187,5 | 187,4 |
| Um milhão de pares em círculo | 3 | 1.815 (1.708) | 1.882 (1.661) | 20,4 | 20,4 |

- **Tempo e memória são os mesmos.** As diferenças vão de 6% a menos a 4% a mais, e ficam dentro da variação entre medidas.
- **No Linux,** na mesma máquina em uma máquina virtual, as medianas ficaram entre 2% a menos e 3% a mais.
- **Pela biblioteca, uma chamada simples feita do Python leva 19 µs**, contando a conversão dos valores.

## Defeitos encontrados

| O quê | Onde | Situação |
|---|---|---|
| Em 32 bits, com `--memoria`, o Enlace podia dizer que o limite tinha sido passado sem que fosse verdade (M18) | Linguagem | Corrigido |
| O ERP podia gravar por cima da única cópia em uma pasta que não consegue ler | ERP | Corrigido |
| Um caminho com acento não abria a partir de `main` em C no Windows | Exemplo e guia | Corrigido e documentado |

Com as permissões, não resta nenhum defeito conhecido em aberto na [auditoria](../projeto/AUDITORIA.md).

## Ressalvas

- **Sem `--ler`, `--gravar` ou `--restrito`**, um programa acessa tudo o que o usuário acessa. Dentro de outro sistema é o contrário: nada é liberado sem autorização.
- **As permissões não substituem o isolamento do sistema** para código de terceiros.
- **Uma regra ainda não chama funções do sistema** que a executa.
- **Nenhuma aplicação real usa o Enlace ainda.** A loja e o caixa são demonstrações.

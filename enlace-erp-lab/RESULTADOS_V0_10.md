# Resultados da validação da v0.10

**Parecer: preliminar.** O ERP Lab usa todos os recursos da v0.10 e nenhum teste foi reprovado. O parecer final depende da versão candidata à publicação, com uma hora de
programas malformados em cada ambiente.

| Item | Valor |
|---|---|
| Versão testada | `0.10.0-dev`, no ramo `v0.10-tipos` |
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

## No GitHub

| Verificação | Ambientes | Resultado |
|---|---|---|
| ERP Lab, 80 repetições | 9, em Windows, Linux e macOS | Nenhum teste reprovado |
| Testes do projeto | 8, em Windows, Linux e macOS | Nenhuma falha |
| Extensão do VS Code | 4, em Windows, Linux e macOS | Nenhuma falha |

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

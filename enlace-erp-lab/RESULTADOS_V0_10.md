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

No Windows, na máquina local. Mediana de três medidas, com cada versão executando o ERP da sua época; `D06` da v0.10 foi medido uma vez.

| Programa | v0.9 (ms) | v0.10 (ms) | v0.9 (MB) | v0.10 (MB) |
|---|---|---|---|---|
| `D04_clientes_1000` | 213 | 228 | 16,4 | 17,8 |
| `D05_clientes_10000` | 1.337 | 1.387 | 54,9 | 60,4 |
| `D06_clientes_100000` | 24.501 | 19.734 | 439,5 | 485,3 |
| `D09_muitos_pedidos` | 4.054 | 4.443 | 140,2 | 148,1 |
| `D10_muitos_itens` | 1.080 | 1.285 | 24,9 | 26,7 |
| `D12_lotes` | 226 | 171 | 19,8 | 21,2 |
| `D11_recursao` | 135 | 126 | 6,5 | 6,6 |
| `D13_chamadas` | 631 | 674 | 6,5 | 6,5 |

- **Com 100 mil clientes, o ERP leva 19% menos tempo,** porque o índice novo guarda a chave de cada registro. Ele usa 10% mais memória.
- **Com muitos pedidos e itens, leva de 10% a 19% mais.** Com o mesmo ERP nas duas versões, a linguagem ficou 2% mais rápida em `D09` e 10%
  mais lenta em `D10`; o resto vem das funções genéricas no lugar de laços escritos à mão.
- **Copiar o estado inteiro** do ERP, com 10.000 clientes e 1.000 pedidos, leva cerca de 17 ms. É o custo de cada `tudo_ou_nada`.
- Nos programas que não usam o ERP, as diferenças ficaram perto da variação entre medidas.

## Defeitos encontrados

| O quê | Onde | Situação |
|---|---|---|
| Função anônima guardada em um `tipo` prendia a memória do lugar onde nascia, mesmo sem usar nada dele: 387 MB em `memoria_recusas` | Linguagem | Corrigido (D56) |
| A primeira versão do índice novo chamava uma função por candidato, e a busca em 100 mil clientes ficou duas vezes mais lenta | ERP | Corrigido |

Seguem abertos os defeitos da [auditoria](../projeto/AUDITORIA.md) já marcados para outras versões. Os altos são M14, B4 e B5 (v0.11) e B6 (v0.12). O T9, que era
ressalva na v0.9, foi corrigido.

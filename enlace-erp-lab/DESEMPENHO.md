# Desempenho

Medidas da v0.7. A comparação com a v0.8 está em [RESULTADOS_V0_8.md](RESULTADOS_V0_8.md#desempenho-em-relação-à-v07).

Medido em 27 de dezembro de 2026, com o interpretador do commit `ac43711`: Windows 11 x64, Intel i7-13650HX, 32 GB, GCC
15.2.0 com `-O2`. São números de referência, sem meta: só um resultado errado reprova.

Cada programa roda uma vez sem contar e depois três vezes. A tabela traz a mediana, com o menor e o maior tempo.

| Programa | O que mede | Tempo (ms) | Pico (MB) |
|---|---|---|---|
| `D01_inicializacao` | programa mínimo | 8 (7 a 9) | 6,5 |
| `D02_checagem` | checagem de 5.000 funções (30 mil linhas) que não são chamadas | 300 (253 a 614) | 33,0 |
| `D03_modulos` | 200 módulos importados lado a lado | 41 (38 a 41) | 7,5 |
| `D04_clientes_1000` | 1000 clientes no ERP: cadastrar, buscar, gravar e ler | 857 (821 a 1.213) | 15,3 |
| `D05_clientes_10000` | 10000 clientes no ERP: cadastrar, buscar, gravar e ler | 3.747 (3.648 a 4.090) | 49,8 |
| `D06_clientes_100000` | 100000 clientes no ERP: cadastrar, buscar, gravar e ler | 48.321 (47.099 a 55.801) | 396,7 |
| `D07_lista_extensa` | lista de 1 milhão de números | 424 (423 a 426) | 106,0 |
| `D08_ordenar` | ordenar 300 mil números e 100 mil textos | 241 (230 a 276) | 49,2 |
| `D09_muitos_pedidos` | 5.000 pedidos de 4 itens: criar, finalizar, receber, relatórios, gravar e ler | 9.485 (9.408 a 9.490) | 128,5 |
| `D10_muitos_itens` | 20 pedidos de 500 itens diferentes | 1.216 (1.208 a 1.225) | 23,5 |
| `D11_recursao` | fib(25), cerca de 243 mil chamadas | 253 (253 a 256) | 6,7 |
| `D12_lotes` | 2.000 pedidos finalizados por 20 tarefas | 206 (206 a 216) | 18,9 |
| `D13_chamadas` | 1 milhão de chamadas de função | 1.093 (1.082 a 1.106) | 6,6 |
| `D14_texto_extenso` | texto de 16 milhões de letras, com busca e troca | 148 (147 a 150) | 83,1 |
| `D15_dividir_e_unir` | dividir e unir texto de 500 mil partes | 141 (139 a 142) | 72,5 |
| `D16_arquivo` | gravar e ler 100 mil linhas de 60 letras | 164 (163 a 178) | 58,4 |
| `D17_closures_e_metodos` | 300 mil chamadas de método e de função guardada | 551 (540 a 566) | 6,6 |
| `D18_excecoes` | 200 mil erros capturados | 336 (332 a 348) | 6,6 |
| `D19_resultado` | 300 mil Resultados com ? e combinar | 786 (782 a 794) | 11,2 |
| `D20_tarefas_pendentes` | 5.000 tarefas agendadas ao mesmo tempo | 163 (155 a 164) | 186,7 |

`D01`, `D17` e `D18` trazem a mediana de nove medidas. Na passagem de três, saíram com cerca do dobro do tempo (14, 1.194 e
632 ms); repetidos em seguida, voltaram aos valores da tabela. A máquina oscila, então diferenças
de até pouco mais de duas vezes precisam ser medidas de novo antes de qualquer conclusão.

## Fases do ERP

| Fase (ms) | 1.000 clientes | 10.000 clientes | 100.000 clientes |
|---|---|---|---|
| Cadastrar | 274 | 1.372 | 18.429 |
| Buscar todos por código | 7 | 37 | 2.597 |
| Buscar por nome | 1 | 8 | 60 |
| Gravar | 152 | 561 | 4.434 |
| Ler e conferir | 366 | 1.798 | 21.613 |

| Fase | 5.000 pedidos de 4 itens (ms) |
|---|---|
| Criar, finalizar e receber | 969 |
| Relatório de contas | 317 |
| Gravar | 1.948 |
| Ler, conferir e comparar | 6.214 |

No Windows, `agora_ms()` avança em saltos de até 16 ms. Fases menores que isso não têm precisão.

## O que os números mostram

- **Cadastrar e ler crescem um pouco mais que os dados.** De 10 mil para 100 mil clientes, o tempo sobe de 12 a 13 vezes.
- **A busca por código piora com o volume:** de cerca de 4 µs por cliente, com 10 mil, para 26 µs, com 100 mil. A causa não
  foi investigada.
- **Ler é o mais lento no uso com pedidos:** cerca de 6 s para 5.000 pedidos. A linguagem não tem função que
  converta texto em número, e a conversão escrita em Enlace, dígito a dígito, pesa em cada campo numérico.
- **Tarefas pendentes custam memória:** cerca de 37 KB cada. 5.000 ao mesmo tempo ocupam 187 MB. Criadas e concluídas em
  sequência, não acumulam.
- **Uma chamada de função** custa cerca de 1 µs, e um erro capturado, menos de 2 µs.

## Em relação à versão auditada

Mediana de cinco medidas, feitas em seguida nas duas versões. A anterior é o commit `8c12699`, de antes da auditoria.

| Programa | Antes (ms) | Agora (ms) | Antes (MB) | Agora (MB) |
|---|---|---|---|---|
| `D07_lista_extensa` | 424 | 428 | 103,7 | 106,0 |
| `D08_ordenar` | 247 | 241 | 46,9 | 49,2 |
| `D11_recursao` | 267 | 253 | 100,7 | 6,7 |
| `D13_chamadas` | 1.085 | 1.065 | 3,9 | 6,6 |
| `D15_dividir_e_unir` | 137 | 137 | 70,2 | 72,5 |
| `D16_arquivo` | 155 | 164 | 56,3 | 58,4 |
| `D17_closures_e_metodos` | 557 | 539 | 3,9 | 6,6 |
| `D18_excecoes` | 322 | 330 | 22,4 | 6,6 |
| `D19_resultado` | 770 | 749 | 97,5 | 11,2 |

As correções não deixaram o interpretador mais lento, e a memória deixou de crescer em recursão, exceções e `Resultado`. O
consumo mínimo subiu cerca de 2,5 MB. `D02`, `D14` e `D20` ficaram de fora porque a versão anterior não dá o resultado
certo, e os programas do ERP, porque nela o `importar` não acha os módulos. `D01` e `D03` não foram comparados.

## Repetir a medição

```sh
python enlace-erp-lab/ferramentas/medir.py CAMINHO_DO_INTERPRETADOR            # todos, cerca de 5 minutos
python enlace-erp-lab/ferramentas/medir.py CAMINHO_DO_INTERPRETADOR --so D13   # só um
```

`--comparar RELATORIO.json` acrescenta os tempos de uma medição anterior, guardada em `relatorio/desempenho.json`.

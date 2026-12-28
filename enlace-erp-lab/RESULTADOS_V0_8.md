# Resultados da validação da v0.8

**Situação: candidato em validação.** Nesta máquina, nenhum teste reprovou. Falta terminar a execução com 80 repetições nas outras
plataformas e a hora de programas malformados; o parecer sai depois delas.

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

Mediana de cinco medidas, nas duas versões, uma em seguida da outra.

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

- **Chamadas de função, métodos, exceções e `Resultado`** levam cerca de metade do tempo, ou menos.
- **A checagem de programas muito grandes** ficou cerca de 50% mais lenta, e a memória subiu até 37%. A v0.8 guarda a posição de cada
  trecho do código e a lista da memória de cada programa.
- `D01`, `D03`, `D14` e `D20` ficaram iguais.
- O ERP adaptado não roda na v0.7. Em relação às medidas de [DESEMPENHO.md](DESEMPENHO.md), do dia anterior, 10.000 clientes levam
  3,4 s, contra 3,7 s, e usam 61 MB, contra 50 MB; 5.000 pedidos levam 8,4 s, contra 9,5 s, e usam 156 MB, contra 128 MB.

## Outras plataformas

Em execução. Na primeira tentativa, o Clang recusou uma linha do formatador por estilo, sem defeito de funcionamento; ela foi
reescrita, e a validação recomeçou.

## Defeitos encontrados

Nenhum defeito novo do interpretador até aqui. Seguem abertos 13 defeitos da [auditoria](../projeto/AUDITORIA.md), todos com versão
marcada; seis são altos: M14, N6, T9, B4, B5 e B6.

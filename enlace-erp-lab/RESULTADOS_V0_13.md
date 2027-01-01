# Resultados da validação da v0.13

**Parecer: aprovada com ressalvas.** O ERP Lab usa os recursos da v0.13, nenhum teste foi reprovado nos nove ambientes, e uma hora de programas malformados em cada um de quatro
ambientes não produziu nenhuma queda. A velocidade é equivalente à da v0.12, exceto com 100.000 clientes, em que a v0.13 é 4% mais lenta. As ressalvas são os limites do que a versão oferece, no fim.

| Item | Valor |
|---|---|
| Candidato | Commit `90e0ed5`, versão `0.13.0`. Os seguintes só mudam testes e documentos |
| Máquina local | Windows 11 x64, Intel i7-13650HX, GCC 15.2.0 |
| Data | 31 de dezembro de 2026 |

O que mudou no ERP e nos testes está na [seção 15 do plano](PLANO.md#15-adaptação-à-v013). O parecer da versão anterior está em
[RESULTADOS_V0_12.md](RESULTADOS_V0_12.md).

## Nesta máquina

| Verificação | Resultado |
|---|---|
| Testes do ERP Lab, 40 repetições | 760: 758 aprovados, 2 de outros sistemas, nenhum reprovado |
| ERP usado pela biblioteca, em Python | 42 conferências certas, com os mesmos relatórios e arquivos do interpretador |
| ERP usado pela biblioteca, em C | Igual ao calculado à mão, sem erros de memória nem memória esquecida |
| Comandos para editores e balcão, com o ERP | 42 conferências certas |
| 16 falhas introduzidas de propósito no balcão e nos laços do ERP | 14 percebidas; as outras 2 não mudam nenhum resultado |
| Suíte do projeto, 80 repetições | Nenhuma falha |
| Programas de tarefas sorteados, comparados com um modelo em Python | 1.500 iguais |
| Contas e datas sorteadas, comparadas com o Python | 100.000 certas |
| Exemplos em C, Python e Lazarus | Certos |
| Extensão 0.5.0 | 114 testes, e outros 21 dentro do VS Code |

## O ERP da v0.12 no interpretador novo

Dos 741 testes escritos para a v0.12, 711 passam sem mudança, 2 são de outros sistemas e 28 dão outro resultado. Os 28 foram conferidos um a um, e todos vêm de mudanças
[anunciadas](../projeto/notas/v0.13.0.md):

| Motivo | Testes |
|---|---|
| O nome de um tipo aparece sem o apelido do módulo | 11 |
| Remover ou reordenar a lista durante o laço é erro | 6 |
| O mesmo arquivo tem os mesmos tipos; círculo de módulos mostrado por inteiro | 4 |
| Mensagem de erro com sugestão ou explicação | 6 |
| `escopo` deixou de ser palavra reservada | 1 |

Em um dos seis casos da lista alterada, `C40`, o programa antigo não termina: a tarefa que percorre a lista falha com o erro novo, e o programa espera para sempre, em um laço
próprio, por itens que ela não vai mais trazer. Um programa que espera uma tarefa com `esperar` recebe o erro na hora.

O ERP em si não precisou de nenhuma mudança para funcionar. As que recebeu servem para usar os recursos novos.

## Todas as plataformas

Execução no GitHub, com os mesmos 760 testes, o caixa em C e o ERP dentro do Python.

| Ambiente | Repetições | Aprovados | De outros sistemas | Reprovados |
|---|---|---|---|---|
| Linux x64 | 80 | 760 | 0 | 0 |
| Linux ARM64 | 80 | 760 | 0 | 0 |
| Linux x64, Clang | 80 | 760 | 0 | 0 |
| Linux x64, tarefas com pthread | 80 | 760 | 0 | 0 |
| Linux x64, detector de erros de memória | 3 | 760 | 0 | 0 |
| Linux x64, detector de comportamento indefinido | 3 | 760 | 0 | 0 |
| Windows x64 | 80 | 758 | 2 | 0 |
| macOS x64 | 80 | 759 | 1 | 0 |
| macOS ARM64 | 80 | 759 | 1 | 0 |

O ERP dentro do Python não roda com o detector de erros de memória, que não funciona ali. O caixa em C roda. Os testes do projeto passaram em 8 ambientes, com acentos
conferidos em terminais de verdade no Windows, no Linux e no macOS, e os da extensão, em Windows, Linux e macOS.

## Uma hora de programas malformados

Programas estragados de propósito, durante uma hora em cada ambiente.

| Ambiente | Programas | Pontos de falta de memória | Pontos de falta de tempo | Quedas |
|---|---|---|---|---|
| Linux ARM64 | 19.119.950 | 106.400 | 98.436 | 0 |
| Linux x64, detector de comportamento indefinido | 10.171.450 | 106.524 | 98.700 | 0 |
| Windows x64 | 7.700.400 | 109.785 | 98.721 | 0 |
| Linux x64, detector de erros de memória | 885.650 | 106.421 | 98.893 | 0 |
| **Total** | **37.877.450** | **429.130** | **394.750** | **0** |

Na primeira tentativa, o ambiente com o detector de erros de memória passou do limite de 90 minutos do GitHub. Não era travamento: um único processo ficava com `copiar.enlace`, que
leva um segundo por execução nesse ambiente, também na v0.12, e o repetia umas 3.000 vezes. Os processos agora dividem os pontos de cada programa, e a hora foi refeita nos quatro.

## Desempenho em relação à v0.12

No Windows, na máquina local, nos núcleos rápidos do processador. As duas versões rodaram alternadas, cada uma com o ERP da sua época, e a tabela traz a mediana, com
o menor tempo entre parênteses.

| Programa | Medidas | v0.12 (ms) | v0.13 (ms) | v0.12 (MB) | v0.13 (MB) |
|---|---|---|---|---|---|
| `D05_clientes_10000` | 21 | 932 (923) | 938 (913) | 62,6 | 61,8 |
| `D06_clientes_100000` | 5 | 17.593 (17.468) | 18.305 (18.248) | 492,9 | 491,4 |
| `D07_lista_extensa` | 15 | 415 (409) | 420 (415) | 106,2 | 106,2 |
| `D09_muitos_pedidos` | 15 | 3.284 (3.145) | 3.170 (3.108) | 152,2 | 151,5 |
| `D10_muitos_itens` | 31 | 1.028 (1.007) | 1.008 (996) | 28,2 | 27,1 |
| `D11_recursao` | 15 | 85 (83) | 84 (83) | 6,7 | 6,7 |
| `D13_chamadas` | 15 | 422 (414) | 418 (414) | 6,7 | 6,7 |
| `D20_tarefas_pendentes` | 9 | 157 (156) | 158 (157) | 187,4 | 187,5 |
| Um milhão de pares em círculo | 9 | 1.599 (1.586) | 1.622 (1.601) | 20,4 | 20,4 |

- **Com 100.000 clientes, a v0.13 ficou 4% mais lenta**, em todas as fases e nas duas medições feitas. A diferença aparece a partir da mudança que confere as listas percorridas.
- **Nos outros programas, os tempos são equivalentes:** de 3,5% a menos a 1,5% a mais.
- **No Linux,** na mesma máquina em uma máquina virtual, as medianas ficaram entre 4% a menos e 2% a mais.
- **Uma variação do Windows apareceu nesta medição.** Em algumas posições dos dados na memória, que mudam até com o tamanho das variáveis de ambiente, `D10_muitos_itens` leva
  uns 37% a mais, sempre na mesma posição. Aconteceu nas duas versões: em 5 de 128 posições na v0.12 e em 21 na v0.13. Contando também essas, a média da v0.13 foi 4% maior. Por isso, aqui cada execução usa uma posição
  diferente, igual para as duas versões. A causa exata não foi isolada (E56).

## Defeitos encontrados

| O quê | Onde | Situação |
|---|---|---|
| Laços com `parar` no lugar de `continuar` não eram percebidos pelos testes de contas | Testes do ERP | Corrigido, com um teste novo |
| A hora de programas malformados não cabia no limite do GitHub, por má divisão do trabalho | Testes do projeto | Corrigido: mesmos pontos, divididos por igual |
| Depois da publicação, `ciclo_de_funcoes` reprovou uma vez no macOS x64: 1,1 MB a mais, com 1 MB permitido. Não é vazamento: 64 vezes mais voltas cabem em `--memoria 1` no Windows e no Linux | Medição de memória do ERP Lab | Corrigido: um crescimento é confirmado com o dobro das voltas |

Não resta nenhum defeito conhecido em aberto na [auditoria](../projeto/AUDITORIA.md).

## Ressalvas

- **`--tempo` não interrompe a espera pelo teclado.** O limite age assim que a linha chega.
- **As opções do Enlace vêm antes do arquivo.** Escrito depois, `--restrito` vai para o programa, que roda sem restrição.
- **Sem `--ler`, `--gravar` ou `--restrito`**, um programa acessa tudo o que o usuário acessa, e as permissões não substituem o isolamento do sistema para código de terceiros.
- **Uma regra ainda não chama funções do sistema** que a executa.
- **Nenhuma aplicação real usa o Enlace ainda.** O balcão, a loja e o caixa são demonstrações.

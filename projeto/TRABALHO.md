# Organização do trabalho

Quem cuida de quê, como uma mudança entra e o que está em andamento.

**Atualizado em:** 27 de dezembro de 2026.

## Frentes

| Frente | Cuida de | Onde altera |
|---|---|---|
| **Coordenação e núcleo** | Linguagem, interpretador, testes, versões, documentos e integração | Tudo, exceto trabalho em andamento de outra frente |
| **Ferramentas** | Extensão do VS Code, servidor de linguagem, Enlace Studio e depurador | `tools/` e `projeto/ferramentas/` |
| **Validação** | Enlace ERP Lab: aplicação de referência e testes da versão entregue | `enlace-erp-lab/` |

As frentes de ferramentas e de validação trabalham em ramos próprios. Quando precisam de algo do interpretador, pedem;
não alteram. Só a coordenação integra na `main`.

## Como uma mudança entra

1. Necessidade descrita com um exemplo.
2. Se muda a linguagem, um contrato ou a estrutura, uma [decisão](DECISOES.md) registrada.
3. Implementação com teste. Correção de defeito sempre ganha teste de regressão.
4. Revisão e testes pela coordenação.
5. Documentos atualizados na mesma entrega.
6. Integração na `main` e conferência em todos os ambientes.

### Critérios de qualidade

- Compila sem avisos, com GCC e Clang.
- A suíte passa nos oito ambientes. Mudança em tarefas, exceções ou memória passa com 80 repetições.
- Regra nova do checador tem um caso recusado e um aceito.
- Nenhuma dependência nova no interpretador e nenhuma função obsoleta.
- Licença de terceiros conferida antes de incluir.
- O que não foi verificado é dito na entrega.

### Que documento atualizar

| Mudou | Atualize |
|---|---|
| Comportamento da linguagem | [LINGUAGEM.md](../LINGUAGEM.md), a página do site gerada dela e [HISTORICO.md](../HISTORICO.md) |
| Algo que exige ajuste em programas, ou um recurso novo da linguagem | [MUDANCAS.md](../MUDANCAS.md), na seção da versão, com a página do site |
| O que o visitante precisa saber: versão, instalação, recursos, planos | [Site](../docs/index.html) e [README](../README.md) |
| Estrutura interna ou contrato | [ARQUITETURA.md](ARQUITETURA.md) |
| Uma escolha entre alternativas | [DECISOES.md](DECISOES.md) |
| O que o projeto faz ou deixa de fazer | [ESCOPO.md](ESCOPO.md) e [ROADMAP.md](../ROADMAP.md), com a página do site |
| Defeito encontrado ou corrigido | [AUDITORIA.md](AUDITORIA.md), com a página do site |
| Andamento de uma tarefa | Este arquivo |

### Site

A referência, as mudanças, a integração, as versões e a auditoria do site são geradas dos documentos. Toda correção, mudança perceptível ou nova
versão atualiza na mesma entrega:

- `LINGUAGEM.md`, se muda o que alguém percebe ao usar a linguagem;
- `MUDANCAS.md`, se um programa precisa de ajuste ou ganha um recurso: a conferência reprova uma versão sem a sua seção;
- `ROADMAP.md`, se um item fica pronto, entra, sai ou muda de versão;
- `projeto/AUDITORIA.md`, se um defeito é encontrado ou corrigido;
- a página inicial, se muda a versão, a instalação ou o resumo.

Depois, gere as páginas e envie tudo junto:

```bash
python testes/paginas.py ./enlace
```

O GitHub confere a cada envio e reprova página desatualizada, exemplo com saída diferente, palavra ou função sem
documentação, e versões ou contagens que não batem. Uma mudança que nenhum exemplo mostra só é percebida na revisão:
acrescente um exemplo.

## Tarefas

Situações: na fila, em andamento, em revisão, bloqueada, concluída. "Concluída" exige comprovação.

| ID | Tarefa | Frente | Situação | Pronta quando |
|---|---|---|---|---|
| E1 | Lançar a v0.7 | Núcleo | Concluída em 28 de dezembro de 2026 | Release revisada e publicada |
| E2 | Plano das ferramentas | Ferramentas | Concluída | Documentos em [`projeto/ferramentas/`](ferramentas) |
| E3 | Extensão do VS Code, primeira parte: cores, execução, escolha do interpretador | Ferramentas | Concluída | 71 testes fora do editor e 14 dentro dele; pacote montado a partir de cópia limpa |
| E4 | `enlace --verificar`, com erros estruturados | Núcleo | Concluída | Verifica sem executar; mesmos erros da execução em 702 programas, por `testes/verificar.py` |
| E5 | Diagnósticos no editor | Ferramentas | Concluída, junto com a E17 | Mesmos erros do interpretador em toda a suíte |
| E6 | Contexto sem variáveis globais e divisão do `enlace.c` | Núcleo | Concluída | Duas instâncias no mesmo processo; comportamento igual |
| E7 | Posições exatas, vários erros de sintaxe e análise para editores | Núcleo | Concluída | Sugestões de código funcionam em programa incompleto |
| E8 | Saída entregue sem atraso a outros programas (B9) | Núcleo | Concluída | Editor mostra a saída durante a execução |
| E9 | Testar a extensão dentro do VS Code no macOS | Ferramentas | Concluída | Os 13 testes passam no macOS; causa em [`BUILD.md`](ferramentas/BUILD.md) |
| E10 | Referência, versões e auditoria no site, geradas dos documentos | Núcleo | Concluída | Páginas publicadas e conferidas a cada envio |
| E11 | Extensão do VS Code nos pacotes da versão, com instruções no site e no README | Núcleo | Concluída | Pacote montado pelo GitHub instala e executa um programa; textos prontos para o lançamento |
| E12 | `importar` a partir da pasta do arquivo (L9, D25) | Núcleo | Concluída | Mesmo resultado de qualquer pasta, nos oito ambientes; documentos e extensão atualizados |
| E13 | Parâmetros e campos agrupados por tipo (D26) | Núcleo | Concluída | Aceito em funções, métodos, funções anônimas e `tipo`, com testes; referência, exemplos e cores do editor atualizados |
| E14 | Regras de cópia de cada tipo e, depois, variáveis agrupadas (D27) | Núcleo | Concluída (cópia na E30) | As cinco regras da D27 cobertas por testes, inclusive listas dentro de listas; referência, exemplos e cores do editor atualizados |
| E17 | Erros, sugestões e formatação na extensão do VS Code, com `--analisar` e `--formatar` | Ferramentas | Concluída | O erro aparece no trecho certo com o arquivo ainda não salvo; formatar um arquivo com erro não muda nada |
| E15 | Enlace ERP Lab: sistema de gestão escrito em Enlace e validação completa da v0.7 | Validação | Concluída: v0.7 aprovada com ressalvas | Aplicação funcionando e parecer de liberação com evidências, sem defeito impeditivo |
| E16 | Corrigir os achados altos e médios da validação (T15 a T17, L10, B10, B12) | Núcleo | Concluída | Um teste para cada achado; oito ambientes aprovados |
| E18 | Adaptar o ERP Lab e validar o candidato da v0.8 | Validação | Concluída: aprovada com ressalvas | Nenhum teste reprovado em nove ambientes e uma hora de programas malformados sem queda; [parecer](../enlace-erp-lab/RESULTADOS_V0_8.md) |
| E19 | Chamadas de função lentas no macOS: o `setjmp` de lá guarda também a máscara de sinais; medir com `sigsetjmp(…, 0)` | Núcleo | Na fila | Tempo de `D13_chamadas` medido antes e depois no macOS; suíte com 80 repetições nos oito ambientes |
| E20 | Lançar a v0.8 com a extensão 0.2.0 | Núcleo | Concluída em 28 de dezembro de 2026 | Pacotes de Windows e Linux baixados e executados; site com as novidades no ar |
| E21 | Decimal exato, limites, datas e conversões da v0.9 (D42 a D45) | Núcleo | Concluída | `0.1 + 0.2 == 0.3`; contas e datas iguais às do Python em mais de 1,5 milhão de sorteios, por `testes/numeros.py`; suíte com 80 repetições |
| E22 | Adaptar o ERP Lab para `decimal` e `data`, e validar o candidato da v0.9 | Validação | Concluída: aprovada com ressalvas | ERP adaptado (D47); nenhum teste reprovado em nove ambientes e uma hora de programas malformados sem queda; [parecer](../enlace-erp-lab/RESULTADOS_V0_9.md) |
| E23 | Lançar a v0.9 com a extensão 0.2.1 | Núcleo | Concluída em 28 de dezembro de 2026 | Pacotes de Windows e Linux baixados e executados; site com as novidades no ar |
| E24 | Explicar o que fazer ao executar um módulo sem `principal` | Núcleo e ferramentas | Feito em 31 de dezembro de 2026 (D77) | A mensagem diz que o arquivo é um módulo, e a extensão indica o programa a executar |
| E25 | Tipos com parâmetro conferidos (T9, D49) | Núcleo | Concluída | Misturar tipos em `Pilha<T>` é erro antes da execução; ERP Lab e casos antigos sem nenhuma mudança |
| E26 | Funções e métodos com parâmetro de tipo (D50) | Núcleo e ferramentas | Concluída | O tipo do resultado acompanha o dos argumentos, também entre módulos; cores e formatador reconhecem a escrita |
| E27 | Limites dentro de listas e de tipos com parâmetro (D51) | Núcleo | Concluída | O limite vale por qualquer variável, em listas dentro de listas, campos e ciclos; nada muda quando um valor não cabe |
| E28 | Tipo de função e valores fixos (D52, D53) | Núcleo e ferramentas | Concluída | Função errada é recusada antes de executar; nenhum caminho altera um valor fixo; programas com `Funcao` não mudam |
| E29 | Interfaces e exigência em parâmetro de tipo (D54) | Núcleo e ferramentas | Concluída | Tipo sem o método é recusado antes de executar, com o motivo; lista de um tipo não vira lista da interface |
| E30 | Regras de cópia e `copiar(x)` (D55), primeira parte da E14 | Núcleo e ferramentas | Concluída | A cópia não divide nada alterável com a original, inclusive com repetição, círculo e listas longas |
| E31 | Adaptar o ERP Lab aos recursos da v0.10 (D56) | Validação | Concluída | Sistema usando todos os recursos, com os mesmos arquivos e relatórios de antes; cada recurso com teste de uso e de recusa; falhas de propósito percebidas |
| E32 | Lançar a v0.10 com a extensão 0.3.0 | Núcleo | Concluída em 29 de dezembro de 2026 | Pacotes de Windows e Linux baixados e executados; site com as novidades no ar |
| E33 | Palavras contextuais `fixo` e `interface`: mensagens quando falta o nome e testes de cada contexto (D57) | Núcleo | Concluída | Os mesmos programas aceitos e recusados que no candidato anterior, em mais de 12 mil programas gerados; só mudam as mensagens dos casos sem nome |
| E34 | Liberar valores que se referem em círculo (M14, D58) | Núcleo | Concluída | Memória estável com círculos por campo, por lista e entre funções; suíte sem mudança com a procura a cada instrução e com o detector de erros de memória |
| E35 | Liberar o que sobra de uma expressão interrompida (M15, D59) | Núcleo | Concluída | Nenhum bloco de memória a mais em 26 formas de interrupção; mesmas mensagens e mesma profundidade de recursão que na v0.10 |
| E36 | Limites de memória e de tempo (M16, D60) | Núcleo | Concluída | Laços, comparações, impressões e buscas param em até 0,2 s depois do limite; um programa que cria círculos cabe em 1 MB |
| E37 | Comparar e imprimir com qualquer número de níveis (M17, D61) | Núcleo | Concluída | Correntes de 200 mil níveis comparadas e impressas; 1.800 pares sorteados com o mesmo resultado que em Python; mesma velocidade |
| E38 | Adaptar o ERP Lab aos recursos da v0.11 | Validação | Concluída | O validador executa com `--memoria` e `--tempo`; o sistema do ERP roda igual com limites folgados; estruturas de produto e plano de contas com muitos níveis; tarefas e módulos isolados |
| E39 | Esperar, receber o resultado, cancelar e tratar o erro de uma tarefa (B4, B5) | Núcleo | Concluída (D62) | Os 25 testes pedidos, a suíte, os testes de memória e os cenários de falha; semântica na referência |
| E40 | Módulos isolados (L14, L15, D63) | Núcleo | Concluída | Nomes de quem importa recusados em função, tipo, interface, método e módulo no meio do caminho; ERP Lab sem mudança; mesma velocidade |
| E41 | Lançar a v0.11 com a extensão 0.4.0 | Núcleo | Concluída em 30 de dezembro de 2026 | Candidato aprovado no ERP Lab ([parecer](../enlace-erp-lab/RESULTADOS_V0_11.md)); pacotes de Windows e Linux baixados e executados; novidades no site |
| E42 | Permissões de leitura e escrita por pasta (B6, D65) | Núcleo | Concluída | Nenhum caminho sorteado sai das pastas autorizadas em Windows, Linux e macOS; programas sem as opções rodam como antes |
| E43 | API em C para usar o Enlace dentro de outros programas | Núcleo | Concluída (D66) | Um programa em C executa uma regra, passa e recebe valores e trata o erro sem cair |
| E44 | Exemplos em Python e Lazarus sobre a API | Núcleo | Concluída, sem o de Delphi, adiado (D67) | Cada exemplo executa uma regra e trata o erro dela |
| E45 | Adaptar o ERP Lab aos recursos da v0.12 | Validação | Concluída | Uma loja em Python usa o ERP pela biblioteca, com os mesmos resultados do interpretador; a suíte roda igual só com as permissões necessárias |
| E46 | Lançar a v0.12 com a extensão 0.4.1 | Núcleo | Concluída em 30 de dezembro de 2026 | Candidato aprovado no ERP Lab ([parecer](../enlace-erp-lab/RESULTADOS_V0_12.md)); pacotes baixados e executados, e novidades no site |
| E47 | Revisar a linguagem antes de congelar e planejar a v1.0 | Coordenação | Mudanças da linguagem aprovadas e feitas (D70 a D75); faltam as etapas seguintes do plano | [Plano](V1_0.md) com o que muda, o que fica e as etapas |
| E48 | `--tempo` vale também durante a carga | Núcleo | Concluída | Etapa 1 do [plano](V1_0.md#commits-e-critérios-de-aceitação) |
| E49 | Abertura segura de arquivos (D72) | Núcleo | Concluída | Etapa 2 do plano, comprovada em Windows, Linux e macOS |
| E50 | Identidade única dos módulos (D70, D71) | Núcleo | Feito em 31 de dezembro de 2026 | Etapas 3 a 6 do plano |
| E51 | `parar` e `continuar`, lista mudada no laço e `escopo` (D73 a D75) | Núcleo | Feito em 31 de dezembro de 2026 | Regras das três decisões em testes, com os programas antigos adaptados e nenhum apagado |
| E52 | `argumentos()` e `ler_linha()` (D76) | Núcleo | Feito em 31 de dezembro de 2026 | Acentos certos no console do Windows e em terminais do Linux e do macOS |
| E53 | Sugestão para enganos de digitação (D77) | Núcleo | Feito em 31 de dezembro de 2026 | `imprimr` sugere `imprimir`; nenhuma sugestão errada nos programas do repositório |
| E54 | Adaptar o ERP Lab aos recursos da v0.13 | Validação | Concluída | Balcão pelo teclado e nenhum contorno para tipos de módulos; dez testes novos |
| E55 | Lançar a v0.13 com a extensão 0.5.0 | Núcleo | Concluída em 31 de dezembro de 2026 | Candidata aprovada no ERP Lab ([parecer](../enlace-erp-lab/RESULTADOS_V0_13.md)) e pelo mantenedor, pacotes baixados e executados, e novidades no site |
| E56 | Variação de tempo no Windows conforme a posição dos dados na memória (uns 37% em `D10_muitos_itens`, nas v0.12 e v0.13) | Núcleo | Na fila | Causa isolada, e o tempo igual em 128 posições |
| E57 | Página do site com o que mudou na linguagem em cada versão (D79) | Núcleo | Concluída | Uma seção por versão, com exemplos executados, e nenhuma versão sai sem a sua |

## Riscos acompanhados

| Risco | Tratamento |
|---|---|
| A v0.8 crescer demais | Ordem fixa: E4, E6, E7. O que não couber passa para a versão seguinte |
| Ferramentas atrasarem a linguagem | Só a coordenação altera o interpretador |
| Quem escreve é quem revisa | Testes automáticos em oito ambientes e revisão separada antes de integrar |

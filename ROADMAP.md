# Versões do Enlace

O Enlace quer ser uma linguagem moderna, em português, para regras de negócio, automação e
aplicações profissionais: legível para quem conhece a regra, conferida antes de executar e capaz de
viver dentro de sistemas que já existem.

A v0.13 é a versão atual. As outras são uma **ordem**, não um calendário: cada uma sai quando
cumpre seus critérios.

## Visão geral

| Versão | Tema | O que traz |
|---|---|---|
| v0.7 | Confiança | Primeira versão pública |
| v0.8 | Base | Interpretador pronto para viver dentro de outros programas |
| v0.9 | Números | Decimal exato, com arredondamento à escolha, e datas |
| v0.10 | Tipos | Genéricos conferidos de verdade e interfaces |
| v0.11 | Memória | Limites configuráveis, tarefas com resultado e módulos isolados |
| v0.12 | Integração | API em C para usar regras dentro de outros sistemas, e permissões por pasta |
| v0.13 | Dia a dia | Laços, argumentos e teclado, e módulos que trocam valores |
| v1.0 | Estável | Linguagem especificada e compatível em toda a série 1 |
| v2.0 | Uso profissional | Biblioteca e ferramentas maduras |
| v3.0 | Ecossistema | Pacotes e integração com outras linguagens |

## v0.7: Confiança

- [x] Tipos conferidos antes de executar, funções como valores, métodos, módulos, tratamento de erros e tarefas
- [x] [Auditoria completa](projeto/AUDITORIA.md) do interpretador
- [x] Correção dos defeitos marcados para esta versão, cada um com um teste que impede a volta
- [x] Testes automáticos em Linux, macOS e Windows, repetidos para revelar falhas intermitentes
- [x] Detectores de erro de memória e um segundo compilador nos testes
- [x] Nenhuma função obsoleta dos sistemas
- [x] Referência da linguagem com exemplos executados
- [x] `importar` acha o módulo a partir do arquivo que importa, de onde quer que o programa seja executado
- [x] Programas prontos para baixar

## v0.8: Base

- [x] Conferir um programa sem executá-lo (`enlace --verificar`), com o código, o arquivo e a linha de cada erro
- [x] Linha também nos erros de execução que vêm de funções embutidas
- [x] Arquivo, além da linha, nos erros de execução dentro de um módulo
- [x] Recusar arquivos que não estão em UTF-8, `para cada` sobre texto e variável com nome de `tipo`; aceitar número
  negativo em `caso`
- [x] Mais de um programa Enlace rodando no mesmo processo, sem um interferir no outro
- [x] Interpretador dividido em partes, sem mudar o comportamento
- [x] Teste contínuo com programas malformados, gerados aos milhares, e com falta de memória
- [x] Erros internos devolvidos a quem chamou, em vez de encerrar o processo
- [x] Vários erros de escrita mostrados de uma vez
- [x] Análise do programa para editores: nomes, tipos e onde cada um é usado
- [x] Saída entregue na hora a outros programas
- [x] Formatador de código
- [x] Vários parâmetros ou campos com o mesmo tipo escrito uma vez: `func soma(a, b: inteiro64)`

**Pronta quando:** duas instâncias rodarem no mesmo processo sem interferência, e uma hora de programas
malformados não produzir nenhuma queda.

## v0.9: Números

- [x] `decimal` exato, com até 38 dígitos, e `decimal(P, E)` com precisão, escala, arredondamento e limite definidos
- [x] `inteiro32` com o tamanho de verdade
- [x] Datas e formatação de valores
- [x] Converter texto em número
- [x] Erro, em vez de `nan` ou `inf`, em `raiz`, `log` e `potencia`
- [x] Comparação exata entre `inteiro` e `decimal`, também com números muito grandes
- [x] Cinco regras de arredondamento, com a quantidade de casas à escolha
- [x] ERP Lab adaptado para `decimal` e `data`, e candidato aprovado nele

**Pronta quando:** `0.1 + 0.2 == 0.3`, e cada regra de arredondamento estiver especificada e testada.

## v0.10: Tipos

- [x] `tipo Pilha<T>(...)` com `T` conferido em cada uso, inclusive nos métodos
- [x] Funções e métodos com parâmetro de tipo: `func primeiro<T>(itens: Lista<T>) -> T`
- [x] `decimal(P, E)` e `inteiro32` também dentro de listas e outros tipos com parâmetro
- [x] Interfaces: declarar um contrato e conferir quem o cumpre
- [x] Tipo de função com os parâmetros conferidos, e valores que não podem ser alterados
- [x] Regras de cópia definidas para cada tipo, com cópia completa de listas e `tipo`s
- [x] Variáveis agrupadas: `var a, b: inteiro64 = 0`, com qualquer tipo e valor. Cada variável tem o próprio valor: mudar a
  lista de uma não muda a da outra
- [x] ERP Lab adaptado para os recursos novos, e candidato aprovado nele

Herança de implementação não está prevista: interfaces e composição atendem aos mesmos casos e criam
menos dependência entre os tipos.

**Pronta quando:** misturar tipos na mesma `Pilha<T>` for erro antes da execução, sem recusar
programas corretos.

## v0.11: Memória

- [x] Liberar da memória valores que se referem uns aos outros em círculo
- [x] Liberar também o que sobra de uma expressão interrompida por um erro
- [x] Limites de memória e de tempo, escolhidos por quem executa (`--memoria` e `--tempo`)
- [x] Comparar e imprimir estruturas com qualquer número de níveis, sem encerrar o programa
- [x] Módulos isolados: cada arquivo só enxerga o que declara e o que importa, e `privado` vale também para métodos
- [x] Esperar uma tarefa, receber seu resultado e cancelá-la
- [x] Tratar o erro de uma tarefa sem encerrar o programa inteiro
- [x] ERP Lab adaptado para os recursos novos, e candidato aprovado nele

**Pronta quando:** um programa que cria círculos sem parar mantiver a memória estável.

## v0.12: Integração

- [x] API em C para executar regras em Enlace dentro de outros programas
- [x] Permissões: um programa só acessa as pastas que quem executa autorizou (`--ler`, `--gravar` e `--restrito`)
- [x] Exemplos em C, Python e Lazarus
- [x] ERP Lab adaptado para os recursos novos, usado por uma loja em Python e por um caixa em C
- [x] Candidato aprovado no ERP Lab

**Pronta quando:** um programa em C e outro em Lazarus executarem uma regra e tratarem seus erros, sem
que uma falha na regra derrube o sistema.

## v0.13: Dia a dia

É a versão atual. Traz as últimas mudanças planejadas na linguagem, para que passem por uso real antes de serem congeladas na 1.0.

- [x] Um arquivo importado por vários módulos tem os mesmos tipos em todos eles
- [x] `parar` e `continuar` nos laços
- [x] Remover itens da lista que está sendo percorrida é erro, em vez de pular itens em silêncio
- [x] Argumentos da linha de comando e leitura do teclado
- [x] Sugestão para qualquer engano de digitação nas mensagens de erro
- [x] Mensagem que explica o que fazer ao executar um módulo
- [x] O limite de tempo vale também enquanto o programa é lido e conferido
- [x] Pastas autorizadas à prova de outro processo que as troque durante a abertura
- [x] ERP Lab adaptado, com um balcão de atendimento pelo teclado
- [ ] Candidato aprovado no ERP Lab

**Pronta quando:** cada regra nova tiver testes nos três sistemas, e o ERP Lab for aprovado sem os contornos que as versões anteriores exigiam.

## v1.0: Estável

- [ ] Primeira aplicação real, usada no dia a dia por alguém
- [ ] Especificação da linguagem, independente deste interpretador
- [ ] Sintaxe congelada: programas da 1.0 continuam rodando em toda a série 1
- [ ] Tutorial para iniciantes e guia para quem vem de outras linguagens

**Pronta quando:** a especificação estiver completa e conferida por testes próprios.

## v2.0: Uso profissional

Biblioteca madura, com JSON, texto, rede e bancos de dados; medição de desempenho; e execução mais
rápida, se as medições mostrarem que faz falta.

## v3.0: Ecossistema

Pacotes, integração com bibliotecas de outras linguagens, execução isolada e aplicações empresariais
consolidadas.

## Ferramentas

Têm versões próprias e não atrasam as da linguagem.

- [x] Extensão do VS Code com cores e execução, testada em Windows, Linux e macOS (versão prévia)
- [x] Extensão do VS Code com erros, sugestões, navegação e formatação
- [ ] Enlace Studio, um ambiente de desenvolvimento próprio
- [ ] Depurador, no VS Code e no Studio (depois da v0.8)

## Em estudo e fora dos planos

- **Vários núcleos ao mesmo tempo:** a forma depende de medições, depois da v0.8.
- **Mais de um resultado por função:** `var a, b := funcao()`, um resultado para cada variável.
- **Delphi:** exemplo e unidade próprios ficam para bem mais adiante, sem versão marcada.
- **Máquina virtual:** só se a velocidade for um limite medido em programas reais.
- **Compilar para um programa nativo:** fora dos planos. O mesmo arquivo `.enlace` deve rodar em qualquer
  sistema que tenha o interpretador.

Cada recurso precisa servir a pelo menos um destes projetos: sistema financeiro, serviço de API, automação
industrial, regras de ERP ou linguagem embutida em outro produto.

O que já foi construído está no [histórico](HISTORICO.md); os motivos das escolhas, nas
[decisões](projeto/DECISOES.md).

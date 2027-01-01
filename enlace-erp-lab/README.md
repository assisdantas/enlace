# Enlace ERP Lab

Um pequeno ERP escrito inteiramente em Enlace, e uma suíte de testes que usa o ERP e centenas de programas menores para
validar a linguagem.

- **Aplicação:** clientes, produtos, estoque, pedidos, contas a receber, onze relatórios e gravação em arquivos.
- **Também:** faturamento em lotes com tarefas, produção com estrutura de vários níveis e balancete.
- **Suíte:** cada recurso da linguagem, recursos combinados, programas inválidos, defeitos já corrigidos e o próprio ERP.

**Resultado:** a v0.7 foi [aprovada com ressalvas](RESULTADOS_VALIDACAO.md). O candidato
da v0.8 também foi [aprovado com ressalvas](RESULTADOS_V0_8.md). O da v0.9 também foi
[aprovado com ressalvas](RESULTADOS_V0_9.md). O da v0.10 também foi
[aprovado com ressalvas](RESULTADOS_V0_10.md). O da v0.11 também foi
[aprovado com ressalvas](RESULTADOS_V0_11.md). O da v0.12 também foi
[aprovado com ressalvas](RESULTADOS_V0_12.md). O da v0.13 também foi
[aprovado com ressalvas](RESULTADOS_V0_13.md).

Para executar, veja [EXECUCAO.md](EXECUCAO.md). O plano, os achados e o andamento estão em [PLANO.md](PLANO.md); as medidas
de tempo e memória, em [DESEMPENHO.md](DESEMPENHO.md).

O ERP também funciona dentro de outro programa: [`integracao/loja.py`](integracao/loja.py) é uma loja em Python que usa as regras dele, e
[`integracao/caixa.c`](integracao/caixa.c), um caixa em C.

## Como o ERP é organizado

```text
app/
  principal.enlace       demonstração
  sistema.enlace         reúne os módulos e aplica as regras que cruzam cadastros
  servico.enlace         o que outros sistemas chamam
  balcao.enlace          atendimento pelo teclado
  clientes.enlace  produtos.enlace  pedidos.enlace  financeiro.enlace
  estrutura.enlace       de que cada produto é feito
  plano.enlace           plano de contas
  relatorios.enlace      montagem de tabelas e somas
  persistencia.enlace    formato dos arquivos
  comum/                 dinheiro, textos, coleções, leitura de campos, índice de busca e lotes
cenarios/                quatro programas completos
integracao/              uma loja em Python e um caixa em C que usam o ERP
dados/exemplo/           base lida pela demonstração
```

Só `sistema.enlace` conhece todos os módulos. `servico.enlace` só o repassa a quem está fora do Enlace. `balcao.enlace` importa os dois: desde a v0.13,
o `Sistema` de um é o do outro. Um pedido guarda o código do cliente, e não o cliente, como fica no arquivo. A gravação pede uma interface, `Gravavel`: qualquer
registro com o método `campos` serve, sem conhecer o módulo que grava.

## Regras principais

- **Dinheiro é `decimal`**, guardado em campos `decimal(15, 2)`: até R$ 9.999.999.999.999,99. Um valor com fração de centavo ou
  acima do limite é recusado antes de ser guardado, nunca arredondado. Somas de muitos valores usam `decimal` sem limite.
- **Toda operação que pode falhar devolve `Resultado`**, com um código no começo: `EST-002: saldo insuficiente do
  produto 7: há 3`.
- **Tudo ou nada.** Uma operação confere tudo antes de alterar. Se devolve `Erro`, nada mudou.
- **Várias operações como uma só:** `sistema.tudo_ou_nada(operacoes)` trabalha em uma cópia do estado, que só substitui o original se tudo der
  certo.
- **Faturar em lotes:** `sistema.finalizar_em_lotes(numeros, hoje)` usa uma tarefa por lote. Um pedido recusado, ou um lote que quebra, não
  impede os outros.
- **Produzir** baixa tudo o que a estrutura do produto pede, em todos os níveis, ou não baixa nada. Um produto que faz parte dele mesmo é recusado.
- **As regras do sistema são fixas:** o desconto máximo e o prazo são definidos ao criar o sistema, e nada os muda depois.
- **Finalizar** um pedido baixa o estoque e gera a conta a receber. **Cancelar** devolve o estoque e cancela a conta, mas
  só enquanto nada tiver sido recebido.
- **Datas são do tipo `data`.** O dia de hoje é sempre informado por quem chama, para o resultado não mudar com o calendário.

## Arquivos

Cada cadastro é um arquivo de texto, com um registro por linha e campos separados por `|`:

```text
ENLACE-ERP|2|clientes|2
1|José da Conceição|12345678901|||Natal|RN|S
FIM|1
```

O cabeçalho traz o formato, a versão, o conteúdo e o número da gravação. O rodapé traz a quantidade de registros. Datas são
`2027-01-31`, e valores, `125.90`. Dentro dos campos, `\` vira `\\`, `|` vira `\p` e quebras de linha viram `\n` e `\r`.

A leitura confere cada campo e também a concordância entre os arquivos: saldo com movimentos, total com itens, conta com
pagamentos e com o pedido.

## Limitações

- **Não há gravação transacional.** A linguagem não renomeia arquivos. Uma interrupção no meio pode deixar arquivos de
  gravações diferentes; a leitura percebe isso pelo número da gravação e recusa. A gravação passada fica nos arquivos
  `.anterior`, e voltar a ela é uma escolha de quem opera: `carregar(pasta, 10, 30, verdadeiro)`.
- **Só lê a versão 2 dos arquivos.** A versão 1, da época em que o dinheiro era guardado em centavos, é recusada com um aviso.
- **Gravar exige também poder ler a pasta**, para conferir o que foi gravado e guardar a gravação anterior.
- **As pastas precisam existir.** A linguagem não cria pastas.
- **Os dígitos verificadores** de CPF e CNPJ não são conferidos, só o tamanho e os caracteres.
- **Não há estorno de pagamento.**
- **O faturamento** usa a data do pedido.
- **Um registro alterado fora de `sistema.enlace`** não passa pelas regras: quem recebe um cliente ou pedido recebe o
  próprio registro, e não uma cópia.

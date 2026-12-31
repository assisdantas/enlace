/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* A biblioteca para outros programas (src/enlace_api.h), usada de todas as formas certas e erradas.

   Uso: api <segundos> <semente>   (testes/api.sh compila e chama, em testes/api/)

   Confere os resultados e as mensagens; falta de memória em cada pedido; usos sorteados, com valores errados, já usados e de outra
   instância; e várias threads. Em todos os casos o processo continua, e toda a memória é devolvida. */
#ifndef _WIN32
#define _DEFAULT_SOURCE 1
#endif
#include <float.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static atomic_long blocos_vivos;
/* de todas as threads: em uma das trocas de pilha, cada tarefa é uma */
static atomic_long pedidos;
static long recusar_pedido;   /* 0 = nenhum */
static int recusar_seguintes;
static int recusado(void) { long n = atomic_fetch_add(&pedidos, 1) + 1; return recusar_pedido && (n == recusar_pedido || (recusar_seguintes && n > recusar_pedido)); }
static void *contar_novo(void *p) { if (p) atomic_fetch_add(&blocos_vivos, 1); return p; }
static void contar_free(void *p) { if (p) atomic_fetch_sub(&blocos_vivos, 1); free(p); }
static void *contar_malloc(size_t n) { return recusado() ? NULL : contar_novo(malloc(n)); }
static void *contar_calloc(size_t n, size_t t) { return recusado() ? NULL : contar_novo(calloc(n, t)); }
static void *contar_realloc(void *p, size_t n) { return recusado() ? NULL : p ? realloc(p, n) : contar_novo(realloc(p, n)); }
#define malloc contar_malloc
#define calloc contar_calloc
#define realloc contar_realloc
#define free contar_free
/* tudo menos main.c, num arquivo só, para trocar as funções de memória */
#include "../src/base.c"
#include "../src/permissoes.c"
#include "../src/analise.c"
#include "../src/formatador.c"
#include "../src/datas.c"
#include "../src/decimal.c"
#include "../src/lexador.c"
#include "../src/parser.c"
#include "../src/modulos.c"
#include "../src/valores.c"
#include "../src/ciclos.c"
#include "../src/avaliador.c"
#include "../src/biblioteca.c"
#include "../src/sugestoes.c"
#include "../src/checador.c"
#include "../src/tarefas.c"
#include "../src/instancia.c"
#include "../src/api.c"
#undef malloc
#undef calloc
#undef realloc
#undef free
#ifndef _WIN32
#include <pthread.h>
#endif

typedef EnlaceInstancia I;
typedef EnlaceValor V;
static atomic_int falhas;
static atomic_long feitos;

static void conferir(int linha, const char *obtido, const char *esperado) {
    atomic_fetch_add(&feitos, 1);
    if (strcmp(obtido, esperado) == 0) return;
    if (atomic_fetch_add(&falhas, 1) < 20) printf("FALHOU linha %d:\n  esperado: %s\n  obtido:   %s\n", linha, esperado, obtido);
}
static void conferir_numero(int linha, long long obtido, long long esperado) {
    char a[32], b[32];
    snprintf(a, sizeof a, "%lld", obtido); snprintf(b, sizeof b, "%lld", esperado);
    conferir(linha, a, b);
}
#define TEXTO(obtido, esperado) conferir(__LINE__, obtido, esperado)
#define IGUAL(obtido, esperado) conferir_numero(__LINE__, obtido, esperado)
#define ERRO(i, codigo, esperado, texto) do { int codigo_ = (codigo); IGUAL(codigo_, esperado); TEXTO(enlace_erro(i), texto); } while (0)

/* chama e solta os argumentos; devolve o resultado como texto, precedido do código se houver erro */
static _Thread_local char devolvido[4096];
static const char *chamar_texto(I *i, const char *funcao, V **args, int n) {
    V *r = NULL;
    int codigo = enlace_chamar(i, funcao, args, n, &r);
    if (codigo) snprintf(devolvido, sizeof devolvido, "%d: %s", codigo, enlace_erro(i));
    else snprintf(devolvido, sizeof devolvido, "%s", enlace_texto(r));
    enlace_soltar(r);
    for (int k = 0; k < n; k++) enlace_soltar(args[k]);
    return devolvido;
}
#define CHAMA(i, funcao, ...) chamar_texto(i, funcao, (V *[]){__VA_ARGS__}, (int)(sizeof((V *[]){__VA_ARGS__}) / sizeof(V *)))
#define CHAMA0(i, funcao) chamar_texto(i, funcao, NULL, 0)
#define INT(x) enlace_novo_inteiro(i, x)
#define DEC(x) enlace_novo_decimal(i, x)
#define TXT(x) enlace_novo_texto(i, x)

static V *novo(I *i, const char *nome, V **campos, int n) {
    V *r = enlace_novo_tipo(i, nome, campos, n);
    for (int k = 0; k < n; k++) enlace_soltar(campos[k]);
    return r;
}
static V *lista(I *i, V **itens, int n) {
    V *l = enlace_novo_lista(i);
    for (int k = 0; k < n; k++) { enlace_adicionar(l, itens[k]); enlace_soltar(itens[k]); }
    return l;
}
#define NOVO_TIPO(i, nome, ...) novo(i, nome, (V *[]){__VA_ARGS__}, (int)(sizeof((V *[]){__VA_ARGS__}) / sizeof(V *)))
#define LISTA(i, ...) lista(i, (V *[]){__VA_ARGS__}, (int)(sizeof((V *[]){__VA_ARGS__}) / sizeof(V *)))
static V *caso(I *i, const char *nome, V *dentro) { V *r = enlace_novo_caso(i, nome, dentro); enlace_soltar(dentro); return r; }
static V *pedido(I *i) {
    return NOVO_TIPO(i, "Pedido", TXT("Zélia"), LISTA(i, NOVO_TIPO(i, "Item", TXT("caneta"), INT(3), DEC("1.50")), NOVO_TIPO(i, "Item", TXT("régua"), INT(2), DEC("4.255"))),
                     caso(i, "Algo", enlace_novo_data(i, "2026-12-31")));
}
static I *abrir(void) {
    I *i = enlace_criar();
    if (i && enlace_carregar_arquivo(i, "regras.enlace") != ENLACE_OK && !recusar_pedido) { printf("não carregou: %s\n", enlace_erro(i)); exit(2); }
    return i;
}

/* ---------------- uso correto e mensagens ---------------- */

static void testar_valores(void) {
    I *i = abrir();
    TEXTO(CHAMA(i, "total", pedido(i)), "13.02");   /* 4.255 foi guardado como decimal(10, 2) */
    TEXTO(CHAMA(i, "com_frete", pedido(i)), "26.02");
    TEXTO(CHAMA(i, "com_frete", pedido(i), DEC("10")), "38.02");
    TEXTO(CHAMA(i, "fretes.frete", DEC("0.1")), "10.15");
    TEXTO(CHAMA(i, "aprovar", pedido(i)), "Ok(13.02)");
    TEXTO(CHAMA(i, "juntar", TXT("-"), TXT("a"), TXT("é"), TXT("")), "a-é--");
    TEXTO(CHAMA(i, "juntar", TXT("-")), "");
    TEXTO(CHAMA(i, "primeiro", LISTA(i, TXT("um"), TXT("dois"))), "um");
    TEXTO(CHAMA(i, "maior_desconto", NOVO_TIPO(i, "Cupom", DEC("5"))), "5");
    TEXTO(CHAMA(i, "descontar", NOVO_TIPO(i, "Cupom", DEC("-5.10"))), "-5.1");
    TEXTO(CHAMA(i, "guardar", NOVO_TIPO(i, "Caixa", INT(40), LISTA(i, INT(1), INT(2)))), "42");
    TEXTO(CHAMA(i, "precos", LISTA(i, DEC("1.005"), DEC("2"))), "[1.01, 2]");
    TEXTO(CHAMA(i, "com_tarefas", INT(3), INT(4)), "14");
    TEXTO(enlace_saida(i), "tarefa 3\ntarefa 4\n");
    TEXTO(CHAMA0(i, "nada"), "nulo");
    TEXTO(enlace_saida(i), "olá, ação\n");
    TEXTO(enlace_erro(i), "");

    /* o caminho todo de um resultado */
    V *cliente = TXT("Ana"), *r = NULL;
    IGUAL(enlace_chamar(i, "montar", &cliente, 1, &r), ENLACE_OK);
    IGUAL(enlace_tipo(r), ENLACE_TIPO); TEXTO(enlace_nome(r), "Pedido"); IGUAL(enlace_tamanho(r), 3);
    TEXTO(enlace_nome_do_campo(r, 2), "entrega"); TEXTO(enlace_nome_do_campo(r, 3), ""); TEXTO(enlace_nome_do_campo(r, -1), ""); TEXTO(enlace_nome_do_campo(cliente, 0), "");
    V *itens = enlace_campo(r, "itens"), *item = enlace_item(itens, 0), *qtd = enlace_campo(item, "quantidade"), *preco = enlace_campo(item, "preco");
    IGUAL(enlace_tipo(itens), ENLACE_LISTA); IGUAL(enlace_tamanho(itens), 1); IGUAL(enlace_inteiro(qtd), 3);
    IGUAL(enlace_tipo(preco), ENLACE_DECIMAL); TEXTO(enlace_texto(preco), "1.5");
    V *entrega = enlace_campo(r, "entrega"), *quando = enlace_conteudo(entrega);
    IGUAL(enlace_tipo(entrega), ENLACE_CASO); TEXTO(enlace_nome(entrega), "Algo"); IGUAL(enlace_tipo(quando), ENLACE_DATA); TEXTO(enlace_texto(quando), "2026-12-31");
    TEXTO(enlace_texto(r), "Pedido(Ana, [Item(caneta, 3, 1.5)], Algo(2026-12-31))");
    IGUAL(enlace_item(itens, 1) == NULL, 1); TEXTO(enlace_erro(i), "não há item 1: a lista tem 1");
    IGUAL(enlace_item(r, 0) == NULL, 1); TEXTO(enlace_erro(i), "o valor é Pedido, e não uma lista");
    IGUAL(enlace_campo(r, "nada") == NULL, 1); TEXTO(enlace_erro(i), "Pedido não tem um campo 'nada'");
    IGUAL(enlace_conteudo(r) == NULL, 1); TEXTO(enlace_erro(i), "Pedido não tem conteúdo");
    /* o que veio do programa volta para ele, e a lista dele só ele muda */
    TEXTO(CHAMA(i, "total", r), "4.5");
    IGUAL(enlace_adicionar(itens, qtd), ENLACE_USO); TEXTO(enlace_erro(i), "a lista já foi usada, e só o programa pode mudá-la");
    enlace_soltar(cliente); enlace_soltar(itens); enlace_soltar(item); enlace_soltar(qtd); enlace_soltar(preco); enlace_soltar(entrega); enlace_soltar(quando);

    /* uma lista é a mesma dos dois lados */
    V *l = LISTA(i, INT(1));
    IGUAL(enlace_chamar(i, "acrescentar", &l, 1, NULL), ENLACE_OK);
    TEXTO(enlace_texto(l), "[1, 99]");
    IGUAL(enlace_chamar(i, "acrescentar", &l, 1, NULL), ENLACE_OK);
    TEXTO(enlace_texto(l), "[1, 99, 99]");
    enlace_soltar(l);

    /* funções e tarefas só voltam para o programa */
    V *f = NULL, *t = NULL;
    IGUAL(enlace_chamar(i, "dobrador", NULL, 0, &f), ENLACE_OK);
    IGUAL(enlace_tipo(f), ENLACE_OUTRO); TEXTO(enlace_texto(f), "<função>");
    TEXTO(CHAMA(i, "aplicar", f, INT(21)), "42");
    V *n = INT(5);
    IGUAL(enlace_chamar(i, "esquecer", &n, 1, &t), ENLACE_OK);
    IGUAL(enlace_tipo(t), ENLACE_OUTRO); TEXTO(enlace_texto(t), "<tarefa>");
    enlace_soltar(t); enlace_soltar(n);

    /* longe demais para uma conferência recursiva */
    V *cem_mil = INT(100000), *elo = NULL;
    IGUAL(enlace_chamar(i, "corrente", &cem_mil, 1, &elo), ENLACE_OK);
    TEXTO(CHAMA(i, "usar_corrente", elo), "verdadeiro");
    enlace_soltar(cem_mil);
    TEXTO(CHAMA(i, "juntar", TXT("9223372036854775807")), "");
    V *grande = INT(INT64_MIN);
    TEXTO(enlace_texto(grande), "-9223372036854775808"); IGUAL(enlace_inteiro(grande) == INT64_MIN, 1);
    enlace_soltar(grande);
    enlace_destruir(i);
}

/* cada tipo que não é privado sai do programa e volta, com o endereço; e cada resultado de enlace_endereco() */
static int endereco_de(V *v, const char *esperado) {
    const char *e = "?";
    int r = enlace_endereco(v, &e);
    TEXTO(e ? e : "NULL", esperado);
    return r;
}
static void testar_enderecos(void) {
    static const char *const TIPOS[][4] = {   /* a função que cria, a que confere, o endereço e o nome */
        { "criar_local", "receber_local", "Local", "Local" }, { "criar_meu", "receber_meu", "Meu", "Meu" },
        { "criar_venda", "receber_venda", "vendas.Venda", "Venda" }, { "vendas.p.novo", "m.prod.receber", "m.prod.Produto", "Produto" },
        { "criar_caixa", "receber_caixa", "m.Caixa", "Caixa" }, { "m.fundo.raso.criar", "m.fundo.raso.receber", "m.fundo.raso.Fim", "Fim" },
        { "criar_unico", "água.receber", "zebra.Unico", "Unico" },
    };
    I *i = enlace_criar();
    IGUAL(enlace_carregar_arquivo(i, "enderecos/programa.enlace"), ENLACE_OK);
    for (size_t k = 0; k < sizeof TIPOS / sizeof *TIPOS; k++) {
        V *v = NULL, *campos[4];
        IGUAL(enlace_chamar(i, TIPOS[k][0], NULL, 0, &v), ENLACE_OK);
        IGUAL(endereco_de(v, TIPOS[k][2]), ENLACE_OK); IGUAL(endereco_de(v, TIPOS[k][2]), ENLACE_OK);
        TEXTO(enlace_nome(v), TIPOS[k][3]);
        const char *endereco;
        enlace_endereco(v, &endereco);
        int n = enlace_tamanho(v);
        for (int c = 0; c < n; c++) campos[c] = enlace_campo(v, enlace_nome_do_campo(v, c));
        TEXTO(chamar_texto(i, TIPOS[k][1], (V *[]){ novo(i, endereco, campos, n) }, 1), "verdadeiro");
        enlace_soltar(v);
    }
    /* os caminhos, também para funções; e o que não é caminho */
    TEXTO(CHAMA0(i, "vendas.p.novo"), "Produto(caneta, 1.5)"); TEXTO(CHAMA0(i, "m.prod.novo"), "Produto(caneta, 1.5)");
    TEXTO(CHAMA0(i, "m.fundo.raso.p.novo"), "Produto(caneta, 1.5)");
    TEXTO(CHAMA0(i, "p.novo"), "2: o programa não tem uma função 'p.novo'"); TEXTO(CHAMA0(i, "vendas.p"), "2: o programa não tem uma função 'vendas.p'");
    TEXTO(CHAMA0(i, "vendas..novo"), "2: o programa não tem uma função 'vendas..novo'"); TEXTO(CHAMA0(i, "vendas.p."), "2: o programa não tem uma função 'vendas.p.'");
    TEXTO(CHAMA0(i, "1.novo"), "2: o programa não tem uma função '1.novo'"); TEXTO(CHAMA0(i, "2.novo"), "2: o programa não tem uma função '2.novo'");
    IGUAL(NOVO_TIPO(i, "vendas.p.Interno", INT(1)) == NULL, 1); TEXTO(enlace_erro(i), "o programa não tem um tipo 'vendas.p.Interno'");
    IGUAL(NOVO_TIPO(i, "2::Interno", INT(1)) == NULL, 1); IGUAL(NOVO_TIPO(i, "::Local", INT(1)) == NULL, 1);
    /* todos os outros resultados */
    V *privado = NULL, *f = NULL;
    IGUAL(enlace_chamar(i, "vendas.p.segredo", NULL, 0, &privado), ENLACE_OK);
    TEXTO(enlace_nome(privado), "Interno"); TEXTO(enlace_texto(privado), "Interno(7)");
    ERRO(i, endereco_de(privado, "NULL"), ENLACE_PRIVADO, "o tipo 'Interno' é privado, e não pode ser criado de fora do módulo");
    TEXTO(CHAMA(i, "m.prod.abrir", privado), "7");
    IGUAL(enlace_chamar(i, "tipos", NULL, 0, &f), ENLACE_OK);
    V *sem[] = { INT(1), DEC("1.5"), TXT("Local"), enlace_novo_booleano(i, 1), enlace_novo_data(i, "2026-12-31"), caso(i, "Nada", NULL), caso(i, "Ok", INT(1)), f };
    for (size_t k = 0; k < sizeof sem / sizeof *sem; k++) { IGUAL(endereco_de(sem[k], "NULL"), ENLACE_SEM_ENDERECO); enlace_soltar(sem[k]); }
    TEXTO(enlace_erro(i), "o valor é Lista, e só o de um 'tipo' do programa tem endereço");
    IGUAL(endereco_de(NULL, "NULL"), ENLACE_USO);
    V *v = NULL;
    IGUAL(enlace_chamar(i, "m.fundo.raso.criar", NULL, 0, &v), ENLACE_OK);
    IGUAL(enlace_endereco(v, NULL), ENLACE_USO); IGUAL(enlace_encerrada(i), 0);
    /* sem memória em cada pedido: a primeira vez calcula o caminho */
    for (long k = 1, r = -1; r != ENLACE_OK && k < 200; k++) {
        I *outra = enlace_criar();
        IGUAL(enlace_carregar_arquivo(outra, "enderecos/programa.enlace"), ENLACE_OK);
        V *x = NULL;
        IGUAL(enlace_chamar(outra, "m.fundo.raso.criar", NULL, 0, &x), ENLACE_OK);
        const char *e = "?";
        pedidos = 0; recusar_pedido = k; recusar_seguintes = 1;
        r = enlace_endereco(x, &e);
        recusar_pedido = recusar_seguintes = 0;
        if (r != ENLACE_OK) {
            IGUAL(r, ENLACE_SEM_MEMORIA); IGUAL(e == NULL, 1); IGUAL(enlace_encerrada(outra), 1);
            IGUAL(endereco_de(x, "NULL"), ENLACE_ENCERRADA);
        } else { TEXTO(e, "m.fundo.raso.Fim"); IGUAL(k > 5, 1); }
        enlace_soltar(x); enlace_destruir(outra);
    }
    enlace_soltar(v); enlace_destruir(i);
    /* o limite de memória: com o maior texto que ainda cabe guardado, o endereço passa dele */
    char *letras = malloc(1 << 20);
    memset(letras, 'a', 1 << 20);
    int cabe = 0, codigo = ENLACE_OK;
    for (int passo = 1 << 19; passo >= 0; passo = passo > 1 ? passo / 2 : passo - 1) {   /* a última volta repete o maior que coube */
        I *outra = enlace_criar();
        V *x = NULL;
        IGUAL(enlace_limitar(outra, 1, 0), ENLACE_OK);
        IGUAL(enlace_carregar_arquivo(outra, "enderecos/programa.enlace"), ENLACE_OK);
        IGUAL(enlace_chamar(outra, "m.fundo.raso.criar", NULL, 0, &x), ENLACE_OK);
        letras[cabe + passo] = 0;
        V *cheio = enlace_novo_texto(outra, letras);
        letras[cabe + passo] = 'a';
        if (cheio) { cabe += passo; const char *e = "?"; codigo = enlace_endereco(x, &e); if (codigo) IGUAL(e == NULL, 1); }
        if (!passo) { IGUAL(cheio != NULL, 1); IGUAL(enlace_encerrada(outra), 1); }
        enlace_soltar(cheio); enlace_soltar(x); enlace_destruir(outra);
    }
    IGUAL(codigo, ENLACE_LIMITE);
    free(letras);
}

static void testar_usos_errados(void) {
    I *i = enlace_criar(), *outra = abrir();
    ERRO(i, enlace_chamar(i, "total", NULL, 0, NULL), ENLACE_USO, "nenhum programa foi carregado");
    IGUAL(INT(1) == NULL, 1);
    ERRO(i, enlace_autorizar(i, "", ENLACE_LER), ENLACE_USO, "falta a pasta a autorizar");
    ERRO(i, enlace_autorizar(i, ".", 4), ENLACE_USO, "o acesso é ENLACE_LER, ENLACE_GRAVAR ou a soma dos dois");
    ERRO(i, enlace_limitar(i, -1, 0), ENLACE_USO, "cada limite vai de 1 a 999999, ou é 0, sem limite");
    IGUAL(enlace_carregar_arquivo(i, "regras.enlace"), ENLACE_OK);
    ERRO(i, enlace_carregar_arquivo(i, "regras.enlace"), ENLACE_USO, "esta instância já tem um programa; crie outra");
    ERRO(i, enlace_limitar(i, 1, 1), ENLACE_USO, "os limites são dados antes de carregar o programa");
    ERRO(i, enlace_autorizar(i, ".", ENLACE_LER), ENLACE_USO, "as pastas são autorizadas antes de carregar o programa");

    TEXTO(CHAMA0(i, "nao_existe"), "2: o programa não tem uma função 'nao_existe'");
    TEXTO(CHAMA0(i, "imprimir"), "2: o programa não tem uma função 'imprimir'");
    TEXTO(CHAMA0(i, NULL), "2: o programa não tem uma função ''");
    TEXTO(CHAMA0(i, "escondida"), "2: a função 'escondida' é privada");
    TEXTO(CHAMA0(i, "fretes.segredo"), "2: o programa não tem uma função 'fretes.segredo'");
    TEXTO(CHAMA0(i, "fretes::segredo"), "2: o programa não tem uma função 'fretes::segredo'");
    TEXTO(CHAMA0(i, "total"), "2: 'total' espera 1 argumento(s), e recebeu 0");
    TEXTO(CHAMA0(i, "com_frete"), "2: 'com_frete' espera pelo menos 1 argumento(s), e recebeu 0");
    TEXTO(CHAMA(i, "falhar", INT(1), INT(2)), "2: 'falhar' espera 1 argumento(s), e recebeu 2");
    TEXTO(CHAMA(i, "falhar", TXT("1")), "2: o argumento 'divisor' de 'falhar' espera inteiro, mas recebeu texto");
    TEXTO(CHAMA(i, "fretes.frete", INT(1)), "2: o argumento 'peso' de 'frete' espera decimal, mas recebeu inteiro; use enlace_novo_decimal");
    TEXTO(CHAMA(i, "total", INT(1)), "2: o argumento 'p' de 'total' espera Pedido, mas recebeu inteiro");
    TEXTO(CHAMA(i, "juntar", TXT(","), TXT("a"), INT(1)), "2: o argumento 'partes' de 'juntar' espera texto, mas recebeu inteiro");
    TEXTO(CHAMA(i, "acrescentar", LISTA(i, INT(1), TXT("x"))), "2: o argumento 'lista' de 'acrescentar' espera Lista<inteiro>, mas dentro dele há texto");
    TEXTO(CHAMA(i, "guardar", NOVO_TIPO(i, "Caixa", INT(1), LISTA(i, TXT("x")))), "2: o argumento 'c' de 'guardar' espera Caixa<inteiro>, mas dentro dele há texto");
    TEXTO(CHAMA(i, "maior_desconto", NOVO_TIPO(i, "Elo", caso(i, "Nada", NULL))), "2: o argumento 'd' de 'maior_desconto' espera Descontavel, mas recebeu Elo");
    TEXTO(CHAMA(i, "descontar", INT(3)), "2: o argumento 'd' de 'descontar' espera Descontavel, mas recebeu inteiro");
    TEXTO(CHAMA(i, "falhar", NULL), "2: o valor 1 é NULL");
    V *dela = enlace_novo_inteiro(outra, 1);
    TEXTO(CHAMA(i, "falhar", dela), "2: o valor 1 é de outra instância");

    V *item[3] = { TXT("a"), INT(1), INT(2) };
    IGUAL(enlace_novo_tipo(i, "Item", item, 3) == NULL, 1);
    TEXTO(enlace_erro(i), "o campo 'preco' de 'Item' espera decimal(10, 2), mas recebeu inteiro; use enlace_novo_decimal");
    IGUAL(enlace_novo_tipo(i, "Item", item, 2) == NULL, 1); TEXTO(enlace_erro(i), "'Item' tem 3 campo(s), e não 2");
    IGUAL(enlace_novo_tipo(i, "Nada", item, 0) == NULL, 1); TEXTO(enlace_erro(i), "o programa não tem um tipo 'Nada'");
    IGUAL(enlace_novo_tipo(i, "Descontavel", item, 0) == NULL, 1); TEXTO(enlace_erro(i), "o programa não tem um tipo 'Descontavel'");
    enlace_soltar(item[2]); item[2] = DEC("123456789.00");
    IGUAL(enlace_novo_tipo(i, "Item", item, 3) == NULL, 1);
    TEXTO(enlace_erro(i), "linha 6: 123456789 não cabe em decimal(10, 2)");
    IGUAL(enlace_adicionar(item[0], item[1]), ENLACE_USO); TEXTO(enlace_erro(i), "o valor é texto, e não uma lista");
    for (int k = 0; k < 3; k++) enlace_soltar(item[k]);
    V *l = enlace_novo_lista(i);
    ERRO(i, enlace_adicionar(l, l), ENLACE_USO, "uma lista não pode ser colocada nela mesma");
    ERRO(i, enlace_adicionar(l, NULL), ENLACE_USO, "o valor 1 é NULL");
    enlace_soltar(l);

    IGUAL(DEC("1,5") == NULL, 1); TEXTO(enlace_erro(i), "'1,5' não é um número");
    IGUAL(DEC("1234567890123456789012345678901234567890") == NULL, 1); TEXTO(enlace_erro(i), "'1234567890123456789012345678901234567890' tem mais de 38 dígitos");
    IGUAL(enlace_novo_data(i, "2026-02-30") == NULL, 1); TEXTO(enlace_erro(i), "'2026-02-30' não é uma data que existe, no formato aaaa-mm-dd");
    IGUAL(TXT("a\xE9") == NULL, 1); TEXTO(enlace_erro(i), "o texto não está em UTF-8");
    IGUAL(enlace_novo_caso(i, "Talvez", NULL) == NULL, 1); TEXTO(enlace_erro(i), "os casos são Algo, Nada, Ok e Erro");
    IGUAL(enlace_novo_caso(i, "Ok", NULL) == NULL, 1); TEXTO(enlace_erro(i), "'Ok' precisa de um conteúdo");
    char longo[3000];
    memset(longo, 0, sizeof longo);
    for (int k = 0; k < 1400; k++) memcpy(longo + 2 * k, "é", 2);
    CHAMA0(i, longo);
    for (const unsigned char *p = (const unsigned char *)enlace_erro(i); *p; ) { int n = tamanho_utf8(p); if (!n) { TEXTO("cortado no meio de um caractere", ""); break; } p += n; }

    /* NULL em tudo */
    enlace_destruir(NULL); enlace_soltar(NULL);
    IGUAL(enlace_limitar(NULL, 0, 0), ENLACE_USO); IGUAL(enlace_carregar_arquivo(NULL, "x"), ENLACE_USO); IGUAL(enlace_carregar_texto(NULL, "x", "x"), ENLACE_USO);
    IGUAL(enlace_chamar(NULL, "x", NULL, 0, NULL), ENLACE_USO); TEXTO(enlace_erro(NULL), "falta a instância"); TEXTO(enlace_saida(NULL), ""); IGUAL(enlace_encerrada(NULL), 1);
    IGUAL(enlace_novo_inteiro(NULL, 1) == NULL && !enlace_novo_lista(NULL) && !enlace_novo_tipo(NULL, "x", NULL, 0) && !enlace_novo_decimal(NULL, "1"), 1);
    IGUAL(enlace_tipo(NULL), ENLACE_NULO); IGUAL(enlace_inteiro(NULL), 0); IGUAL(enlace_booleano(NULL), 0); TEXTO(enlace_texto(NULL), ""); TEXTO(enlace_nome(NULL), "");
    IGUAL(enlace_tamanho(NULL), 0); IGUAL(!enlace_item(NULL, 0) && !enlace_campo(NULL, "x") && !enlace_conteudo(NULL), 1); IGUAL(enlace_adicionar(NULL, NULL), ENLACE_USO);
    enlace_destruir(outra); enlace_destruir(i);
}

/* ---------------- erros do programa ---------------- */

static void testar_erros(void) {
    I *i = abrir();
    for (int k = 0; k < 3; k++) {   /* a instância continua */
        TEXTO(CHAMA(i, "falhar", INT(0)), "1: linha 37: divisão por zero");
        TEXTO(enlace_saida(i), "antes de dividir\n");
        TEXTO(CHAMA(i, "falhar", INT(5)), "2");
        TEXTO(CHAMA(i, "com_tarefas", INT(1), INT(-1)), "1: linha 106: índice fora dos limites");
        TEXTO(CHAMA(i, "esquecer", INT(-1)), "1: erro na tarefa da linha 114: linha 106: índice fora dos limites");
        TEXTO(CHAMA(i, "precos", LISTA(i, DEC("12345"))), "1: linha 60: 12345 não cabe em decimal(5, 2)");
        TEXTO(CHAMA(i, "ler", TXT("regras.enlace")), "1: linha 127: sem permissão para ler 'regras.enlace'");
        IGUAL(enlace_encerrada(i), 0);
        TEXTO(CHAMA(i, "entradas"), "Nada"); TEXTO(enlace_saida(i), "[]\n");   /* a entrada e os argumentos do sistema não são da regra */
    }
    /* sem volta: a pilha acabou */
    V *guardado = TXT("guardado"), *lista_guardada = LISTA(i, INT(1));
    TEXTO(CHAMA(i, "fundo", INT(0)), "4: pilha de chamadas excedida (recursão profunda demais)");
    IGUAL(enlace_encerrada(i), 1);
    TEXTO(CHAMA(i, "falhar", NULL), "4: pilha de chamadas excedida (recursão profunda demais)");
    IGUAL(INT(1) == NULL, 1); TEXTO(enlace_texto(guardado), "guardado"); TEXTO(enlace_texto(lista_guardada), "");
    IGUAL(enlace_item(lista_guardada, 0) == NULL, 1); IGUAL(enlace_carregar_arquivo(i, "regras.enlace"), ENLACE_ENCERRADA);
    TEXTO(enlace_erro(i), "pilha de chamadas excedida (recursão profunda demais)");
    enlace_soltar(guardado); enlace_soltar(lista_guardada);
    enlace_destruir(i);

    i = enlace_criar(); enlace_limitar(i, 0, 1); enlace_carregar_arquivo(i, "regras.enlace");
    TEXTO(CHAMA(i, "falhar", INT(5)), "2");
    V *r = NULL;
    IGUAL(enlace_chamar(i, "sem_fim", NULL, 0, &r), ENLACE_LIMITE);
    IGUAL(strstr(enlace_erro(i), "o programa passou do limite de 1 segundo") != NULL, 1); IGUAL(enlace_encerrada(i), 1);
    enlace_destruir(i);
    i = enlace_criar(); enlace_limitar(i, 20, 0); enlace_carregar_arquivo(i, "regras.enlace");
    TEXTO(CHAMA0(i, "encher"), "3: o programa passou do limite de 20 MB de memória");
    enlace_destruir(i);
    i = enlace_criar(); enlace_limitar(i, 1, 0); enlace_carregar_arquivo(i, "regras.enlace");
    V *l = enlace_novo_lista(i);   /* o limite também vale para o que vem de fora */
    int codigo = 0;
    for (int k = 0; k < 100000 && !codigo; k++) { V *n = INT(k); codigo = n ? enlace_adicionar(l, n) : ENLACE_LIMITE; enlace_soltar(n); }
    ERRO(i, codigo, ENLACE_LIMITE, "o programa passou do limite de 1 MB de memória"); IGUAL(enlace_encerrada(i), 1);
    enlace_destruir(i);

    /* ao carregar */
    i = enlace_criar();
    ERRO(i, enlace_carregar_arquivo(i, "falta.enlace"), ENLACE_ERRO, "não foi possível abrir 'falta.enlace'"); IGUAL(enlace_encerrada(i), 1);
    enlace_destruir(i);
    i = enlace_criar();
    ERRO(i, enlace_carregar_texto(i, NULL, "func f(\n"), ENLACE_ERRO, "linha 1: esperado nome de parâmetro");
    enlace_destruir(i);
    i = enlace_criar();
    ERRO(i, enlace_carregar_texto(i, NULL, "func f() -> texto:\n    retornar 1\n\nfunc g() -> inteiro:\n    retornar \"\"\n"), ENLACE_ERRO,
         "2 erro(s) de tipo -- o programa não foi executado:\n  linha 2: 'retornar' devolve inteiro, mas a função declara -> texto\n"
         "  linha 5: 'retornar' devolve texto, mas a função declara -> inteiro");
    enlace_destruir(i);
    i = enlace_criar(); enlace_autorizar(i, "pasta_que_falta", ENLACE_LER);
    ERRO(i, enlace_carregar_texto(i, NULL, "func f():\n    imprimir(1)\n"), ENLACE_USO, "não foi possível encontrar a pasta autorizada 'pasta_que_falta'");
    enlace_destruir(i);

    /* um texto só importa das pastas autorizadas */
    const char *com_modulo = "importar \"fretes.enlace\" como f\n\nfunc g() -> decimal:\n    retornar f.frete(1.0)\n";
    i = enlace_criar();
    ERRO(i, enlace_carregar_texto(i, NULL, com_modulo), ENLACE_ERRO, "linha 1: sem permissão para ler 'fretes.enlace'");
    enlace_destruir(i);
    i = enlace_criar(); enlace_autorizar(i, ".", ENLACE_LER);
    IGUAL(enlace_carregar_texto(i, "regra do banco", com_modulo), ENLACE_OK);
    TEXTO(CHAMA0(i, "g"), "11.5");
    enlace_destruir(i);
    /* o nome dado a um texto não o confunde com o arquivo de mesmo nome: não é um círculo, nem o módulo é o texto */
    i = enlace_criar(); enlace_autorizar(i, ".", ENLACE_LER);
    IGUAL(enlace_carregar_texto(i, "fretes.enlace", com_modulo), ENLACE_OK);
    TEXTO(CHAMA0(i, "g"), "11.5");
    enlace_destruir(i);
    /* o registro de módulos é de cada instância: a segunda lê o arquivo como ele está agora */
    I *instancias[2];
    for (int k = 0; k < 2; k++) {
        FILE *f = fopen("modulo_de_teste.enlace", "wb");
        fprintf(f, "func n() -> inteiro:\n    retornar %d\n", k + 1);
        fclose(f);
        i = instancias[k] = enlace_criar(); enlace_autorizar(i, ".", ENLACE_LER);
        IGUAL(enlace_carregar_texto(i, NULL, "importar \"modulo_de_teste.enlace\" como m\nfunc g() -> inteiro:\n    retornar m.n()\n"), ENLACE_OK);
    }
    remove("modulo_de_teste.enlace");
    for (int k = 0; k < 2; k++) { i = instancias[k]; TEXTO(CHAMA0(i, "g"), k ? "2" : "1"); enlace_destruir(i); }
    i = enlace_criar(); enlace_autorizar(i, ".", ENLACE_LER); enlace_carregar_arquivo(i, "regras.enlace");
    IGUAL(strstr(CHAMA(i, "ler", TXT("fretes.enlace")), "func frete") != NULL, 1);
    enlace_destruir(i);
}

/* ---------------- memória ---------------- */

static void um_pouco_de_tudo(void) {
    I *i = abrir();
    if (!i) return;
    CHAMA(i, "total", pedido(i));
    CHAMA(i, "com_tarefas", INT(1), INT(2));
    CHAMA(i, "falhar", INT(0));
    CHAMA(i, "guardar", NOVO_TIPO(i, "Caixa", INT(40), LISTA(i, INT(1), INT(2))));
    CHAMA(i, "maior_desconto", NOVO_TIPO(i, "Cupom", DEC("5")));
    V *nome = TXT("Ana"), *r = NULL;
    if (enlace_chamar(i, "montar", &nome, 1, &r) == ENLACE_OK) { V *campo = enlace_campo(r, "itens"); enlace_texto(campo); enlace_texto(r); enlace_soltar(campo); }
    enlace_soltar(r); enlace_soltar(nome);
    if (recusar_pedido && pedidos >= recusar_pedido && recusar_seguintes && !enlace_encerrada(i)) { printf("FALHOU: a falta de memória no pedido %ld não foi percebida\n", recusar_pedido); falhas++; }
    enlace_destruir(i);
}
static void testar_falta_de_memoria(void) {
    pedidos = 0;
    um_pouco_de_tudo();
    long total = pedidos, passo = total / 6000 + 1, pontos = 0;
    for (long k = 1; k <= total && falhas < 20; k += passo, pontos++) {
        for (recusar_seguintes = 0; recusar_seguintes < 2; recusar_seguintes++) {
            pedidos = 0; recusar_pedido = k;
            um_pouco_de_tudo();
            if (atomic_load(&blocos_vivos)) { printf("FALHOU: %ld bloco(s) não devolvidos, pedido %ld recusado\n", atomic_load(&blocos_vivos), k); falhas++; atomic_store(&blocos_vivos, 0); }
        }
    }
    recusar_pedido = recusar_seguintes = 0;
    printf("falta de memória: %ld pontos de %ld pedidos\n", pontos, total);
}
/* o mesmo uso muitas vezes não pode acumular nada */
static void testar_acumulo(void) {
    I *i = abrir();
    long antes = 0;
    for (int k = 0; k < 3000; k++) {
        CHAMA(i, "total", pedido(i));
        CHAMA(i, "guardar", NOVO_TIPO(i, "Caixa", INT(40), LISTA(i, INT(1))));
        CHAMA(i, "maior_desconto", NOVO_TIPO(i, "Cupom", DEC("5")));
        CHAMA(i, "maior_desconto", INT(1));
        CHAMA(i, "falhar", INT(0));
        CHAMA(i, "com_tarefas", INT(1), INT(-2));
        CHAMA(i, "esquecer", INT(-1));
        if (k == 100) antes = atomic_load(&blocos_vivos);
    }
    IGUAL(atomic_load(&blocos_vivos), antes);
    enlace_destruir(i);
}

/* ---------------- usos sorteados ---------------- */

static _Thread_local uint64_t estado;
static uint64_t acaso(uint64_t n) {   /* SplitMix64, de Sebastiano Vigna (domínio público) */
    uint64_t z = (estado += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return (z ^ (z >> 31)) % n;
}
#define VALORES 24
static void sortear_usos(void) {
    static const char *const FUNCOES[] = { "total", "decimal_de", "com_frete", "aprovar", "montar", "falhar", "juntar", "primeiro", "maior_desconto", "descontar", "guardar",
        "acrescentar", "precos", "corrente", "usar_corrente", "com_tarefas", "esquecer", "dobrador", "aplicar", "ler", "nada", "fretes.frete", "escondida", "fundo", "trabalho", "nome_nenhum" };
    static const char *const TIPOS[] = { "Item", "Pedido", "Cupom", "Caixa", "Elo", "Descontavel", "fretes.Faixa", "inteiro" };
    static const char *const CASOS_[] = { "Algo", "Nada", "Ok", "Erro", "x" };
    I *is[2] = { enlace_criar(), enlace_criar() };
    for (int k = 0; k < 2; k++) { enlace_limitar(is[k], acaso(3) ? 0 : 1 + (int64_t)acaso(4), 5); enlace_carregar_arquivo(is[k], "regras.enlace"); }
    V *v[VALORES] = {0};
    for (int passos = 60 + (int)acaso(200); passos > 0; passos--) {
        I *i = is[acaso(12) == 0];
        int de = (int)acaso(VALORES);
        V *novo_valor = NULL, *args[4];
        int n = (int)acaso(5);
        for (int k = 0; k < n; k++) args[k] = v[acaso(VALORES)];
        switch (acaso(16)) {
            case 0: novo_valor = INT((int64_t)acaso(7) - 2); break;
            case 1: novo_valor = DEC(acaso(2) ? "12.345" : "99999999999.9"); break;
            case 2: novo_valor = TXT(acaso(2) ? "ação" : ""); break;
            case 3: novo_valor = acaso(2) ? enlace_novo_booleano(i, 1) : enlace_novo_data(i, "2026-01-31"); break;
            case 4: novo_valor = enlace_novo_lista(i); for (int k = 0; k < n; k++) enlace_adicionar(novo_valor, args[k]); break;
            case 5: enlace_adicionar(v[de], v[acaso(VALORES)]); continue;
            case 6: novo_valor = enlace_novo_caso(i, CASOS_[acaso(5)], n ? args[0] : NULL); break;
            case 7: case 8: novo_valor = enlace_novo_tipo(i, TIPOS[acaso(8)], args, n); break;
            case 9: novo_valor = enlace_item(v[acaso(VALORES)], (int)acaso(3) - 1); break;
            case 10: novo_valor = acaso(2) ? enlace_conteudo(v[acaso(VALORES)]) : enlace_campo(v[acaso(VALORES)], acaso(2) ? "itens" : "outros"); break;
            case 11: enlace_texto(v[de]); enlace_nome(v[de]); enlace_tamanho(v[de]); enlace_tipo(v[de]); enlace_erro(i); enlace_saida(i); continue;
            case 12: break;   /* solta o que estava lá */
            default: {
                const char *f = FUNCOES[acaso(sizeof FUNCOES / sizeof *FUNCOES)];
                if (strcmp(f, "fundo") == 0 && acaso(20)) f = "nada";
                int r = enlace_chamar(i, f, args, n, acaso(5) ? &novo_valor : NULL);
                if (r != ENLACE_OK && !enlace_erro(i)[0]) { printf("FALHOU: código %d e erro '%s'\n", r, enlace_erro(i)); falhas++; }
                atomic_fetch_add(&feitos, 1);
            }
        }
        enlace_soltar(v[de]);
        v[de] = novo_valor;
    }
    /* metade das vezes, quem usa esquece de soltar */
    for (int k = 0; k < VALORES; k++) if (acaso(2)) enlace_soltar(v[k]);
    enlace_destruir(is[0]); enlace_destruir(is[1]);
}

/* ---------------- threads ---------------- */

#define THREADS 8
static uint64_t semente;
static I *passada;   /* a mesma instância, por uma thread de cada vez */
static void na_thread(int id) {
    if (id < 0) { I *i = passada; TEXTO(CHAMA(i, "com_tarefas", INT(3), INT(4)), "14"); TEXTO(CHAMA(i, "falhar", INT(0)), "1: linha 37: divisão por zero"); return; }
    for (int k = 0; k < 40; k++) {
        I *i = abrir();
        TEXTO(CHAMA(i, "com_frete", pedido(i)), "26.02");
        TEXTO(CHAMA(i, "com_tarefas", INT(3), INT(4)), "14");
        TEXTO(CHAMA(i, "falhar", INT(0)), "1: linha 37: divisão por zero");
        enlace_destruir(i);
        estado = semente + (uint64_t)(id * 1000 + k);
        sortear_usos();
    }
}
#define PILHA_PEQUENA (256 * 1024)   /* a de quem chama não precisa ser grande */
#ifdef _WIN32
static DWORD WINAPI corpo(LPVOID id) { na_thread((int)(intptr_t)id); return 0; }
typedef HANDLE Fio;
static Fio criar_fio(int id) { return CreateThread(NULL, PILHA_PEQUENA, corpo, (LPVOID)(intptr_t)id, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL); }
static void esperar_fio(Fio f) { WaitForSingleObject(f, INFINITE); CloseHandle(f); }
#else
static void *corpo(void *id) { na_thread((int)(intptr_t)id); return NULL; }
typedef pthread_t Fio;
static Fio criar_fio(int id) {
    pthread_t t; pthread_attr_t a;
    pthread_attr_init(&a); pthread_attr_setstacksize(&a, PILHA_PEQUENA);
    if (pthread_create(&t, &a, corpo, (void *)(intptr_t)id) != 0) exit(2);
    pthread_attr_destroy(&a);
    return t;
}
static void esperar_fio(Fio f) { pthread_join(f, NULL); }
#endif
static void testar_threads(void) {
    Fio f[THREADS];
    for (int k = 0; k < THREADS; k++) f[k] = criar_fio(k);
    for (int k = 0; k < THREADS; k++) esperar_fio(f[k]);
    passada = abrir();
    for (int k = 0; k < 20; k++) { esperar_fio(criar_fio(-1)); I *i = passada; TEXTO(CHAMA(i, "falhar", INT(5)), "2"); }
    enlace_destruir(passada);
}

/* O Lazarus liga a interrupção em contas inválidas; dentro da biblioteca, elas dão infinito, e na volta tudo está como antes */
#if defined(__x86_64__)
static void estourar(Enlace *en, void *dado) {   /* com os dois conjuntos de registradores */
    volatile double x = 1e308, zero = 0;
    volatile long double y = LDBL_MAX;
    (void)en;
    x *= 10; y *= 10; y = y / (long double)zero;
    *(int *)dado = isinf(x) && isinf(1 / zero) && isinf(y);
}
#endif
static void testar_contas_invalidas(void) {
#if defined(__x86_64__)
    I *i = enlace_criar();
    const char *p = "func f(x: decimal, y: decimal) -> decimal:\n    retornar potencia(x, y)\n";
    unsigned antes = __builtin_ia32_stmxcsr(), ligada = (antes & ~0x3Fu) & ~0x680u;   /* inválida, divisão por zero e estouro */
    unsigned short x87_antes, x87_ligado = 0x1372, x87_depois;
    __asm__ volatile("fnstcw %0\n\tfldcw %1" : "=m"(x87_antes) : "m"(x87_ligado));
    __builtin_ia32_ldmxcsr(ligada);
    IGUAL(enlace_carregar_texto(i, NULL, p), ENLACE_OK);
    TEXTO(CHAMA(i, "f", DEC("2"), DEC("0.5")), "1.4142135623731");
    TEXTO(CHAMA(i, "f", DEC("99999999999999999999999999999999"), DEC("1000000.5")), "1: linha 2: potencia(): o resultado passa do limite de decimal, que é de 38 dígitos");
    TEXTO(CHAMA(i, "f", DEC("-8"), DEC("0.5")), "1: linha 2: potencia(): base negativa com expoente que não é inteiro");
    int infinito = 0;
    IGUAL(executar_aqui(i, estourar, &infinito), ENLACE_OK); IGUAL(infinito, 1);
    unsigned depois = __builtin_ia32_stmxcsr();
    __builtin_ia32_ldmxcsr(antes);
    __asm__ volatile("fnstcw %0\n\tfnclex\n\tfldcw %1" : "=m"(x87_depois) : "m"(x87_antes));
    IGUAL(depois, ligada); IGUAL(x87_depois, x87_ligado);
    enlace_destruir(i);
#endif
}

/* sem memória nem para a mensagem, a última toma o lugar das outras */
static void testar_mensagem_sem_memoria(void) {
    Enlace *en = enlace_abrir(EXECUTAR, NULL, NULL, NULL);
    escrever_erros(en, "%0500d\n", 7);
    pedidos = 0; recusar_pedido = 1; recusar_seguintes = 1;
    escrever_erros(en, "erro: sem memória\n");
    recusar_pedido = recusar_seguintes = 0;
    TEXTO(texto_dos_erros(en), "sem memória");
    enlace_fechar(en);
}
/* um bloco que encolhe diminui a memória em uso; em 32 bits, a conta já deu a volta */
static void testar_bloco_que_encolhe(void) {
    Enlace *en = enlace_abrir(EXECUTAR, &(LimitesDeUso){ .memoria_mb = 1 }, NULL, NULL);
    uint64_t antes = en->em_uso;
    char *p = xrealloc(en, xmalloc(en, 10000), 100);
    IGUAL(en->em_uso > antes && en->em_uso < antes + 1000, 1);
    xfree(en, p);
    IGUAL(en->em_uso, antes);
    enlace_fechar(en);
}
/* o tempo só conta durante uma chamada */
static void testar_pausa(void) {
    I *i = enlace_criar();
    enlace_limitar(i, 0, 1); enlace_carregar_arquivo(i, "regras.enlace");
    V *l = enlace_novo_lista(i);
    for (int k = 0; k < 500; k++) { V *n = INT(1); enlace_adicionar(l, n); enlace_soltar(n); }
#ifdef _WIN32
    Sleep(1200);
#else
    nanosleep(&(struct timespec){ 1, 200000000 }, NULL);
#endif
    IGUAL(strlen(enlace_texto(l)), 1500); IGUAL(enlace_encerrada(i), 0);
    TEXTO(CHAMA(i, "falhar", INT(5)), "2");
    enlace_soltar(l);
    enlace_destruir(i);
}

/* a carga também respeita o limite, e a resposta é a mesma das chamadas */
static void testar_tempo_da_carga(void) {
    enum { FUNCOES = 40000 };
    char *programa = malloc(FUNCOES * 80), *p = programa;
    for (int k = 0; k < FUNCOES; k++) p += sprintf(p, "func f%d(n: inteiro) -> inteiro:\n    retornar n + %d\n", k, k);
    I *i = enlace_criar();
    enlace_limitar(i, 0, 1);
    IGUAL(enlace_carregar_texto(i, NULL, programa), ENLACE_LIMITE);
    TEXTO(enlace_erro(i), "o programa passou do limite de 1 segundo ao carregar");
    IGUAL(enlace_encerrada(i), 1);
    enlace_destruir(i);
    free(programa);
}

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    setvbuf(stdout, NULL, _IONBF, 0);
    semente = strtoull(argv[2], NULL, 10);
    TEXTO(enlace_versao(), ENLACE_VERSAO);
    testar_valores();
    testar_enderecos();
    testar_usos_errados();
    testar_erros();
    testar_contas_invalidas();
    testar_mensagem_sem_memoria();
    testar_pausa();
    testar_tempo_da_carga();
    testar_bloco_que_encolhe();
    if (atomic_load(&blocos_vivos)) { printf("FALHOU: %ld bloco(s) não devolvidos\n", atomic_load(&blocos_vivos)); falhas++; atomic_store(&blocos_vivos, 0); }
    testar_acumulo();
    testar_falta_de_memoria();
    long sorteios = 0;
    for (time_t fim = time(NULL) + atol(argv[1]); time(NULL) < fim && falhas < 20; sorteios++) {
        estado = semente + 1000000 + (uint64_t)sorteios;
        sortear_usos();
        if (atomic_load(&blocos_vivos)) { printf("FALHOU: %ld bloco(s) não devolvidos, sorteio %ld\n", atomic_load(&blocos_vivos), sorteios); falhas++; atomic_store(&blocos_vivos, 0); }
    }
    testar_threads();
    if (atomic_load(&blocos_vivos)) { printf("FALHOU: %ld bloco(s) não devolvidos pelas threads\n", atomic_load(&blocos_vivos)); falhas++; }
    printf("API: %ld conferências, %ld sorteios de usos, %d falha(s)\n", atomic_load(&feitos), sorteios, atomic_load(&falhas));
    return falhas ? 1 : 0;
}

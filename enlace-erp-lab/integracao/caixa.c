/* Um caixa de loja em C, que usa as regras do ERP em Enlace.

       caixa SERVICO PASTA      ex.: caixa ../app/servico.enlace dados

   PASTA tem uma base do ERP, que é alterada. O caixa só pede: preço, estoque, contas e gravação são do ERP. Como compilar: EXECUCAO.md. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include "enlace_api.h"
#ifdef _WIN32
#include <windows.h>
/* No Windows, os argumentos de main() vêm na codificação antiga do sistema, e a biblioteca espera UTF-8 */
static char *utf8(const char *texto) {
    int n = MultiByteToWideChar(CP_ACP, 0, texto, -1, NULL, 0);
    WCHAR *largo = malloc((size_t)n * sizeof *largo);
    char *saida = malloc((size_t)n * 3);
    if (!largo || !saida) exit(1);
    MultiByteToWideChar(CP_ACP, 0, texto, -1, largo, n);
    WideCharToMultiByte(CP_UTF8, 0, largo, -1, saida, n * 3, NULL, NULL);
    free(largo);
    return saida;   /* vale até o fim do programa */
}
#endif

#define HOJE "2027-03-01"

static EnlaceInstancia *regras;
static EnlaceValor *erp;   /* o Sistema: fica no Enlace, e o caixa só o devolve a cada chamada */

static void parar(const char *motivo) {
    printf("Parou: %s\n", motivo);
    enlace_destruir(regras);
    exit(1);
}

/* 's' texto, 'i' inteiro, 'd' decimal, 'h' a data de hoje, 'v' um valor já pronto, que é solto. O Sistema vai na frente. NULL = a chamada falhou */
static EnlaceValor *pedir(const char *funcao, const char *formato, ...) {
    EnlaceValor *args[8] = { erp }, *resultado = NULL;
    int n = erp ? 1 : 0, inicio = n;
    va_list lista;
    va_start(lista, formato);
    for (const char *f = formato; *f; f++)
        args[n++] = *f == 's' ? enlace_novo_texto(regras, va_arg(lista, const char *)) : *f == 'i' ? enlace_novo_inteiro(regras, va_arg(lista, int)) :
                    *f == 'd' ? enlace_novo_decimal(regras, va_arg(lista, const char *)) : *f == 'h' ? enlace_novo_data(regras, HOJE) : va_arg(lista, EnlaceValor *);
    va_end(lista);
    if (enlace_chamar(regras, funcao, args, n, &resultado) != ENLACE_OK) resultado = NULL;
    while (n > inicio) enlace_soltar(args[--n]);
    return resultado;
}

/* o que há dentro de Ok ou de Erro; 'deu_certo' diz qual dos dois */
static EnlaceValor *abrir_caso(EnlaceValor *caso, int *deu_certo) {
    if (!caso) parar(enlace_erro(regras));
    EnlaceValor *conteudo = enlace_conteudo(caso);
    *deu_certo = enlace_nome(caso)[0] == 'O';
    enlace_soltar(caso);
    return conteudo;
}

static void mostrar(const char *rotulo, EnlaceValor *caso) {
    int certo;
    EnlaceValor *v = abrir_caso(caso, &certo);
    printf("%s: %s%s\n", rotulo, certo ? "" : "recusado, ", enlace_texto(v));
    enlace_soltar(v);
}

static EnlaceValor *itens(int quantos, const int (*pares)[2]) {
    EnlaceValor *lista = enlace_novo_lista(regras);
    for (int i = 0; i < quantos; i++) {
        EnlaceValor *par = enlace_novo_lista(regras);
        for (int k = 0; k < 2; k++) {
            EnlaceValor *n = enlace_novo_inteiro(regras, pares[i][k]);
            enlace_adicionar(par, n);
            enlace_soltar(n);
        }
        enlace_adicionar(lista, par);
        enlace_soltar(par);
    }
    return lista;
}

/* vende e recebe na hora */
static void passar(int cliente, int quantos, const int (*pares)[2], const char *desconto) {
    int certo;
    EnlaceValor *venda = abrir_caso(pedir("vender", "ihvd", cliente, itens(quantos, pares), desconto), &certo);
    if (certo) {
        EnlaceValor *total = enlace_campo(venda, "total"), *conta = enlace_campo(venda, "conta");
        printf("Venda de R$ %s, conta %s\n", enlace_texto(total), enlace_texto(conta));
        mostrar("  falta receber", pedir("receber", "ihds", (int)enlace_inteiro(conta), enlace_texto(total), "DINHEIRO"));
        enlace_soltar(total); enlace_soltar(conta);
    } else printf("Venda recusada: %s\n", enlace_texto(venda));
    enlace_soltar(venda);
}

static void abrir(const char *servico, const char *pasta) {
    int certo;
    erp = NULL;
    regras = enlace_criar();
    if (!regras) { printf("Parou: falta de memória\n"); exit(1); }
    enlace_limitar(regras, 64, 20);
    if (enlace_autorizar(regras, pasta, ENLACE_LER + ENLACE_GRAVAR) != ENLACE_OK || enlace_carregar_arquivo(regras, servico) != ENLACE_OK) parar(enlace_erro(regras));
    EnlaceValor *aberto = abrir_caso(pedir("abrir", "s", pasta), &certo);
    if (!certo) parar(enlace_texto(aberto));
    erp = aberto;
}

static void balancete(void) {
    EnlaceValor *linhas = pedir("balancete", "h");
    if (!linhas) parar(enlace_erro(regras));
    for (int i = 0; i < enlace_tamanho(linhas); i++) {
        EnlaceValor *linha = enlace_item(linhas, i);
        printf("%s\n", enlace_texto(linha));
        enlace_soltar(linha);
    }
    enlace_soltar(linhas);
}

int main(int argc, char **argv) {
    if (argc != 3) { fprintf(stderr, "uso: caixa SERVICO PASTA\n"); return 2; }
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    for (int i = 1; i < argc; i++) argv[i] = utf8(argv[i]);
#endif
    abrir(argv[1], argv[2]);
    passar(3, 2, (const int[][2]){ {10, 2}, {30, 1} }, "5.00");
    passar(1, 1, (const int[][2]){ {20, 60} }, "0");

    /* um engano do caixa é recusado antes de a regra começar */
    if (!pedir("receber", "ihis", 2, 1, "PIX")) printf("Engano: %s\n", enlace_erro(regras));

    /* os pedidos abertos do dia */
    EnlaceValor *numeros = enlace_novo_lista(regras);
    for (int i = 0; i < 3; i++) {
        EnlaceValor *n = enlace_novo_inteiro(regras, (const int[]){ 4, 1, 99 }[i]);
        enlace_adicionar(numeros, n);
        enlace_soltar(n);
    }
    EnlaceValor *lote = pedir("faturar", "vhi", numeros, 2);
    if (!lote) parar(enlace_erro(regras));
    EnlaceValor *feitos = enlace_campo(lote, "feitos"), *problemas = enlace_campo(lote, "problemas");
    printf("Faturados: %s. Problemas: %s\n", enlace_texto(feitos), enlace_texto(problemas));
    enlace_soltar(feitos); enlace_soltar(problemas); enlace_soltar(lote);

    mostrar("Açúcar no estoque", pedir("saldo", "i", 30));
    mostrar("Registros gravados", pedir("gravar", "s", argv[2]));
    enlace_soltar(erp);
    enlace_destruir(regras);

    /* no dia seguinte: outra instância lê o que ficou gravado */
    abrir(argv[1], argv[2]);
    balancete();
    enlace_destruir(regras);   /* com o Sistema e tudo mais */
    return 0;
}

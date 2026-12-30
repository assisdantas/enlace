/* Executa as regras de regras.enlace em um programa em C. Como compilar: INTEGRACAO.md, na raiz do projeto. */
#include <stdio.h>
#include "enlace_api.h"

/* monta uma Venda; os valores usados para montar outro são soltos logo depois */
static EnlaceValor *nova_venda(EnlaceInstancia *regras, const char *cliente, int quantos) {
    static const struct { const char *produto; int quantidade; const char *preco; } LINHAS[] = { {"cadeira", 4, "189.90"}, {"mesa", 1, "640.40"} };
    EnlaceValor *itens = enlace_novo_lista(regras);
    for (int i = 0; i < quantos; i++) {
        EnlaceValor *campos[] = { enlace_novo_texto(regras, LINHAS[i].produto), enlace_novo_inteiro(regras, LINHAS[i].quantidade), enlace_novo_decimal(regras, LINHAS[i].preco) };
        EnlaceValor *item = enlace_novo_tipo(regras, "Item", campos, 3);
        enlace_adicionar(itens, item);
        enlace_soltar(item);
        for (int k = 0; k < 3; k++) enlace_soltar(campos[k]);
    }
    EnlaceValor *campos[] = { enlace_novo_texto(regras, cliente), itens, enlace_novo_data(regras, "2026-12-30") };
    EnlaceValor *venda = enlace_novo_tipo(regras, "Venda", campos, 3);
    for (int k = 0; k < 3; k++) enlace_soltar(campos[k]);
    return venda;
}

static void cobrar(EnlaceInstancia *regras, const char *cliente, int quantos) {
    EnlaceValor *venda = nova_venda(regras, cliente, quantos), *resultado;
    if (enlace_chamar(regras, "cobrar", &venda, 1, &resultado) != ENLACE_OK) {
        printf("Erro na regra: %s\n", enlace_erro(regras));
    } else {   /* Ok(Cobranca) ou Erro(texto) */
        EnlaceValor *conteudo = enlace_conteudo(resultado);
        if (enlace_tipo(conteudo) == ENLACE_TIPO) {
            EnlaceValor *total = enlace_campo(conteudo, "total"), *vencimento = enlace_campo(conteudo, "vencimento");
            printf("Cobrar de %s: %s, até %s\n", cliente, enlace_texto(total), enlace_texto(vencimento));
            enlace_soltar(total); enlace_soltar(vencimento);
        } else printf("Recusada: %s\n", enlace_texto(conteudo));
        enlace_soltar(conteudo); enlace_soltar(resultado);
    }
    enlace_soltar(venda);
}
static void preco_medio(EnlaceInstancia *regras, const char *total, int quantidade) {
    EnlaceValor *args[] = { enlace_novo_decimal(regras, total), enlace_novo_inteiro(regras, quantidade) }, *resultado;
    if (enlace_chamar(regras, "preco_medio", args, 2, &resultado) == ENLACE_OK) printf("Preço médio: %s\n", enlace_texto(resultado));
    else printf("Erro na regra: %s\n", enlace_erro(regras));
    enlace_soltar(resultado); enlace_soltar(args[0]); enlace_soltar(args[1]);
}

int main(int argc, char **argv) {
    EnlaceInstancia *regras = enlace_criar();
    enlace_limitar(regras, 64, 5);   /* 64 MB e 5 segundos por chamada */
    if (enlace_carregar_arquivo(regras, argc > 1 ? argv[1] : "regras.enlace") != ENLACE_OK) {
        printf("%s\n", enlace_erro(regras));
        enlace_destruir(regras);
        return 1;
    }
    cobrar(regras, "Ana", 2);
    cobrar(regras, "Rui", 0);
    preco_medio(regras, "100", 0);
    preco_medio(regras, "100", 8);
    enlace_destruir(regras);
    return 0;
}

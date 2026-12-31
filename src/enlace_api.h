/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* Enlace dentro de outro programa. Este é o único arquivo de src/ feito para ser usado de fora; o guia está em INTEGRACAO.md.

   - Todo texto é UTF-8 e termina em zero. O que a biblioteca devolve é dela: copie o que precisar guardar.
   - Uma instância é usada por uma thread de cada vez. Instâncias diferentes podem rodar ao mesmo tempo.
   - Nada é escrito na tela, o processo nunca é encerrado, e nenhum arquivo é acessível até ser autorizado. */
#ifndef ENLACE_API_H
#define ENLACE_API_H

#include <stdint.h>

#if defined(_WIN32) && defined(ENLACE_BIBLIOTECA)
#define ENLACE_API __declspec(dllexport)
#elif defined(__GNUC__) && defined(ENLACE_BIBLIOTECA)
#define ENLACE_API __attribute__((visibility("default")))
#else
#define ENLACE_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct EnlaceInstancia EnlaceInstancia;   /* um programa carregado, com tudo que é dele */
typedef struct EnlaceValor EnlaceValor;           /* um valor de uma instância */

/* o que as funções que devolvem int respondem; em todos os casos menos ENLACE_OK, enlace_erro() diz o motivo */
enum {
    ENLACE_OK = 0,
    ENLACE_ERRO = 1,        /* erro no programa em Enlace: ao carregar, ou não capturado durante a execução */
    ENLACE_USO = 2,         /* pedido inválido de quem chama: função que não existe, argumento de outro tipo... */
    ENLACE_LIMITE = 3,      /* passou do limite de memória ou de tempo; a instância terminou */
    ENLACE_ENCERRADA = 4,   /* a instância terminou, agora ou antes: destrua e crie outra */
    /* só de enlace_endereco(). Outros podem surgir: trate um código desconhecido como erro */
    ENLACE_SEM_ENDERECO = 5,   /* o valor não é de um 'tipo' declarado no programa */
    ENLACE_PRIVADO = 6,        /* o 'tipo' é 'privado' em um módulo, e não pode ser criado de fora */
    ENLACE_SEM_MEMORIA = 7     /* faltou memória; a instância terminou */
};
enum { ENLACE_LER = 1, ENLACE_GRAVAR = 2 };
typedef enum {
    ENLACE_NULO, ENLACE_INTEIRO, ENLACE_DECIMAL, ENLACE_BOOLEANO, ENLACE_DATA, ENLACE_TEXTO, ENLACE_LISTA,
    ENLACE_TIPO,            /* um 'tipo' declarado no programa */
    ENLACE_CASO,            /* Algo, Nada, Ok ou Erro */
    ENLACE_OUTRO            /* função ou tarefa: só serve para ser devolvido ao programa */
} EnlaceTipoDeValor;

ENLACE_API const char *enlace_versao(void);

/* ---- instância ---- */
ENLACE_API EnlaceInstancia *enlace_criar(void);                   /* NULL se faltar memória */
/* Com todos os valores dela, que não podem mais ser usados, nem soltos. Aceita NULL. */
ENLACE_API void enlace_destruir(EnlaceInstancia *instancia);

/* Antes de carregar. 0 = sem limite. O tempo vale para cada chamada; a memória, para a instância inteira. */
ENLACE_API int enlace_limitar(EnlaceInstancia *instancia, int64_t memoria_mb, int64_t segundos);
/* ENLACE_LER, ENLACE_GRAVAR ou a soma dos dois; pode ser chamada para várias pastas */
ENLACE_API int enlace_autorizar(EnlaceInstancia *instancia, const char *pasta, int acesso);

/* Uma vez por instância. O programa é conferido inteiro, e não precisa de 'principal'. Se falhar, a instância terminou. */
ENLACE_API int enlace_carregar_arquivo(EnlaceInstancia *instancia, const char *caminho);
ENLACE_API int enlace_carregar_texto(EnlaceInstancia *instancia, const char *nome, const char *programa);

/* 'resultado' pode ser NULL. Uma função que não devolve nada resulta em ENLACE_NULO. */
/* 'funcao': "nome" ou, em um módulo, "apelido.nome". Com mais apelidos, cada um é procurado no arquivo do anterior: "vendas.p.novo". */
ENLACE_API int enlace_chamar(EnlaceInstancia *instancia, const char *funcao, EnlaceValor *const *argumentos, int quantos, EnlaceValor **resultado);

ENLACE_API const char *enlace_erro(EnlaceInstancia *instancia);   /* o motivo da última falha, até a próxima chamada; nunca NULL */
ENLACE_API const char *enlace_saida(EnlaceInstancia *instancia);  /* o que a última chamada escreveu com 'imprimir' */
ENLACE_API int enlace_encerrada(EnlaceInstancia *instancia);      /* 1 = não aceita mais chamadas */

/* ---- valores: criar ----
   Depois de carregar. Devolvem NULL se não der, com o motivo em enlace_erro(). O que é passado para outra função continua de quem
   chamou, que solta quando quiser. */
ENLACE_API EnlaceValor *enlace_novo_inteiro(EnlaceInstancia *instancia, int64_t valor);
ENLACE_API EnlaceValor *enlace_novo_decimal(EnlaceInstancia *instancia, const char *valor);   /* "1234.56", exato */
ENLACE_API EnlaceValor *enlace_novo_booleano(EnlaceInstancia *instancia, int valor);
ENLACE_API EnlaceValor *enlace_novo_data(EnlaceInstancia *instancia, const char *valor);      /* "2026-12-31" */
ENLACE_API EnlaceValor *enlace_novo_texto(EnlaceInstancia *instancia, const char *valor);
ENLACE_API EnlaceValor *enlace_novo_lista(EnlaceInstancia *instancia);
ENLACE_API int enlace_adicionar(EnlaceValor *lista, EnlaceValor *item);   /* até a lista ser usada em outro lugar */
ENLACE_API EnlaceValor *enlace_novo_tipo(EnlaceInstancia *instancia, const char *nome, EnlaceValor *const *campos, int quantos);   /* na ordem da declaração; o nome, como em enlace_chamar */
ENLACE_API EnlaceValor *enlace_novo_caso(EnlaceInstancia *instancia, const char *caso, EnlaceValor *conteudo);   /* "Algo", "Ok", "Erro"; "Nada", com NULL */

/* ---- valores: ler ---- */
ENLACE_API int enlace_tipo(const EnlaceValor *valor);                       /* EnlaceTipoDeValor */
ENLACE_API int64_t enlace_inteiro(const EnlaceValor *valor);                /* 0 se não for inteiro */
ENLACE_API int enlace_booleano(const EnlaceValor *valor);                   /* 0 se não for booleano */
ENLACE_API const char *enlace_texto(EnlaceValor *valor);                    /* de qualquer valor, como 'imprimir' mostra; vale até ele ser solto */
ENLACE_API const char *enlace_nome(const EnlaceValor *valor);               /* do 'tipo', sem apelido, ou do caso; "" nos outros */
/* Põe em '*endereco' o que enlace_novo_tipo() aceita para criar outro valor do mesmo 'tipo' nesta instância, como "vendas.p.Produto". Vale até
   o valor ser solto; não é para guardar, porque depende dos apelidos do programa. Se não for ENLACE_OK, '*endereco' é NULL. */
ENLACE_API int enlace_endereco(EnlaceValor *valor, const char **endereco);
ENLACE_API int enlace_tamanho(const EnlaceValor *valor);                    /* itens da lista ou campos do 'tipo' */
ENLACE_API const char *enlace_nome_do_campo(const EnlaceValor *valor, int posicao);   /* a partir de 0; "" se não existir */
/* cada um devolve um valor novo, a ser solto, ou NULL se não existir */
ENLACE_API EnlaceValor *enlace_item(EnlaceValor *lista, int posicao);       /* a partir de 0 */
ENLACE_API EnlaceValor *enlace_campo(EnlaceValor *valor, const char *nome);
ENLACE_API EnlaceValor *enlace_conteudo(EnlaceValor *caso);
ENLACE_API void enlace_soltar(EnlaceValor *valor);                          /* aceita NULL */

#ifdef __cplusplus
}
#endif
#endif

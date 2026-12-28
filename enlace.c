/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* ============================================================
   ENLACE — interpretador de referência em C11, sem dependências além da libc.

   Uso:   ./enlace caminho/arquivo.enlace   (ou ./enlace --versao)
   Build: gcc -std=c11 -O2 -o enlace enlace.c -lm

   Seções, na ordem: lexador, árvore e parser, avaliador, funções embutidas, checador de
   tipos, tarefas e main().
   ============================================================ */

/* -std=c11 esconde clock_gettime e alloca nos cabeçalhos da glibc. Precisa vir antes de
   qualquer #include. */
#ifndef _WIN32
#define _DEFAULT_SOURCE 1
#endif

#define ENLACE_VERSAO "0.8.0-dev"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdarg.h>
#include <setjmp.h>
#include <math.h>
#include <time.h>
#include <stdint.h>
#include <stddef.h>
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h> /* CommandLineToArgvW */
#include <malloc.h>   /* alloca */
#else
#include <alloca.h>
#endif

/* Como cada tarefa ganha sua própria pilha C (ver TAREFAS / ESCALONADOR COOPERATIVO):
   fiber no Windows; troca de pilha própria em x86-64 e ARM64; nos demais processadores, uma
   thread POSIX por tarefa, com uma só rodando por vez. A última pode ser forçada com
   -DENLACE_TAREFAS_PTHREAD, que é como o CI a testa. */
#if defined(_WIN32)
#define TAREFAS_FIBER 1
#elif (defined(__x86_64__) || defined(__aarch64__)) && !defined(ENLACE_TAREFAS_PTHREAD)
#define TAREFAS_ASM 1
#else
#define TAREFAS_PTHREAD 1
#include <pthread.h>
#endif

/* No Windows de 64 bits, longjmp desfaz a pilha quadro a quadro, como numa exceção de C++, e isso
   derruba o programa de vez em quando em código otimizado. Sem o endereço do quadro, ele só restaura
   os registradores, como nos outros sistemas. */
#if defined(_WIN64) && defined(__x86_64__)
#undef setjmp
#define setjmp(buf) _setjmp((buf), NULL)
#endif

/* ---------------- utilitários genéricos ---------------- */

typedef struct Enlace Enlace;   /* uma instância do interpretador; ver a definição abaixo */

/* o que fazer com o programa: executar, ou só conferir (--verificar) */
typedef enum { EXECUTAR, VERIFICAR_TEXTO, VERIFICAR_JSON } Modo;

/* Todo bloco de memória de uma instância fica numa lista, para ser devolvido quando ela termina: um
   erro fatal abandona a leitura ou a execução no meio, e ciclos de referência nunca são soltos. */
typedef struct Bloco { _Alignas(max_align_t) struct Bloco *ant; struct Bloco *prox; } Bloco;

#define MAX_DIAGNOSTICOS 256
typedef struct { const char *codigo; int arquivo, linha; char *mensagem; } Diagnostico;

#define TAM_NOME_TIPO 240

/* Todo o estado de uma instância. Não há variável global que mude: duas instâncias, na mesma thread
   uma depois da outra ou em threads diferentes ao mesmo tempo, nunca se encontram. */
struct Enlace {
    Modo modo;
    FILE *saida, *erros;
    FILE *arquivo_aberto;              /* no máximo um por vez; ver abrir_arquivo() */
    Bloco blocos;                      /* cabeça da lista de blocos, que é circular */
    jmp_buf fim;                       /* onde encerrar() cai fora de uma tarefa */
    int codigo, encerrando;            /* código de saída; se uma tarefa pediu para encerrar */

    /* leitura do programa */
    Diagnostico diagnosticos[MAX_DIAGNOSTICOS]; int n_diagnosticos;
    char **arquivos_fonte; int n_arquivos_fonte, cap_arquivos_fonte;
    int arquivo_atual;                 /* arquivo em leitura ou da declaração em conferência */
    uintptr_t base_pilha_analise;
    char **generic_params_ativos; int n_generic_params_ativos, cap_generic_params_ativos;
    char **nomes_genericos; int n_nomes_genericos, cap_nomes_genericos;
    /* apelidos dos arquivos em leitura; os do arquivo atual vão de 'inicio_aliases' em diante, e os
       anteriores são de quem o importa, que ele não enxerga */
    char **aliases_importados; int n_aliases_importados, cap_aliases_importados;
    int inicio_aliases;
    char **pilha_importacao; int n_pilha_importacao, cap_pilha_importacao;
    char **sombras; int n_sombras, cap_sombras;   /* variáveis locais que escondem uma função na renomeação */

    /* declarações */
    struct Node **decls_tipos; int n_decls_tipos, cap_decls_tipos;
    struct Node **metodos_decls; int n_metodos_decls, cap_metodos_decls;
    struct Node **funcoes_decls; int n_funcoes_decls, cap_funcoes_decls;

    /* checador: a função cujo corpo está sendo conferido */
    struct Tipo *retorno_atual;        /* tipo de retorno declarado; NULL = nenhum */
    int em_tarefa;                     /* a expressão atual é a de um 'tarefa', que roda fora de qualquer função */
    int em_capturar;                   /* dentro de um bloco 'capturar' da função atual */
    char texto_sugestao[300];          /* resultado de voce_quis_dizer() */
    char textos_tipo[4][TAM_NOME_TIPO]; int vez_texto_tipo;   /* resultados de tipo_nome_legivel() */

    /* execução */
    struct Env *globais;
    struct RcList *listas_mortas; struct Env *envs_mortos; int enterrando;   /* ver enterrar() */
    uint64_t estado_aleatorio;
    struct Tarefa *tarefa_atual;       /* NULL fora de uma tarefa */
    struct Tarefa *tarefas;            /* todas as que ainda não foram liberadas */
    struct Tarefa *fila_pronta_ini, *fila_pronta_fim;
    void *ctx_escalonador;
    int escalonador_pronto;
#if defined(TAREFAS_FIBER)
    int converteu_thread;
#elif defined(TAREFAS_PTHREAD)
    pthread_mutex_t trava_vez;
    pthread_cond_t acorda_escalonador;
    struct Tarefa *vez;                /* NULL = escalonador */
#endif
};

/* Termina a instância, de qualquer ponto: volta para enlace_rodar(), que devolve o código. */
static _Noreturn void encerrar(Enlace *en, int codigo);

/* encerra por um motivo que não é defeito do programa conferido */
static _Noreturn void sem_memoria(Enlace *en) {
    fprintf(en->erros, "erro: sem memória\n");
    encerrar(en, en->modo == EXECUTAR ? 1 : 2);
}
static void ligar_bloco(Enlace *en, Bloco *b) {
    Bloco *cabeca = &en->blocos;
    b->ant = cabeca; b->prox = cabeca->prox;
    b->prox->ant = b; cabeca->prox = b;
}
static void *xmalloc(Enlace *en, size_t n) {
    Bloco *b = n > SIZE_MAX - sizeof(Bloco) ? NULL : malloc(sizeof(Bloco) + n);
    if (!b) sem_memoria(en);
    ligar_bloco(en, b);
    return b + 1;
}
static void xfree(void *p) {
    if (!p) return;
    Bloco *b = (Bloco *)p - 1;
    b->ant->prox = b->prox; b->prox->ant = b->ant;
    free(b);
}
static void *xrealloc(Enlace *en, void *p, size_t n) {
    if (!p) return xmalloc(en, n);
    Bloco *b = (Bloco *)p - 1;
    b->ant->prox = b->prox; b->prox->ant = b->ant;
    Bloco *novo = n > SIZE_MAX - sizeof(Bloco) ? NULL : realloc(b, sizeof(Bloco) + n);
    ligar_bloco(en, novo ? novo : b);
    if (!novo) sem_memoria(en);
    return novo + 1;
}
static char *xstrdup(Enlace *en, const char *s) {
    size_t n = strlen(s) + 1;
    char *p = xmalloc(en, n);
    memcpy(p, s, n);
    return p;
}
static char *xstrndup(Enlace *en, const char *s, size_t n) {
    char *p = xmalloc(en, n + 1);
    memcpy(p, s, n);
    p[n] = 0;
    return p;
}

/* garante espaço pra mais um item em 'v' (n usados, cap reservados) */
#define CRESCER(v, n, cap) \
    do { \
        if ((n) >= (cap)) { (cap) = (cap) ? (cap) * 2 : 16; (v) = xrealloc(en, (v), (size_t)(cap) * sizeof *(v)); } \
    } while (0)

static _Noreturn void erro_fatal(Enlace *en, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fprintf(en->erros, "erro: ");
    vfprintf(en->erros, fmt, ap);
    fprintf(en->erros, "\n");
    va_end(ap);
    encerrar(en, 1);
}

/* ---------------- diagnósticos ----------------
   Erros achados antes de executar: do lexador, do parser, dos módulos e do checador de tipos. Cada
   mensagem tem um código fixo, que ferramentas podem guardar: E1 escrita do código, E2 sintaxe, E3
   nomes, E4 tipos, E5 chamadas, E6 módulos e programa. Um código nunca muda de sentido nem é
   reaproveitado. A lista fica em projeto/ferramentas/CODIGOS.md, gerada por testes/paginas.py. */
static int registrar_arquivo(Enlace *en, const char *caminho) {
    for (int i = 0; i < en->n_arquivos_fonte; i++) if (strcmp(en->arquivos_fonte[i], caminho) == 0) return i;
    CRESCER(en->arquivos_fonte, en->n_arquivos_fonte, en->cap_arquivos_fonte);
    en->arquivos_fonte[en->n_arquivos_fonte] = xstrdup(en, caminho);
    return en->n_arquivos_fonte++;
}
static void diagnosticar(Enlace *en, const char *codigo, int linha, const char *mensagem) {
    if (en->n_diagnosticos >= MAX_DIAGNOSTICOS) return;
    if (en->modo != EXECUTAR)   /* um módulo importado duas vezes é conferido duas vezes */
        for (int i = 0; i < en->n_diagnosticos; i++) {
            Diagnostico *d = &en->diagnosticos[i];
            if (d->arquivo == en->arquivo_atual && d->linha == linha && strcmp(d->mensagem, mensagem) == 0) return;
        }
    en->diagnosticos[en->n_diagnosticos++] = (Diagnostico){ codigo, en->arquivo_atual, linha, xstrdup(en, mensagem) };
}

/* tamanho do caractere UTF-8 que começa em 's', ou 0 se os bytes não formam um */
static int tamanho_utf8(const unsigned char *s) {
    int n = s[0] < 0x80 ? 1 : s[0] >= 0xC2 && s[0] <= 0xDF ? 2 : (s[0] & 0xF0) == 0xE0 ? 3 : s[0] >= 0xF0 && s[0] <= 0xF4 ? 4 : 0;
    for (int i = 1; i < n; i++) if ((s[i] & 0xC0) != 0x80) return 0;
    if ((s[0] == 0xE0 && s[1] < 0xA0) || (s[0] == 0xED && s[1] > 0x9F)) return 0;
    if ((s[0] == 0xF0 && s[1] < 0x90) || (s[0] == 0xF4 && s[1] > 0x8F)) return 0;
    return n;
}
static void imprimir_json(Enlace *en, const char *texto) {
    fputc('"', en->saida);
    for (const unsigned char *s = (const unsigned char *)texto; *s; ) {
        int n = tamanho_utf8(s);
        if (n == 0) { fputs("\\ufffd", en->saida); s++; continue; }   /* JSON não aceita bytes soltos */
        if (*s == '"' || *s == '\\') { fputc('\\', en->saida); fputc(*s, en->saida); }
        else if (*s < 0x20) fprintf(en->saida, "\\u%04x", (unsigned)*s);
        else fwrite(s, 1, (size_t)n, en->saida);
        s += n;
    }
    fputc('"', en->saida);
}
/* mostra o que a conferência achou, por arquivo e linha, e encerra */
static _Noreturn void terminar_verificacao(Enlace *en) {
    for (int i = 1; i < en->n_diagnosticos; i++) {   /* ordenação estável; são poucos */
        Diagnostico d = en->diagnosticos[i];
        int j = i;
        for (; j > 0; j--) {
            Diagnostico *a = &en->diagnosticos[j - 1];
            if (a->arquivo < d.arquivo || (a->arquivo == d.arquivo && a->linha <= d.linha)) break;
            en->diagnosticos[j] = *a;
        }
        en->diagnosticos[j] = d;
    }
    if (en->modo == VERIFICAR_JSON) {
        fprintf(en->saida, "{\"formato\":1,\"versao\":\"" ENLACE_VERSAO "\",\"arquivos\":[");
        for (int i = 0; i < en->n_arquivos_fonte; i++) { if (i) fputc(',', en->saida); imprimir_json(en, en->arquivos_fonte[i]); }
        fprintf(en->saida, "],\"diagnosticos\":[");
        for (int i = 0; i < en->n_diagnosticos; i++) {
            Diagnostico *d = &en->diagnosticos[i];
            fprintf(en->saida, "%s{\"codigo\":\"%s\",\"severidade\":\"erro\",\"arquivo\":%d,\"linha\":%d,\"mensagem\":", i ? "," : "", d->codigo, d->arquivo, d->linha);
            imprimir_json(en, d->mensagem);
            fputc('}', en->saida);
        }
        fprintf(en->saida, "]}\n");
    } else {
        for (int i = 0; i < en->n_diagnosticos; i++) {
            Diagnostico *d = &en->diagnosticos[i];
            fprintf(en->erros, "%s:%d: %s: %s\n", en->arquivos_fonte[d->arquivo], d->linha, d->codigo, d->mensagem);
        }
        if (en->n_diagnosticos) fprintf(en->erros, "%d erro(s) encontrado(s).\n", en->n_diagnosticos);
        else fprintf(en->saida, "Nenhum erro encontrado.\n");
    }
    encerrar(en, en->n_diagnosticos ? 1 : 0);
}
/* erro que impede de continuar a leitura do programa */
static _Noreturn void erro_fonte(Enlace *en, const char *codigo, int linha, const char *fmt, ...) {
    char corpo[2048];
    va_list ap;
    va_start(ap, fmt); vsnprintf(corpo, sizeof corpo, fmt, ap); va_end(ap);
    if (en->modo == EXECUTAR) erro_fatal(en, "linha %d: %s", linha, corpo);
    diagnosticar(en, codigo, linha, corpo);
    terminar_verificacao(en);
}
/* o mesmo, para um arquivo que não dá para usar. 'linha' é a do 'importar', ou 0 no arquivo principal */
static _Noreturn void erro_arquivo(Enlace *en, const char *codigo, int linha, const char *fmt, const char *caminho) {
    if (en->modo != EXECUTAR && linha > 0) erro_fonte(en, codigo, linha, fmt, caminho);
    if (en->modo == EXECUTAR) erro_fatal(en, fmt, caminho);
    fprintf(en->erros, "erro: "); fprintf(en->erros, fmt, caminho); fprintf(en->erros, "\n");
    encerrar(en, 2);
}

/* Parser, renomeação de módulos e checador são recursivos e rodam na pilha do processo (a
   menor é a do Windows, 2 MB). Código aninhado demais vira erro claro antes de estourá-la. */
#define PILHA_ANALISE (700 * 1024)
/* Endereço do quadro atual na pilha C. Não serve o de uma variável local: o AddressSanitizer pode
   mover as variáveis para fora da pilha. */
#define AQUI_NA_PILHA ((uintptr_t)__builtin_frame_address(0))
static void checar_aninhamento(Enlace *en, int linha) {
    uintptr_t aqui = AQUI_NA_PILHA;
    if (aqui < en->base_pilha_analise && en->base_pilha_analise - aqui > PILHA_ANALISE)
        erro_fonte(en, "E2001", linha, "código aninhado demais");
}

/* ---------------- lexador ---------------- */

typedef enum {
    T_INDENT, T_DEDENT, T_NEWLINE, T_EOF,
    T_IDENT, T_INT, T_DEC, T_STR,
    /* palavras-chave */
    T_FUNC, T_VAR, T_TIPO, T_ESCOPO, T_SE, T_SENAO, T_SENAOSE,
    T_COMBINAR, T_CASO, T_RETORNAR, T_ENQUANTO, T_PARA, T_CADA, T_EM,
    T_TAREFA, T_VERDADEIRO, T_FALSO, T_E, T_OU, T_NAO,
    T_IMPORTAR, T_COMO, T_TENTAR, T_CAPTURAR, T_CEDER, T_RELANCAR, T_PRIVADO,
    /* operadores/pontuação */
    T_SETA, T_DEFINE, T_IGUAL, T_DIFERENTE, T_LE, T_GE,
    T_MAIS, T_MENOS, T_VEZES, T_DIV, T_MOD, T_ATRIB,
    T_MENOR, T_MAIOR, T_ABRE_P, T_FECHA_P, T_ABRE_C, T_FECHA_C,
    T_VIRGULA, T_DOISPONTOS, T_PONTO, T_INTERR, T_NEGACAO, T_RETICENCIAS
} TipoToken;

typedef struct {
    TipoToken tipo;
    char *texto;   /* valor textual (identificador, número, string) */
    int linha;
} Token;

typedef struct {
    Token *itens;
    int len, cap;
} Tokens;

static void tokens_push(Enlace *en, Tokens *t, TipoToken tipo, const char *texto, int linha) {
    if (t->len >= t->cap) {
        t->cap = t->cap ? t->cap * 2 : 64;
        t->itens = xrealloc(en, t->itens, t->cap * sizeof(Token));
    }
    t->itens[t->len].tipo = tipo;
    t->itens[t->len].texto = texto ? xstrdup(en, texto) : NULL;
    t->itens[t->len].linha = linha;
    t->len++;
}

typedef struct { const char *palavra; TipoToken tipo; } Keyword;
static const Keyword KEYWORDS[] = {
    {"func", T_FUNC}, {"funcao", T_FUNC}, {"var", T_VAR}, {"tipo", T_TIPO},
    {"escopo", T_ESCOPO}, {"se", T_SE}, {"senao", T_SENAO}, {"senaose", T_SENAOSE},
    {"combinar", T_COMBINAR}, {"caso", T_CASO}, {"retornar", T_RETORNAR},
    {"enquanto", T_ENQUANTO}, {"para", T_PARA}, {"cada", T_CADA}, {"em", T_EM},
    {"tarefa", T_TAREFA}, {"verdadeiro", T_VERDADEIRO}, {"falso", T_FALSO},
    {"e", T_E}, {"ou", T_OU}, {"nao", T_NAO},
    {"importar", T_IMPORTAR}, {"como", T_COMO},
    {"tentar", T_TENTAR}, {"capturar", T_CAPTURAR}, {"ceder", T_CEDER},
    {"relancar", T_RELANCAR}, {"privado", T_PRIVADO},
    /* as mesmas palavras, com a grafia correta */
    {"função", T_FUNC}, {"senão", T_SENAO}, {"senãose", T_SENAOSE}, {"não", T_NAO},
    {"relançar", T_RELANCAR},
    {NULL, 0}
};

static int indent_largura(const char *s, int n) {
    int w = 0;
    for (int i = 0; i < n; i++) w += (s[i] == '\t') ? 4 : 1;
    return w;
}

/* token de número, sem os separadores '_' */
static void tokens_push_numero(Enlace *en, Tokens *t, TipoToken tipo, const char *ini, size_t n, int linha) {
    char *txt = xmalloc(en, n + 1); size_t k = 0;
    for (size_t i = 0; i < n; i++) if (ini[i] != '_') txt[k++] = ini[i];
    txt[k] = 0;
    tokens_push(en, t, tipo, txt, linha);
    xfree(txt);
}

/* Um arquivo salvo em outra codificação (comum no Windows) teria os textos estragados na saída. */
static void conferir_utf8(Enlace *en, const char *fonte) {
    int linha = 1;
    for (const unsigned char *s = (const unsigned char *)fonte; *s; ) {
        int n = tamanho_utf8(s);
        if (n == 0) erro_fonte(en, "E1011", linha, "o arquivo precisa ser salvo em UTF-8");
        if (*s == '\n') linha++;
        s += n;
    }
}

static Tokens lexar(Enlace *en, const char *fonte, int linha) {
    Tokens toks = {0};
    int pilha[256]; int topo = 0; pilha[0] = 0;
    int profundidade_parenteses = 0;   /* () e [] abertos e ainda não fechados */
    const char *p = fonte;

    while (*p) {
        /* só faz processamento de indentação no início de uma linha lógica
           (fora de qualquer () ou [] aberto) */
        if (profundidade_parenteses == 0) {
            const char *inicio_linha = p;
            while (*p == ' ' || *p == '\t') p++;
            const char *conteudo = p;

            const char *fim_linha = conteudo;
            while (*fim_linha && *fim_linha != '\n') fim_linha++;
            int so_comentario_ou_vazio = 1;
            for (const char *q = conteudo; q < fim_linha; q++) {
                if (*q == '/' && *(q + 1) == '/') break;
                if (!isspace((unsigned char)*q)) { so_comentario_ou_vazio = 0; break; }
            }
            if (so_comentario_ou_vazio) {
                p = fim_linha;
                if (*p == '\n') { p++; linha++; }
                continue;
            }

            int indent = indent_largura(inicio_linha, (int)(conteudo - inicio_linha));
            if (indent > pilha[topo]) {
                if (topo + 1 >= 256) erro_fonte(en, "E1001", linha, "indentação profunda demais");
                pilha[++topo] = indent;
                tokens_push(en, &toks, T_INDENT, NULL, linha);
            }
            while (indent < pilha[topo]) {
                topo--;
                tokens_push(en, &toks, T_DEDENT, NULL, linha);
            }
            if (indent != pilha[topo]) erro_fonte(en, "E1002", linha, "indentação inconsistente");
            p = conteudo;
        } else {
            /* dentro de () ou []: início de linha de continuação — só pula espaços */
            while (*p == ' ' || *p == '\t') p++;
        }

        /* tokeniza até o fim da linha física, OU (se dentro de parênteses/colchetes)
           até esgotar a linha, continuando na próxima sem fechar a linha lógica */
        while (*p && *p != '\n') {
            if (*p == ' ' || *p == '\t') { p++; continue; }
            if (*p == '/' && *(p + 1) == '/') { while (*p && *p != '\n') p++; break; }

            if (isdigit((unsigned char)*p)) {
                const char *ini = p;
                while (isdigit((unsigned char)*p) || *p == '_') p++;
                if (*p == '.' && isdigit((unsigned char)p[1])) {
                    p++;
                    while (isdigit((unsigned char)*p) || *p == '_') p++;
                    tokens_push_numero(en, &toks, T_DEC, ini, p - ini, linha);
                } else {
                    tokens_push_numero(en, &toks, T_INT, ini, p - ini, linha);
                }
                continue;
            }
            if (*p == '"') {
                p++;
                const char *ini = p;
                int linha_ini = linha;
                while (*p && *p != '"') {
                    if (*p == '\\' && p[1]) p++;
                    if (*p == '\n') linha++;
                    p++;
                }
                if (!*p) erro_fonte(en, "E1003", linha_ini, "texto sem aspas de fechamento");
                char *txt = xstrndup(en, ini, p - ini);
                tokens_push(en, &toks, T_STR, txt, linha_ini);
                xfree(txt);
                p++;
                continue;
            }
            if (isalpha((unsigned char)*p) || *p == '_' || (unsigned char)*p >= 0x80) {
                const char *ini = p;
                while (isalnum((unsigned char)*p) || *p == '_' || (unsigned char)*p >= 0x80) p++;
                char *txt = xstrndup(en, ini, p - ini);
                TipoToken kw = T_IDENT;
                for (const Keyword *k = KEYWORDS; k->palavra; k++) {
                    if (strcmp(k->palavra, txt) == 0) { kw = k->tipo; break; }
                }
                tokens_push(en, &toks, kw, kw == T_IDENT ? txt : NULL, linha);
                xfree(txt);
                continue;
            }
            /* operadores (multi-char primeiro) */
            struct { const char *op; TipoToken t; } ops[] = {
                {"->", T_SETA}, {":=", T_DEFINE}, {"==", T_IGUAL}, {"!=", T_DIFERENTE},
                {"<=", T_LE}, {">=", T_GE},
                {"+", T_MAIS}, {"-", T_MENOS}, {"*", T_VEZES}, {"/", T_DIV}, {"%", T_MOD},
                {"=", T_ATRIB}, {"<", T_MENOR}, {">", T_MAIOR},
                {"(", T_ABRE_P}, {")", T_FECHA_P}, {"[", T_ABRE_C}, {"]", T_FECHA_C},
                {",", T_VIRGULA}, {":", T_DOISPONTOS}, {"...", T_RETICENCIAS}, {".", T_PONTO},
                {"?", T_INTERR}, {"!", T_NEGACAO}, {NULL, 0}
            };
            int achou = 0;
            for (int i = 0; ops[i].op; i++) {
                size_t l = strlen(ops[i].op);
                if (strncmp(p, ops[i].op, l) == 0) {
                    if (ops[i].t == T_ABRE_P || ops[i].t == T_ABRE_C) profundidade_parenteses++;
                    if (ops[i].t == T_FECHA_P || ops[i].t == T_FECHA_C) {
                        if (profundidade_parenteses > 0) profundidade_parenteses--;
                    }
                    tokens_push(en, &toks, ops[i].t, NULL, linha);
                    p += l; achou = 1; break;
                }
            }
            if (!achou) erro_fonte(en, "E1004", linha, "caractere inesperado '%c'", *p);
        }

        if (profundidade_parenteses > 0 && *p == '\n') {
            /* dentro de () ou []: quebra de linha é só um separador visual —
               não fecha a linha lógica, não emite NEWLINE nem indenta de novo */
            p++; linha++;
            continue;
        }
        tokens_push(en, &toks, T_NEWLINE, NULL, linha);
        if (*p == '\n') { p++; linha++; }
    }
    while (topo > 0) { topo--; tokens_push(en, &toks, T_DEDENT, NULL, linha); }
    tokens_push(en, &toks, T_EOF, NULL, linha);
    return toks;
}

/* ---------------- AST ---------------- */

typedef enum {
    ND_PROGRAM, ND_FUNC_DECL, ND_TIPO_DECL,
    ND_VAR_DECL, ND_ASSIGN, ND_IF, ND_BLOCK,
    ND_MATCH, ND_MATCH_CASE,
    ND_PAT_CTOR, ND_PAT_LITERAL, ND_PAT_BIND, ND_PAT_WILDCARD,
    ND_RETURN, ND_WHILE, ND_FOREACH, ND_TASK, ND_EXPR_STMT, ND_TRY, ND_CEDER, ND_RELANCAR,
    ND_LIT_INT, ND_LIT_DEC, ND_LIT_BOOL, ND_LIT_STR_PART,
    ND_STR_INTERP, ND_IDENT, ND_BINARY, ND_UNARY,
    ND_CALL, ND_FIELD, ND_INDEX, ND_PROPAGATE, ND_LIST_LIT, ND_FUNC_LIT, ND_SLICE
} NodeType;

/* --- tipos estáticos (usados pelo checador, ver seção CHECADOR DE TIPOS) --- */
typedef enum {
    TB_DESCONHECIDO, TB_INT, TB_DECIMAL, TB_TEXTO, TB_BOOLEANO,
    TB_LISTA, TB_OPCIONAL, TB_RESULTADO, TB_NOMEADO
} TipoBase;

typedef struct Tipo {
    TipoBase base;
    struct Tipo *p1, *p2;   /* parâmetros genéricos: elemento da Lista, T de Opcional, T/E de Resultado */
    char *nome;              /* nome do tipo 'tipo Nome(...)' quando base == TB_NOMEADO */
} Tipo;

typedef struct Node {
    NodeType tipo;
    int linha, arquivo;    /* arquivo: posição em 'arquivos_fonte' */
    char *str;             /* nome / operador / campo / texto literal */
    long long ival;
    double dval;
    int bval;
    struct Node *a, *b;     /* filhos nomeados (cond/alvo, valor/índice, etc.) */
    struct Node **list; int list_len; /* corpo de bloco, argumentos, itens, padrões, casos */
    char **names; int names_len;      /* nomes de parâmetros / campos de tipo; em ND_CALL,
                                          nome do argumento nomeado (ou NULL) paralelo a 'list' */
    Tipo *tipo1;                       /* tipo anotado de var/campo, ou retorno de função */
    Tipo **tipos_lista; int tipos_lista_len; /* tipos de parâmetros de função / campos de struct */
    struct Node **defaults;             /* valor default por parâmetro (NULL = sem default),
                                           paralelo a 'names'/'tipos_lista' em ND_FUNC_DECL/ND_FUNC_LIT */
    int variadico;                     /* 1 se o ÚLTIMO parâmetro é '...nome' (coleta o resto
                                           dos argumentos posicionais numa Lista<tipo_declarado>) */
    char *dono;                        /* nome do 'tipo' dono, em ND_FUNC_DECL declarada com
                                           'em TipoNome' — é método, não função livre; o primeiro
                                           parâmetro é a instância (por convenção chamado 'self',
                                           não é palavra reservada) */
} Node;

static Node *node_new(Enlace *en, NodeType tipo, int linha) {
    Node *n = xmalloc(en, sizeof(Node));
    memset(n, 0, sizeof(Node));
    n->tipo = tipo;
    n->linha = linha;
    n->arquivo = en->arquivo_atual;
    return n;
}
static void list_add(Enlace *en, Node ***list, int *len, Node *item) {
    *list = xrealloc(en, *list, (*len + 1) * sizeof(Node *));
    (*list)[*len] = item;
    (*len)++;
}
static void names_add(Enlace *en, char ***names, int *len, char *nome) {
    *names = xrealloc(en, *names, (*len + 1) * sizeof(char *));
    (*names)[*len] = nome;
    (*len)++;
}

/* ---------------- parser ---------------- */

typedef struct { Token *t; int len; int pos; } Parser;

static Token *pk(Parser *p) { return &p->t[p->pos]; }
static int checa(Parser *p, TipoToken t) { return pk(p)->tipo == t; }
static Token *avanca(Parser *p) { Token *tok = &p->t[p->pos]; if (tok->tipo != T_EOF) p->pos++; return tok; }
static Token *espera(Enlace *en, Parser *p, TipoToken t, const char *desc) {
    if (!checa(p, t)) erro_fonte(en, "E2002", pk(p)->linha, "esperado %s", desc);
    return avanca(p);
}
static void pula_newlines(Parser *p) { while (checa(p, T_NEWLINE)) avanca(p); }

static char *ler_arquivo(Enlace *en, const char *caminho, int linha);
static FILE *abrir_arquivo(Enlace *en, const char *caminho, const char *acesso);
static int fechar_arquivo(Enlace *en);
static int eh_tag_construtora(const char *nome);

static Node *parse_expressao(Enlace *en, Parser *p);
static Node **parse_bloco(Enlace *en, Parser *p, int *out_len);
static Node **parse_corpo(Enlace *en, Parser *p, int *out_len);
static Node *parse_instrucao(Enlace *en, Parser *p);
static Node *parse_primaria(Enlace *en, Parser *p);
static Node *parse_unaria(Enlace *en, Parser *p);
static Node *parse_se_continuacao(Enlace *en, Parser *p);
static Node *parse_func_lit(Enlace *en, Parser *p);

static Tipo *tipo_new(Enlace *en, TipoBase base) {
    Tipo *t = xmalloc(en, sizeof(Tipo));
    memset(t, 0, sizeof(Tipo));
    t->base = base;
    return t;
}

/* parâmetros genéricos ('T', 'U') do 'tipo Nome<T, U>(...)' sendo parseado no momento —
   usados só enquanto os CAMPOS desse tipo são parseados (ver parse_tipo_decl), pra 'T'
   virar TB_DESCONHECIDO (compatível com qualquer coisa) em vez de um TB_NOMEADO literal
   "T" que nunca bateria com tipo real nenhum. Não se estende a métodos declarados
   separadamente com 'em Nome' — limitação conhecida, ver LINGUAGEM.md. */
/* todo nome já usado como parâmetro genérico: em método ('em Pilha') ele aparece fora da
   declaração do tipo, e não pode ser acusado de tipo inexistente */
static void generic_param_ativar(Enlace *en, const char *nome) {
    CRESCER(en->generic_params_ativos, en->n_generic_params_ativos, en->cap_generic_params_ativos);
    en->generic_params_ativos[en->n_generic_params_ativos++] = xstrdup(en, nome);
    CRESCER(en->nomes_genericos, en->n_nomes_genericos, en->cap_nomes_genericos);
    en->nomes_genericos[en->n_nomes_genericos++] = xstrdup(en, nome);
}
static int eh_generic_param_ativo(Enlace *en, const char *nome) {
    for (int i = 0; i < en->n_generic_params_ativos; i++) if (strcmp(en->generic_params_ativos[i], nome) == 0) return 1;
    return 0;
}

static int eh_alias_importado(Enlace *en, const char *nome);
static char *nome_qualificado(Enlace *en, const char *apelido, const char *nome);

static Tipo *parse_tipo(Enlace *en, Parser *p) {
    checar_aninhamento(en, pk(p)->linha);
    char *nome = xstrdup(en, espera(en, p, T_IDENT, "nome de tipo")->texto);
    if (strcmp(nome, "Função") == 0) { xfree(nome); nome = xstrdup(en, "Funcao"); }
    if (checa(p, T_PONTO) && eh_alias_importado(en, nome)) {   /* 'apelido.Tipo' */
        avanca(p);
        char *q = nome_qualificado(en, nome, espera(en, p, T_IDENT, "nome de tipo")->texto);
        xfree(nome); nome = q;
    }

    if (checa(p, T_MENOR)) {
        avanca(p);
        Tipo *p1 = parse_tipo(en, p);
        Tipo *p2 = NULL;
        if (checa(p, T_VIRGULA)) { avanca(p); p2 = parse_tipo(en, p); }
        espera(en, p, T_MAIOR, "'>' fechando tipo genérico");
        TipoBase base = strcmp(nome, "Lista") == 0 ? TB_LISTA
                       : strcmp(nome, "Opcional") == 0 ? TB_OPCIONAL
                       : strcmp(nome, "Resultado") == 0 ? TB_RESULTADO
                       : TB_NOMEADO;
        Tipo *r = tipo_new(en, base);
        r->p1 = p1; r->p2 = p2; r->nome = nome;
        return r;
    }
    if (strcmp(nome, "decimal") == 0) {
        if (checa(p, T_ABRE_P)) {
            avanca(p);
            espera(en, p, T_INT, "precisão do decimal");
            espera(en, p, T_VIRGULA, "','");
            espera(en, p, T_INT, "escala do decimal");
            espera(en, p, T_FECHA_P, "')'");
        }
        xfree(nome);
        return tipo_new(en, TB_DECIMAL);
    }
    if (strcmp(nome, "inteiro") == 0 || strcmp(nome, "inteiro32") == 0 || strcmp(nome, "inteiro64") == 0) {
        xfree(nome); return tipo_new(en, TB_INT);
    }
    if (strcmp(nome, "texto") == 0) { xfree(nome); return tipo_new(en, TB_TEXTO); }
    if (strcmp(nome, "booleano") == 0) { xfree(nome); return tipo_new(en, TB_BOOLEANO); }
    if (eh_generic_param_ativo(en, nome)) { xfree(nome); return tipo_new(en, TB_DESCONHECIDO); }
    /* tipo nomeado (struct definida pelo usuário) */
    Tipo *r = tipo_new(en, TB_NOMEADO);
    r->nome = nome;
    return r;
}

static Node *parse_padrao(Enlace *en, Parser *p) {
    int linha = pk(p)->linha;
    checar_aninhamento(en, linha);
    if (checa(p, T_INT) || checa(p, T_DEC) || checa(p, T_STR) || checa(p, T_VERDADEIRO) || checa(p, T_FALSO)) {
        Node *n = node_new(en, ND_PAT_LITERAL, linha);
        n->a = parse_primaria(en, p);
        return n;
    }
    if (checa(p, T_MENOS) && (p->t[p->pos + 1].tipo == T_INT || p->t[p->pos + 1].tipo == T_DEC)) {
        Node *n = node_new(en, ND_PAT_LITERAL, linha);
        n->a = parse_unaria(en, p);
        return n;
    }
    Token *id = espera(en, p, T_IDENT, "identificador de padrão");
    if (strcmp(id->texto, "_") == 0) return node_new(en, ND_PAT_WILDCARD, linha);
    if (checa(p, T_ABRE_P)) {
        avanca(p);
        Node *n = node_new(en, ND_PAT_CTOR, linha);
        n->str = xstrdup(en, id->texto);
        if (!checa(p, T_FECHA_P)) {
            list_add(en, &n->list, &n->list_len, parse_padrao(en, p));
            while (checa(p, T_VIRGULA)) { avanca(p); list_add(en, &n->list, &n->list_len, parse_padrao(en, p)); }
        }
        espera(en, p, T_FECHA_P, "')'");
        return n;
    }
    /* 'Nada'/'Algo'/'Ok'/'Erro' sem parênteses é o construtor, com qualquer conteúdo (bval) —
       não uma variável nova com esse nome, que casaria com tudo */
    int construtor = eh_tag_construtora(id->texto);
    Node *n = node_new(en, construtor ? ND_PAT_CTOR : ND_PAT_BIND, linha);
    n->str = xstrdup(en, id->texto);
    n->bval = construtor;
    return n;
}

static Node *parse_declaracao_topo(Enlace *en, Parser *p);
static Node *parse(Enlace *en, Tokens toks);

/* ---- 'importar "caminho.enlace" como apelido' ----
   Resolve, lexa e parseia o arquivo importado IMEDIATAMENTE (recursivo — o próprio arquivo
   importado pode ter seus próprios 'importar'), e funde as declarações de topo dele na lista
   do programa atual, renomeadas com prefixo "apelido." (funções e tipos ficam
   "apelido.nome"; métodos mantêm o nome original mas têm 'dono' prefixado, pra dispatch
   'instancia.metodo()' continuar batendo quando a instância foi construída via
   'apelido.Tipo(...)'). O caminho parte da pasta do arquivo que importa (caminho_importado).
   Já os arquivos que o programa lê e grava partem do diretório de trabalho do processo.

   Cada OCORRÊNCIA de 'importar' faz sua própria mescla independente, mesmo que o mesmo
   arquivo já tenha sido importado em outro lugar do programa — de propósito: se B e C
   importam "base.enlace" cada um com seu próprio apelido, cada um precisa da SUA PRÓPRIA
   cópia renomeada consistentemente (a de B vira "b.base.X", a de C vira "c.base.X"); tentar
   compartilhar uma única cópia entre os dois exigiria rastrear qual prefixo "canônico" cada
   símbolo recebeu na primeira vez que foi mesclado, o que so vale a pena numa resolução de
   módulo de verdade, não nessa versão simples. O preço é reimportações repetidas do mesmo
   caminho não serem deduplicadas (só reparseia de novo) e, num "diamante" de verdade (B e C
   deveriam enxergar o MESMO tipo de A), os tipos de cada cópia não são intercambiáveis — ver
   LINGUAGEM.md. Pilha de importação em andamento detecta CICLO de verdade (A importa B
   importa A), que é sempre um erro em qualquer estratégia de cache. */
static void pilha_importacao_push(Enlace *en, const char *caminho) {
    CRESCER(en->pilha_importacao, en->n_pilha_importacao, en->cap_pilha_importacao);
    en->pilha_importacao[en->n_pilha_importacao++] = xstrdup(en, caminho);
}

static int eh_separador(char c) {
#ifdef _WIN32
    if (c == '\\') return 1;
#endif
    return c == '/';
}
/* Posição, no caminho, do que vem depois da raiz ("/", "C:/", "//servidor"); 0 se for relativo. */
static size_t tamanho_raiz(const char *c) {
    size_t n = 0;
#ifdef _WIN32
    if (isalpha((unsigned char)c[0]) && c[1] == ':') n = 2;
    if (n == 0 && eh_separador(c[0]) && eh_separador(c[1])) return 2;
#endif
    return eh_separador(c[n]) ? n + 1 : n;
}
/* Tira "." e "..", no próprio texto. Sem isso, o mesmo arquivo teria vários nomes, e uma importação
   em círculo passando por "../" nunca seria reconhecida. */
static void normalizar_caminho(char *c) {
    size_t raiz = tamanho_raiz(c);
    for (size_t i = 0; i < raiz; i++) if (eh_separador(c[i])) c[i] = '/';
    char *base = c + raiz, *dst = base, *src = base;
    while (*src) {
        while (eh_separador(*src)) src++;
        char *ini = src;
        while (*src && !eh_separador(*src)) src++;
        size_t n = (size_t)(src - ini);
        if (n == 0 || (n == 1 && ini[0] == '.')) continue;
        if (n == 2 && ini[0] == '.' && ini[1] == '.') {
            char *ult = dst;
            while (ult > base && ult[-1] != '/') ult--;
            int sobe = dst > base && !(dst - ult == 2 && ult[0] == '.' && ult[1] == '.');
            if (sobe) { dst = ult > base ? ult - 1 : base; continue; }
            if (raiz) continue;   /* acima da raiz não há nada */
        }
        if (dst > base) *dst++ = '/';
        memmove(dst, ini, n);
        dst += n;
    }
    *dst = 0;
}
/* Onde está o arquivo pedido por um 'importar' escrito em 'de'. */
static char *caminho_importado(Enlace *en, const char *de, const char *caminho) {
    size_t pasta = tamanho_raiz(de);
    for (size_t i = pasta; de[i]; i++) if (eh_separador(de[i])) pasta = i + 1;
    if (tamanho_raiz(caminho)) pasta = 0;
    size_t tam = pasta + strlen(caminho) + 1;
    char *r = xmalloc(en, tam);
    snprintf(r, tam, "%.*s%s", (int)pasta, de, caminho);
    normalizar_caminho(r);
    return r;
}

static int eh_alias_importado(Enlace *en, const char *nome) {
    for (int i = en->inicio_aliases; i < en->n_aliases_importados; i++) if (strcmp(en->aliases_importados[i], nome) == 0) return 1;
    return 0;
}
static char *nome_qualificado(Enlace *en, const char *apelido, const char *nome) {
    size_t tam = strlen(apelido) + strlen(nome) + 2;
    char *r = xmalloc(en, tam);
    snprintf(r, tam, "%s.%s", apelido, nome);
    return r;
}

/* Nomes declarados no topo de um arquivo importado e o nome que cada um passa a ter no
   programa: "apelido.nome" pros públicos e "apelido::nome" pros 'privado'. '::' não existe na
   sintaxe, então quem importa não consegue escrever o nome de um privado, e privados iguais de
   módulos diferentes não colidem. */
typedef struct {
    char **de, **para; int n, cap_de, cap_para;
    int apelidos;   /* 1 = trocar 'apelido.nome' pelo nome qualificado, em vez de renomear */
} Renomeacao;

static char *nome_privado(Enlace *en, const char *apelido, const char *nome) {
    size_t tam = strlen(apelido) + strlen(nome) + 3;
    char *r = xmalloc(en, tam);
    snprintf(r, tam, "%s::%s", apelido, nome);
    return r;
}
static const char *nome_novo(const Renomeacao *r, const char *nome) {
    for (int i = 0; i < r->n; i++) if (strcmp(r->de[i], nome) == 0) return r->para[i];
    return NULL;
}
static void trocar_nome(Enlace *en, char **nome, const Renomeacao *r) {
    const char *novo = *nome ? nome_novo(r, *nome) : NULL;
    if (novo) { xfree(*nome); *nome = xstrdup(en, novo); }
}
/* troca, num Tipo e nos seus parâmetros, os nomes do arquivo importado pelos novos */
static void renomear_tipo(Enlace *en, Tipo *t, const Renomeacao *r) {
    if (!t) return;
    if (t->base == TB_NOMEADO) trocar_nome(en, &t->nome, r);
    renomear_tipo(en, t->p1, r);
    renomear_tipo(en, t->p2, r);
}

static void sombra_push(Enlace *en, char *nome) { CRESCER(en->sombras, en->n_sombras, en->cap_sombras); en->sombras[en->n_sombras++] = nome; }
static int eh_sombra(Enlace *en, const char *nome) {
    for (int i = en->n_sombras - 1; i >= 0; i--) if (strcmp(en->sombras[i], nome) == 0) return 1;
    return 0;
}
static void sombras_do_padrao(Enlace *en, Node *pat) {
    if (pat->tipo == ND_PAT_BIND) sombra_push(en, pat->str);
    for (int i = 0; i < pat->list_len; i++) sombras_do_padrao(en, pat->list[i]);
}
static void renomear_nos(Enlace *en, Node *n, const Renomeacao *r);
static void renomear_lista(Enlace *en, Node **itens, int len, const Renomeacao *r) {
    for (int i = 0; i < len; i++) renomear_nos(en, itens[i], r);
}
/* mesma troca no código, respeitando o escopo das variáveis locais */
static void renomear_nos(Enlace *en, Node *n, const Renomeacao *r) {
    if (!n) return;
    checar_aninhamento(en, n->linha);
    int marca = en->n_sombras;
    renomear_tipo(en, n->tipo1, r);
    for (int i = 0; i < n->tipos_lista_len; i++) renomear_tipo(en, n->tipos_lista[i], r);
    switch (n->tipo) {
        case ND_IDENT:
            if (!eh_tag_construtora(n->str) && !eh_sombra(en, n->str)) trocar_nome(en, &n->str, r);
            return;
        case ND_FIELD:
            /* 'apelido.nome' vira um identificador só, "apelido.nome", e segue o despacho de
               função e de tipo que já existe: o apelido não é um valor em tempo de execução.
               Uma variável local com o nome do apelido o esconde. */
            if (r->apelidos && n->a->tipo == ND_IDENT && eh_alias_importado(en, n->a->str) && !eh_sombra(en, n->a->str)) {
                char *q = nome_qualificado(en, n->a->str, n->str);
                xfree(n->str);
                n->str = q;
                n->tipo = ND_IDENT;
                n->a = NULL;
                return;
            }
            renomear_nos(en, n->a, r);
            break;
        case ND_FUNC_DECL: case ND_FUNC_LIT:
            for (int i = 0; i < n->names_len; i++) {
                if (n->defaults) renomear_nos(en, n->defaults[i], r);
                sombra_push(en, n->names[i]);
            }
            renomear_lista(en, n->list, n->list_len, r);
            break;
        case ND_VAR_DECL:
            renomear_nos(en, n->a, r);
            sombra_push(en, n->str);   /* vale até o fim do bloco que contém a declaração */
            return;
        case ND_FOREACH:
            renomear_nos(en, n->a, r);
            sombra_push(en, n->str);
            renomear_lista(en, n->list, n->list_len, r);
            break;
        case ND_TRY:
            renomear_lista(en, n->list, n->list_len, r);
            en->n_sombras = marca;
            sombra_push(en, n->str);
            renomear_lista(en, n->b->list, n->b->list_len, r);
            break;
        case ND_MATCH_CASE:
            sombras_do_padrao(en, n->a);
            renomear_nos(en, n->b, r);
            renomear_lista(en, n->list, n->list_len, r);
            break;
        case ND_IF:
            renomear_nos(en, n->a, r);
            renomear_lista(en, n->list, n->list_len, r);
            en->n_sombras = marca;
            renomear_nos(en, n->b, r);
            break;
        default:
            renomear_nos(en, n->a, r);
            renomear_nos(en, n->b, r);
            renomear_lista(en, n->list, n->list_len, r);
            break;
    }
    en->n_sombras = marca;
}

static void mesclar_importado(Enlace *en, Node *prog, const char *pedido, const char *apelido, int linha) {
    const char *de = en->pilha_importacao[en->n_pilha_importacao - 1];
    char *caminho = caminho_importado(en, de, pedido);
    for (int i = 0; i < en->n_pilha_importacao; i++)
        if (strcmp(en->pilha_importacao[i], caminho) == 0) erro_arquivo(en, "E6001", linha, "importação cíclica envolvendo '%s'", caminho);
    FILE *f = abrir_arquivo(en, caminho, "rb");
    if (!f && en->modo == EXECUTAR) erro_fatal(en, "%s, linha %d: não foi possível abrir '%s'", de, linha, caminho);
    if (!f) erro_arquivo(en, "E6002", linha, "não foi possível abrir '%s'", caminho);
    fechar_arquivo(en);
    char *fonte = ler_arquivo(en, caminho, linha);
    pilha_importacao_push(en, caminho);
    int arquivo_de_quem_importa = en->arquivo_atual;
    en->arquivo_atual = registrar_arquivo(en, caminho);
    xfree(caminho);
    conferir_utf8(en, fonte);
    Tokens toks = lexar(en, fonte, 1);
    xfree(fonte);
    int inicio_de_quem_importa = en->inicio_aliases;
    en->inicio_aliases = en->n_aliases_importados;
    Node *sub = parse(en, toks);
    while (en->n_aliases_importados > en->inicio_aliases) xfree(en->aliases_importados[--en->n_aliases_importados]);
    en->inicio_aliases = inicio_de_quem_importa;
    CRESCER(en->aliases_importados, en->n_aliases_importados, en->cap_aliases_importados);
    en->aliases_importados[en->n_aliases_importados++] = xstrdup(en, apelido);
    en->n_pilha_importacao--;

    /* métodos ficam de fora: são acessados pela instância, nunca por nome livre. Os nomes são
       cópias, porque o laço seguinte troca os originais. */
    Renomeacao r = {0};
    for (int i = 0; i < sub->list_len; i++) {
        Node *d = sub->list[i];
        if (d->tipo == ND_FUNC_DECL && d->dono) continue;
        CRESCER(r.de, r.n, r.cap_de);
        CRESCER(r.para, r.n, r.cap_para);
        r.de[r.n] = xstrdup(en, d->str);
        r.para[r.n++] = d->bval ? nome_privado(en, apelido, d->str) : nome_qualificado(en, apelido, d->str);
    }
    for (int i = 0; i < sub->list_len; i++) {
        Node *d = sub->list[i];
        renomear_nos(en, d, &r);
        if (d->tipo == ND_FUNC_DECL && d->dono) trocar_nome(en, &d->dono, &r);
        else trocar_nome(en, &d->str, &r);
        list_add(en, &prog->list, &prog->list_len, d);
    }
    en->arquivo_atual = arquivo_de_quem_importa;
    for (int i = 0; i < r.n; i++) { xfree(r.de[i]); xfree(r.para[i]); }
    xfree(r.de); xfree(r.para);
}

static void parse_importar(Enlace *en, Parser *p, Node *prog) {
    avanca(p); /* importar */
    Token *caminho_tok = espera(en, p, T_STR, "caminho do arquivo (texto)");
    espera(en, p, T_COMO, "'como'");
    Token *apelido_tok = espera(en, p, T_IDENT, "apelido do módulo");
    espera(en, p, T_NEWLINE, "quebra de linha");
    mesclar_importado(en, prog, caminho_tok->texto, apelido_tok->texto, caminho_tok->linha);
}

static Node *parse_programa(Enlace *en, Parser *p) {
    Node *prog = node_new(en, ND_PROGRAM, 1);
    pula_newlines(p);
    while (!checa(p, T_EOF)) {
        if (checa(p, T_IMPORTAR)) parse_importar(en, p, prog);
        else {
            Node *d = parse_declaracao_topo(en, p);
            if (en->n_aliases_importados > en->inicio_aliases) renomear_nos(en, d, &(Renomeacao){ .apelidos = 1 });
            list_add(en, &prog->list, &prog->list_len, d);
        }
        pula_newlines(p);
    }
    return prog;
}

/* lista de parâmetros: 'nome : tipo [= default]' repetido por vírgula, com um opcional
   '...' antes do ÚLTIMO nome marcando parâmetro variádico (coleta o resto dos argumentos
   posicionais numa Lista<tipo_declarado>). Compartilhado por 'func nome(...)' de topo e
   por lambdas 'func(...)'. */
static void parse_parametros(Enlace *en, Parser *p, Node *n) {
    if (checa(p, T_FECHA_P)) return;
    for (;;) {
        int este_variadico = 0;
        if (checa(p, T_RETICENCIAS)) { avanca(p); este_variadico = 1; }
        names_add(en, &n->names, &n->names_len, xstrdup(en, espera(en, p, T_IDENT, "nome de parâmetro")->texto));
        espera(en, p, T_DOISPONTOS, "':'");
        list_add(en, (Node ***)&n->tipos_lista, &n->tipos_lista_len, (Node *)parse_tipo(en, p));
        Node *def = NULL;
        if (checa(p, T_ATRIB)) { avanca(p); def = parse_expressao(en, p); }
        n->defaults = xrealloc(en, n->defaults, n->names_len * sizeof(Node *));
        n->defaults[n->names_len - 1] = def;
        if (este_variadico) {
            n->variadico = 1;
            if (checa(p, T_VIRGULA)) erro_fonte(en, "E2003", pk(p)->linha, "parâmetro '...' variádico precisa ser o último");
            break;
        }
        if (!checa(p, T_VIRGULA)) break;
        avanca(p);
    }
}

static Node *parse_funcao(Enlace *en, Parser *p) {
    int linha = pk(p)->linha;
    avanca(p); /* func */
    Node *n = node_new(en, ND_FUNC_DECL, linha);
    n->str = xstrdup(en, espera(en, p, T_IDENT, "nome da função")->texto);
    espera(en, p, T_ABRE_P, "'('");
    parse_parametros(en, p, n);
    espera(en, p, T_FECHA_P, "')'");
    if (checa(p, T_SETA)) { avanca(p); n->tipo1 = parse_tipo(en, p); }
    /* 'em TipoNome' marca a função como MÉTODO de TipoNome — primeiro parâmetro é a
       instância (self), chamado como 'instancia.nome(resto)' em vez de por nome livre */
    if (checa(p, T_EM)) { avanca(p); n->dono = xstrdup(en, espera(en, p, T_IDENT, "nome do escopo")->texto); }
    espera(en, p, T_DOISPONTOS, "':'");
    espera(en, p, T_NEWLINE, "quebra de linha");
    n->list = parse_bloco(en, p, &n->list_len);
    return n;
}

/* função anônima (closure) como expressão: 'func(params) [-> tipo]: expressão'. Corpo é
   SEMPRE uma expressão única com retorno implícito (sem 'retornar') — diferente de 'func'
   no nível de topo, que sempre usa bloco com 'retornar' explícito. Duas razões pra essa
   forma reduzida, e não um bloco completo: (1) é a única que funciona dentro dos
   parênteses de uma chamada — o lexador suprime NEWLINE ali (ver 'profundidade_parenteses'
   no lexador), então um corpo em bloco (que depende de NEWLINE+INDENT+DEDENT) não teria
   como ser reconhecido; (2) mesmo fora de parênteses, um corpo em bloco consumiria o
   NEWLINE/DEDENT que a instrução externa ('var x := func(...): ...') também esperava pra
   terminar a própria linha — precisaria de um mecanismo de "a expressão já consumiu meu
   terminador" que não existe hoje no parser. Pra corpos com múltiplas instruções, declare
   uma função nomeada normal e passe-a por nome (funções de topo já são valores de primeira
   classe) — só falta closure sobre variável local, que é exatamente o que esta forma reduzida
   cobre. */
static Node *parse_func_lit(Enlace *en, Parser *p) {
    int linha = pk(p)->linha;
    avanca(p); /* func */
    Node *n = node_new(en, ND_FUNC_LIT, linha);
    espera(en, p, T_ABRE_P, "'('");
    parse_parametros(en, p, n);
    espera(en, p, T_FECHA_P, "')'");
    if (checa(p, T_SETA)) { avanca(p); n->tipo1 = parse_tipo(en, p); }
    espera(en, p, T_DOISPONTOS, "':'");
    Node *corpo = parse_expressao(en, p);
    Node *ret = node_new(en, ND_RETURN, corpo->linha);
    ret->a = corpo;
    list_add(en, &n->list, &n->list_len, ret);
    return n;
}

static Node *parse_tipo_decl(Enlace *en, Parser *p) {
    int linha = pk(p)->linha;
    avanca(p); /* tipo */
    if (checa(p, T_ESCOPO)) avanca(p);
    Node *n = node_new(en, ND_TIPO_DECL, linha);
    n->str = xstrdup(en, espera(en, p, T_IDENT, "nome do tipo")->texto);
    int n_generics_deste_tipo = 0;
    if (checa(p, T_MENOR)) {
        /* parâmetros genéricos ('tipo Pilha<T>(...)'): 'T'/'U' ficam ativos enquanto os
           campos são parseados logo abaixo, então viram TB_DESCONHECIDO (compatível com
           qualquer coisa) em vez de TB_NOMEADO literal — sem checagem de substituição real
           ainda (ver LINGUAGEM.md, "genéricos definidos pelo usuário") */
        avanca(p);
        generic_param_ativar(en, espera(en, p, T_IDENT, "parâmetro genérico")->texto);
        n_generics_deste_tipo++;
        while (checa(p, T_VIRGULA)) {
            avanca(p);
            generic_param_ativar(en, espera(en, p, T_IDENT, "parâmetro genérico")->texto);
            n_generics_deste_tipo++;
        }
        espera(en, p, T_MAIOR, "'>' fechando parâmetros genéricos");
    }
    espera(en, p, T_ABRE_P, "'('");
    names_add(en, &n->names, &n->names_len, xstrdup(en, espera(en, p, T_IDENT, "campo")->texto));
    espera(en, p, T_DOISPONTOS, "':'");
    list_add(en, (Node ***)&n->tipos_lista, &n->tipos_lista_len, (Node *)parse_tipo(en, p));
    while (checa(p, T_VIRGULA)) {
        avanca(p);
        names_add(en, &n->names, &n->names_len, xstrdup(en, espera(en, p, T_IDENT, "campo")->texto));
        espera(en, p, T_DOISPONTOS, "':'");
        list_add(en, (Node ***)&n->tipos_lista, &n->tipos_lista_len, (Node *)parse_tipo(en, p));
    }
    espera(en, p, T_FECHA_P, "')'");
    espera(en, p, T_NEWLINE, "quebra de linha");
    en->n_generic_params_ativos -= n_generics_deste_tipo;
    return n;
}

static Node *parse_declaracao_topo(Enlace *en, Parser *p) {
    /* 'privado' marca a declaração como não-exportável quando o arquivo é importado (ver
       'importar', mesclar_importado) — reaproveita 'bval' (não usado em ND_FUNC_DECL/
       ND_TIPO_DECL) como flag. Continua chamável por nome não-qualificado dentro do
       próprio arquivo, só não vira 'apelido.nome' pra quem importa. */
    int privado = 0;
    if (checa(p, T_PRIVADO)) { avanca(p); privado = 1; }
    Node *n;
    if (checa(p, T_FUNC)) n = parse_funcao(en, p);
    else if (checa(p, T_TIPO)) n = parse_tipo_decl(en, p);
    else { erro_fonte(en, "E2004", pk(p)->linha, "declaração de topo inesperada"); }
    n->bval = privado;
    return n;
}

static Node **parse_corpo(Enlace *en, Parser *p, int *out_len) {
    checar_aninhamento(en, pk(p)->linha);
    if (checa(p, T_NEWLINE)) {
        avanca(p);
        return parse_bloco(en, p, out_len);
    }
    Node **corpo = xmalloc(en, sizeof(Node *));
    corpo[0] = parse_instrucao(en, p);
    *out_len = 1;
    return corpo;
}

static Node **parse_bloco(Enlace *en, Parser *p, int *out_len) {
    checar_aninhamento(en, pk(p)->linha);
    espera(en, p, T_INDENT, "aumento de indentação");
    Node **lst = NULL; int len = 0;
    while (!checa(p, T_DEDENT)) {
        list_add(en, &lst, &len, parse_instrucao(en, p));
    }
    espera(en, p, T_DEDENT, "fim de bloco");
    *out_len = len;
    return lst;
}

static Node *parse_var_decl(Enlace *en, Parser *p) {
    int linha = pk(p)->linha;
    avanca(p); /* var */
    Node *n = node_new(en, ND_VAR_DECL, linha);
    n->str = xstrdup(en, espera(en, p, T_IDENT, "nome de variável")->texto);
    if (checa(p, T_DOISPONTOS)) { avanca(p); n->tipo1 = parse_tipo(en, p); }
    if (checa(p, T_DEFINE)) avanca(p); else espera(en, p, T_ATRIB, "'=' ou ':='");
    n->a = parse_expressao(en, p);
    espera(en, p, T_NEWLINE, "quebra de linha");
    return n;
}

static Node *parse_se(Enlace *en, Parser *p) {
    int linha = pk(p)->linha;
    avanca(p); /* se */
    Node *n = node_new(en, ND_IF, linha);
    n->a = parse_expressao(en, p);
    espera(en, p, T_DOISPONTOS, "':'");
    Node **entao; int entao_len;
    entao = parse_corpo(en, p, &entao_len);
    n->list = entao; n->list_len = entao_len;
    if (checa(p, T_SENAOSE)) {
        n->b = parse_se_continuacao(en, p); /* declarado abaixo */
    } else if (checa(p, T_SENAO)) {
        avanca(p); espera(en, p, T_DOISPONTOS, "':'");
        Node *bloco = node_new(en, ND_BLOCK, linha);
        bloco->list = parse_corpo(en, p, &bloco->list_len);
        n->b = bloco;
    }
    return n;
}

/* 'tentar: bloco capturar nome: bloco' — captura exceções lançadas (por 'lancar_erro' no
   avaliador, ver seção de erros) dentro do bloco 'tentar', inclusive as lançadas várias
   chamadas de função abaixo, não só diretamente no bloco. 'nome' é ligado ao valor lançado
   (hoje sempre um 'texto' com a mensagem) dentro do bloco 'capturar'. */
static Node *parse_tentar(Enlace *en, Parser *p) {
    int linha = pk(p)->linha;
    avanca(p); /* tentar */
    Node *n = node_new(en, ND_TRY, linha);
    espera(en, p, T_DOISPONTOS, "':'");
    n->list = parse_corpo(en, p, &n->list_len);
    espera(en, p, T_CAPTURAR, "'capturar'");
    n->str = xstrdup(en, espera(en, p, T_IDENT, "nome da variável de erro")->texto);
    espera(en, p, T_DOISPONTOS, "':'");
    Node *bloco = node_new(en, ND_BLOCK, linha);
    bloco->list = parse_corpo(en, p, &bloco->list_len);
    n->b = bloco;
    return n;
}

static Node *parse_se_continuacao(Enlace *en, Parser *p) {
    int linha = pk(p)->linha;
    checar_aninhamento(en, linha);
    avanca(p); /* senaose */
    Node *n = node_new(en, ND_IF, linha);
    n->a = parse_expressao(en, p);
    espera(en, p, T_DOISPONTOS, "':'");
    n->list = parse_corpo(en, p, &n->list_len);
    if (checa(p, T_SENAOSE)) {
        n->b = parse_se_continuacao(en, p);
    } else if (checa(p, T_SENAO)) {
        avanca(p); espera(en, p, T_DOISPONTOS, "':'");
        Node *bloco = node_new(en, ND_BLOCK, linha);
        bloco->list = parse_corpo(en, p, &bloco->list_len);
        n->b = bloco;
    }
    return n;
}

static Node *parse_clausula_caso(Enlace *en, Parser *p) {
    int linha = pk(p)->linha;
    avanca(p); /* caso */
    Node *n = node_new(en, ND_MATCH_CASE, linha);
    n->a = parse_padrao(en, p);
    if (checa(p, T_SE)) { avanca(p); n->b = parse_expressao(en, p); }
    espera(en, p, T_DOISPONTOS, "':'");
    n->list = parse_corpo(en, p, &n->list_len);
    return n;
}

static Node *parse_combinar(Enlace *en, Parser *p) {
    int linha = pk(p)->linha;
    avanca(p); /* combinar */
    Node *n = node_new(en, ND_MATCH, linha);
    n->a = parse_expressao(en, p);
    espera(en, p, T_DOISPONTOS, "':'");
    espera(en, p, T_NEWLINE, "quebra de linha");
    espera(en, p, T_INDENT, "bloco de casos");
    while (checa(p, T_CASO)) list_add(en, &n->list, &n->list_len, parse_clausula_caso(en, p));
    espera(en, p, T_DEDENT, "fim do 'combinar'");
    return n;
}

static Node *parse_retornar(Enlace *en, Parser *p) {
    int linha = pk(p)->linha;
    avanca(p);
    Node *n = node_new(en, ND_RETURN, linha);
    if (!checa(p, T_NEWLINE)) n->a = parse_expressao(en, p);
    espera(en, p, T_NEWLINE, "quebra de linha");
    return n;
}

static Node *parse_enquanto(Enlace *en, Parser *p) {
    int linha = pk(p)->linha;
    avanca(p);
    Node *n = node_new(en, ND_WHILE, linha);
    n->a = parse_expressao(en, p);
    espera(en, p, T_DOISPONTOS, "':'");
    n->list = parse_corpo(en, p, &n->list_len);
    return n;
}

static Node *parse_para_cada(Enlace *en, Parser *p) {
    int linha = pk(p)->linha;
    avanca(p); /* para */
    espera(en, p, T_CADA, "'cada'");
    Node *n = node_new(en, ND_FOREACH, linha);
    n->str = xstrdup(en, espera(en, p, T_IDENT, "variável do laço")->texto);
    espera(en, p, T_EM, "'em'");
    n->a = parse_expressao(en, p);
    espera(en, p, T_DOISPONTOS, "':'");
    n->list = parse_corpo(en, p, &n->list_len);
    return n;
}

static Node *parse_instrucao(Enlace *en, Parser *p) {
    if (checa(p, T_VAR)) return parse_var_decl(en, p);
    if (checa(p, T_SE)) return parse_se(en, p);
    if (checa(p, T_COMBINAR)) return parse_combinar(en, p);
    if (checa(p, T_RETORNAR)) return parse_retornar(en, p);
    if (checa(p, T_ENQUANTO)) return parse_enquanto(en, p);
    if (checa(p, T_PARA)) return parse_para_cada(en, p);
    if (checa(p, T_TENTAR)) return parse_tentar(en, p);
    if (checa(p, T_CEDER)) {
        int linha = pk(p)->linha;
        avanca(p);
        espera(en, p, T_NEWLINE, "quebra de linha");
        return node_new(en, ND_CEDER, linha);
    }
    if (checa(p, T_RELANCAR)) {
        int linha = pk(p)->linha;
        avanca(p);
        espera(en, p, T_NEWLINE, "quebra de linha");
        return node_new(en, ND_RELANCAR, linha);
    }
    if (checa(p, T_TAREFA)) {
        int linha = pk(p)->linha;
        avanca(p);
        Node *n = node_new(en, ND_TASK, linha);
        n->a = parse_expressao(en, p);
        espera(en, p, T_NEWLINE, "quebra de linha");
        return n;
    }
    int linha = pk(p)->linha;
    Node *expr = parse_expressao(en, p);
    if (checa(p, T_ATRIB)) {
        avanca(p);
        Node *n = node_new(en, ND_ASSIGN, linha);
        n->a = expr;
        n->b = parse_expressao(en, p);
        espera(en, p, T_NEWLINE, "quebra de linha");
        return n;
    }
    espera(en, p, T_NEWLINE, "quebra de linha");
    Node *n = node_new(en, ND_EXPR_STMT, linha);
    n->a = expr;
    return n;
}

/* ---------------- expressões ---------------- */

static Node *parse_ou(Enlace *en, Parser *p);

static Node *parse_expressao(Enlace *en, Parser *p) { checar_aninhamento(en, pk(p)->linha); return parse_ou(en, p); }

static Node *parse_e(Enlace *en, Parser *p);
static Node *parse_ou(Enlace *en, Parser *p) {
    Node *esq = parse_e(en, p);
    while (checa(p, T_OU)) { int l = pk(p)->linha; avanca(p);
        Node *n = node_new(en, ND_BINARY, l); n->str = xstrdup(en, "ou"); n->a = esq; n->b = parse_e(en, p); esq = n; }
    return esq;
}
static Node *parse_igualdade(Enlace *en, Parser *p);
static Node *parse_e(Enlace *en, Parser *p) {
    Node *esq = parse_igualdade(en, p);
    while (checa(p, T_E)) { int l = pk(p)->linha; avanca(p);
        Node *n = node_new(en, ND_BINARY, l); n->str = xstrdup(en, "e"); n->a = esq; n->b = parse_igualdade(en, p); esq = n; }
    return esq;
}
static Node *parse_relacional(Enlace *en, Parser *p);
static Node *parse_igualdade(Enlace *en, Parser *p) {
    Node *esq = parse_relacional(en, p);
    while (checa(p, T_IGUAL) || checa(p, T_DIFERENTE)) {
        int l = pk(p)->linha; TipoToken op = avanca(p)->tipo;
        Node *n = node_new(en, ND_BINARY, l); n->str = xstrdup(en, op == T_IGUAL ? "==" : "!=");
        n->a = esq; n->b = parse_relacional(en, p); esq = n;
    }
    return esq;
}
static Node *parse_aditiva(Enlace *en, Parser *p);
static Node *parse_relacional(Enlace *en, Parser *p) {
    Node *esq = parse_aditiva(en, p);
    while (checa(p, T_MENOR) || checa(p, T_MAIOR) || checa(p, T_LE) || checa(p, T_GE)) {
        int l = pk(p)->linha; TipoToken op = avanca(p)->tipo;
        const char *s = op == T_MENOR ? "<" : op == T_MAIOR ? ">" : op == T_LE ? "<=" : ">=";
        Node *n = node_new(en, ND_BINARY, l); n->str = xstrdup(en, s); n->a = esq; n->b = parse_aditiva(en, p); esq = n;
    }
    return esq;
}
static Node *parse_mult(Enlace *en, Parser *p);
static Node *parse_aditiva(Enlace *en, Parser *p) {
    Node *esq = parse_mult(en, p);
    while (checa(p, T_MAIS) || checa(p, T_MENOS)) {
        int l = pk(p)->linha; TipoToken op = avanca(p)->tipo;
        Node *n = node_new(en, ND_BINARY, l); n->str = xstrdup(en, op == T_MAIS ? "+" : "-");
        n->a = esq; n->b = parse_mult(en, p); esq = n;
    }
    return esq;
}
static Node *parse_unaria(Enlace *en, Parser *p);
static Node *parse_mult(Enlace *en, Parser *p) {
    Node *esq = parse_unaria(en, p);
    while (checa(p, T_VEZES) || checa(p, T_DIV) || checa(p, T_MOD)) {
        int l = pk(p)->linha; TipoToken op = avanca(p)->tipo;
        const char *s = op == T_VEZES ? "*" : op == T_DIV ? "/" : "%";
        Node *n = node_new(en, ND_BINARY, l); n->str = xstrdup(en, s); n->a = esq; n->b = parse_unaria(en, p); esq = n;
    }
    return esq;
}
static Node *parse_postfixa(Enlace *en, Parser *p);
static Node *parse_unaria(Enlace *en, Parser *p) {
    checar_aninhamento(en, pk(p)->linha);
    /* o menor inteiro64 não cabe como "menos o maior": o número sozinho já passaria do limite */
    if (checa(p, T_MENOS) && p->t[p->pos + 1].tipo == T_INT && strcmp(p->t[p->pos + 1].texto, "9223372036854775808") == 0) {
        Node *n = node_new(en, ND_LIT_INT, avanca(p)->linha);
        avanca(p);
        n->ival = LLONG_MIN;
        return n;
    }
    if (checa(p, T_NAO) || checa(p, T_NEGACAO) || checa(p, T_MENOS)) {
        int l = pk(p)->linha; TipoToken op = avanca(p)->tipo;
        Node *n = node_new(en, ND_UNARY, l);
        n->str = xstrdup(en, op == T_MENOS ? "-" : "nao");
        n->a = parse_unaria(en, p);
        return n;
    }
    return parse_postfixa(en, p);
}

static Node *parse_texto_interpolado(Enlace *en, const char *bruto, int linha) {
    Node *n = node_new(en, ND_STR_INTERP, linha);
    size_t len = strlen(bruto);
    char *lit = xmalloc(en, len + 1); size_t lit_len = 0;   /* trecho literal, já sem escapes */
    for (size_t i = 0; ; i++) {
        if ((i >= len || bruto[i] == '{') && lit_len > 0) {
            Node *parte = node_new(en, ND_LIT_STR_PART, linha);
            parte->str = xstrndup(en, lit, lit_len);
            list_add(en, &n->list, &n->list_len, parte);
            lit_len = 0;
        }
        if (i >= len) break;
        char c = bruto[i];
        if (c == '\n') linha++;
        if (c == '\\') {
            c = bruto[++i];
            switch (c) {
                case 'n': c = '\n'; break;
                case 't': c = '\t'; break;
                case 'r': c = '\r'; break;
                case '"': case '\\': case '{': case '}': break;
                default: erro_fonte(en, "E1005", linha, "'\\%c' não é um escape conhecido (use \\\\ para uma barra invertida)", c ? c : ' ');
            }
        } else if (c == '{') {
            size_t fim = i + 1;
            for (int prof = 1; fim < len; fim++) {
                if (bruto[fim] == '{') prof++;
                else if (bruto[fim] == '}' && --prof == 0) break;
            }
            if (fim >= len) erro_fonte(en, "E1006", linha, "falta '}' no texto (use \\{ para uma chave literal)");
            char *sub = xmalloc(en, fim - i); size_t k = 0;
            for (size_t j = i + 1; j < fim; j++) {
                if (bruto[j] == '\\' && bruto[j + 1] == '"') continue;       /* aspas dentro da expressão */
                if (k == 0 && (bruto[j] == ' ' || bruto[j] == '\t')) continue; /* não é indentação */
                sub[k++] = bruto[j];
            }
            sub[k] = 0;
            Tokens toks = lexar(en, sub, linha);
            Parser sub_p = { toks.itens, toks.len, 0 };
            if (checa(&sub_p, T_EOF)) erro_fonte(en, "E1007", linha, "'{}' vazio no texto (use \\{ para uma chave literal)");
            list_add(en, &n->list, &n->list_len, parse_expressao(en, &sub_p));
            pula_newlines(&sub_p);
            if (!checa(&sub_p, T_EOF)) erro_fonte(en, "E1008", linha, "só uma expressão é aceita entre '{' e '}'");
            for (size_t j = i; j < fim; j++) if (bruto[j] == '\n') linha++;
            xfree(sub);
            i = fim;
            continue;
        }
        lit[lit_len++] = c;
    }
    xfree(lit);
    return n;
}

static Node *parse_primaria(Enlace *en, Parser *p) {
    Token *t = pk(p);
    if (checa(p, T_INT)) {
        avanca(p);
        Node *n = node_new(en, ND_LIT_INT, t->linha); errno = 0; n->ival = strtoll(t->texto, NULL, 10);
        if (errno == ERANGE) erro_fonte(en, "E1009", t->linha, "número grande demais para inteiro64: %s", t->texto);
        return n;
    }
    if (checa(p, T_DEC)) {
        avanca(p);
        Node *n = node_new(en, ND_LIT_DEC, t->linha); n->dval = strtod(t->texto, NULL);
        if (isinf(n->dval)) erro_fonte(en, "E1010", t->linha, "número grande demais: %s", t->texto);
        return n;
    }
    if (checa(p, T_STR)) { avanca(p); return parse_texto_interpolado(en, t->texto, t->linha); }
    if (checa(p, T_VERDADEIRO)) { avanca(p); Node *n = node_new(en, ND_LIT_BOOL, t->linha); n->bval = 1; return n; }
    if (checa(p, T_FALSO)) { avanca(p); Node *n = node_new(en, ND_LIT_BOOL, t->linha); n->bval = 0; return n; }
    if (checa(p, T_ABRE_P)) {
        avanca(p);
        Node *e = parse_expressao(en, p);
        espera(en, p, T_FECHA_P, "')'");
        return e;
    }
    if (checa(p, T_ABRE_C)) {
        avanca(p);
        Node *n = node_new(en, ND_LIST_LIT, t->linha);
        if (!checa(p, T_FECHA_C)) {
            list_add(en, &n->list, &n->list_len, parse_expressao(en, p));
            while (checa(p, T_VIRGULA)) { avanca(p); list_add(en, &n->list, &n->list_len, parse_expressao(en, p)); }
        }
        espera(en, p, T_FECHA_C, "']'");
        return n;
    }
    if (checa(p, T_IDENT)) {
        avanca(p);
        Node *n = node_new(en, ND_IDENT, t->linha);
        n->str = xstrdup(en, t->texto);
        return n;
    }
    if (checa(p, T_FUNC)) return parse_func_lit(en, p);
    erro_fonte(en, "E2005", t->linha, "expressão inesperada");
}

/* um argumento de chamada: 'nome: expr' (nomeado) ou 'expr' (posicional). 'n->names[i]'
   fica paralelo a 'n->list[i]' — NULL quando o argumento é posicional. */
#define MAX_ARGUMENTOS 1000   /* os argumentos ficam na pilha (alloca): têm que caber em TAREFA_FOLGA_PILHA */
static void parse_argumento_chamada(Enlace *en, Parser *p, Node *n) {
    if (n->list_len >= MAX_ARGUMENTOS) erro_fonte(en, "E2006", pk(p)->linha, "chamada com mais de %d argumentos", MAX_ARGUMENTOS);
    char *nome = NULL;
    if (checa(p, T_IDENT) && p->t[p->pos + 1].tipo == T_DOISPONTOS) {
        nome = xstrdup(en, pk(p)->texto);
        avanca(p); avanca(p); /* nome ':' */
    }
    list_add(en, &n->list, &n->list_len, parse_expressao(en, p));
    n->names = xrealloc(en, n->names, n->list_len * sizeof(char *));
    n->names[n->list_len - 1] = nome;
}

static Node *parse_postfixa(Enlace *en, Parser *p) {
    Node *expr = parse_primaria(en, p);
    for (;;) {
        if (checa(p, T_ABRE_P)) {
            int l = pk(p)->linha; avanca(p);
            Node *n = node_new(en, ND_CALL, l);
            n->a = expr;
            if (!checa(p, T_FECHA_P)) {
                parse_argumento_chamada(en, p, n);
                while (checa(p, T_VIRGULA)) { avanca(p); parse_argumento_chamada(en, p, n); }
            }
            espera(en, p, T_FECHA_P, "')'");
            expr = n;
        } else if (checa(p, T_PONTO)) {
            int l = pk(p)->linha; avanca(p);
            const char *campo = espera(en, p, T_IDENT, "nome de campo")->texto;
            Node *n = node_new(en, ND_FIELD, l);   /* 'apelido.nome' é resolvido em parse_programa */
            n->a = expr;
            n->str = xstrdup(en, campo);
            expr = n;
        } else if (checa(p, T_ABRE_C)) {
            /* índice único 'lista[i]' ou slice 'lista[ini:fim]' (qualquer um dos dois lados
               do ':' pode faltar: 'lista[:fim]', 'lista[ini:]', 'lista[:]') */
            int l = pk(p)->linha; avanca(p);
            Node *ini = NULL, *fim = NULL;
            int eh_slice = 0;
            if (!checa(p, T_DOISPONTOS)) ini = parse_expressao(en, p);
            if (checa(p, T_DOISPONTOS)) {
                eh_slice = 1;
                avanca(p);
                if (!checa(p, T_FECHA_C)) fim = parse_expressao(en, p);
            }
            espera(en, p, T_FECHA_C, "']'");
            if (eh_slice) {
                Node *n = node_new(en, ND_SLICE, l);
                n->a = expr;
                n->b = ini;
                if (fim) list_add(en, &n->list, &n->list_len, fim);
                expr = n;
            } else {
                Node *n = node_new(en, ND_INDEX, l);
                n->a = expr;
                n->b = ini;
                expr = n;
            }
        } else if (checa(p, T_INTERR)) {
            int l = pk(p)->linha; avanca(p);
            Node *n = node_new(en, ND_PROPAGATE, l);
            n->a = expr;
            expr = n;
        } else break;
    }
    return expr;
}

static Node *parse(Enlace *en, Tokens toks) {
    Parser p = { toks.itens, toks.len, 0 };
    return parse_programa(en, &p);
}

/* ============================================================
   AVALIADOR (interpretador tree-walking)
   ============================================================ */

typedef enum { V_NULO, V_INT, V_DEC, V_BOOL, V_STR, V_LIST, V_TAGGED, V_STRUCT, V_FUNC, V_BUILTIN } ValueType;

/* ---- reference counting das partes de Value que vivem no heap ----
   Strings (V_STR/tag/nome) usam um cabeçalho oculto logo antes do buffer de texto, então
   'Value.str' continua sendo um 'char *' comum no resto do arquivo (nenhum ponto de leitura
   precisa mudar). Listas (V_LIST/V_TAGGED payload/V_STRUCT campos) usam uma caixa explícita
   RcList: além do rc ela carrega 'len'/'cap' compartilhados entre todo alias da mesma lista —
   necessário pra mutação (adicionar/remover) ser visível em toda variável que aponta pra ela,
   não só numa cópia stale de comprimento. Ciclos (ex.: struct que referencia a si mesma via
   closure) não são coletados nesta versão — ver LINGUAGEM.md. */
typedef struct { int rc; } StrHdr;
#define STR_HDR(s) (((StrHdr *)(void *)(s)) - 1)

typedef struct RcList {
    int rc, len, cap;
    int visitando;              /* sendo convertida em texto agora: evita laço numa lista que contém a si mesma */
    struct Value **itens;
    struct RcList *prox_morta;  /* fila de liberação, ver enterrar() */
} RcList;

typedef struct Value {
    ValueType tipo;
    long long ival;
    double dval;
    int bval;
    char *str;                 /* V_STR: com StrHdr oculto antes do buffer. V_TAGGED (tag) e V_STRUCT
                                  (nome): emprestado da árvore, nunca retido nem liberado */
    RcList *list;               /* V_LIST itens, V_TAGGED payload, V_STRUCT valores de campo */
    char **field_names;        /* V_STRUCT — emprestado do Node do 'tipo', nunca liberado por Value */
    Node *func_decl;           /* V_FUNC */
    struct Env *closure;       /* V_FUNC */
    struct Value (*builtin)(Enlace *en, struct Value *args, int nargs);
} Value;

static char *rcstr_new(Enlace *en, const char *s) {
    size_t n = strlen(s);
    StrHdr *h = xmalloc(en, sizeof(StrHdr) + n + 1);
    h->rc = 1;
    char *str = (char *)(h + 1);
    memcpy(str, s, n + 1);
    return str;
}
static char *rcstr_retain(char *s) { if (s) STR_HDR(s)->rc++; return s; }
static void rcstr_release(char *s) { if (!s) return; StrHdr *h = STR_HDR(s); if (--h->rc <= 0) xfree(h); }

static Value v_nulo(void) { Value v = {0}; v.tipo = V_NULO; return v; }
static Value v_int(long long i) { Value v = {0}; v.tipo = V_INT; v.ival = i; return v; }
static Value v_dec(double d) { Value v = {0}; v.tipo = V_DEC; v.dval = d; return v; }
static Value v_bool(int b) { Value v = {0}; v.tipo = V_BOOL; v.bval = b; return v; }
static Value v_str(Enlace *en, const char *s) { Value v = {0}; v.tipo = V_STR; v.str = rcstr_new(en, s); return v; }

typedef struct EnvEntry { char *nome; Value valor; } EnvEntry;
typedef struct Env {
    struct Env *pai;
    EnvEntry *entradas; int len, cap;
    int rc;
    struct Env *prox_morto;     /* fila de liberação, ver enterrar() */
} Env;

/* Convenção de posse (igual a toda API refcontada C-style): funções de LEITURA (env_obter,
   acesso a campo/índice de lista, extração de payload de Opcional/Resultado) retêm antes de
   devolver — quem lê fica dono de uma referência própria. Funções de ESCRITA/ARMAZENAMENTO
   (env_definir, env_atribuir, rclist_push) CONSOMEM o valor recebido — quem chama não deve
   reter antes nem liberar depois, a posse passa pro contêiner. Isso é consistente em todo
   avaliador porque toda 'Value' que chega numa função de escrita já veio ou de uma construção
   fresca (dona única) ou de uma leitura (que já reteve sua própria cópia). */
static void value_retain(Value v);
static void value_release(Enlace *en, Value v);
static void env_retain(Env *e);
static void env_release(Enlace *en, Env *e);

static RcList *rclist_new(Enlace *en) {
    RcList *l = xmalloc(en, sizeof(RcList));
    memset(l, 0, sizeof *l);
    l->rc = 1;
    return l;
}
static RcList *rclist_retain(RcList *l) { if (l) l->rc++; return l; }
/* O que chega a zero referências entra numa fila, e só o laço de enterrar() libera. Liberar
   direto, por recursão, estourava a pilha C numa estrutura encadeada longa. */
static void enterrar(Enlace *en);
static void rclist_release(Enlace *en, RcList *l) {
    if (!l || --l->rc > 0) return;
    l->prox_morta = en->listas_mortas; en->listas_mortas = l;
    enterrar(en);
}
/* posse de 'item' é consumida */
static void rclist_push(Enlace *en, RcList *l, Value item) {
    if (l->len >= l->cap) { l->cap = l->cap ? l->cap * 2 : 4; l->itens = xrealloc(en, l->itens, l->cap * sizeof(Value *)); }
    Value *slot = xmalloc(en, sizeof(Value));
    *slot = item;
    l->itens[l->len++] = slot;
}
/* remove e devolve o item — posse transferida pra quem chamou, a lista libera só o slot interno */
static Value rclist_remove_at(RcList *l, int idx) {
    Value v = *l->itens[idx];
    xfree(l->itens[idx]);
    for (int i = idx; i < l->len - 1; i++) l->itens[i] = l->itens[i + 1];
    l->len--;
    return v;
}

static void value_retain(Value v) {
    switch (v.tipo) {
        case V_STR: rcstr_retain(v.str); break;
        case V_LIST: case V_TAGGED: case V_STRUCT: rclist_retain(v.list); break;
        case V_FUNC: env_retain(v.closure); break;
        default: break;
    }
}
static void value_release(Enlace *en, Value v) {
    switch (v.tipo) {
        case V_STR: rcstr_release(v.str); break;
        case V_LIST: case V_TAGGED: case V_STRUCT: rclist_release(en, v.list); break;
        case V_FUNC: env_release(en, v.closure); break;
        default: break;
    }
}

static Env *env_new(Enlace *en, Env *pai) {
    Env *e = xmalloc(en, sizeof(Env));
    e->pai = pai; e->entradas = NULL; e->len = 0; e->cap = 0; e->rc = 1;
    if (pai) env_retain(pai);
    return e;
}
static void env_retain(Env *e) { if (e) e->rc++; }
/* Um fecho guardado no MESMO env que ele fecha sobre (o padrão mais comum de closure —
   'var f := func(...): ...' dentro de um bloco que usa variáveis desse bloco) cria um
   ciclo de posse: env -> entrada 'f' -> closure -> o mesmo env. RC simples nunca zera
   isso sozinho. Como é de longe o caso mais comum (não um caso raro), tratamos esse elo
   específico como referência fraca: não conta pra rc do env nem na ida (aqui, cancelando
   o retain que ND_FUNC_LIT fez ao criar o fecho) nem na volta (em env_release, pulando a
   liberação dessas entradas em vez de tentar soltar uma referência que nunca foi contada).
   Ciclos indiretos (fecho A preso a B, B preso a A) continuam não coletados — ver
   LINGUAGEM.md. */
static void desfaz_autorreferencia(Enlace *en, Env *e, Value v) {
    if (v.tipo == V_FUNC && v.closure == e) env_release(en, v.closure);
}
/* solta o valor de um slot de 'e' — menos o fecho sobre o próprio 'e', que nunca foi contado */
static void soltar_slot(Enlace *en, Env *e, Value v) {
    if (!(v.tipo == V_FUNC && v.closure == e)) value_release(en, v);
}
static void env_release(Enlace *en, Env *e) {
    if (!e || --e->rc > 0) return;
    e->prox_morto = en->envs_mortos; en->envs_mortos = e;
    enterrar(en);
}
static void enterrar(Enlace *en) {
    if (en->enterrando) return;   /* chamada de dentro do laço abaixo: ele mesmo chega lá */
    en->enterrando = 1;
    while (en->listas_mortas || en->envs_mortos) {
        if (en->listas_mortas) {
            RcList *l = en->listas_mortas; en->listas_mortas = l->prox_morta;
            for (int i = 0; i < l->len; i++) { value_release(en, *l->itens[i]); xfree(l->itens[i]); }
            xfree(l->itens);
            xfree(l);
        } else {
            Env *e = en->envs_mortos; en->envs_mortos = e->prox_morto;
            for (int i = 0; i < e->len; i++) { soltar_slot(en, e, e->entradas[i].valor); xfree(e->entradas[i].nome); }
            xfree(e->entradas);
            env_release(en, e->pai);
            xfree(e);
        }
    }
    en->enterrando = 0;
}
/* 'v' é consumido (posse passa pro slot do escopo) */
static void env_definir(Enlace *en, Env *e, const char *nome, Value v) {
    desfaz_autorreferencia(en, e, v);
    for (int i = 0; i < e->len; i++)
        if (strcmp(e->entradas[i].nome, nome) == 0) { Value velho = e->entradas[i].valor; e->entradas[i].valor = v; soltar_slot(en, e, velho); return; }
    if (e->len >= e->cap) { e->cap = e->cap ? e->cap * 2 : 8; e->entradas = xrealloc(en, e->entradas, e->cap * sizeof(EnvEntry)); }
    e->entradas[e->len].nome = xstrdup(en, nome);
    e->entradas[e->len].valor = v;
    e->len++;
}
/* devolve uma referência retida — quem chama é dono da cópia */
static int env_obter(Env *e, const char *nome, Value *out) {
    for (Env *a = e; a; a = a->pai)
        for (int i = 0; i < a->len; i++)
            if (strcmp(a->entradas[i].nome, nome) == 0) { *out = a->entradas[i].valor; value_retain(*out); return 1; }
    return 0;
}
/* 'v' é consumido (posse passa pro slot do escopo) */
static int env_atribuir(Enlace *en, Env *e, const char *nome, Value v) {
    for (Env *a = e; a; a = a->pai)
        for (int i = 0; i < a->len; i++)
            if (strcmp(a->entradas[i].nome, nome) == 0) {
                desfaz_autorreferencia(en, a, v);
                Value velho = a->entradas[i].valor;
                a->entradas[i].valor = v;
                soltar_slot(en, a, velho);
                return 1;
            }
    return 0;
}

/* pilha de retorno via longjmp (implementa 'retornar' e propagação '?'), e pilha de
   tratamento de erro de 'tentar/capturar' (independente da de retorno — ver lancar_erro
   abaixo). Cada 'tarefa' cooperativa (ver TAREFAS/ESCALONADOR mais abaixo) roda na sua
   própria pilha C e por isso PRECISA da sua própria cópia dessas duas
   pilhas — se fossem globais compartilhadas, uma tarefa cedendo o processador no meio de
   uma chamada e outra tarefa começando a chamar funções reaproveitaria os MESMOS índices
   de profundidade pra chamadas totalmente diferentes, corrompendo os jmp_buf de ambas. Por
   isso viraram campos de 'Tarefa', com 'tarefa_atual' apontando pra qual está rodando agora
   (nunca mais de uma por vez — cooperativo, não paralelo de verdade). */
#define MAX_PROFUNDIDADE 512

/* Algo que um trecho em execução precisa soltar ao terminar: o escopo de um bloco ou o valor
   percorrido por 'para cada'/'combinar'. Como 'retornar', '?' e erros saem por longjmp, sem
   passar pelo fim do bloco, quem recebe o salto solta tudo que ficou acima da sua marca. */
typedef struct { Env *env; Value valor; } Vivo;

typedef struct Tarefa {
    void *ctx;                  /* fiber, topo salvo da pilha (TAREFAS_ASM) ou TarefaThread* */
    char *pilha_c;               /* stack C alocado pra essa tarefa (só em TAREFAS_ASM) */
    uintptr_t limite_pilha;      /* endereço mais baixo que a pilha C pode atingir com folga —
                                    ver checar_pilha */
    Node *chamada;                 /* expressão a avaliar (tarefa normal) ou ND_FUNC_DECL de
                                       'principal' (quando eh_principal) */
    Env *env;                      /* ambiente em que a chamada foi originada (NULL na principal) */
    int eh_principal;
    int concluida;
    struct Tarefa *anterior, *seguinte;   /* na lista de todas as tarefas da instância */
    struct Tarefa *prox;           /* fila circular de tarefas prontas pra rodar */

    jmp_buf *pilha_retorno;
    Value *valor_retorno;
    int profundidade;
    int linha_chamada;           /* linha da última chamada iniciada, para os erros que ela mesma lança */
    jmp_buf *pilha_excecao;
    Value *valor_excecao;
    int pilha_excecao_topo;
    char *capturando;            /* capturando[i]: o 'tentar' i já recebeu seu erro e está no
                                    'capturar' — não recebe outros, e valor_excecao[i] é o erro
                                    que 'relancar' repassa */
    Vivo *vivos; int n_vivos, cap_vivos;
} Tarefa;

static void agendar_tarefa(Enlace *en, Node *n, Env *env);
static void enfileirar_tarefa(Enlace *en, Tarefa *t);
static void trocar_para_escalonador(Enlace *en);

/* Erro limpo ANTES de a pilha C da tarefa estourar. Contar chamadas (MAX_PROFUNDIDADE) não
   basta: o gasto por chamada depende de quanta expressão/bloco há aninhado em cada nível.
   Chamada na entrada de avaliar/executar/chamar_funcao, por onde toda recursão do programa
   passa. Supõe pilha crescendo pra baixo (verdade em x86/ARM). */
static inline void checar_pilha(Enlace *en) {
    if (AQUI_NA_PILHA < en->tarefa_atual->limite_pilha)
        erro_fatal(en, "pilha de chamadas excedida (recursão profunda demais)");
}

/* abre um escopo dentro de 'pai', solto por soltar_vivos() */
static Env *abrir_escopo(Enlace *en, Env *pai) {
    Tarefa *t = en->tarefa_atual;
    Env *e = env_new(en, pai);
    CRESCER(t->vivos, t->n_vivos, t->cap_vivos);
    t->vivos[t->n_vivos++] = (Vivo){ .env = e };
    return e;
}
/* a posse de 'v' passa pra pilha de vivos */
static void guardar_vivo(Enlace *en, Value v) {
    Tarefa *t = en->tarefa_atual;
    CRESCER(t->vivos, t->n_vivos, t->cap_vivos);
    t->vivos[t->n_vivos++] = (Vivo){ .valor = v };
}
static void soltar_vivos(Enlace *en, int marca) {
    Tarefa *t = en->tarefa_atual;
    while (t->n_vivos > marca) {
        Vivo v = t->vivos[--t->n_vivos];
        if (v.env) env_release(en, v.env); else value_release(en, v.valor);
    }
}
/* descarta os 'tentar' acima da marca, com o erro guardado pelos que estavam em 'capturar' */
static void soltar_tratadores(Enlace *en, int marca) {
    Tarefa *t = en->tarefa_atual;
    while (t->pilha_excecao_topo > marca) {
        int i = --t->pilha_excecao_topo;
        if (t->capturando[i]) { t->capturando[i] = 0; value_release(en, t->valor_excecao[i]); }
    }
}

/* entrega 'v' (consumido) ao 'tentar' mais próximo que ainda não recebeu erro */
static _Noreturn void lancar_valor(Enlace *en, Value v) {
    Tarefa *t = en->tarefa_atual;
    for (int i = t->pilha_excecao_topo - 1; i >= 0; i--)
        if (!t->capturando[i]) {
            t->valor_excecao[i] = v;
            longjmp(t->pilha_excecao[i], 1);
        }
    erro_fatal(en, "%s", v.str);   /* ninguém captura */
}
static _Noreturn void lancar_erro(Enlace *en, const char *fmt, ...) {
    char buf[512];
    va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    lancar_valor(en, v_str(en, buf));
}

/* erro de quem foi chamado (função embutida, ou argumentos que não servem): a linha é a da chamada */
static _Noreturn void lancar_erro_na_chamada(Enlace *en, const char *fmt, ...) {
    char buf[512];
    va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    lancar_erro(en, "linha %d: %s", en->tarefa_atual->linha_chamada, buf);
}


static Value avaliar(Enlace *en, Node *n, Env *env);
static void executar(Enlace *en, Node *n, Env *env);
static void executar_bloco(Enlace *en, Node **stmts, int len, Env *env);

static Node *achar_tipo_decl(Enlace *en, const char *nome) {
    for (int i = 0; i < en->n_decls_tipos; i++)
        if (strcmp(en->decls_tipos[i]->str, nome) == 0) return en->decls_tipos[i];
    return NULL;
}
/* método de 'tipo_nome' chamado 'metodo_nome' (declarado com 'func ... em tipo_nome:') */
static Node *achar_metodo(Enlace *en, const char *tipo_nome, const char *metodo_nome) {
    for (int i = 0; i < en->n_metodos_decls; i++)
        if (strcmp(en->metodos_decls[i]->dono, tipo_nome) == 0 && strcmp(en->metodos_decls[i]->str, metodo_nome) == 0)
            return en->metodos_decls[i];
    return NULL;
}

static int eh_tag_construtora(const char *nome) {
    return strcmp(nome, "Algo") == 0 || strcmp(nome, "Nada") == 0 ||
           strcmp(nome, "Ok") == 0 || strcmp(nome, "Erro") == 0;
}

static double to_double(Value v) { return v.tipo == V_DEC ? v.dval : (double)v.ival; }
static int eh_numerico(Value v) { return v.tipo == V_INT || v.tipo == V_DEC; }

/* <0, 0 ou >0. Dois inteiros são comparados como inteiros: em double, acima de 2^53, vizinhos
   diferentes viram o mesmo número */
static int comparar_numeros(Value a, Value b) {
    if (a.tipo == V_INT && b.tipo == V_INT) return (a.ival > b.ival) - (a.ival < b.ival);
    double x = to_double(a), y = to_double(b);
    return (x > y) - (x < y);
}
static int valores_iguais(Enlace *en, Value a, Value b) {
    checar_pilha(en);
    if (eh_numerico(a) && eh_numerico(b))
        return a.tipo == V_INT && b.tipo == V_INT ? a.ival == b.ival : to_double(a) == to_double(b);
    if (a.tipo != b.tipo) return 0;
    switch (a.tipo) {
        case V_BOOL: return a.bval == b.bval;
        case V_STR: return strcmp(a.str, b.str) == 0;
        case V_NULO: return 1;
        case V_FUNC: return a.func_decl == b.func_decl && a.closure == b.closure;
        case V_BUILTIN: return a.builtin == b.builtin;
        default: break;   /* lista, tipo, ou Algo/Nada/Ok/Erro: compara o conteúdo */
    }
    if (a.tipo != V_LIST && strcmp(a.str, b.str) != 0) return 0;
    if (a.list == b.list) return 1;
    int na = a.list ? a.list->len : 0, nb = b.list ? b.list->len : 0;
    if (na != nb) return 0;
    for (int i = 0; i < na; i++) if (!valores_iguais(en, *a.list->itens[i], *b.list->itens[i])) return 0;
    return 1;
}

static void sb_append(Enlace *en, char **buf, size_t *len, size_t *cap, const char *s) {
    size_t n = strlen(s);
    if (*len + n + 1 > *cap) { *cap = (*len + n + 1) * 2; *buf = xrealloc(en, *buf, *cap); }
    memcpy(*buf + *len, s, n + 1);
    *len += n;
}
/* texto de um valor, usado por imprimir() e pela interpolação */
static void valor_para_texto_sb(Enlace *en, Value v, char **buf, size_t *len, size_t *cap) {
    char tmp[64];
    checar_pilha(en);
    switch (v.tipo) {
        case V_INT: snprintf(tmp, sizeof tmp, "%lld", v.ival); sb_append(en, buf, len, cap, tmp); return;
        case V_DEC: snprintf(tmp, sizeof tmp, "%.15g", v.dval); sb_append(en, buf, len, cap, tmp); return;
        case V_BOOL: sb_append(en, buf, len, cap, v.bval ? "verdadeiro" : "falso"); return;
        case V_STR: sb_append(en, buf, len, cap, v.str); return;
        case V_NULO: sb_append(en, buf, len, cap, "nulo"); return;
        case V_LIST: case V_TAGGED: case V_STRUCT: break;
        default: sb_append(en, buf, len, cap, "<função>"); return;
    }
    int n = v.list ? v.list->len : 0;
    if (v.tipo != V_LIST) sb_append(en, buf, len, cap, v.str);
    if (v.tipo == V_TAGGED && n == 0) return;
    const char *abre = v.tipo == V_LIST ? "[" : "(", *fecha = v.tipo == V_LIST ? "]" : ")";
    sb_append(en, buf, len, cap, abre);
    if (v.list && v.list->visitando) sb_append(en, buf, len, cap, "...");
    else if (v.list) {
        v.list->visitando = 1;
        for (int i = 0; i < n; i++) {
            if (i) sb_append(en, buf, len, cap, ", ");
            valor_para_texto_sb(en, *v.list->itens[i], buf, len, cap);
        }
        v.list->visitando = 0;
    }
    sb_append(en, buf, len, cap, fecha);
}
static char *valor_para_texto(Enlace *en, Value v) {
    char *buf = xmalloc(en, 1); buf[0] = 0;
    size_t len = 0, cap = 1;
    valor_para_texto_sb(en, v, &buf, &len, &cap);
    return buf;
}

/* Liga 'args'/'arg_nomes' (paralelos — arg_nomes[j] é o nome usado em 'f(nome: valor)', ou
   NULL se posicional) aos parâmetros de 'decl'. Argumentos posicionais preenchem os
   parâmetros fixos na ordem; nomeados preenchem por nome (em qualquer posição); o que sobra
   sem valor usa o default declarado, se houver; se 'decl->variadico', tudo que sobra além
   dos parâmetros fixos vira uma Lista no último parâmetro (mesmo que zero itens). O checador
   já confere tudo isso quando sabe qual função está sendo chamada; os erros daqui cobrem
   funções guardadas em variáveis. */
#if defined(__GNUC__) && !defined(__clang__)
__attribute__((optimize("O0")))
#endif
static Value chamar_funcao(Enlace *en, Node *decl, Env *closure, Value *args, char **arg_nomes, int nargs) {
    checar_pilha(en);
    if (en->tarefa_atual->profundidade >= MAX_PROFUNDIDADE) erro_fatal(en, "pilha de chamadas excedida (recursão profunda demais)");
    /* 'volatile': lida no ramo pós-longjmp de 'retornar'/'?' mais abaixo — mesmo motivo do
       'volatile' em ND_TRY (ver comentário lá): sem isso, um longjmp encadeado (ex.:
       'relancar' saindo de dentro de uma chamada de função) podia corromper o valor em -O2. */
    volatile int minha_prof = en->tarefa_atual->profundidade++;
    volatile int vivos_marca = en->tarefa_atual->n_vivos;
    volatile int tratadores_marca = en->tarefa_atual->pilha_excecao_topo;
    Env *local = abrir_escopo(en, closure);

    int n_fixos = decl->variadico ? decl->names_len - 1 : decl->names_len;
    int cap = n_fixos > 0 ? n_fixos : 1;
    Value *resolved = alloca(cap * sizeof(Value));
    int *preenchido = alloca(cap * sizeof(int));
    for (int i = 0; i < n_fixos; i++) preenchido[i] = 0;
    RcList *extra = decl->variadico ? rclist_new(en) : NULL;

    int linha = en->tarefa_atual->linha_chamada;
    int pos_fixo = 0;
    for (int j = 0; j < nargs; j++) {
        const char *nome = arg_nomes ? arg_nomes[j] : NULL;
        int idx = -1;
        if (nome) for (int i = 0; i < n_fixos; i++) if (strcmp(decl->names[i], nome) == 0) { idx = i; break; }
        if (nome) {
            if (idx < 0) lancar_erro_na_chamada(en, "argumento nomeado '%s' não existe nesta função", nome);
            if (preenchido[idx]) lancar_erro_na_chamada(en, "parâmetro '%s' informado duas vezes", nome);
            resolved[idx] = args[j]; preenchido[idx] = 1;
        } else if (pos_fixo < n_fixos) {
            if (preenchido[pos_fixo]) lancar_erro_na_chamada(en, "parâmetro '%s' informado duas vezes", decl->names[pos_fixo]);
            resolved[pos_fixo] = args[j]; preenchido[pos_fixo] = 1; pos_fixo++;
        } else if (decl->variadico) {
            rclist_push(en, extra, args[j]);
        } else lancar_erro_na_chamada(en, "função chamada com argumentos demais: espera %d, recebeu %d", n_fixos, nargs);
    }
    for (int i = 0; i < n_fixos; i++) {
        if (!preenchido[i]) {
            en->tarefa_atual->linha_chamada = linha;   /* o valor padrão de outro parâmetro pode ter feito chamadas */
            if (decl->defaults && decl->defaults[i]) resolved[i] = avaliar(en, decl->defaults[i], local);
            else lancar_erro_na_chamada(en, "parâmetro '%s' não informado", decl->names[i]);
        }
        env_definir(en, local, decl->names[i], resolved[i]);
    }
    if (decl->variadico) {
        Value v = {0}; v.tipo = V_LIST; v.list = extra;
        env_definir(en, local, decl->names[decl->names_len - 1], v);
    }

    Value resultado = v_nulo();
    if (setjmp(en->tarefa_atual->pilha_retorno[minha_prof]) == 0) {
        executar_bloco(en, decl->list, decl->list_len, local);
    } else {
        resultado = en->tarefa_atual->valor_retorno[minha_prof];
        soltar_tratadores(en, tratadores_marca);   /* 'retornar' de dentro de 'tentar'/'capturar' */
    }
    soltar_vivos(en, vivos_marca);
    en->tarefa_atual->profundidade = minha_prof;
    return resultado;
}

static Value chamar_valor(Enlace *en, Value alvo, Value *args, char **arg_nomes, int nargs) {
    if (alvo.tipo == V_FUNC) return chamar_funcao(en, alvo.func_decl, alvo.closure, args, arg_nomes, nargs);
    if (alvo.tipo == V_BUILTIN) return alvo.builtin(en, args, nargs);
    lancar_erro_na_chamada(en, "valor não é chamável");
}

/* casamento de padrão: retorna 1 se casou (e liga variáveis em env). 'valor' é emprestado —
   quem chama continua dono; só o caso BIND retém sua própria cópia antes de guardar no env. */
static int casa_padrao(Enlace *en, Node *pat, Value valor, Env *env) {
    if (pat->tipo == ND_PAT_WILDCARD) return 1;
    if (pat->tipo == ND_PAT_BIND) { value_retain(valor); env_definir(en, env, pat->str, valor); return 1; }
    if (pat->tipo == ND_PAT_LITERAL) {
        Value lit = avaliar(en, pat->a, env);
        int casou = lit.tipo == valor.tipo && valores_iguais(en, lit, valor);
        value_release(en, lit);
        return casou;
    }
    if (pat->tipo == ND_PAT_CTOR) {
        if (valor.tipo != V_TAGGED || strcmp(valor.str, pat->str) != 0) return 0;
        if (pat->bval) return 1;   /* sem parênteses: qualquer conteúdo */
        if (pat->list_len != (valor.list ? valor.list->len : 0)) return 0;
        for (int i = 0; i < pat->list_len; i++)
            if (!casa_padrao(en, pat->list[i], *valor.list->itens[i], env)) return 0;
        return 1;
    }
    return 0;
}

/* consome 'v' */
static int condicao(Enlace *en, Value v, int linha) {
    if (v.tipo != V_BOOL) { value_release(en, v); lancar_erro(en, "linha %d: a condição precisa ser booleana", linha); }
    return v.bval;
}
static long long indice(Enlace *en, Value v, int linha) {
    if (v.tipo != V_INT) { value_release(en, v); lancar_erro(en, "linha %d: o índice precisa ser inteiro", linha); }
    return v.ival;
}
static _Noreturn void erro_limite(Enlace *en, int linha) {
    lancar_erro(en, "linha %d: o resultado passa do limite de inteiro64", linha);
}
static Value aritmetica(Enlace *en, char op, Value a, Value b, int linha) {
    if (!eh_numerico(a) || !eh_numerico(b)) {
        value_release(en, a); value_release(en, b);
        lancar_erro(en, "linha %d: '%c' só se aplica a números", linha, op);
    }
    if (a.tipo == V_DEC || b.tipo == V_DEC) {
        double x = to_double(a), y = to_double(b);
        if ((op == '/' || op == '%') && y == 0) lancar_erro(en, "linha %d: divisão por zero", linha);
        return v_dec(op == '+' ? x + y : op == '-' ? x - y : op == '*' ? x * y : op == '/' ? x / y : fmod(x, y));
    }
    long long x = a.ival, y = b.ival, res = 0;
    int passou = 0;
    switch (op) {
        case '+': passou = __builtin_add_overflow(x, y, &res); break;
        case '-': passou = __builtin_sub_overflow(x, y, &res); break;
        case '*': passou = __builtin_mul_overflow(x, y, &res); break;
        default:
            if (y == 0) lancar_erro(en, "linha %d: divisão por zero", linha);
            if (op == '%') res = y == -1 ? 0 : x % y;
            else if (x == LLONG_MIN && y == -1) passou = 1;
            else res = x / y;
    }
    if (passou) erro_limite(en, linha);
    return v_int(res);
}

/* Os vetores de argumentos de ND_CALL usam alloca, com o tamanho exato da chamada: um vetor
   fixo aqui entraria no quadro de TODA avaliação recursiva (já foi assim: ~12 KB por nível),
   e malloc vazaria quando uma exceção pula este quadro via longjmp. */
static Value avaliar(Enlace *en, Node *n, Env *env) {
    checar_pilha(en);
    switch (n->tipo) {
        case ND_LIT_INT: return v_int(n->ival);
        case ND_LIT_DEC: return v_dec(n->dval);
        case ND_LIT_BOOL: return v_bool(n->bval);
        case ND_LIT_STR_PART: return v_str(en, n->str);
        case ND_STR_INTERP: {
            char *acc = xstrdup(en, "");
            for (int i = 0; i < n->list_len; i++) {
                Value v = avaliar(en, n->list[i], env);
                char *parte = valor_para_texto(en, v);
                value_release(en, v);
                size_t nl = strlen(acc) + strlen(parte) + 1;
                char *novo = xmalloc(en, nl);
                snprintf(novo, nl, "%s%s", acc, parte);
                xfree(acc); xfree(parte);
                acc = novo;
            }
            Value v = v_str(en, acc);
            xfree(acc);
            return v;
        }
        case ND_IDENT: {
            if (eh_tag_construtora(n->str)) { Value v = {0}; v.tipo = V_TAGGED; v.str = n->str; return v; }
            Value v;
            if (!env_obter(env, n->str, &v)) erro_fatal(en, "linha %d: variável não definida: %s", n->linha, n->str);
            return v;
        }
        case ND_BINARY: {
            const char *op = n->str;
            Value a = avaliar(en, n->a, env);
            if (strcmp(op, "e") == 0) return v_bool(condicao(en, a, n->linha) && condicao(en, avaliar(en, n->b, env), n->linha));
            if (strcmp(op, "ou") == 0) return v_bool(condicao(en, a, n->linha) || condicao(en, avaliar(en, n->b, env), n->linha));
            Value b = avaliar(en, n->b, env);
            Value r;
            if (strcmp(op, "==") == 0) r = v_bool(valores_iguais(en, a, b));
            else if (strcmp(op, "!=") == 0) r = v_bool(!valores_iguais(en, a, b));
            else if (op[0] == '<' || op[0] == '>') {
                int c;
                if (eh_numerico(a) && eh_numerico(b)) c = comparar_numeros(a, b);
                else if (a.tipo == V_STR && b.tipo == V_STR) c = strcmp(a.str, b.str);
                else {
                    value_release(en, a); value_release(en, b);
                    lancar_erro(en, "linha %d: '%s' só compara números entre si ou textos entre si", n->linha, op);
                }
                r = v_bool(op[0] == '<' ? (op[1] ? c <= 0 : c < 0) : (op[1] ? c >= 0 : c > 0));
            }
            else if (op[0] == '+' && (a.tipo == V_STR) != (b.tipo == V_STR)) {
                value_release(en, a); value_release(en, b);
                lancar_erro(en, "linha %d: '+' só junta texto com texto; para juntar outro valor, use \"{valor}\"", n->linha);
            }
            else if (op[0] == '+' && a.tipo == V_STR) {
                char *sa = valor_para_texto(en, a), *sb = valor_para_texto(en, b);
                size_t na = strlen(sa), nb = strlen(sb);
                sa = xrealloc(en, sa, na + nb + 1);
                memcpy(sa + na, sb, nb + 1);
                r = v_str(en, sa); xfree(sa); xfree(sb);
            }
            else return aritmetica(en, op[0], a, b, n->linha);
            value_release(en, a); value_release(en, b);
            return r;
        }
        case ND_UNARY: {
            Value a = avaliar(en, n->a, env);
            if (n->str[0] != '-') return v_bool(!condicao(en, a, n->linha));
            return a.tipo == V_DEC ? v_dec(-a.dval) : aritmetica(en, '-', v_int(0), a, n->linha);
        }
        case ND_LIST_LIT: {
            Value v = {0}; v.tipo = V_LIST; v.list = rclist_new(en);
            for (int i = 0; i < n->list_len; i++) rclist_push(en, v.list, avaliar(en, n->list[i], env));
            return v;
        }
        case ND_FUNC_LIT: {
            /* fecha sobre 'env' vivo (mesmo mecanismo de closure que as funções de topo já
               usavam) — precisa reter porque este Value é uma referência nova sendo criada */
            Value v = {0}; v.tipo = V_FUNC; v.func_decl = n; v.closure = env; env_retain(env);
            return v;
        }
        case ND_CALL: {
            if (n->a->tipo == ND_IDENT) {
                const char *nome = n->a->str;
                if (eh_tag_construtora(nome)) {
                    for (int i = 0; i < n->list_len; i++)
                        if (n->names && n->names[i]) erro_fatal(en, "linha %d: '%s' não aceita argumento nomeado", n->linha, nome);
                    Value v = {0}; v.tipo = V_TAGGED; v.str = n->a->str;
                    if (n->list_len) v.list = rclist_new(en);
                    for (int i = 0; i < n->list_len; i++) rclist_push(en, v.list, avaliar(en, n->list[i], env));
                    return v;
                }
                Node *tdecl = achar_tipo_decl(en, nome);
                if (tdecl) {
                    Value v = {0}; v.tipo = V_STRUCT; v.str = tdecl->str;
                    v.field_names = tdecl->names;
                    if (tdecl->names_len) v.list = rclist_new(en);
                    int cap = tdecl->names_len ? tdecl->names_len : 1;
                    Value *campos = alloca(cap * sizeof(Value));
                    int *preenchido = alloca(cap * sizeof(int));
                    for (int i = 0; i < tdecl->names_len; i++) preenchido[i] = 0;
                    int pos = 0;
                    for (int i = 0; i < n->list_len; i++) {
                        Value val = avaliar(en, n->list[i], env);
                        const char *argnome = n->names ? n->names[i] : NULL;
                        int idx;
                        if (argnome) {
                            idx = -1;
                            for (int k = 0; k < tdecl->names_len; k++) if (strcmp(tdecl->names[k], argnome) == 0) { idx = k; break; }
                            if (idx < 0) erro_fatal(en, "linha %d: '%s' não tem campo '%s'", n->linha, nome, argnome);
                        } else idx = pos++;
                        if (idx >= tdecl->names_len) erro_fatal(en, "linha %d: '%s' recebeu argumentos demais", n->linha, nome);
                        if (preenchido[idx]) erro_fatal(en, "linha %d: campo '%s' de '%s' informado duas vezes", n->linha, tdecl->names[idx], nome);
                        campos[idx] = val; preenchido[idx] = 1;
                    }
                    for (int i = 0; i < tdecl->names_len; i++) {
                        if (!preenchido[i]) erro_fatal(en, "linha %d: '%s' faltam campo(s)", n->linha, nome);
                        rclist_push(en, v.list, campos[i]);
                    }
                    return v;
                }
            }
            if (n->a->tipo == ND_FIELD) {
                /* 'receptor.nome(args)' — se 'nome' não é um campo de dado do struct, mas
                   bate com um método declarado 'em TipoDono', despacha como método (self =
                   receptor). Avalia o receptor UMA vez só aqui — não reavalia via ND_FIELD
                   normal depois, pra não duplicar efeito colateral. */
                Value alvo = avaliar(en, n->a->a, env);
                if (alvo.tipo == V_STRUCT) {
                    int n_campos = alvo.list ? alvo.list->len : 0;
                    int idx_campo = -1;
                    for (int i = 0; i < n_campos; i++) if (strcmp(alvo.field_names[i], n->a->str) == 0) { idx_campo = i; break; }
                    if (idx_campo < 0) {
                        Node *m = achar_metodo(en, alvo.str, n->a->str);
                        if (!m) { value_release(en, alvo); lancar_erro(en, "linha %d: '%s' não tem campo nem método '%s'", n->linha, alvo.str, n->a->str); }
                        int nargs = n->list_len;
                        Value *args = alloca((nargs + 1) * sizeof(Value));
                        char **arg_nomes = alloca((nargs + 1) * sizeof(char *));
                        args[0] = alvo; arg_nomes[0] = NULL;
                        for (int i = 0; i < nargs; i++) { args[i + 1] = avaliar(en, n->list[i], env); arg_nomes[i + 1] = n->names ? n->names[i] : NULL; }
                        en->tarefa_atual->linha_chamada = n->linha;
                        return chamar_funcao(en, m, en->globais, args, arg_nomes, nargs + 1);
                    }
                    /* é campo de dado normal — extrai o valor chamável sem reavaliar o receptor */
                    Value alvo_chamavel = *alvo.list->itens[idx_campo];
                    value_retain(alvo_chamavel);
                    value_release(en, alvo);
                    int nargs = n->list_len;
                    Value *args = alloca((nargs + 1) * sizeof(Value));
                    char **arg_nomes = alloca((nargs + 1) * sizeof(char *));
                    for (int i = 0; i < nargs; i++) { args[i] = avaliar(en, n->list[i], env); arg_nomes[i] = n->names ? n->names[i] : NULL; }
                    en->tarefa_atual->linha_chamada = n->linha;
                    Value r = chamar_valor(en, alvo_chamavel, args, arg_nomes, nargs);
                    if (alvo_chamavel.tipo == V_BUILTIN) for (int i = 0; i < nargs; i++) value_release(en, args[i]);
                    value_release(en, alvo_chamavel);
                    return r;
                }
                value_release(en, alvo);
                lancar_erro(en, "linha %d: campo '%s' não encontrado", n->linha, n->a->str);
            }
            Value alvo = avaliar(en, n->a, env);
            int nargs = n->list_len;
            Value *args = alloca((nargs + 1) * sizeof(Value));   /* +1: alloca(0) não é portável */
            char **arg_nomes = alloca((nargs + 1) * sizeof(char *));
            for (int i = 0; i < nargs; i++) { args[i] = avaliar(en, n->list[i], env); arg_nomes[i] = n->names ? n->names[i] : NULL; }
            en->tarefa_atual->linha_chamada = n->linha;
            Value r = chamar_valor(en, alvo, args, arg_nomes, nargs);
            /* chamadas de função definida pelo usuário consomem args via env_definir dentro de
               chamar_funcao; builtins não guardam args em lugar nenhum, então a chamada aqui é
               que precisa devolver essas referências */
            if (alvo.tipo == V_BUILTIN) for (int i = 0; i < nargs; i++) value_release(en, args[i]);
            value_release(en, alvo);
            return r;
        }
        case ND_FIELD: {
            Value alvo = avaliar(en, n->a, env);
            if (alvo.tipo == V_STRUCT) {
                int n_campos = alvo.list ? alvo.list->len : 0;
                for (int i = 0; i < n_campos; i++)
                    if (strcmp(alvo.field_names[i], n->str) == 0) {
                        Value r = *alvo.list->itens[i];
                        value_retain(r);
                        value_release(en, alvo);
                        return r;
                    }
            }
            value_release(en, alvo);
            lancar_erro(en, "linha %d: campo '%s' não encontrado", n->linha, n->str);
        }
        case ND_INDEX: {
            Value alvo = avaliar(en, n->a, env);
            Value idx = avaliar(en, n->b, env);
            int n_itens = alvo.list ? alvo.list->len : 0;
            if (idx.tipo != V_INT) value_release(en, alvo);
            indice(en, idx, n->linha);
            if (alvo.tipo == V_LIST && idx.ival >= 0 && idx.ival < n_itens) {
                Value r = *alvo.list->itens[idx.ival];
                value_retain(r);
                value_release(en, alvo);
                return r;
            }
            value_release(en, alvo);
            lancar_erro(en, "linha %d: índice fora dos limites", n->linha);
        }
        case ND_SLICE: {
            Value alvo = avaliar(en, n->a, env);
            if (alvo.tipo != V_LIST) { value_release(en, alvo); lancar_erro(en, "linha %d: slice requer lista", n->linha); }
            long long n_itens = alvo.list ? alvo.list->len : 0;
            long long ini = 0, fim = n_itens;
            if (n->b) { Value vi = avaliar(en, n->b, env); ini = indice(en, vi, n->linha); }
            if (n->list_len) { Value vf = avaliar(en, n->list[0], env); fim = indice(en, vf, n->linha); }
            if (ini < 0) ini = 0;
            if (fim > n_itens) fim = n_itens;
            if (ini > fim) ini = fim;
            Value r = {0}; r.tipo = V_LIST; r.list = rclist_new(en);
            for (long long i = ini; i < fim; i++) {
                Value item = *alvo.list->itens[i];
                value_retain(item);
                rclist_push(en, r.list, item);
            }
            value_release(en, alvo);
            return r;
        }
        case ND_PROPAGATE: {
            Value v = avaliar(en, n->a, env);
            if (v.tipo != V_TAGGED) { value_release(en, v); lancar_erro(en, "linha %d: operador '?' requer Opcional/Resultado", n->linha); }
            if (strcmp(v.str, "Ok") == 0 || strcmp(v.str, "Algo") == 0) {
                Value r = (v.list && v.list->len) ? *v.list->itens[0] : v_nulo();
                value_retain(r);
                value_release(en, v);
                return r;
            }
            /* Erro/Nada: propaga como retorno imediato da função atual — 'v' é consumido pelo mecanismo de retorno */
            if (en->tarefa_atual->profundidade == 0) { value_release(en, v); lancar_erro(en, "linha %d: '?' só pode ser usado dentro de uma função", n->linha); }
            en->tarefa_atual->valor_retorno[en->tarefa_atual->profundidade - 1] = v;
            longjmp(en->tarefa_atual->pilha_retorno[en->tarefa_atual->profundidade - 1], 1);
        }
        default:
            erro_fatal(en, "nó de expressão inesperado (tipo %d)", n->tipo);
    }
}

static void executar_bloco(Enlace *en, Node **stmts, int len, Env *env) {
    for (int i = 0; i < len; i++) executar(en, stmts[i], env);
}

static Value builtin_imprimir(Enlace *en, Value *args, int nargs) {
    char *buf = xmalloc(en, 1); buf[0] = 0;
    size_t len = 0, cap = 1;
    for (int i = 0; i < nargs; i++) {
        if (i) sb_append(en, &buf, &len, &cap, " ");
        valor_para_texto_sb(en, args[i], &buf, &len, &cap);
    }
    sb_append(en, &buf, &len, &cap, "\n");
    fwrite(buf, 1, len, en->saida);   /* de uma vez: outra instância pode usar a mesma saída */
    xfree(buf);
    return v_nulo();
}
static Value builtin_tamanho(Enlace *en, Value *args, int nargs) {
    if (nargs != 1) lancar_erro_na_chamada(en, "tamanho() espera 1 argumento");
    if (args[0].tipo == V_LIST) return v_int(args[0].list ? args[0].list->len : 0);
    if (args[0].tipo == V_STR) {
        long long n = 0;   /* caracteres, não bytes: os bytes 10xxxxxx continuam um caractere UTF-8 */
        for (const char *p = args[0].str; *p; p++) n += ((unsigned char)*p & 0xC0) != 0x80;
        return v_int(n);
    }
    lancar_erro_na_chamada(en, "tamanho() espera uma lista ou um texto");
}
static Value builtin_adicionar(Enlace *en, Value *args, int nargs) {
    if (nargs != 2 || args[0].tipo != V_LIST) lancar_erro_na_chamada(en, "adicionar() espera (lista, valor)");
    value_retain(args[1]);
    rclist_push(en, args[0].list, args[1]);
    return v_nulo();
}
static Value builtin_remover(Enlace *en, Value *args, int nargs) {
    if (nargs != 2 || args[0].tipo != V_LIST || args[1].tipo != V_INT) lancar_erro_na_chamada(en, "remover() espera (lista, indice)");
    int n = args[0].list ? args[0].list->len : 0;
    if (args[1].ival < 0 || args[1].ival >= n) lancar_erro_na_chamada(en, "remover(): índice fora dos limites");
    return rclist_remove_at(args[0].list, (int)args[1].ival);
}

/* ---- stdlib básica: texto ---- */
/* ASCII e as letras acentuadas de U+00C0 a U+00FE, que cobrem o português. Em UTF-8 elas são
   0xC3 mais um byte, e as duas caixas diferem em 0x20 (menos × e ÷, que não são letras). */
static void trocar_caixa(unsigned char *p, int maiuscula) {
    for (; *p; p++) {
        if (*p < 0x80) *p = (unsigned char)(maiuscula ? toupper(*p) : tolower(*p));
        else if (*p == 0xC3 && p[1]) {
            p++;
            if (maiuscula && *p >= 0xA0 && *p <= 0xBE && *p != 0xB7) *p -= 0x20;
            else if (!maiuscula && *p >= 0x80 && *p <= 0x9E && *p != 0x97) *p += 0x20;
        }
    }
}
static Value builtin_maiusculo(Enlace *en, Value *args, int nargs) {
    if (nargs != 1 || args[0].tipo != V_STR) lancar_erro_na_chamada(en, "maiusculo() espera 1 argumento texto");
    char *buf = xstrdup(en, args[0].str);
    trocar_caixa((unsigned char *)buf, 1);
    Value r = v_str(en, buf); xfree(buf); return r;
}
static Value builtin_minusculo(Enlace *en, Value *args, int nargs) {
    if (nargs != 1 || args[0].tipo != V_STR) lancar_erro_na_chamada(en, "minusculo() espera 1 argumento texto");
    char *buf = xstrdup(en, args[0].str);
    trocar_caixa((unsigned char *)buf, 0);
    Value r = v_str(en, buf); xfree(buf); return r;
}
static Value builtin_aparar(Enlace *en, Value *args, int nargs) {
    if (nargs != 1 || args[0].tipo != V_STR) lancar_erro_na_chamada(en, "aparar() espera 1 argumento texto");
    const char *s = args[0].str;
    while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r') s++;
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\n' || s[n - 1] == '\r')) n--;
    char *buf = xstrndup(en, s, n);
    Value r = v_str(en, buf); xfree(buf); return r;
}
static Value builtin_contem(Enlace *en, Value *args, int nargs) {
    if (nargs != 2 || args[0].tipo != V_STR || args[1].tipo != V_STR) lancar_erro_na_chamada(en, "contem() espera (texto, texto)");
    return v_bool(strstr(args[0].str, args[1].str) != NULL);
}
static Value builtin_substituir(Enlace *en, Value *args, int nargs) {
    if (nargs != 3 || args[0].tipo != V_STR || args[1].tipo != V_STR || args[2].tipo != V_STR)
        lancar_erro_na_chamada(en, "substituir() espera (texto, de, para)");
    const char *s = args[0].str, *de = args[1].str, *para = args[2].str;
    size_t de_len = strlen(de), para_len = strlen(para);
    if (de_len == 0) return v_str(en, s);
    size_t cap = strlen(s) + 1, out_len = 0;
    char *buf = xmalloc(en, cap);
    for (const char *p = s; *p; ) {
        if (strncmp(p, de, de_len) == 0) {
            if (out_len + para_len + 1 > cap) { cap = (out_len + para_len + 1) * 2; buf = xrealloc(en, buf, cap); }
            memcpy(buf + out_len, para, para_len); out_len += para_len; p += de_len;
        } else {
            if (out_len + 2 > cap) { cap *= 2; buf = xrealloc(en, buf, cap); }
            buf[out_len++] = *p++;
        }
    }
    buf[out_len] = 0;
    Value r = v_str(en, buf); xfree(buf); return r;
}
static Value builtin_dividir_texto(Enlace *en, Value *args, int nargs) {
    if (nargs != 2 || args[0].tipo != V_STR || args[1].tipo != V_STR) lancar_erro_na_chamada(en, "dividir_texto() espera (texto, separador)");
    Value r = {0}; r.tipo = V_LIST; r.list = rclist_new(en);
    const char *s = args[0].str, *sep = args[1].str;
    size_t sep_len = strlen(sep);
    if (sep_len == 0) { rclist_push(en, r.list, v_str(en, s)); return r; }
    const char *ini = s;
    for (const char *p = s; *p; ) {
        if (strncmp(p, sep, sep_len) == 0) {
            char *parte = xstrndup(en, ini, (size_t)(p - ini));
            rclist_push(en, r.list, v_str(en, parte)); xfree(parte);
            p += sep_len; ini = p;
        } else p++;
    }
    char *parte = xstrndup(en, ini, (size_t)(s + strlen(s) - ini));
    rclist_push(en, r.list, v_str(en, parte)); xfree(parte);
    return r;
}
static Value builtin_unir_texto(Enlace *en, Value *args, int nargs) {
    if (nargs != 2 || args[0].tipo != V_LIST || args[1].tipo != V_STR) lancar_erro_na_chamada(en, "unir_texto() espera (lista, separador)");
    int n = args[0].list ? args[0].list->len : 0;
    size_t cap = 1, len = 0;
    char *buf = xmalloc(en, cap); buf[0] = 0;
    for (int i = 0; i < n; i++) {
        char *texto = valor_para_texto(en, *args[0].list->itens[i]);
        size_t add = strlen(texto) + (i > 0 ? strlen(args[1].str) : 0);
        if (len + add + 1 > cap) { cap = (len + add + 1) * 2; buf = xrealloc(en, buf, cap); }
        if (i > 0) { strcpy(buf + len, args[1].str); len += strlen(args[1].str); }
        strcpy(buf + len, texto); len += strlen(texto);
        xfree(texto);
    }
    Value r = v_str(en, buf); xfree(buf); return r;
}

/* ---- stdlib básica: matemática ---- */
static Value builtin_abs(Enlace *en, Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) lancar_erro_na_chamada(en, "abs() espera 1 argumento numérico");
    if (args[0].tipo == V_DEC) return v_dec(fabs(args[0].dval));
    if (args[0].ival == LLONG_MIN) lancar_erro_na_chamada(en, "abs(): o resultado passa do limite de inteiro64");
    return v_int(args[0].ival < 0 ? -args[0].ival : args[0].ival);
}
static Value inteiro_de(Enlace *en, double d, const char *nome) {
    /* 2^63 é exato em double; o maior inteiro64, não. NaN também cai no erro. */
    if (!(d >= -9223372036854775808.0 && d < 9223372036854775808.0))
        lancar_erro_na_chamada(en, "%s(): o resultado passa do limite de inteiro64", nome);
    return v_int((long long)d);
}
static Value builtin_piso(Enlace *en, Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) lancar_erro_na_chamada(en, "piso() espera 1 argumento numérico");
    return args[0].tipo == V_INT ? args[0] : inteiro_de(en, floor(args[0].dval), "piso");
}
static Value builtin_teto(Enlace *en, Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) lancar_erro_na_chamada(en, "teto() espera 1 argumento numérico");
    return args[0].tipo == V_INT ? args[0] : inteiro_de(en, ceil(args[0].dval), "teto");
}
static Value builtin_arredondar(Enlace *en, Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) lancar_erro_na_chamada(en, "arredondar() espera 1 argumento numérico");
    return args[0].tipo == V_INT ? args[0] : inteiro_de(en, round(args[0].dval), "arredondar");
}
static Value builtin_decimal(Enlace *en, Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) lancar_erro_na_chamada(en, "decimal() espera 1 argumento numérico");
    return v_dec(to_double(args[0]));
}
static Value builtin_raiz(Enlace *en, Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) lancar_erro_na_chamada(en, "raiz() espera 1 argumento numérico");
    return v_dec(sqrt(to_double(args[0])));
}
static Value builtin_potencia(Enlace *en, Value *args, int nargs) {
    if (nargs != 2 || !eh_numerico(args[0]) || !eh_numerico(args[1])) lancar_erro_na_chamada(en, "potencia() espera 2 argumentos numéricos");
    return v_dec(pow(to_double(args[0]), to_double(args[1])));
}
static Value builtin_minimo(Enlace *en, Value *args, int nargs) {
    if (nargs != 2 || !eh_numerico(args[0]) || !eh_numerico(args[1])) lancar_erro_na_chamada(en, "minimo() espera 2 argumentos numéricos");
    return comparar_numeros(args[0], args[1]) <= 0 ? args[0] : args[1];
}
static Value builtin_maximo(Enlace *en, Value *args, int nargs) {
    if (nargs != 2 || !eh_numerico(args[0]) || !eh_numerico(args[1])) lancar_erro_na_chamada(en, "maximo() espera 2 argumentos numéricos");
    return comparar_numeros(args[0], args[1]) >= 0 ? args[0] : args[1];
}

/* ---- stdlib básica: lista (complementa adicionar/remover) ---- */
static int cmp_value_asc(const void *a, const void *b) {
    Value *va = *(Value *const *)a, *vb = *(Value *const *)b;
    return va->tipo == V_STR ? strcmp(va->str, vb->str) : comparar_numeros(*va, *vb);
}
static Value builtin_ordenar(Enlace *en, Value *args, int nargs) {
    if (nargs != 1 || args[0].tipo != V_LIST) lancar_erro_na_chamada(en, "ordenar() espera 1 argumento lista");
    int n = args[0].list ? args[0].list->len : 0, textos = 0, numeros = 0;
    for (int i = 0; i < n; i++) {
        textos += args[0].list->itens[i]->tipo == V_STR;
        numeros += eh_numerico(*args[0].list->itens[i]);
    }
    if (textos != n && numeros != n) lancar_erro_na_chamada(en, "ordenar(): a lista precisa ter só números ou só textos");
    if (n > 1) qsort(args[0].list->itens, args[0].list->len, sizeof(Value *), cmp_value_asc);
    return v_nulo();
}
static Value builtin_inverter(Enlace *en, Value *args, int nargs) {
    if (nargs != 1 || args[0].tipo != V_LIST) lancar_erro_na_chamada(en, "inverter() espera 1 argumento lista");
    if (args[0].list) {
        Value **it = args[0].list->itens; int n = args[0].list->len;
        for (int i = 0; i < n / 2; i++) { Value *tmp = it[i]; it[i] = it[n - 1 - i]; it[n - 1 - i] = tmp; }
    }
    return v_nulo();
}

/* ---- stdlib básica: arquivo, tempo, aleatório, matemática extra (Fase 7.4) ---- */
static int fechar_arquivo(Enlace *en) {
    FILE *f = en->arquivo_aberto;
    en->arquivo_aberto = NULL;
    return fclose(f);
}
/* Lê até o fim, sem perguntar o tamanho antes: canais e dispositivos não têm um. NULL se a
   leitura falhar (no Linux, abrir uma pasta funciona e só a leitura falha). */
static char *ler_tudo(Enlace *en, FILE *f, size_t *n) {
    size_t cap = 0, len = 0, lido;
    char *buf = NULL;
    do {
        if (cap - len < 4096) { cap = cap ? cap * 2 : 8192; buf = xrealloc(en, buf, cap); }
        lido = fread(buf + len, 1, cap - len - 1, f);
        len += lido;
    } while (lido > 0);
    if (ferror(f)) { xfree(buf); return NULL; }
    buf[len] = 0;
    *n = len;
    return buf;
}
/* fopen com caminho em UTF-8. No Windows o fopen lê o caminho na página de código do sistema:
   'relatório.txt' viraria 'relatÃ³rio.txt'. */
static FILE *abrir_arquivo(Enlace *en, const char *caminho, const char *acesso) {
#ifdef _WIN32
    wchar_t wmodo[8];
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, caminho, -1, NULL, 0);
    if (n <= 0 || !MultiByteToWideChar(CP_UTF8, 0, acesso, -1, wmodo, 8)) return NULL;
    wchar_t *wcaminho = xmalloc(en, (size_t)n * sizeof(wchar_t));
    MultiByteToWideChar(CP_UTF8, 0, caminho, -1, wcaminho, n);
    en->arquivo_aberto = _wfopen(wcaminho, wmodo);
    xfree(wcaminho);
#else
    en->arquivo_aberto = fopen(caminho, acesso);
#endif
    return en->arquivo_aberto;
}
static Value builtin_ler_arquivo_texto(Enlace *en, Value *args, int nargs) {
    if (nargs != 1 || args[0].tipo != V_STR) lancar_erro_na_chamada(en, "ler_arquivo_texto() espera 1 argumento texto");
    FILE *f = abrir_arquivo(en, args[0].str, "rb");
    if (!f) lancar_erro_na_chamada(en, "não foi possível abrir '%s' pra leitura", args[0].str);
    size_t n = 0;
    char *buf = ler_tudo(en, f, &n);
    fechar_arquivo(en);
    if (!buf) lancar_erro_na_chamada(en, "falha ao ler '%s'", args[0].str);
    if (memchr(buf, 0, n)) { xfree(buf); lancar_erro_na_chamada(en, "'%s' não é um arquivo de texto", args[0].str); }
    Value r = v_str(en, buf);
    xfree(buf);
    return r;
}
static Value builtin_escrever_arquivo_texto(Enlace *en, Value *args, int nargs) {
    if (nargs != 2 || args[0].tipo != V_STR || args[1].tipo != V_STR) lancar_erro_na_chamada(en, "escrever_arquivo_texto() espera (caminho, conteudo)");
    FILE *f = abrir_arquivo(en, args[0].str, "wb");
    if (!f) lancar_erro_na_chamada(en, "não foi possível abrir '%s' pra escrita", args[0].str);
    size_t n = strlen(args[1].str);
    int gravou = fwrite(args[1].str, 1, n, f) == n;
    if (fechar_arquivo(en) != 0 || !gravou) lancar_erro_na_chamada(en, "falha ao gravar '%s'", args[0].str);
    return v_nulo();
}
static Value builtin_agora_ms(Enlace *en, Value *args, int nargs) {
    (void)args;
    if (nargs != 0) lancar_erro_na_chamada(en, "agora_ms() não espera argumentos");
#ifdef _WIN32
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);   /* centenas de nanossegundos desde 1601 */
    unsigned long long t = (unsigned long long)ft.dwHighDateTime << 32 | ft.dwLowDateTime;
    return v_int((long long)(t / 10000ULL - 11644473600000ULL));
#else
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return v_int((long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
#endif
}
/* SplitMix64, de Sebastiano Vigna (domínio público): mesma qualidade em todo sistema (o rand() do Windows só dá 32768 valores). Não
   serve pra segurança. */
static uint64_t sortear(Enlace *en) {
    uint64_t z = (en->estado_aleatorio += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}
static Value builtin_aleatorio(Enlace *en, Value *args, int nargs) {
    (void)args;
    if (nargs != 0) lancar_erro_na_chamada(en, "aleatorio() não espera argumentos");
    return v_dec((double)(sortear(en) >> 11) / 9007199254740992.0);   /* 53 bits / 2^53 */
}
static Value builtin_aleatorio_inteiro(Enlace *en, Value *args, int nargs) {
    if (nargs != 2 || args[0].tipo != V_INT || args[1].tipo != V_INT) lancar_erro_na_chamada(en, "aleatorio_inteiro() espera (min, max)");
    long long minv = args[0].ival, maxv = args[1].ival;
    if (maxv < minv) lancar_erro_na_chamada(en, "aleatorio_inteiro(): max menor que min");
    uint64_t faixa = (uint64_t)maxv - (uint64_t)minv + 1;   /* 0 = todos os 2^64 valores */
    uint64_t x = sortear(en);
    if (faixa) {
        uint64_t sobra = (0 - faixa) % faixa;   /* descarta o começo que favoreceria alguns valores */
        while (x < sobra) x = sortear(en);
        x %= faixa;
    }
    return v_int((long long)((uint64_t)minv + x));
}
static Value builtin_seno(Enlace *en, Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) lancar_erro_na_chamada(en, "seno() espera 1 argumento numérico");
    return v_dec(sin(to_double(args[0])));
}
static Value builtin_cosseno(Enlace *en, Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) lancar_erro_na_chamada(en, "cosseno() espera 1 argumento numérico");
    return v_dec(cos(to_double(args[0])));
}
static Value builtin_log(Enlace *en, Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) lancar_erro_na_chamada(en, "log() espera 1 argumento numérico");
    return v_dec(log(to_double(args[0])));
}
static Value builtin_log10(Enlace *en, Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) lancar_erro_na_chamada(en, "log10() espera 1 argumento numérico");
    return v_dec(log10(to_double(args[0])));
}

/* ---- tabela central de builtins: um único ponto de registro, usado tanto
   pelo checador de tipos (checar_call) quanto pelo runtime (main). Adicionar
   um builtin novo é só acrescentar uma linha aqui — nada mais precisa mudar. ---- */
static Tipo *bc_desconhecido(Enlace *en, Tipo **a, int n) { (void)a; (void)n; return tipo_new(en, TB_DESCONHECIDO); }
static Tipo *bc_int(Enlace *en, Tipo **a, int n) { (void)a; (void)n; return tipo_new(en, TB_INT); }
static Tipo *bc_decimal(Enlace *en, Tipo **a, int n) { (void)a; (void)n; return tipo_new(en, TB_DECIMAL); }
static Tipo *bc_texto(Enlace *en, Tipo **a, int n) { (void)a; (void)n; return tipo_new(en, TB_TEXTO); }
static Tipo *bc_booleano(Enlace *en, Tipo **a, int n) { (void)a; (void)n; return tipo_new(en, TB_BOOLEANO); }
static Tipo *bc_lista_texto(Enlace *en, Tipo **a, int n) { (void)a; (void)n; Tipo *r = tipo_new(en, TB_LISTA); r->p1 = tipo_new(en, TB_TEXTO); return r; }
static Tipo *bc_remover(Enlace *en, Tipo **a, int n) { return (n > 0 && a[0] && a[0]->base == TB_LISTA) ? a[0]->p1 : tipo_new(en, TB_DESCONHECIDO); }
static Tipo *bc_mesmo_arg0(Enlace *en, Tipo **a, int n) { return (n > 0 && a[0]) ? a[0] : tipo_new(en, TB_DESCONHECIDO); }

typedef struct {
    const char *nome;
    const char *params;   /* uma letra por argumento, conferida antes da execução: i inteiro,
                             n número, t texto, l lista, m lista ou texto, q qualquer.
                             "*" = quantos vierem, de qualquer tipo */
    Tipo *(*checar)(Enlace *en, Tipo **args, int nargs);
    Value (*fn)(Enlace *en, Value *args, int nargs);
} BuiltinDef;

static const BuiltinDef BUILTINS[] = {
    {"imprimir", "*", bc_desconhecido, builtin_imprimir},
    {"tamanho", "m", bc_int, builtin_tamanho},
    {"adicionar", "lq", bc_desconhecido, builtin_adicionar},
    {"remover", "li", bc_remover, builtin_remover},
    {"maiusculo", "t", bc_texto, builtin_maiusculo},
    {"minusculo", "t", bc_texto, builtin_minusculo},
    {"aparar", "t", bc_texto, builtin_aparar},
    {"contem", "tt", bc_booleano, builtin_contem},
    {"substituir", "ttt", bc_texto, builtin_substituir},
    {"dividir_texto", "tt", bc_lista_texto, builtin_dividir_texto},
    {"unir_texto", "lt", bc_texto, builtin_unir_texto},
    {"abs", "n", bc_mesmo_arg0, builtin_abs},
    {"piso", "n", bc_int, builtin_piso},
    {"teto", "n", bc_int, builtin_teto},
    {"arredondar", "n", bc_int, builtin_arredondar},
    {"decimal", "n", bc_decimal, builtin_decimal},
    {"raiz", "n", bc_decimal, builtin_raiz},
    {"potencia", "nn", bc_decimal, builtin_potencia},
    {"minimo", "nn", bc_mesmo_arg0, builtin_minimo},
    {"maximo", "nn", bc_mesmo_arg0, builtin_maximo},
    {"ordenar", "l", bc_desconhecido, builtin_ordenar},
    {"inverter", "l", bc_desconhecido, builtin_inverter},
    {"ler_arquivo_texto", "t", bc_texto, builtin_ler_arquivo_texto},
    {"escrever_arquivo_texto", "tt", bc_desconhecido, builtin_escrever_arquivo_texto},
    {"agora_ms", "", bc_int, builtin_agora_ms},
    {"aleatorio", "", bc_decimal, builtin_aleatorio},
    {"aleatorio_inteiro", "ii", bc_int, builtin_aleatorio_inteiro},
    {"seno", "n", bc_decimal, builtin_seno},
    {"cosseno", "n", bc_decimal, builtin_cosseno},
    {"log", "n", bc_decimal, builtin_log},
    {"log10", "n", bc_decimal, builtin_log10},
    {NULL, NULL, NULL, NULL}
};
static const BuiltinDef *achar_builtin(const char *nome) {
    for (const BuiltinDef *b = BUILTINS; b->nome; b++) if (strcmp(b->nome, nome) == 0) return b;
    return NULL;
}

/* Escopos de bloco são abertos e soltos aqui mesmo, logo após o uso, então um laço longo não
   acumula um Env por iteração. Quando o bloco é abandonado por longjmp, quem recebe o salto
   os solta (ver Vivo). */
#if defined(__GNUC__) && !defined(__clang__)
__attribute__((optimize("O0")))
#endif
static void executar(Enlace *en, Node *n, Env *env) {
    checar_pilha(en);
    switch (n->tipo) {
        case ND_VAR_DECL: env_definir(en, env, n->str, avaliar(en, n->a, env)); return;
        case ND_ASSIGN: {
            Value v = avaliar(en, n->b, env);
            if (n->a->tipo == ND_IDENT) {
                if (!env_atribuir(en, env, n->a->str, v)) erro_fatal(en, "linha %d: variável não definida: %s", n->linha, n->a->str);
            } else if (n->a->tipo == ND_FIELD) {
                Value alvo = avaliar(en, n->a->a, env);
                int n_campos = alvo.list ? alvo.list->len : 0;
                int achou = 0;
                for (int i = 0; i < n_campos; i++)
                    if (strcmp(alvo.field_names[i], n->a->str) == 0) {
                        Value velho = *alvo.list->itens[i];
                        *alvo.list->itens[i] = v;
                        value_release(en, velho);
                        achou = 1;
                        break;
                    }
                value_release(en, alvo);
                if (!achou) { value_release(en, v); lancar_erro(en, "linha %d: campo '%s' não encontrado", n->linha, n->a->str); }
            } else if (n->a->tipo == ND_INDEX) {
                Value alvo = avaliar(en, n->a->a, env);
                Value idx = avaliar(en, n->a->b, env);
                int n_itens = alvo.list ? alvo.list->len : 0;
                if (idx.tipo != V_INT) { value_release(en, alvo); value_release(en, v); }
                indice(en, idx, n->linha);
                if (alvo.tipo != V_LIST || idx.ival < 0 || idx.ival >= n_itens) {
                    value_release(en, alvo); value_release(en, v);
                    lancar_erro(en, "linha %d: índice fora dos limites", n->linha);
                }
                Value velho = *alvo.list->itens[idx.ival];
                *alvo.list->itens[idx.ival] = v;
                value_release(en, velho);
                value_release(en, alvo);
            } else { value_release(en, v); erro_fatal(en, "linha %d: alvo de atribuição inválido", n->linha); }
            return;
        }
        case ND_IF: {
            int marca = en->tarefa_atual->n_vivos;
            if (condicao(en, avaliar(en, n->a, env), n->linha)) executar_bloco(en, n->list, n->list_len, abrir_escopo(en, env));
            else if (n->b && n->b->tipo == ND_IF) executar(en, n->b, env);
            else if (n->b) executar_bloco(en, n->b->list, n->b->list_len, abrir_escopo(en, env));
            soltar_vivos(en, marca);
            return;
        }
        case ND_MATCH: {
            int marca = en->tarefa_atual->n_vivos;
            Value alvo = avaliar(en, n->a, env);
            guardar_vivo(en, alvo);
            for (int i = 0; i < n->list_len; i++) {
                Node *clausula = n->list[i];
                Env *local = abrir_escopo(en, env);
                if (casa_padrao(en, clausula->a, alvo, local) &&
                    (!clausula->b || condicao(en, avaliar(en, clausula->b, local), clausula->linha))) {
                    executar_bloco(en, clausula->list, clausula->list_len, local);
                    soltar_vivos(en, marca);
                    return;
                }
                soltar_vivos(en, marca + 1);
            }
            soltar_vivos(en, marca);
            lancar_erro(en, "linha %d: 'combinar' não exaustivo", n->linha);
        }
        case ND_RETURN: {
            en->tarefa_atual->valor_retorno[en->tarefa_atual->profundidade - 1] = n->a ? avaliar(en, n->a, env) : v_nulo();
            longjmp(en->tarefa_atual->pilha_retorno[en->tarefa_atual->profundidade - 1], 1);
        }
        case ND_WHILE:
            while (condicao(en, avaliar(en, n->a, env), n->linha)) {
                int marca = en->tarefa_atual->n_vivos;
                executar_bloco(en, n->list, n->list_len, abrir_escopo(en, env));
                soltar_vivos(en, marca);
            }
            return;
        case ND_FOREACH: {
            int marca = en->tarefa_atual->n_vivos;
            Value it = avaliar(en, n->a, env);
            if (it.tipo != V_LIST) { value_release(en, it); lancar_erro(en, "linha %d: 'para cada' requer uma lista", n->linha); }
            guardar_vivo(en, it);
            /* itens acrescentados durante o laço ficam de fora; removidos encurtam o laço */
            int n_itens = it.list ? it.list->len : 0;
            for (int i = 0; i < n_itens && i < it.list->len; i++) {
                Env *local = abrir_escopo(en, env);
                Value item = *it.list->itens[i]; value_retain(item);
                env_definir(en, local, n->str, item);
                executar_bloco(en, n->list, n->list_len, local);
                soltar_vivos(en, marca + 1);
            }
            soltar_vivos(en, marca);
            return;
        }
        case ND_TRY: {
            Tarefa *const volatile t = en->tarefa_atual;
            if (t->pilha_excecao_topo >= MAX_PROFUNDIDADE) erro_fatal(en, "pilha de tratamento de erro excedida");
            /* 'volatile': lidas depois do longjmp, quando o padrão C só garante o valor de
               variáveis automáticas voláteis */
            volatile int minha_exc = t->pilha_excecao_topo++;
            volatile int prof_salva = t->profundidade;
            volatile int marca = t->n_vivos;
            Node *const volatile n_v = n;
            Env *const volatile env_v = env;
            t->capturando[minha_exc] = 0;
            if (setjmp(t->pilha_excecao[minha_exc]) == 0) {
                executar_bloco(en, n_v->list, n_v->list_len, abrir_escopo(en, env_v));
            } else {
                /* o salto pode ter abandonado chamadas, blocos e outros 'tentar' */
                soltar_tratadores(en, minha_exc + 1);
                soltar_vivos(en, marca);
                t->profundidade = prof_salva;
                /* este 'tentar' continua na pilha durante o 'capturar', marcado: assim um
                   'tentar' aninhado ali usa a posição seguinte, em vez de sobrescrever esta */
                t->capturando[minha_exc] = 1;
                Env *local = abrir_escopo(en, env_v);
                value_retain(t->valor_excecao[minha_exc]);
                env_definir(en, local, n_v->str, t->valor_excecao[minha_exc]);
                executar_bloco(en, n_v->b->list, n_v->b->list_len, local);
            }
            soltar_vivos(en, marca);
            soltar_tratadores(en, minha_exc);
            return;
        }
        case ND_TASK: agendar_tarefa(en, n, env); return;   /* enfileira, não roda na hora — ver escalonador */
        case ND_CEDER: trocar_para_escalonador(en); return;
        case ND_RELANCAR: {
            Tarefa *t = en->tarefa_atual;
            for (int i = t->pilha_excecao_topo - 1; i >= 0; i--)
                if (t->capturando[i]) { value_retain(t->valor_excecao[i]); lancar_valor(en, t->valor_excecao[i]); }
            erro_fatal(en, "linha %d: 'relancar' só pode ser usado dentro de um bloco 'capturar'", n->linha);
        }
        case ND_EXPR_STMT: { Value v = avaliar(en, n->a, env); value_release(en, v); return; }
        default: erro_fatal(en, "linha %d: instrução inesperada (tipo %d)", n->linha, n->tipo);
    }
}

/* arquivo de código-fonte; 'linha' é a do 'importar' que o pediu, ou 0 no arquivo principal */
static char *ler_arquivo(Enlace *en, const char *caminho, int linha) {
    FILE *f = abrir_arquivo(en, caminho, "rb");
    if (!f) erro_arquivo(en, "E6002", linha, "não foi possível abrir '%s'", caminho);
    size_t n = 0;
    char *buf = ler_tudo(en, f, &n);
    fechar_arquivo(en);
    if (!buf) erro_arquivo(en, "E6003", linha, "falha ao ler '%s'", caminho);
    if (memchr(buf, 0, n)) erro_arquivo(en, "E6004", linha, "'%s' não é um arquivo de texto", caminho);
    /* marca invisível (BOM) que alguns editores do Windows põem no começo de arquivos UTF-8 */
    if (n >= 3 && memcmp(buf, "\xEF\xBB\xBF", 3) == 0) memmove(buf, buf + 3, n - 2);
    /* CRLF -> LF: arquivo salvo por editor do Windows vale igual. Só código-fonte passa por
       aqui — ler_arquivo_texto() devolve o conteúdo intacto. */
    char *dst = buf;
    for (const char *src = buf; *src; src++)
        if (!(src[0] == '\r' && src[1] == '\n')) *dst++ = *src;
    *dst = 0;
    return buf;
}

/* ============================================================
   CHECADOR DE TIPOS ESTÁTICO
   Roda inteiramente ANTES de qualquer instrução ser executada — pega
   variáveis/funções não definidas, contagem errada de argumentos,
   'combinar' não exaustivo, uso de '?' fora de Opcional/Resultado,
   e mistura de decimal+inteiro sem conversão explícita. Não faz
   verificação de ownership (isso fica pra próxima iteração).
   ============================================================ */

typedef struct EscopoTipo { struct EscopoTipo *pai; char **nomes; Tipo **tipos; int len, cap_nomes, cap_tipos; } EscopoTipo;

static EscopoTipo *esc_new(Enlace *en, EscopoTipo *pai) {
    EscopoTipo *e = xmalloc(en, sizeof(EscopoTipo));
    memset(e, 0, sizeof *e);
    e->pai = pai;
    return e;
}
static void esc_definir(Enlace *en, EscopoTipo *e, const char *nome, Tipo *t) {
    /* tipo NULL (ex.: item de uma lista criada com '[]') é "não sei", mas esc_buscar usa NULL
       pra "não existe" — sem isso, a variável era acusada de não definida */
    if (!t) t = tipo_new(en, TB_DESCONHECIDO);
    for (int i = 0; i < e->len; i++) if (strcmp(e->nomes[i], nome) == 0) { e->tipos[i] = t; return; }
    CRESCER(e->nomes, e->len, e->cap_nomes);
    CRESCER(e->tipos, e->len, e->cap_tipos);
    e->nomes[e->len] = xstrdup(en, nome);
    e->tipos[e->len++] = t;
}
static Tipo *esc_buscar(EscopoTipo *e, const char *nome) {
    for (EscopoTipo *a = e; a; a = a->pai)
        for (int i = 0; i < a->len; i++)
            if (strcmp(a->nomes[i], nome) == 0) return a->tipos[i];
    return NULL;
}

static Node *achar_funcao_decl(Enlace *en, const char *nome) {
    for (int i = 0; i < en->n_funcoes_decls; i++) if (strcmp(en->funcoes_decls[i]->str, nome) == 0) return en->funcoes_decls[i];
    return NULL;
}

static void erro_tipo(Enlace *en, const char *codigo, int linha, const char *fmt, ...) {
    char corpo[512];
    va_list ap;
    va_start(ap, fmt); vsnprintf(corpo, sizeof corpo, fmt, ap); va_end(ap);
    diagnosticar(en, codigo, linha, corpo);
}

/* Próxima letra de um nome sem o acento: 'ç' vale 'c'. Cobre as letras latinas de U+00C0 a
   U+00FF e o acento escrito como caractere à parte (U+0300 a U+036F). */
static int proxima_sem_acento(const unsigned char **p) {
    static const char BASES[] = "AAAAAA?CEEEEIIII?NOOOOO??UUUUY??aaaaaa?ceeeeiiii?nooooo??uuuuy?y";
    while ((**p == 0xCC && (*p)[1]) || (**p == 0xCD && (*p)[1] && (*p)[1] <= 0xAF)) *p += 2;
    if (**p == 0xC3 && (*p)[1] >= 0x80 && (*p)[1] <= 0xBF && BASES[(*p)[1] - 0x80] != '?') {
        *p += 2;
        return BASES[(*p)[-1] - 0x80];
    }
    return **p ? *(*p)++ : 0;
}
/* 1 se os nomes são diferentes, mas só no acento ('preço' e 'preco') */
static int so_muda_acento(const char *a, const char *b) {
    if (strcmp(a, b) == 0) return 0;
    const unsigned char *x = (const unsigned char *)a, *y = (const unsigned char *)b;
    int c;
    do {
        c = proxima_sem_acento(&x);
        if (c != proxima_sem_acento(&y)) return 0;
    } while (c);
    return 1;
}
/* final da mensagem de nome não encontrado; vale até a próxima chamada */
static const char *voce_quis_dizer(Enlace *en, const char *certo) {
    if (!certo) return "";
    snprintf(en->texto_sugestao, sizeof en->texto_sugestao, ". Você quis dizer '%s'?", certo);
    return en->texto_sugestao;
}
static const char *parecido_em(char **nomes, int n, const char *nome) {
    for (int i = 0; i < n; i++) if (so_muda_acento(nomes[i], nome)) return nomes[i];
    return NULL;
}
static const char *parecido_decl(Node **decls, int n, const char *nome) {
    for (int i = 0; i < n; i++) if (so_muda_acento(decls[i]->str, nome)) return decls[i]->str;
    return NULL;
}
static const char *parecido_no_escopo(EscopoTipo *e, const char *nome) {
    for (; e; e = e->pai) {
        const char *achado = parecido_em(e->nomes, e->len, nome);
        if (achado) return achado;
    }
    return NULL;
}
/* variável, função ou função embutida visível em 'esc' */
static const char *parecido_visivel(Enlace *en, EscopoTipo *esc, const char *nome) {
    const char *achado = parecido_no_escopo(esc, nome);
    if (!achado) achado = parecido_decl(en->funcoes_decls, en->n_funcoes_decls, nome);
    for (const BuiltinDef *b = BUILTINS; !achado && b->nome; b++) if (so_muda_acento(b->nome, nome)) achado = b->nome;
    return achado;
}
/* 'tipo' com esse nome declarado no arquivo em conferência; os de um módulo têm prefixo no nome */
static int tipo_do_arquivo(Enlace *en, const char *nome) {
    for (int i = 0; i < en->n_decls_tipos; i++) {
        const char *t = en->decls_tipos[i]->str, *fim = strrchr(t, '.'), *privado = strrchr(t, ':');
        if (privado > fim) fim = privado;
        if (en->decls_tipos[i]->arquivo == en->arquivo_atual && strcmp(fim ? fim + 1 : t, nome) == 0) return 1;
    }
    return 0;
}
/* define uma variável escrita pelo usuário; recusa a que só difere no acento de outra visível e a
   que tem o nome de um 'tipo', porque 'Nome(...)' ficaria ambíguo */
static void declarar_variavel(Enlace *en, EscopoTipo *esc, const char *nome, Tipo *t, int linha) {
    const char *outro = esc_buscar(esc, nome) ? NULL : parecido_no_escopo(esc, nome);
    if (tipo_do_arquivo(en, nome)) erro_tipo(en, "E3017", linha, "'%s' é o nome de um tipo; escolha outro nome para a variável", nome);
    if (eh_tag_construtora(nome)) erro_tipo(en, "E3018", linha, "'%s' é um construtor da linguagem; escolha outro nome para a variável", nome);
    if (outro) erro_tipo(en, "E3001", linha, "já existe '%s'; '%s' só muda o acento", outro, nome);
    esc_definir(en, esc, nome, t);
}

static int tipo_eh_numerico(Tipo *t) { return t && (t->base == TB_INT || t->base == TB_DECIMAL); }

/* compatibilidade "frouxa": DESCONHECIDO casa com qualquer coisa (não bloqueia
   quando a inferência não sabe o tipo exato — evita falsos positivos) */
static int tipos_compativeis(Tipo *esperado, Tipo *real) {
    if (!esperado || !real) return 1;
    if (esperado->base == TB_DESCONHECIDO || real->base == TB_DESCONHECIDO) return 1;
    if (esperado->base != real->base) return 0;
    if (esperado->base == TB_NOMEADO) return strcmp(esperado->nome, real->nome) == 0;
    if (esperado->base == TB_LISTA || esperado->base == TB_OPCIONAL)
        return tipos_compativeis(esperado->p1, real->p1);
    if (esperado->base == TB_RESULTADO)
        return tipos_compativeis(esperado->p1, real->p1) && tipos_compativeis(esperado->p2, real->p2);
    return 1;
}

/* acrescenta a 'out' o tipo como se escreve no código; o que não se sabe, ou está fundo demais, vira "..." */
static void escrever_tipo(char *out, Tipo *t, int nivel) {
    const char *nome = "...";
    Tipo *p1 = NULL, *p2 = NULL;
    if (t && nivel < 5) switch (t->base) {
        case TB_INT: nome = "inteiro"; break;
        case TB_DECIMAL: nome = "decimal"; break;
        case TB_TEXTO: nome = "texto"; break;
        case TB_BOOLEANO: nome = "booleano"; break;
        case TB_LISTA: nome = "Lista"; p1 = t->p1; break;
        case TB_OPCIONAL: nome = "Opcional"; p1 = t->p1; break;
        case TB_RESULTADO: nome = "Resultado"; p1 = t->p1; p2 = t->p2; break;
        case TB_NOMEADO: nome = t->nome; break;
        default: break;
    }
    int composto = nome[0] != '.' && (t->base == TB_LISTA || t->base == TB_OPCIONAL || t->base == TB_RESULTADO);
    size_t len = strlen(out);
    snprintf(out + len, TAM_NOME_TIPO - len, "%s%s", nome, composto ? "<" : "");
    if (!composto) return;
    escrever_tipo(out, p1, nivel + 1);
    if (t->base == TB_RESULTADO) {
        len = strlen(out); snprintf(out + len, TAM_NOME_TIPO - len, ", ");
        escrever_tipo(out, p2, nivel + 1);
    }
    len = strlen(out); snprintf(out + len, TAM_NOME_TIPO - len, ">");
}
/* o texto vale até a quarta chamada seguinte: uma mensagem cita no máximo dois tipos */
static const char *tipo_nome_legivel(Enlace *en, Tipo *t) {
    if (!t || t->base == TB_DESCONHECIDO) return "desconhecido";
    char *out = en->textos_tipo[en->vez_texto_tipo = (en->vez_texto_tipo + 1) % 4];
    out[0] = 0;
    escrever_tipo(out, t, 0);
    return out;
}

static Tipo *checar_expr(Enlace *en, Node *n, EscopoTipo *esc);
static void checar_stmt(Enlace *en, Node *n, EscopoTipo *esc, Tipo *retorno_esperado);
static void checar_stmt_lista(Enlace *en, Node **stmts, int len, EscopoTipo *esc, Tipo *retorno_esperado);
static void checar_corpo(Enlace *en, Node *f, EscopoTipo *esc);


static int eh_funcao(Tipo *t) { return t && t->base == TB_NOMEADO && strcmp(t->nome, "Funcao") == 0; }
static int tipo_conhecido(Tipo *t) { return t && t->base != TB_DESCONHECIDO; }

static void exigir_booleano(Enlace *en, Tipo *t, int linha, const char *onde) {
    if (tipo_conhecido(t) && t->base != TB_BOOLEANO)
        erro_tipo(en, "E4001", linha, "%s precisa ser booleano, mas é %s", onde, tipo_nome_legivel(en, t));
}
static void exigir_inteiro(Enlace *en, Tipo *t, int linha, const char *onde) {
    if (tipo_conhecido(t) && t->base != TB_INT)
        erro_tipo(en, "E4002", linha, "%s precisa ser inteiro, mas é %s", onde, tipo_nome_legivel(en, t));
}

/* confere os nomes de tipo escritos numa anotação */
static void checar_tipo_existe(Enlace *en, Tipo *t, int linha) {
    if (!t) return;
    if (t->base == TB_NOMEADO && !eh_funcao(t) && !achar_tipo_decl(en, t->nome)) {
        int generico = 0;
        for (int i = 0; i < en->n_nomes_genericos; i++) if (strcmp(en->nomes_genericos[i], t->nome) == 0) generico = 1;
        if (!generico) erro_tipo(en, "E3002", linha, "tipo não existe: '%s'%s", t->nome,
                                  voce_quis_dizer(en, parecido_decl(en->decls_tipos, en->n_decls_tipos, t->nome)));
    }
    checar_tipo_existe(en, t->p1, linha);
    checar_tipo_existe(en, t->p2, linha);
}

/* Confere os argumentos de uma chamada contra os parâmetros de 'decl' (função, método ou
   campos de um 'tipo'), do mesmo jeito que chamar_funcao os distribui. 'pula' é 1 em método:
   o primeiro parâmetro é a instância. */
static void checar_argumentos(Enlace *en, Node *n, Tipo **args, Node *decl, int pula, const char *oque, const char *nome) {
    int n_fixos = decl->variadico ? decl->names_len - 1 : decl->names_len;
    char *preenchido = xmalloc(en, n_fixos + 1);
    memset(preenchido, 0, n_fixos + 1);
    int pos = pula, sobras = 0, nomeado_errado = 0;
    for (int i = 0; i < n->list_len; i++) {
        const char *argnome = n->names ? n->names[i] : NULL;
        int idx = -1;
        if (argnome) {
            for (int k = pula; k < n_fixos; k++) if (strcmp(decl->names[k], argnome) == 0) { idx = k; break; }
            if (idx < 0) {
                erro_tipo(en, "E3003", n->list[i]->linha, "%s '%s' não tem '%s'%s", oque, nome, argnome,
                          voce_quis_dizer(en, parecido_em(decl->names + pula, n_fixos - pula, argnome)));
                nomeado_errado = 1;
                continue;
            }
        } else if (pos < n_fixos) idx = pos++;
        else if (decl->variadico) idx = n_fixos;
        else { sobras++; continue; }
        if (idx < n_fixos) {
            if (preenchido[idx]) erro_tipo(en, "E5001", n->list[i]->linha, "'%s' de '%s' informado duas vezes", decl->names[idx], nome);
            preenchido[idx] = 1;
        }
        if (!tipos_compativeis(decl->tipos_lista[idx], args[i]))
            erro_tipo(en, "E5002", n->list[i]->linha, "'%s' de '%s' espera %s, recebeu %s",
                      decl->names[idx], nome, tipo_nome_legivel(en, decl->tipos_lista[idx]), tipo_nome_legivel(en, args[i]));
    }
    int minimo = 0, falta = -1;
    for (int k = pula; k < n_fixos; k++) {
        if (decl->defaults && decl->defaults[k]) continue;
        minimo++;
        if (!preenchido[k] && falta < 0) falta = k;
    }
    if (sobras || (falta >= 0 && !nomeado_errado)) {
        int maximo = n_fixos - pula;
        if (falta >= 0 && !sobras && n->list_len >= minimo)
            erro_tipo(en, "E5003", n->linha, "falta '%s' na chamada de '%s'", decl->names[falta], nome);
        else if (decl->variadico)
            erro_tipo(en, "E5004", n->linha, "%s '%s' espera pelo menos %d argumento(s), recebeu %d", oque, nome, minimo, n->list_len);
        else if (minimo == maximo)
            erro_tipo(en, "E5005", n->linha, "%s '%s' espera %d argumento(s), recebeu %d", oque, nome, maximo, n->list_len);
        else
            erro_tipo(en, "E5006", n->linha, "%s '%s' espera entre %d e %d argumentos, recebeu %d", oque, nome, minimo, maximo, n->list_len);
    }
    xfree(preenchido);
}

static Tipo *checar_builtin(Enlace *en, Node *n, Tipo **args, const BuiltinDef *b) {
    int nargs = n->list_len;
    for (int i = 0; i < nargs; i++)
        if (n->names && n->names[i]) erro_tipo(en, "E5007", n->list[i]->linha, "'%s' não aceita argumento nomeado", b->nome);
    if (b->params[0] == '*') return b->checar(en, args, nargs);
    int esperados = (int)strlen(b->params);
    if (nargs != esperados) {
        erro_tipo(en, "E5008", n->linha, "função '%s' espera %d argumento(s), recebeu %d", b->nome, esperados, nargs);
        return b->checar(en, args, nargs);
    }
    for (int i = 0; i < nargs; i++) {
        if (!tipo_conhecido(args[i])) continue;
        TipoBase t = args[i]->base;
        const char *quer = NULL;
        switch (b->params[i]) {
            case 'i': if (t != TB_INT) quer = "inteiro"; break;
            case 'n': if (!tipo_eh_numerico(args[i])) quer = "número"; break;
            case 't': if (t != TB_TEXTO) quer = "texto"; break;
            case 'l': if (t != TB_LISTA) quer = "lista"; break;
            case 'm': if (t != TB_LISTA && t != TB_TEXTO) quer = "lista ou texto"; break;
        }
        if (quer) erro_tipo(en, "E5009", n->list[i]->linha, "argumento %d de '%s' espera %s, recebeu %s", i + 1, b->nome, quer, tipo_nome_legivel(en, args[i]));
    }
    if (b->fn == builtin_adicionar && args[0] && args[0]->base == TB_LISTA && !tipos_compativeis(args[0]->p1, args[1]))
        erro_tipo(en, "E4003", n->linha, "a lista guarda %s, mas recebeu %s", tipo_nome_legivel(en, args[0]->p1), tipo_nome_legivel(en, args[1]));
    if ((b->fn == builtin_minimo || b->fn == builtin_maximo) && !tipos_compativeis(args[0], args[1]))
        erro_tipo(en, "E5010", n->linha, "'%s' precisa de dois números do mesmo tipo — use decimal(x)", b->nome);
    return b->checar(en, args, nargs);
}

static Tipo *checar_call(Enlace *en, Node *n, EscopoTipo *esc) {
    if (n->a->tipo == ND_FIELD) {
        Tipo *alvo = checar_expr(en, n->a->a, esc);
        Node *tdecl = alvo && alvo->base == TB_NOMEADO ? achar_tipo_decl(en, alvo->nome) : NULL;
        int eh_campo = 0;
        if (tdecl) for (int i = 0; i < tdecl->names_len; i++) if (strcmp(tdecl->names[i], n->a->str) == 0) eh_campo = 1;
        Tipo **args = alloca((n->list_len + 1) * sizeof(Tipo *));
        for (int i = 0; i < n->list_len; i++) args[i] = checar_expr(en, n->list[i], esc);
        if (!eh_campo && tipo_conhecido(alvo) && !eh_funcao(alvo)) {
            Node *m = alvo->base == TB_NOMEADO ? achar_metodo(en, alvo->nome, n->a->str) : NULL;
            if (m) {
                checar_argumentos(en, n, args, m, 1, "método", n->a->str);
                return m->tipo1 ? m->tipo1 : tipo_new(en, TB_DESCONHECIDO);
            }
            const char *certo = tdecl ? parecido_em(tdecl->names, tdecl->names_len, n->a->str) : NULL;
            for (int i = 0; tdecl && !certo && i < en->n_metodos_decls; i++)
                if (strcmp(en->metodos_decls[i]->dono, alvo->nome) == 0) certo = parecido_decl(&en->metodos_decls[i], 1, n->a->str);
            erro_tipo(en, "E3004", n->linha, "tipo '%s' não tem campo nem método '%s'%s", tipo_nome_legivel(en, alvo), n->a->str, voce_quis_dizer(en, certo));
        }
        return tipo_new(en, TB_DESCONHECIDO);   /* campo que guarda função, ou tipo desconhecido */
    }
    Tipo *alvo = n->a->tipo == ND_IDENT ? NULL : checar_expr(en, n->a, esc);
    Tipo **args = alloca((n->list_len + 1) * sizeof(Tipo *));
    for (int i = 0; i < n->list_len; i++) args[i] = checar_expr(en, n->list[i], esc);
    if (n->a->tipo == ND_IDENT) {
        const char *nome = n->a->str;
        if (eh_tag_construtora(nome)) {
            int opcional = strcmp(nome, "Algo") == 0 || strcmp(nome, "Nada") == 0;
            int maximo = strcmp(nome, "Nada") != 0;
            if (n->list_len > maximo) erro_tipo(en, "E5011", n->linha, "'%s' aceita no máximo %d valor(es), recebeu %d", nome, maximo, n->list_len);
            Tipo *r = tipo_new(en, opcional ? TB_OPCIONAL : TB_RESULTADO);
            Tipo *conteudo = n->list_len ? args[0] : NULL;
            if (strcmp(nome, "Erro") == 0) r->p2 = conteudo; else r->p1 = conteudo;
            return r;
        }
        Node *decl = achar_tipo_decl(en, nome);
        if (decl) {
            checar_argumentos(en, n, args, decl, 0, "tipo", nome);
            Tipo *r = tipo_new(en, TB_NOMEADO); r->nome = xstrdup(en, nome); return r;
        }
        alvo = esc_buscar(esc, nome);   /* variável local esconde função de mesmo nome */
        if (!alvo) {
            if ((decl = achar_funcao_decl(en, nome))) {
                checar_argumentos(en, n, args, decl, 0, "função", nome);
                return decl->tipo1 ? decl->tipo1 : tipo_new(en, TB_DESCONHECIDO);
            }
            const BuiltinDef *b = achar_builtin(nome);
            if (b) return checar_builtin(en, n, args, b);
            const char *certo = parecido_visivel(en, esc, nome);
            if (!certo) certo = parecido_decl(en->decls_tipos, en->n_decls_tipos, nome);
            erro_tipo(en, "E3005", n->linha, "função ou variável não definida: '%s'%s", nome, voce_quis_dizer(en, certo));
        }
    }
    if (tipo_conhecido(alvo) && !eh_funcao(alvo)) erro_tipo(en, "E5012", n->linha, "valor do tipo %s não pode ser chamado como função", tipo_nome_legivel(en, alvo));
    return tipo_new(en, TB_DESCONHECIDO);
}

static Tipo *checar_expr(Enlace *en, Node *n, EscopoTipo *esc) {
    checar_aninhamento(en, n->linha);
    switch (n->tipo) {
        case ND_LIT_INT: return tipo_new(en, TB_INT);
        case ND_LIT_DEC: return tipo_new(en, TB_DECIMAL);
        case ND_LIT_BOOL: return tipo_new(en, TB_BOOLEANO);
        case ND_STR_INTERP:
            for (int i = 0; i < n->list_len; i++)
                if (n->list[i]->tipo != ND_LIT_STR_PART) checar_expr(en, n->list[i], esc);
            return tipo_new(en, TB_TEXTO);
        case ND_IDENT: {
            if (strcmp(n->str, "Nada") == 0) return tipo_new(en, TB_OPCIONAL);
            if (eh_tag_construtora(n->str)) return tipo_new(en, TB_DESCONHECIDO);
            Tipo *t = esc_buscar(esc, n->str);
            if (!t && !achar_funcao_decl(en, n->str) && !achar_builtin(n->str))
                erro_tipo(en, "E3006", n->linha, "variável não definida: '%s'%s", n->str, voce_quis_dizer(en, parecido_visivel(en, esc, n->str)));
            return t ? t : tipo_new(en, TB_DESCONHECIDO);
        }
        case ND_BINARY: {
            Tipo *a = checar_expr(en, n->a, esc);
            Tipo *b = checar_expr(en, n->b, esc);
            const char *op = n->str;
            if (strcmp(op, "e") == 0 || strcmp(op, "ou") == 0) {
                exigir_booleano(en, a, n->linha, "cada lado de 'e'/'ou'");
                exigir_booleano(en, b, n->linha, "cada lado de 'e'/'ou'");
                return tipo_new(en, TB_BOOLEANO);
            }
            if (strcmp(op, "==") == 0 || strcmp(op, "!=") == 0) {
                if (!(tipo_eh_numerico(a) && tipo_eh_numerico(b)) && !tipos_compativeis(a, b))
                    erro_tipo(en, "E4004", n->linha, "'%s' entre %s e %s: os tipos são diferentes", op, tipo_nome_legivel(en, a), tipo_nome_legivel(en, b));
                return tipo_new(en, TB_BOOLEANO);
            }
            if (op[0] == '<' || op[0] == '>') {
                int serve = !tipo_conhecido(a) || !tipo_conhecido(b)
                          || (tipo_eh_numerico(a) && tipo_eh_numerico(b)) || (a->base == TB_TEXTO && b->base == TB_TEXTO);
                if (!serve) erro_tipo(en, "E4005", n->linha, "'%s' só compara números entre si ou textos entre si, não %s e %s", op, tipo_nome_legivel(en, a), tipo_nome_legivel(en, b));
                return tipo_new(en, TB_BOOLEANO);
            }
            /* + - * / % : aritmética só entre mesmo tipo numérico, ou '+' entre texto */
            if (a && b && a->base == TB_TEXTO && b->base == TB_TEXTO && strcmp(n->str, "+") == 0)
                return tipo_new(en, TB_TEXTO);
            if (tipo_eh_numerico(a) && tipo_eh_numerico(b)) {
                if (a->base != b->base)
                    erro_tipo(en, "E4006", n->linha, "'%s' entre %s e %s sem conversão explícita — use decimal(x) ou trate um dos dois",
                        n->str, tipo_nome_legivel(en, a), tipo_nome_legivel(en, b));
                return a->base == TB_DECIMAL || b->base == TB_DECIMAL ? tipo_new(en, TB_DECIMAL) : tipo_new(en, TB_INT);
            }
            if (a && b && a->base != TB_DESCONHECIDO && b->base != TB_DESCONHECIDO)
                erro_tipo(en, "E4007", n->linha, "operador '%s' não se aplica entre %s e %s", n->str, tipo_nome_legivel(en, a), tipo_nome_legivel(en, b));
            return tipo_new(en, TB_DESCONHECIDO);
        }
        case ND_UNARY: {
            Tipo *a = checar_expr(en, n->a, esc);
            if (strcmp(n->str, "nao") == 0) { exigir_booleano(en, a, n->linha, "o valor negado"); return tipo_new(en, TB_BOOLEANO); }
            if (tipo_conhecido(a) && !tipo_eh_numerico(a)) erro_tipo(en, "E4008", n->linha, "'-' não se aplica a %s", tipo_nome_legivel(en, a));
            return a;
        }
        case ND_LIST_LIT: {
            Tipo *elem = NULL;
            for (int i = 0; i < n->list_len; i++) {
                Tipo *t = checar_expr(en, n->list[i], esc);
                if (!elem) elem = t;
                else if (!tipos_compativeis(elem, t))
                    erro_tipo(en, "E4009", n->list[i]->linha, "lista de %s com um item %s", tipo_nome_legivel(en, elem), tipo_nome_legivel(en, t));
            }
            Tipo *r = tipo_new(en, TB_LISTA); r->p1 = elem; return r;
        }
        case ND_FUNC_LIT: {
            /* corrente com 'esc' (não esc_new(NULL)) porque a closure pode referenciar
               variáveis do escopo que a envolve — checagem real do corpo, mas o tipo estático
               da função-valor em si fica DESCONHECIDO (sem representação de "tipo função"
               ainda, ver LINGUAGEM.md — evita falso positivo em vez de modelar tipo função) */
            EscopoTipo *local = esc_new(en, esc);
            checar_corpo(en, n, local);
            return tipo_new(en, TB_DESCONHECIDO);
        }
        case ND_CALL: return checar_call(en, n, esc);
        case ND_FIELD: {
            Tipo *alvo = checar_expr(en, n->a, esc);
            if (alvo && alvo->base == TB_NOMEADO) {
                Node *tdecl = achar_tipo_decl(en, alvo->nome);
                if (tdecl) {
                    for (int i = 0; i < tdecl->names_len; i++)
                        if (strcmp(tdecl->names[i], n->str) == 0) return tdecl->tipos_lista[i];
                    erro_tipo(en, "E3007", n->linha, "tipo '%s' não tem campo '%s'%s", alvo->nome, n->str,
                              voce_quis_dizer(en, parecido_em(tdecl->names, tdecl->names_len, n->str)));
                }
            } else if (tipo_conhecido(alvo)) erro_tipo(en, "E3008", n->linha, "%s não tem campo '%s'", tipo_nome_legivel(en, alvo), n->str);
            return tipo_new(en, TB_DESCONHECIDO);
        }
        case ND_INDEX: {
            Tipo *alvo = checar_expr(en, n->a, esc);
            exigir_inteiro(en, checar_expr(en, n->b, esc), n->linha, "o índice");
            if (tipo_conhecido(alvo) && alvo->base != TB_LISTA) erro_tipo(en, "E4010", n->linha, "%s não aceita índice, só lista", tipo_nome_legivel(en, alvo));
            if (alvo && alvo->base == TB_LISTA) return alvo->p1 ? alvo->p1 : tipo_new(en, TB_DESCONHECIDO);
            return tipo_new(en, TB_DESCONHECIDO);
        }
        case ND_SLICE: {
            Tipo *alvo = checar_expr(en, n->a, esc);
            if (n->b) exigir_inteiro(en, checar_expr(en, n->b, esc), n->linha, "o início da fatia");
            if (n->list_len) exigir_inteiro(en, checar_expr(en, n->list[0], esc), n->linha, "o fim da fatia");
            if (tipo_conhecido(alvo) && alvo->base != TB_LISTA) erro_tipo(en, "E4011", n->linha, "%s não aceita fatia, só lista", tipo_nome_legivel(en, alvo));
            return (alvo && alvo->base == TB_LISTA) ? alvo : tipo_new(en, TB_DESCONHECIDO);
        }
        case ND_PROPAGATE: {
            Tipo *alvo = checar_expr(en, n->a, esc);
            if (alvo && alvo->base != TB_DESCONHECIDO && alvo->base != TB_OPCIONAL && alvo->base != TB_RESULTADO) {
                erro_tipo(en, "E4012", n->linha, "operador '?' requer Opcional/Resultado, mas expressão é do tipo %s", tipo_nome_legivel(en, alvo));
                return tipo_new(en, TB_DESCONHECIDO);
            }
            if (en->em_tarefa) erro_tipo(en, "E4013", n->linha, "'?' não pode ser usado direto em 'tarefa': não há função de onde retornar");
            else if (tipo_conhecido(en->retorno_atual) && en->retorno_atual->base != TB_OPCIONAL && en->retorno_atual->base != TB_RESULTADO)
                erro_tipo(en, "E4014", n->linha, "'?' exige que a função devolva Opcional ou Resultado, mas ela declara -> %s", tipo_nome_legivel(en, en->retorno_atual));
            else if (tipo_conhecido(en->retorno_atual) && tipo_conhecido(alvo) &&
                     (en->retorno_atual->base != alvo->base || !tipos_compativeis(en->retorno_atual->p2, alvo->p2)))
                erro_tipo(en, "E4015", n->linha, "'?' sobre %s numa função que devolve %s", tipo_nome_legivel(en, alvo), tipo_nome_legivel(en, en->retorno_atual));
            return alvo && alvo->p1 ? alvo->p1 : tipo_new(en, TB_DESCONHECIDO);
        }
        default: return tipo_new(en, TB_DESCONHECIDO);
    }
}

/* 1 se o padrão casa com qualquer valor */
static int padrao_aceita_tudo(Node *pat) { return pat->tipo == ND_PAT_WILDCARD || pat->tipo == ND_PAT_BIND; }

/* confere os construtores de um padrão e define as variáveis que ele cria */
static void checar_padrao(Enlace *en, Node *pat, Tipo *alvo, EscopoTipo *esc) {
    if (pat->tipo == ND_PAT_BIND) { declarar_variavel(en, esc, pat->str, alvo, pat->linha); return; }
    if (pat->tipo == ND_PAT_LITERAL) {
        Tipo *t = checar_expr(en, pat->a, esc);
        if (!tipos_compativeis(alvo, t)) erro_tipo(en, "E4016", pat->linha, "caso %s nunca casa com %s", tipo_nome_legivel(en, t), tipo_nome_legivel(en, alvo));
        return;
    }
    if (pat->tipo != ND_PAT_CTOR) return;
    int opcional = strcmp(pat->str, "Algo") == 0 || strcmp(pat->str, "Nada") == 0;
    if (!eh_tag_construtora(pat->str)) erro_tipo(en, "E3009", pat->linha, "'%s' não pode ser usado como padrão; os construtores são Algo, Nada, Ok e Erro", pat->str);
    else if (tipo_conhecido(alvo) && alvo->base != (opcional ? TB_OPCIONAL : TB_RESULTADO))
        erro_tipo(en, "E4017", pat->linha, "caso '%s' nunca casa com %s", pat->str, tipo_nome_legivel(en, alvo));
    else if (!pat->bval && pat->list_len != (strcmp(pat->str, "Nada") != 0))
        erro_tipo(en, "E5013", pat->linha, "caso '%s' recebeu %d nome(s) entre parênteses", pat->str, pat->list_len);
    Tipo *conteudo = !alvo ? NULL : strcmp(pat->str, "Erro") == 0 ? alvo->p2 : alvo->p1;
    for (int i = 0; i < pat->list_len; i++) checar_padrao(en, pat->list[i], conteudo, esc);
}

/* exaustividade de 'combinar': para Opcional exige Algo+Nada (ou curinga/variável), para
   Resultado exige Ok+Erro. Um caso com guarda, ou que só aceita certos conteúdos, não conta. */
static void checar_exaustividade(Enlace *en, Node *match, Tipo *alvo) {
    if (!alvo || (alvo->base != TB_OPCIONAL && alvo->base != TB_RESULTADO)) return;
    int tem_curinga = 0, tem_a = 0, tem_b = 0;
    const char *nome_a = alvo->base == TB_OPCIONAL ? "Algo" : "Ok";
    const char *nome_b = alvo->base == TB_OPCIONAL ? "Nada" : "Erro";
    for (int i = 0; i < match->list_len; i++) {
        Node *pat = match->list[i]->a;
        if (match->list[i]->b) continue;
        if (padrao_aceita_tudo(pat)) tem_curinga = 1;
        if (pat->tipo != ND_PAT_CTOR) continue;
        int aceita = 1;
        for (int j = 0; j < pat->list_len; j++) if (!padrao_aceita_tudo(pat->list[j])) aceita = 0;
        if (aceita && strcmp(pat->str, nome_a) == 0) tem_a = 1;
        if (aceita && strcmp(pat->str, nome_b) == 0) tem_b = 1;
    }
    if (!tem_curinga && !(tem_a && tem_b))
        erro_tipo(en, "E4018", match->linha, "'combinar' não exaustivo: faltam os casos '%s' e/ou '%s' (ou um curinga '_')", nome_a, nome_b);
}

/* 1 se a execução nunca passa do fim desta lista de instruções: todo caminho retorna, relança
   ou fica num laço sem fim. 'combinar' sem caso que sirva já é erro em execução, então basta
   que todos os casos terminem. */
static int sempre_termina(Node **stmts, int len) {
    for (int i = 0; i < len; i++) {
        Node *n = stmts[i];
        switch (n->tipo) {
            case ND_RETURN: case ND_RELANCAR: return 1;
            case ND_WHILE: if (n->a->tipo == ND_LIT_BOOL && n->a->bval) return 1; break;
            case ND_TRY: if (sempre_termina(n->list, n->list_len) && sempre_termina(n->b->list, n->b->list_len)) return 1; break;
            case ND_IF:
                if (n->b && sempre_termina(n->list, n->list_len) &&
                    (n->b->tipo == ND_IF ? sempre_termina(&n->b, 1) : sempre_termina(n->b->list, n->b->list_len))) return 1;
                break;
            case ND_MATCH: {
                int todos = n->list_len > 0;
                for (int j = 0; j < n->list_len; j++) if (!sempre_termina(n->list[j]->list, n->list[j]->list_len)) todos = 0;
                if (todos) return 1;
                break;
            }
            default: break;
        }
    }
    return 0;
}

static void checar_stmt(Enlace *en, Node *n, EscopoTipo *esc, Tipo *retorno_esperado) {
    checar_aninhamento(en, n->linha);
    switch (n->tipo) {
        case ND_VAR_DECL: {
            Tipo *vt = checar_expr(en, n->a, esc);
            checar_tipo_existe(en, n->tipo1, n->linha);
            if (n->tipo1 && !tipos_compativeis(n->tipo1, vt))
                erro_tipo(en, "E4019", n->linha, "'%s' declarada como %s, mas recebeu %s", n->str, tipo_nome_legivel(en, n->tipo1), tipo_nome_legivel(en, vt));
            declarar_variavel(en, esc, n->str, n->tipo1 ? n->tipo1 : vt, n->linha);
            return;
        }
        case ND_ASSIGN: {
            Tipo *alvo = checar_expr(en, n->a, esc), *valor = checar_expr(en, n->b, esc);
            if (n->a->tipo != ND_IDENT && n->a->tipo != ND_FIELD && n->a->tipo != ND_INDEX)
                erro_tipo(en, "E4020", n->linha, "só é possível atribuir a uma variável, um campo ou um item de lista");
            else if (n->a->tipo == ND_IDENT && !esc_buscar(esc, n->a->str) && (achar_funcao_decl(en, n->a->str) || achar_builtin(n->a->str)))
                erro_tipo(en, "E3010", n->linha, "'%s' é uma função e não pode ser trocada", n->a->str);
            else if (!tipos_compativeis(alvo, valor))
                erro_tipo(en, "E4021", n->linha, "%s%s%s é %s, mas recebeu %s", n->a->str ? "'" : "", n->a->str ? n->a->str : "o item", n->a->str ? "'" : "",
                          tipo_nome_legivel(en, alvo), tipo_nome_legivel(en, valor));
            return;
        }
        case ND_IF: {
            exigir_booleano(en, checar_expr(en, n->a, esc), n->linha, "a condição de 'se'");
            checar_stmt_lista(en, n->list, n->list_len, esc_new(en, esc), retorno_esperado);
            if (n->b) {
                if (n->b->tipo == ND_IF) checar_stmt(en, n->b, esc, retorno_esperado);
                else checar_stmt_lista(en, n->b->list, n->b->list_len, esc_new(en, esc), retorno_esperado);
            }
            return;
        }
        case ND_MATCH: {
            Tipo *alvo = checar_expr(en, n->a, esc);
            checar_exaustividade(en, n, alvo);
            for (int i = 0; i < n->list_len; i++) {
                Node *clausula = n->list[i];
                EscopoTipo *local = esc_new(en, esc);
                checar_padrao(en, clausula->a, alvo, local);
                if (clausula->b) exigir_booleano(en, checar_expr(en, clausula->b, local), clausula->linha, "a condição do 'caso'");
                checar_stmt_lista(en, clausula->list, clausula->list_len, local, retorno_esperado);
            }
            return;
        }
        case ND_RETURN: {
            Tipo *rt = n->a ? checar_expr(en, n->a, esc) : tipo_new(en, TB_DESCONHECIDO);
            if (retorno_esperado && n->a && !tipos_compativeis(retorno_esperado, rt))
                erro_tipo(en, "E4022", n->linha, "'retornar' devolve %s, mas a função declara -> %s", tipo_nome_legivel(en, rt), tipo_nome_legivel(en, retorno_esperado));
            if (retorno_esperado && !n->a)
                erro_tipo(en, "E4023", n->linha, "'retornar' sem valor, mas a função declara -> %s", tipo_nome_legivel(en, retorno_esperado));
            return;
        }
        case ND_WHILE:
            exigir_booleano(en, checar_expr(en, n->a, esc), n->linha, "a condição de 'enquanto'");
            checar_stmt_lista(en, n->list, n->list_len, esc_new(en, esc), retorno_esperado);
            return;
        case ND_FOREACH: {
            Tipo *it = checar_expr(en, n->a, esc);
            if (tipo_conhecido(it) && it->base != TB_LISTA) erro_tipo(en, "E4027", n->linha, "'para cada' percorre uma lista, mas recebeu %s", tipo_nome_legivel(en, it));
            EscopoTipo *local = esc_new(en, esc);
            declarar_variavel(en, local, n->str, it && it->base == TB_LISTA ? it->p1 : tipo_new(en, TB_DESCONHECIDO), n->linha);
            checar_stmt_lista(en, n->list, n->list_len, local, retorno_esperado);
            return;
        }
        case ND_TRY: {
            checar_stmt_lista(en, n->list, n->list_len, esc_new(en, esc), retorno_esperado);
            EscopoTipo *esc_captura = esc_new(en, esc);
            declarar_variavel(en, esc_captura, n->str, tipo_new(en, TB_TEXTO), n->linha); /* valor lançado é sempre texto (mensagem) */
            en->em_capturar++;
            checar_stmt_lista(en, n->b->list, n->b->list_len, esc_captura, retorno_esperado);
            en->em_capturar--;
            return;
        }
        case ND_TASK: en->em_tarefa = 1; checar_expr(en, n->a, esc); en->em_tarefa = 0; return;
        case ND_CEDER: return;
        case ND_RELANCAR:
            if (!en->em_capturar) erro_tipo(en, "E4024", n->linha, "'relancar' só pode ser usado dentro de um bloco 'capturar'");
            return;
        case ND_EXPR_STMT: checar_expr(en, n->a, esc); return;
        default: return;
    }
}
static void checar_stmt_lista(Enlace *en, Node **stmts, int len, EscopoTipo *esc, Tipo *retorno_esperado) {
    for (int i = 0; i < len; i++) checar_stmt(en, stmts[i], esc, retorno_esperado);
}

/* define os parâmetros de 'decl' no escopo de checagem 'esc' — o último parâmetro de uma
   função variádica entra como Lista<tipo_declarado>, não o tipo do elemento, porque é
   assim que ele existe dentro do corpo (ver chamar_funcao). */
static void esc_definir_parametros(Enlace *en, EscopoTipo *esc, Node *decl) {
    for (int j = 0; j < decl->names_len; j++) {
        checar_tipo_existe(en, decl->tipos_lista[j], decl->linha);
        for (int k = 0; k < j; k++)
            if (strcmp(decl->names[k], decl->names[j]) == 0) erro_tipo(en, "E3011", decl->linha, "parâmetro repetido: '%s'", decl->names[j]);
        if (decl->defaults && decl->defaults[j]) {
            Tipo *t = checar_expr(en, decl->defaults[j], esc);
            if (!tipos_compativeis(decl->tipos_lista[j], t))
                erro_tipo(en, "E4025", decl->linha, "valor padrão de '%s' deveria ser %s, mas é %s", decl->names[j], tipo_nome_legivel(en, decl->tipos_lista[j]), tipo_nome_legivel(en, t));
        }
        Tipo *t = decl->tipos_lista[j];
        if (decl->variadico && j == decl->names_len - 1) { t = tipo_new(en, TB_LISTA); t->p1 = decl->tipos_lista[j]; }
        declarar_variavel(en, esc, decl->names[j], t, decl->linha);
    }
}

/* parâmetros e corpo de uma função, método ou função anônima */
static void checar_corpo(Enlace *en, Node *f, EscopoTipo *esc) {
    Tipo *retorno_salvo = en->retorno_atual;
    int tarefa_salva = en->em_tarefa, capturar_salvo = en->em_capturar;
    en->retorno_atual = f->tipo1;
    en->em_tarefa = en->em_capturar = 0;
    checar_tipo_existe(en, f->tipo1, f->linha);
    esc_definir_parametros(en, esc, f);
    checar_stmt_lista(en, f->list, f->list_len, esc, f->tipo1);
    if (f->tipo1 && !sempre_termina(f->list, f->list_len))
        erro_tipo(en, "E4026", f->linha, "função '%s' declara -> %s, mas pode terminar sem 'retornar'", f->str, tipo_nome_legivel(en, f->tipo1));
    en->retorno_atual = retorno_salvo;
    en->em_tarefa = tarefa_salva;
    en->em_capturar = capturar_salvo;
}

/* o mesmo nome declarado duas vezes (no programa inteiro a segunda venceria em silêncio) ou
   dois nomes que só diferem no acento */
static void checar_repetidos(Enlace *en, Node **decls, int n, const char *oque) {
    for (int i = 0; i < n; i++) {
        en->arquivo_atual = decls[i]->arquivo;
        for (int k = 0; k < i; k++) {
            if (decls[i]->dono && strcmp(decls[i]->dono, decls[k]->dono) != 0) continue;
            if (strcmp(decls[i]->str, decls[k]->str) == 0)
                erro_tipo(en, "E3012", decls[i]->linha, "%s '%s' repete o nome usado na linha %d", oque, decls[i]->str, decls[k]->linha);
            else if (so_muda_acento(decls[i]->str, decls[k]->str))
                erro_tipo(en, "E3013", decls[i]->linha, "%s '%s' só muda o acento de '%s', da linha %d", oque, decls[i]->str, decls[k]->str, decls[k]->linha);
            else continue;
            break;
        }
    }
}

static void checar_programa(Enlace *en, Node *programa) {
    for (int i = 0; i < programa->list_len; i++)
        if (programa->list[i]->tipo == ND_FUNC_DECL && !programa->list[i]->dono) {
            CRESCER(en->funcoes_decls, en->n_funcoes_decls, en->cap_funcoes_decls);
            en->funcoes_decls[en->n_funcoes_decls++] = programa->list[i];
        }
    checar_repetidos(en, en->funcoes_decls, en->n_funcoes_decls, "função");
    checar_repetidos(en, en->decls_tipos, en->n_decls_tipos, "tipo");
    checar_repetidos(en, en->metodos_decls, en->n_metodos_decls, "método");

    for (int i = 0; i < en->n_decls_tipos; i++) {
        Node *t = en->decls_tipos[i];
        en->arquivo_atual = t->arquivo;
        for (int j = 0; j < t->names_len; j++) {
            checar_tipo_existe(en, t->tipos_lista[j], t->linha);
            for (int k = 0; k < j; k++)
                if (strcmp(t->names[k], t->names[j]) == 0) erro_tipo(en, "E3014", t->linha, "campo repetido em '%s': '%s'", t->str, t->names[j]);
                else if (so_muda_acento(t->names[k], t->names[j])) erro_tipo(en, "E3015", t->linha, "campos de '%s' só diferem no acento: '%s' e '%s'", t->str, t->names[k], t->names[j]);
        }
    }
    for (int i = 0; i < en->n_funcoes_decls; i++) {
        Node *f = en->funcoes_decls[i];
        en->arquivo_atual = f->arquivo;
        if (strcmp(f->str, "principal") == 0 && f->names_len > 0) erro_tipo(en, "E5014", f->linha, "'principal' não recebe parâmetros");
        checar_corpo(en, f, esc_new(en, NULL));
    }
    /* métodos já foram coletados por main() */
    for (int i = 0; i < en->n_metodos_decls; i++) {
        Node *m = en->metodos_decls[i];
        en->arquivo_atual = m->arquivo;
        if (!achar_tipo_decl(en, m->dono))
            erro_tipo(en, "E3016", m->linha, "método '%s' declarado 'em %s', mas '%s' não é um tipo conhecido", m->str, m->dono, m->dono);
        if (m->names_len == 0) erro_tipo(en, "E5015", m->linha, "método '%s' precisa receber a instância como primeiro parâmetro", m->str);
        checar_corpo(en, m, esc_new(en, NULL));
    }
}

/* ============================================================
   TAREFAS / ESCALONADOR COOPERATIVO
   'tarefa expr' cria uma nova tarefa (com pilha C própria) e ENFILEIRA, sem rodar na hora.
   'ceder' devolve o processador de vez pro
   escalonador, que roda a próxima tarefa pronta (round-robin simples). Uma tarefa também
   cede implicitamente ao terminar. Cooperativo, não paralelo de verdade — só uma tarefa
   roda por vez, o que é exatamente por que o reference counting (Fase 1) continua seguro
   sem operações atômicas nem lock: nunca há duas tarefas mutando o mesmo Value ao mesmo
   tempo, só entrelaçadas em pontos bem definidos (chamadas de 'ceder').

   A tarefa "principal" (que roda a função 'principal()') passa a rodar dentro desse mesmo
   mecanismo, como só mais uma tarefa — quando ela termina, o processo sai imediatamente;
   tarefas ainda pendentes na fila são abandonadas (mesmo comportamento de goroutines em Go
   sem 'sync.WaitGroup': nada espera por elas por padrão).
   ============================================================ */
/* Espaço RESERVADO por tarefa; memória física só é ocupada conforme a pilha é usada. */
#define TAREFA_TAM_PILHA (8 * 1024 * 1024)
#define TAREFA_PILHA_INICIAL (64 * 1024)   /* parte já comprometida na criação (só Windows) */
#define TAREFA_FOLGA_PILHA (128 * 1024)    /* sobra pra builtins, libc e pro próprio erro */


static void enfileirar_tarefa(Enlace *en, Tarefa *t) {
    t->prox = NULL;
    if (en->fila_pronta_fim) en->fila_pronta_fim->prox = t; else en->fila_pronta_ini = t;
    en->fila_pronta_fim = t;
}
static Tarefa *desenfileirar_tarefa(Enlace *en) {
    if (!en->fila_pronta_ini) return NULL;
    Tarefa *t = en->fila_pronta_ini;
    en->fila_pronta_ini = t->prox;
    if (!en->fila_pronta_ini) en->fila_pronta_fim = NULL;
    t->prox = NULL;
    return t;
}

/* Três implementações da mesma interface:
     trocar_para(t)               escalonador -> tarefa
     trocar_para_escalonador()    tarefa atual -> escalonador
     contexto_criar/liberar(t)    prepara/desfaz t->ctx; a tarefa começa em tarefa_corpo()
     escalonador_preparar()       chamada uma vez, antes de tudo */
static void tarefa_corpo(Enlace *en);

#if defined(TAREFAS_FIBER)

static void trocar_para(Enlace *en, Tarefa *t) { (void)en; SwitchToFiber(t->ctx); }
static void trocar_para_escalonador(Enlace *en) { SwitchToFiber(en->ctx_escalonador); }
static VOID CALLBACK tarefa_entrada(LPVOID param) {
    Enlace *en = param;
    tarefa_corpo(en);
    for (;;) trocar_para_escalonador(en);   /* uma fiber que retorna encerraria a thread */
}
static void contexto_criar(Enlace *en, Tarefa *t) {
    /* CreateFiber só recebe o tamanho inicial; o reservado viria do cabeçalho do .exe */
    t->ctx = CreateFiberEx(TAREFA_PILHA_INICIAL, TAREFA_TAM_PILHA, 0, tarefa_entrada, (void *)en);
    if (!t->ctx) erro_fatal(en, "falha ao criar fiber pra tarefa");
}
static void contexto_liberar(Enlace *en, Tarefa *t) { (void)en; DeleteFiber(t->ctx); }
static void escalonador_preparar(Enlace *en) {
    en->converteu_thread = !IsThreadAFiber();
    en->ctx_escalonador = en->converteu_thread ? ConvertThreadToFiber(NULL) : GetCurrentFiber();
    if (!en->ctx_escalonador) { en->converteu_thread = 0; erro_fatal(en, "falha ao converter thread principal em fiber"); }
}
static void escalonador_desfazer(Enlace *en) { if (en->converteu_thread) ConvertFiberToThread(); }

#elif defined(TAREFAS_ASM)
/* Empilha os registradores que a convenção de chamada manda preservar, guarda o topo da pilha
   em *salvo e continua na pilha 'nova', desempilhando os dela. Pro compilador é uma chamada
   de função comum: tudo que não é salvo aqui ele já considera perdido. */
void enlace_trocar_pilha(void **salvo, void *nova) __asm__("enlace_trocar_pilha");
/* Primeira instrução de uma tarefa: chama a função guardada num registrador com o argumento
   guardado em outro. Os dois vêm do quadro que contexto_criar() monta. */
void enlace_iniciar_pilha(void) __asm__("enlace_iniciar_pilha");

#if defined(__x86_64__)   /* System V: rbp, rbx, r12-r15 e os controles de ponto flutuante */
__asm__(
    ".text\n"
    ".p2align 4\n"
    ".globl enlace_trocar_pilha\n"
    "enlace_trocar_pilha:\n"
    "    pushq %rbp\n"
    "    pushq %rbx\n"
    "    pushq %r12\n"
    "    pushq %r13\n"
    "    pushq %r14\n"
    "    pushq %r15\n"
    "    subq $8, %rsp\n"
    "    stmxcsr (%rsp)\n"
    "    fnstcw 4(%rsp)\n"
    "    movq %rsp, (%rdi)\n"
    "    movq %rsi, %rsp\n"
    "    ldmxcsr (%rsp)\n"
    "    fldcw 4(%rsp)\n"
    "    addq $8, %rsp\n"
    "    popq %r15\n"
    "    popq %r14\n"
    "    popq %r13\n"
    "    popq %r12\n"
    "    popq %rbx\n"
    "    popq %rbp\n"
    "    ret\n"
    ".globl enlace_iniciar_pilha\n"
    "enlace_iniciar_pilha:\n"
    "    movq %r12, %rdi\n"
    "    jmp *%r13\n"
);
/* controles FP, 6 registradores, endereço de entrada e um "endereço de retorno" nulo: ao
   entrar em enlace_iniciar_pilha, rsp fica em 8 (mod 16), como depois de um call de verdade */
#define QUADRO_PALAVRAS 9
#define QUADRO_ENTRADA 7
#define QUADRO_ARGUMENTO 4   /* r12 */
#define QUADRO_FUNCAO 3      /* r13 */
#else                     /* AAPCS64: x19-x30 e d8-d15 */
__asm__(
    ".text\n"
    ".p2align 4\n"
    ".globl enlace_trocar_pilha\n"
    "enlace_trocar_pilha:\n"
    "    sub sp, sp, #160\n"
    "    stp x19, x20, [sp, #0]\n"
    "    stp x21, x22, [sp, #16]\n"
    "    stp x23, x24, [sp, #32]\n"
    "    stp x25, x26, [sp, #48]\n"
    "    stp x27, x28, [sp, #64]\n"
    "    stp x29, x30, [sp, #80]\n"
    "    stp d8, d9, [sp, #96]\n"
    "    stp d10, d11, [sp, #112]\n"
    "    stp d12, d13, [sp, #128]\n"
    "    stp d14, d15, [sp, #144]\n"
    "    mov x9, sp\n"
    "    str x9, [x0]\n"
    "    mov sp, x1\n"
    "    ldp x19, x20, [sp, #0]\n"
    "    ldp x21, x22, [sp, #16]\n"
    "    ldp x23, x24, [sp, #32]\n"
    "    ldp x25, x26, [sp, #48]\n"
    "    ldp x27, x28, [sp, #64]\n"
    "    ldp x29, x30, [sp, #80]\n"
    "    ldp d8, d9, [sp, #96]\n"
    "    ldp d10, d11, [sp, #112]\n"
    "    ldp d12, d13, [sp, #128]\n"
    "    ldp d14, d15, [sp, #144]\n"
    "    add sp, sp, #160\n"
    "    ret\n"
    ".globl enlace_iniciar_pilha\n"
    "enlace_iniciar_pilha:\n"
    "    mov x0, x19\n"
    "    br x20\n"
);
#define QUADRO_PALAVRAS 20
#define QUADRO_ENTRADA 11   /* x30, pra onde o ret salta */
#define QUADRO_ARGUMENTO 0  /* x19 */
#define QUADRO_FUNCAO 1     /* x20 */
#endif


static void trocar_para(Enlace *en, Tarefa *t) { enlace_trocar_pilha(&en->ctx_escalonador, t->ctx); }
static void trocar_para_escalonador(Enlace *en) { enlace_trocar_pilha(&en->tarefa_atual->ctx, en->ctx_escalonador); }
static void tarefa_entrada(Enlace *en) {
    tarefa_corpo(en);
    for (;;) trocar_para_escalonador(en);   /* não há pra onde retornar */
}
static void contexto_criar(Enlace *en, Tarefa *t) {
    t->pilha_c = xmalloc(en, TAREFA_TAM_PILHA);
    uintptr_t topo = ((uintptr_t)t->pilha_c + TAREFA_TAM_PILHA) & ~(uintptr_t)15;
    uint64_t *quadro = (uint64_t *)topo - QUADRO_PALAVRAS;
    memset(quadro, 0, QUADRO_PALAVRAS * sizeof *quadro);
#if defined(__x86_64__)
    /* a tarefa herda os controles de ponto flutuante de quem a criou */
    uint32_t mxcsr; uint16_t fcw;
    __asm__ volatile("stmxcsr %0\n\tfnstcw %1" : "=m"(mxcsr), "=m"(fcw));
    quadro[0] = mxcsr | (uint64_t)fcw << 32;
#endif
    quadro[QUADRO_ENTRADA] = (uint64_t)(uintptr_t)enlace_iniciar_pilha;
    quadro[QUADRO_ARGUMENTO] = (uint64_t)(uintptr_t)en;
    quadro[QUADRO_FUNCAO] = (uint64_t)(uintptr_t)tarefa_entrada;
    t->ctx = quadro;
}
static void contexto_liberar(Enlace *en, Tarefa *t) { (void)en; xfree(t->pilha_c); }
static void escalonador_preparar(Enlace *en) { (void)en; }
static void escalonador_desfazer(Enlace *en) { (void)en; }

#else /* TAREFAS_PTHREAD */
/* Uma thread por tarefa, mas só a dona da 'vez' anda; as outras (e o escalonador) dormem.
   Continua cooperativo: o mutex serve pra passar a vez, não pra dividir trabalho. */
typedef struct { Enlace *en; Tarefa *tarefa; pthread_t thread; pthread_cond_t acorda; int morrer; jmp_buf fim; } TarefaThread;

/* com a trava; uma tarefa abandonada no meio volta para o começo da sua thread, que termina */
static void esperar_vez(Enlace *en, Tarefa *t) {
    TarefaThread *tt = t->ctx;
    while (en->vez != t && !tt->morrer) pthread_cond_wait(&tt->acorda, &en->trava_vez);
    if (tt->morrer) { pthread_mutex_unlock(&en->trava_vez); longjmp(tt->fim, 1); }
}
static void trocar_para(Enlace *en, Tarefa *t) {
    pthread_mutex_lock(&en->trava_vez);
    en->vez = t;
    pthread_cond_signal(&((TarefaThread *)t->ctx)->acorda);
    while (en->vez) pthread_cond_wait(&en->acorda_escalonador, &en->trava_vez);
    pthread_mutex_unlock(&en->trava_vez);
}
static void trocar_para_escalonador(Enlace *en) {
    Tarefa *eu = en->tarefa_atual;
    pthread_mutex_lock(&en->trava_vez);
    en->vez = NULL;
    pthread_cond_signal(&en->acorda_escalonador);
    esperar_vez(en, eu);
    pthread_mutex_unlock(&en->trava_vez);
}
static void *tarefa_entrada(void *param) {
    TarefaThread *tt = param;
    Enlace *en = tt->en;
    if (setjmp(tt->fim) != 0) return NULL;
    pthread_mutex_lock(&en->trava_vez);
    esperar_vez(en, tt->tarefa);
    pthread_mutex_unlock(&en->trava_vez);
    tarefa_corpo(en);
    pthread_mutex_lock(&en->trava_vez);
    en->vez = NULL;
    pthread_cond_signal(&en->acorda_escalonador);
    pthread_mutex_unlock(&en->trava_vez);
    return NULL;
}
static void contexto_criar(Enlace *en, Tarefa *t) {
    TarefaThread *tt = xmalloc(en, sizeof *tt);
    pthread_attr_t attr;
    tt->en = en; tt->tarefa = t; tt->morrer = 0;
    t->ctx = tt;
    pthread_cond_init(&tt->acorda, NULL);
    pthread_attr_init(&attr);
    int falhou = pthread_attr_setstacksize(&attr, TAREFA_TAM_PILHA) != 0 ||
                 pthread_create(&tt->thread, &attr, tarefa_entrada, tt) != 0;
    pthread_attr_destroy(&attr);
    if (falhou) { pthread_cond_destroy(&tt->acorda); erro_fatal(en, "falha ao criar thread pra tarefa"); }
}
static void contexto_liberar(Enlace *en, Tarefa *t) {
    TarefaThread *tt = t->ctx;
    pthread_mutex_lock(&en->trava_vez);
    tt->morrer = 1;   /* sem efeito se a tarefa já terminou */
    pthread_cond_signal(&tt->acorda);
    pthread_mutex_unlock(&en->trava_vez);
    pthread_join(tt->thread, NULL);
    pthread_cond_destroy(&tt->acorda);
    xfree(tt);
}
static void escalonador_preparar(Enlace *en) {
    pthread_mutex_init(&en->trava_vez, NULL);
    pthread_cond_init(&en->acorda_escalonador, NULL);
}
static void escalonador_desfazer(Enlace *en) {
    pthread_cond_destroy(&en->acorda_escalonador);
    pthread_mutex_destroy(&en->trava_vez);
}
#endif

/* roda a chamada guardada na tarefa (setada pelo escalonador em 'tarefa_atual' logo antes
   de trocar pra cá — tanto na primeira vez quanto em toda retomada depois de um 'ceder')
   até ela terminar; quem chama (tarefa_entrada) devolve o controle pro escalonador */
static void tarefa_corpo(Enlace *en) {
    Tarefa *t = en->tarefa_atual;
    t->limite_pilha = AQUI_NA_PILHA - TAREFA_TAM_PILHA + TAREFA_FOLGA_PILHA;
    Value v = t->eh_principal ? chamar_funcao(en, t->chamada, en->globais, NULL, NULL, 0)
                               : avaliar(en, t->chamada, t->env);
    value_release(en, v);
    t->concluida = 1;
}

static Tarefa *tarefa_alocar_base(Enlace *en) {
    Tarefa *t = xmalloc(en, sizeof(Tarefa));
    memset(t, 0, sizeof(Tarefa));
    t->pilha_retorno = xmalloc(en, MAX_PROFUNDIDADE * sizeof(jmp_buf));
    t->valor_retorno = xmalloc(en, MAX_PROFUNDIDADE * sizeof(Value));
    t->pilha_excecao = xmalloc(en, MAX_PROFUNDIDADE * sizeof(jmp_buf));
    t->capturando = xmalloc(en, MAX_PROFUNDIDADE);
    t->valor_excecao = xmalloc(en, MAX_PROFUNDIDADE * sizeof(Value));
    contexto_criar(en, t);   /* por último: só uma tarefa com contexto entra na lista */
    t->seguinte = en->tarefas;
    if (en->tarefas) en->tarefas->anterior = t;
    en->tarefas = t;
    return t;
}
static Tarefa *tarefa_criar(Enlace *en, Node *chamada, Env *env) {
    Tarefa *t = tarefa_alocar_base(en);
    t->chamada = chamada;
    t->env = env;
    env_retain(env); /* a tarefa pode rodar bem depois de quem a criou já ter saído de escopo */
    return t;
}
static Node *ident_oculto(Enlace *en, int i, int linha) {
    char nome[24];
    snprintf(nome, sizeof nome, "tarefa:%d", i);   /* ':' não existe em nome de variável */
    Node *n = node_new(en, ND_IDENT, linha);
    n->str = xstrdup(en, nome);
    return n;
}
/* 'tarefa f(x)' calcula 'f' e 'x' já, e deixa pra depois só a chamada: a tarefa recebe os
   valores de quando foi agendada. Eles ficam num escopo próprio dela, e 'n->b' é a mesma chamada
   lendo desse escopo (montada uma vez por 'tarefa' do código). */
static void agendar_tarefa(Enlace *en, Node *n, Env *env) {
    Node *c = n->a;
    if (c->tipo != ND_CALL) { enfileirar_tarefa(en, tarefa_criar(en, c, env)); return; }
    int construtor = c->a->tipo == ND_IDENT && (eh_tag_construtora(c->a->str) || achar_tipo_decl(en, c->a->str));
    int metodo = c->a->tipo == ND_FIELD;
    if (!n->b) {
        Node *d = node_new(en, ND_CALL, c->linha);
        d->names = c->names;
        for (int i = 0; i < c->list_len; i++) list_add(en, &d->list, &d->list_len, ident_oculto(en, i, c->linha));
        Node *alvo = construtor ? c->a : ident_oculto(en, -1, c->linha);
        if (metodo) {
            d->a = node_new(en, ND_FIELD, c->a->linha);
            d->a->str = c->a->str;
            d->a->a = alvo;
        } else d->a = alvo;
        n->b = d;
    }
    int marca = en->tarefa_atual->n_vivos;
    Env *valores = abrir_escopo(en, env);
    if (!construtor) env_definir(en, valores, "tarefa:-1", avaliar(en, metodo ? c->a->a : c->a, env));
    for (int i = 0; i < c->list_len; i++) env_definir(en, valores, n->b->list[i]->str, avaliar(en, c->list[i], env));
    enfileirar_tarefa(en, tarefa_criar(en, n->b, valores));
    soltar_vivos(en, marca);
}
static Tarefa *tarefa_criar_principal(Enlace *en, Node *decl_principal) {
    Tarefa *t = tarefa_alocar_base(en);
    t->chamada = decl_principal;
    t->eh_principal = 1;
    return t;
}
static void tarefa_liberar(Enlace *en, Tarefa *t) {
    if (t->anterior) t->anterior->seguinte = t->seguinte; else en->tarefas = t->seguinte;
    if (t->seguinte) t->seguinte->anterior = t->anterior;
    xfree(t->pilha_retorno); xfree(t->valor_retorno);
    xfree(t->pilha_excecao); xfree(t->valor_excecao); xfree(t->capturando);
    xfree(t->vivos);
    env_release(en, t->env);
    contexto_liberar(en, t);
    xfree(t);
}

/* laço principal do escalonador: roda até a tarefa 'principal' terminar. Tarefas que cedem
   voltam pro fim da fila; tarefas que terminam são liberadas. As que sobram, inclusive a
   'principal', são de fechar(). */
static void escalonador_rodar(Enlace *en, Tarefa *principal) {
    enfileirar_tarefa(en, principal);
    while (!principal->concluida) {
        Tarefa *prox = desenfileirar_tarefa(en);
        if (!prox) break; /* fila vazia sem 'principal' concluída não deveria acontecer */
        en->tarefa_atual = prox;
        trocar_para(en, prox);
        en->tarefa_atual = NULL;
        if (en->encerrando) return;
        if (prox->concluida) { if (prox != principal) tarefa_liberar(en, prox); }
        else enfileirar_tarefa(en, prox);
    }
}

#ifdef _WIN32
/* troca os argumentos, que chegam na página de código do sistema, pelos originais em UTF-8 */
static void argumentos_utf8(int argc, char **argv) {
    int n = 0;
    wchar_t **w = CommandLineToArgvW(GetCommandLineW(), &n);
    if (!w) return;
    for (int i = 0; n == argc && i < n; i++) {   /* n difere se a libc expandiu um '*' */
        int tam = WideCharToMultiByte(CP_UTF8, 0, w[i], -1, NULL, 0, NULL, NULL);
        if (tam <= 0) continue;
        char *utf8 = malloc((size_t)tam);
        if (!utf8) break;
        argv[i] = utf8;
        WideCharToMultiByte(CP_UTF8, 0, w[i], -1, argv[i], tam, NULL, NULL);
    }
    LocalFree(w);
}
#endif

static _Noreturn void encerrar(Enlace *en, int codigo_saida) {
    en->codigo = codigo_saida;
    if (!en->tarefa_atual) longjmp(en->fim, 1);
    en->encerrando = 1;   /* está na pilha da tarefa: quem encerra é o escalonador, na dele */
    for (;;) trocar_para_escalonador(en);
}

/* do arquivo ao código de saída */
static int rodar(Enlace *en, const char *arquivo, int biblioteca) {
    /* registra o arquivo raiz na pilha/cache de importação ANTES de parseá-lo, senão um
       'importar' que forma ciclo de volta pro próprio arquivo raiz não seria detectado
       (só arquivos que passaram por mesclar_importado ficavam na pilha) */
    pilha_importacao_push(en, arquivo);
    normalizar_caminho(en->pilha_importacao[0]);
    en->arquivo_atual = registrar_arquivo(en, en->pilha_importacao[0]);
    char *fonte = ler_arquivo(en, arquivo, 0);
    conferir_utf8(en, fonte);
    Tokens toks = lexar(en, fonte, 1);
    Node *programa = parse(en, toks);
    en->n_pilha_importacao--;

    en->globais = env_new(en, NULL);
    en->estado_aleatorio = (uint64_t)builtin_agora_ms(en, NULL, 0).ival ^ (uint64_t)(uintptr_t)en;
    for (const BuiltinDef *b = BUILTINS; b->nome; b++) {
        Value f = {0}; f.tipo = V_BUILTIN; f.builtin = b->fn;
        env_definir(en, en->globais, b->nome, f);
    }

    Node *principal = NULL;
    for (int i = 0; i < programa->list_len; i++) {
        Node *d = programa->list[i];
        if (d->tipo == ND_FUNC_DECL && d->dono) {
            CRESCER(en->metodos_decls, en->n_metodos_decls, en->cap_metodos_decls);
            en->metodos_decls[en->n_metodos_decls++] = d;
        } else if (d->tipo == ND_FUNC_DECL) {
            Value f = {0}; f.tipo = V_FUNC; f.func_decl = d; f.closure = en->globais; env_retain(en->globais);
            env_definir(en, en->globais, d->str, f);
            if (strcmp(d->str, "principal") == 0) principal = d;
        } else if (d->tipo == ND_TIPO_DECL) {
            CRESCER(en->decls_tipos, en->n_decls_tipos, en->cap_decls_tipos);
            en->decls_tipos[en->n_decls_tipos++] = d;
        }
    }
    if (!principal && !biblioteca) {
        const char *falta = "função 'principal' não encontrada";
        if (en->modo == EXECUTAR) erro_fatal(en, "%s", falta);
        diagnosticar(en, "E6005", 1, falta);
    }

    checar_programa(en, programa);
    if (en->modo != EXECUTAR) terminar_verificacao(en);
    if (en->n_diagnosticos > 0) {
        fprintf(en->erros, "%d erro(s) de tipo -- o programa não foi executado:\n", en->n_diagnosticos);
        for (int i = 0; i < en->n_diagnosticos; i++) fprintf(en->erros, "  linha %d: %s\n", en->diagnosticos[i].linha, en->diagnosticos[i].mensagem);
        return 1;
    }

    escalonador_preparar(en);
    en->escalonador_pronto = 1;
    escalonador_rodar(en, tarefa_criar_principal(en, principal));
    return en->codigo;
}

/* devolve tudo que a instância ainda tem */
static void fechar(Enlace *en) {
    for (Tarefa *t = en->tarefas; t; ) {
        Tarefa *seguinte = t->seguinte;
        contexto_liberar(en, t);
        t = seguinte;
    }
    if (en->escalonador_pronto) escalonador_desfazer(en);
    if (en->arquivo_aberto) fclose(en->arquivo_aberto);
    for (Bloco *b = en->blocos.prox; b != &en->blocos; ) {
        Bloco *prox = b->prox;
        free(b);
        b = prox;
    }
    free(en);
}

/* Executa ou confere um arquivo numa instância nova e devolve o código de saída. Erros vão para
   'erros'; nenhum encerra o processo. 'biblioteca': o arquivo é um módulo, sem 'principal'. */
static int enlace_rodar(const char *arquivo, Modo modo, int biblioteca, FILE *saida, FILE *erros) {
    Enlace *en = calloc(1, sizeof *en);
    if (!en) { fprintf(erros, "erro: sem memória\n"); return modo == EXECUTAR ? 1 : 2; }
    en->modo = modo; en->saida = saida; en->erros = erros;
    en->blocos.ant = en->blocos.prox = &en->blocos;
    en->base_pilha_analise = AQUI_NA_PILHA;
    if (setjmp(en->fim) == 0) en->codigo = rodar(en, arquivo, biblioteca);
    int codigo = en->codigo;
    fechar(en);
    return codigo;
}

static int uso(const char *programa, int codigo) {
    fprintf(stderr, "uso: %s <arquivo.enlace>\n"
                    "     %s --verificar [--biblioteca] [--formato json] <arquivo.enlace>\n"
                    "     %s --versao\n", programa, programa, programa);
    return codigo;
}

int main(int argc, char **argv) {
#ifdef _WIN32
    /* sem isso, o console do Windows mostra acentos como lixo (Ã©, Ã¡ etc.)
       porque o cmd/PowerShell por padrão usa CP850/1252, não UTF-8 */
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    argumentos_utf8(argc, argv);
#endif
    Modo modo = EXECUTAR;
    const char *arquivo = argc == 2 ? argv[1] : NULL;
    int biblioteca = 0;   /* conferir um módulo, que não precisa de 'principal' */
    if (argc == 2 && (strcmp(argv[1], "--versao") == 0 || strcmp(argv[1], "--versão") == 0)) { printf("Enlace " ENLACE_VERSAO "\n"); return 0; }
    if (argc >= 2 && strcmp(argv[1], "--verificar") == 0) {
        modo = VERIFICAR_TEXTO;
        arquivo = NULL;
        for (int i = 2; i < argc; i++) {
            if (strcmp(argv[i], "--biblioteca") == 0) biblioteca = 1;
            else if (strcmp(argv[i], "--formato") == 0 && i + 1 < argc && strcmp(argv[i + 1], "json") == 0) { modo = VERIFICAR_JSON; i++; }
            else if (strncmp(argv[i], "--", 2) == 0 || arquivo) return uso(argv[0], 2);
            else arquivo = argv[i];
        }
    }
    if (!arquivo) return uso(argv[0], modo == EXECUTAR ? 1 : 2);
    return enlace_rodar(arquivo, modo, biblioteca, stdout, stderr);
}

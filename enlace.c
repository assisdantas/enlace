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

/* ---------------- utilitários genéricos ---------------- */

/* o que 'enlace' faz com o programa: executar, ou só conferir (--verificar) */
static enum { EXECUTAR, VERIFICAR_TEXTO, VERIFICAR_JSON } modo = EXECUTAR;

/* encerra por um motivo que não é defeito do programa conferido */
static _Noreturn void sem_memoria(void) {
    fprintf(stderr, "erro: sem memória\n");
    exit(modo == EXECUTAR ? 1 : 2);
}
static void *xmalloc(size_t n) {
    void *p = malloc(n);
    if (!p) sem_memoria();
    return p;
}
static void *xrealloc(void *p, size_t n) {
    void *q = realloc(p, n);
    if (!q) sem_memoria();
    return q;
}
static char *xstrdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *p = xmalloc(n);
    memcpy(p, s, n);
    return p;
}
static char *xstrndup(const char *s, size_t n) {
    char *p = xmalloc(n + 1);
    memcpy(p, s, n);
    p[n] = 0;
    return p;
}

/* garante espaço pra mais um item em 'v' (n usados, cap reservados) */
#define CRESCER(v, n, cap) \
    do { \
        if ((n) >= (cap)) { (cap) = (cap) ? (cap) * 2 : 16; (v) = xrealloc((v), (size_t)(cap) * sizeof *(v)); } \
    } while (0)

static _Noreturn void erro_fatal(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "erro: ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
    exit(1);
}

/* ---------------- diagnósticos ----------------
   Erros achados antes de executar: do lexador, do parser, dos módulos e do checador de tipos. Cada
   mensagem tem um código fixo, que ferramentas podem guardar: E1 escrita do código, E2 sintaxe, E3
   nomes, E4 tipos, E5 chamadas, E6 módulos e programa. Um código nunca muda de sentido nem é
   reaproveitado. A lista fica em projeto/ferramentas/CODIGOS.md, gerada por testes/paginas.py. */
#define MAX_DIAGNOSTICOS 256
typedef struct { const char *codigo; int arquivo, linha; char *mensagem; } Diagnostico;
static Diagnostico diagnosticos[MAX_DIAGNOSTICOS]; static int n_diagnosticos = 0;
static char **arquivos_fonte; static int n_arquivos_fonte = 0, cap_arquivos_fonte = 0;
static int arquivo_atual = 0;   /* arquivo em leitura ou da declaração em conferência */

static int registrar_arquivo(const char *caminho) {
    for (int i = 0; i < n_arquivos_fonte; i++) if (strcmp(arquivos_fonte[i], caminho) == 0) return i;
    CRESCER(arquivos_fonte, n_arquivos_fonte, cap_arquivos_fonte);
    arquivos_fonte[n_arquivos_fonte] = xstrdup(caminho);
    return n_arquivos_fonte++;
}
static void diagnosticar(const char *codigo, int linha, const char *mensagem) {
    if (n_diagnosticos >= MAX_DIAGNOSTICOS) return;
    if (modo != EXECUTAR)   /* um módulo importado duas vezes é conferido duas vezes */
        for (int i = 0; i < n_diagnosticos; i++) {
            Diagnostico *d = &diagnosticos[i];
            if (d->arquivo == arquivo_atual && d->linha == linha && strcmp(d->mensagem, mensagem) == 0) return;
        }
    diagnosticos[n_diagnosticos++] = (Diagnostico){ codigo, arquivo_atual, linha, xstrdup(mensagem) };
}

/* tamanho do caractere UTF-8 que começa em 's', ou 0 se os bytes não formam um */
static int tamanho_utf8(const unsigned char *s) {
    int n = s[0] < 0x80 ? 1 : s[0] >= 0xC2 && s[0] <= 0xDF ? 2 : (s[0] & 0xF0) == 0xE0 ? 3 : s[0] >= 0xF0 && s[0] <= 0xF4 ? 4 : 0;
    for (int i = 1; i < n; i++) if ((s[i] & 0xC0) != 0x80) return 0;
    if ((s[0] == 0xE0 && s[1] < 0xA0) || (s[0] == 0xED && s[1] > 0x9F)) return 0;
    if ((s[0] == 0xF0 && s[1] < 0x90) || (s[0] == 0xF4 && s[1] > 0x8F)) return 0;
    return n;
}
static void imprimir_json(const char *texto) {
    putchar('"');
    for (const unsigned char *s = (const unsigned char *)texto; *s; ) {
        int n = tamanho_utf8(s);
        if (n == 0) { fputs("\\ufffd", stdout); s++; continue; }   /* JSON não aceita bytes soltos */
        if (*s == '"' || *s == '\\') { putchar('\\'); putchar(*s); }
        else if (*s < 0x20) printf("\\u%04x", (unsigned)*s);
        else fwrite(s, 1, (size_t)n, stdout);
        s += n;
    }
    putchar('"');
}
/* mostra o que a conferência achou, por arquivo e linha, e encerra */
static _Noreturn void terminar_verificacao(void) {
    for (int i = 1; i < n_diagnosticos; i++) {   /* ordenação estável; são poucos */
        Diagnostico d = diagnosticos[i];
        int j = i;
        for (; j > 0; j--) {
            Diagnostico *a = &diagnosticos[j - 1];
            if (a->arquivo < d.arquivo || (a->arquivo == d.arquivo && a->linha <= d.linha)) break;
            diagnosticos[j] = *a;
        }
        diagnosticos[j] = d;
    }
    if (modo == VERIFICAR_JSON) {
        printf("{\"formato\":1,\"versao\":\"" ENLACE_VERSAO "\",\"arquivos\":[");
        for (int i = 0; i < n_arquivos_fonte; i++) { if (i) putchar(','); imprimir_json(arquivos_fonte[i]); }
        printf("],\"diagnosticos\":[");
        for (int i = 0; i < n_diagnosticos; i++) {
            Diagnostico *d = &diagnosticos[i];
            printf("%s{\"codigo\":\"%s\",\"severidade\":\"erro\",\"arquivo\":%d,\"linha\":%d,\"mensagem\":", i ? "," : "", d->codigo, d->arquivo, d->linha);
            imprimir_json(d->mensagem);
            putchar('}');
        }
        printf("]}\n");
    } else {
        for (int i = 0; i < n_diagnosticos; i++) {
            Diagnostico *d = &diagnosticos[i];
            fprintf(stderr, "%s:%d: %s: %s\n", arquivos_fonte[d->arquivo], d->linha, d->codigo, d->mensagem);
        }
        if (n_diagnosticos) fprintf(stderr, "%d erro(s) encontrado(s).\n", n_diagnosticos);
        else printf("Nenhum erro encontrado.\n");
    }
    exit(n_diagnosticos ? 1 : 0);
}
/* erro que impede de continuar a leitura do programa */
static _Noreturn void erro_fonte(const char *codigo, int linha, const char *fmt, ...) {
    char corpo[2048];
    va_list ap;
    va_start(ap, fmt); vsnprintf(corpo, sizeof corpo, fmt, ap); va_end(ap);
    if (modo == EXECUTAR) erro_fatal("linha %d: %s", linha, corpo);
    diagnosticar(codigo, linha, corpo);
    terminar_verificacao();
}
/* o mesmo, para um arquivo que não dá para usar. 'linha' é a do 'importar', ou 0 no arquivo principal */
static _Noreturn void erro_arquivo(const char *codigo, int linha, const char *fmt, const char *caminho) {
    if (modo != EXECUTAR && linha > 0) erro_fonte(codigo, linha, fmt, caminho);
    if (modo == EXECUTAR) erro_fatal(fmt, caminho);
    fprintf(stderr, "erro: "); fprintf(stderr, fmt, caminho); fprintf(stderr, "\n");
    exit(2);
}

/* Parser, renomeação de módulos e checador são recursivos e rodam na pilha do processo (a
   menor é a do Windows, 2 MB). Código aninhado demais vira erro claro antes de estourá-la. */
#define PILHA_ANALISE (700 * 1024)
/* Endereço do quadro atual na pilha C. Não serve o de uma variável local: o AddressSanitizer pode
   mover as variáveis para fora da pilha. */
#define AQUI_NA_PILHA ((uintptr_t)__builtin_frame_address(0))
static uintptr_t base_pilha_analise;
static void checar_aninhamento(int linha) {
    uintptr_t aqui = AQUI_NA_PILHA;
    if (aqui < base_pilha_analise && base_pilha_analise - aqui > PILHA_ANALISE)
        erro_fonte("E2001", linha, "código aninhado demais");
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

static void tokens_push(Tokens *t, TipoToken tipo, const char *texto, int linha) {
    if (t->len >= t->cap) {
        t->cap = t->cap ? t->cap * 2 : 64;
        t->itens = xrealloc(t->itens, t->cap * sizeof(Token));
    }
    t->itens[t->len].tipo = tipo;
    t->itens[t->len].texto = texto ? xstrdup(texto) : NULL;
    t->itens[t->len].linha = linha;
    t->len++;
}

typedef struct { const char *palavra; TipoToken tipo; } Keyword;
static Keyword KEYWORDS[] = {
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
static void tokens_push_numero(Tokens *t, TipoToken tipo, const char *ini, size_t n, int linha) {
    char *txt = xmalloc(n + 1); size_t k = 0;
    for (size_t i = 0; i < n; i++) if (ini[i] != '_') txt[k++] = ini[i];
    txt[k] = 0;
    tokens_push(t, tipo, txt, linha);
    free(txt);
}

/* Um arquivo salvo em outra codificação (comum no Windows) teria os textos estragados na saída. */
static void conferir_utf8(const char *fonte) {
    int linha = 1;
    for (const unsigned char *s = (const unsigned char *)fonte; *s; ) {
        int n = tamanho_utf8(s);
        if (n == 0) erro_fonte("E1011", linha, "o arquivo precisa ser salvo em UTF-8");
        if (*s == '\n') linha++;
        s += n;
    }
}

static Tokens lexar(const char *fonte, int linha) {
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
                if (topo + 1 >= 256) erro_fonte("E1001", linha, "indentação profunda demais");
                pilha[++topo] = indent;
                tokens_push(&toks, T_INDENT, NULL, linha);
            }
            while (indent < pilha[topo]) {
                topo--;
                tokens_push(&toks, T_DEDENT, NULL, linha);
            }
            if (indent != pilha[topo]) erro_fonte("E1002", linha, "indentação inconsistente");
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
                    tokens_push_numero(&toks, T_DEC, ini, p - ini, linha);
                } else {
                    tokens_push_numero(&toks, T_INT, ini, p - ini, linha);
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
                if (!*p) erro_fonte("E1003", linha_ini, "texto sem aspas de fechamento");
                char *txt = xstrndup(ini, p - ini);
                tokens_push(&toks, T_STR, txt, linha_ini);
                free(txt);
                p++;
                continue;
            }
            if (isalpha((unsigned char)*p) || *p == '_' || (unsigned char)*p >= 0x80) {
                const char *ini = p;
                while (isalnum((unsigned char)*p) || *p == '_' || (unsigned char)*p >= 0x80) p++;
                char *txt = xstrndup(ini, p - ini);
                TipoToken kw = T_IDENT;
                for (Keyword *k = KEYWORDS; k->palavra; k++) {
                    if (strcmp(k->palavra, txt) == 0) { kw = k->tipo; break; }
                }
                tokens_push(&toks, kw, kw == T_IDENT ? txt : NULL, linha);
                free(txt);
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
                    tokens_push(&toks, ops[i].t, NULL, linha);
                    p += l; achou = 1; break;
                }
            }
            if (!achou) erro_fonte("E1004", linha, "caractere inesperado '%c'", *p);
        }

        if (profundidade_parenteses > 0 && *p == '\n') {
            /* dentro de () ou []: quebra de linha é só um separador visual —
               não fecha a linha lógica, não emite NEWLINE nem indenta de novo */
            p++; linha++;
            continue;
        }
        tokens_push(&toks, T_NEWLINE, NULL, linha);
        if (*p == '\n') { p++; linha++; }
    }
    while (topo > 0) { topo--; tokens_push(&toks, T_DEDENT, NULL, linha); }
    tokens_push(&toks, T_EOF, NULL, linha);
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

static Node *node_new(NodeType tipo, int linha) {
    Node *n = xmalloc(sizeof(Node));
    memset(n, 0, sizeof(Node));
    n->tipo = tipo;
    n->linha = linha;
    n->arquivo = arquivo_atual;
    return n;
}
static void list_add(Node ***list, int *len, Node *item) {
    *list = xrealloc(*list, (*len + 1) * sizeof(Node *));
    (*list)[*len] = item;
    (*len)++;
}
static void names_add(char ***names, int *len, char *nome) {
    *names = xrealloc(*names, (*len + 1) * sizeof(char *));
    (*names)[*len] = nome;
    (*len)++;
}

/* ---------------- parser ---------------- */

typedef struct { Token *t; int len; int pos; } Parser;

static Token *pk(Parser *p) { return &p->t[p->pos]; }
static int checa(Parser *p, TipoToken t) { return pk(p)->tipo == t; }
static Token *avanca(Parser *p) { Token *tok = &p->t[p->pos]; if (tok->tipo != T_EOF) p->pos++; return tok; }
static Token *espera(Parser *p, TipoToken t, const char *desc) {
    if (!checa(p, t)) erro_fonte("E2002", pk(p)->linha, "esperado %s", desc);
    return avanca(p);
}
static void pula_newlines(Parser *p) { while (checa(p, T_NEWLINE)) avanca(p); }

static char *ler_arquivo(const char *caminho, int linha);
static FILE *abrir_arquivo(const char *caminho, const char *modo);
static int eh_tag_construtora(const char *nome);

static Node *parse_expressao(Parser *p);
static Node **parse_bloco(Parser *p, int *out_len);
static Node **parse_corpo(Parser *p, int *out_len);
static Node *parse_instrucao(Parser *p);
static Node *parse_primaria(Parser *p);
static Node *parse_unaria(Parser *p);
static Node *parse_se_continuacao(Parser *p);
static Node *parse_func_lit(Parser *p);

static Tipo *tipo_new(TipoBase base) {
    Tipo *t = xmalloc(sizeof(Tipo));
    memset(t, 0, sizeof(Tipo));
    t->base = base;
    return t;
}

/* parâmetros genéricos ('T', 'U') do 'tipo Nome<T, U>(...)' sendo parseado no momento —
   usados só enquanto os CAMPOS desse tipo são parseados (ver parse_tipo_decl), pra 'T'
   virar TB_DESCONHECIDO (compatível com qualquer coisa) em vez de um TB_NOMEADO literal
   "T" que nunca bateria com tipo real nenhum. Não se estende a métodos declarados
   separadamente com 'em Nome' — limitação conhecida, ver LINGUAGEM.md. */
static char **generic_params_ativos;
static int n_generic_params_ativos = 0, cap_generic_params_ativos = 0;
/* todo nome já usado como parâmetro genérico: em método ('em Pilha') ele aparece fora da
   declaração do tipo, e não pode ser acusado de tipo inexistente */
static char **nomes_genericos;
static int n_nomes_genericos = 0, cap_nomes_genericos = 0;
static void generic_param_ativar(const char *nome) {
    CRESCER(generic_params_ativos, n_generic_params_ativos, cap_generic_params_ativos);
    generic_params_ativos[n_generic_params_ativos++] = xstrdup(nome);
    CRESCER(nomes_genericos, n_nomes_genericos, cap_nomes_genericos);
    nomes_genericos[n_nomes_genericos++] = xstrdup(nome);
}
static int eh_generic_param_ativo(const char *nome) {
    for (int i = 0; i < n_generic_params_ativos; i++) if (strcmp(generic_params_ativos[i], nome) == 0) return 1;
    return 0;
}

static int eh_alias_importado(const char *nome);
static char *nome_qualificado(const char *apelido, const char *nome);

static Tipo *parse_tipo(Parser *p) {
    checar_aninhamento(pk(p)->linha);
    char *nome = xstrdup(espera(p, T_IDENT, "nome de tipo")->texto);
    if (strcmp(nome, "Função") == 0) { free(nome); nome = xstrdup("Funcao"); }
    if (checa(p, T_PONTO) && eh_alias_importado(nome)) {   /* 'apelido.Tipo' */
        avanca(p);
        char *q = nome_qualificado(nome, espera(p, T_IDENT, "nome de tipo")->texto);
        free(nome); nome = q;
    }

    if (checa(p, T_MENOR)) {
        avanca(p);
        Tipo *p1 = parse_tipo(p);
        Tipo *p2 = NULL;
        if (checa(p, T_VIRGULA)) { avanca(p); p2 = parse_tipo(p); }
        espera(p, T_MAIOR, "'>' fechando tipo genérico");
        TipoBase base = strcmp(nome, "Lista") == 0 ? TB_LISTA
                       : strcmp(nome, "Opcional") == 0 ? TB_OPCIONAL
                       : strcmp(nome, "Resultado") == 0 ? TB_RESULTADO
                       : TB_NOMEADO;
        Tipo *r = tipo_new(base);
        r->p1 = p1; r->p2 = p2; r->nome = nome;
        return r;
    }
    if (strcmp(nome, "decimal") == 0) {
        if (checa(p, T_ABRE_P)) {
            avanca(p);
            espera(p, T_INT, "precisão do decimal");
            espera(p, T_VIRGULA, "','");
            espera(p, T_INT, "escala do decimal");
            espera(p, T_FECHA_P, "')'");
        }
        free(nome);
        return tipo_new(TB_DECIMAL);
    }
    if (strcmp(nome, "inteiro") == 0 || strcmp(nome, "inteiro32") == 0 || strcmp(nome, "inteiro64") == 0) {
        free(nome); return tipo_new(TB_INT);
    }
    if (strcmp(nome, "texto") == 0) { free(nome); return tipo_new(TB_TEXTO); }
    if (strcmp(nome, "booleano") == 0) { free(nome); return tipo_new(TB_BOOLEANO); }
    if (eh_generic_param_ativo(nome)) { free(nome); return tipo_new(TB_DESCONHECIDO); }
    /* tipo nomeado (struct definida pelo usuário) */
    Tipo *r = tipo_new(TB_NOMEADO);
    r->nome = nome;
    return r;
}

static Node *parse_padrao(Parser *p) {
    int linha = pk(p)->linha;
    checar_aninhamento(linha);
    if (checa(p, T_INT) || checa(p, T_DEC) || checa(p, T_STR) || checa(p, T_VERDADEIRO) || checa(p, T_FALSO)) {
        Node *n = node_new(ND_PAT_LITERAL, linha);
        n->a = parse_primaria(p);
        return n;
    }
    if (checa(p, T_MENOS) && (p->t[p->pos + 1].tipo == T_INT || p->t[p->pos + 1].tipo == T_DEC)) {
        Node *n = node_new(ND_PAT_LITERAL, linha);
        n->a = parse_unaria(p);
        return n;
    }
    Token *id = espera(p, T_IDENT, "identificador de padrão");
    if (strcmp(id->texto, "_") == 0) return node_new(ND_PAT_WILDCARD, linha);
    if (checa(p, T_ABRE_P)) {
        avanca(p);
        Node *n = node_new(ND_PAT_CTOR, linha);
        n->str = xstrdup(id->texto);
        if (!checa(p, T_FECHA_P)) {
            list_add(&n->list, &n->list_len, parse_padrao(p));
            while (checa(p, T_VIRGULA)) { avanca(p); list_add(&n->list, &n->list_len, parse_padrao(p)); }
        }
        espera(p, T_FECHA_P, "')'");
        return n;
    }
    /* 'Nada'/'Algo'/'Ok'/'Erro' sem parênteses é o construtor, com qualquer conteúdo (bval) —
       não uma variável nova com esse nome, que casaria com tudo */
    int construtor = eh_tag_construtora(id->texto);
    Node *n = node_new(construtor ? ND_PAT_CTOR : ND_PAT_BIND, linha);
    n->str = xstrdup(id->texto);
    n->bval = construtor;
    return n;
}

static Node *parse_declaracao_topo(Parser *p);
static Node *parse(Tokens toks);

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
/* apelidos dos arquivos em leitura; os do arquivo atual vão de 'inicio_aliases' em diante, e os
   anteriores são de quem o importa, que ele não enxerga */
static char **aliases_importados; static int n_aliases_importados = 0, cap_aliases_importados = 0;
static int inicio_aliases = 0;
static char **pilha_importacao; static int n_pilha_importacao = 0, cap_pilha_importacao = 0;
static void pilha_importacao_push(const char *caminho) {
    CRESCER(pilha_importacao, n_pilha_importacao, cap_pilha_importacao);
    pilha_importacao[n_pilha_importacao++] = xstrdup(caminho);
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
static char *caminho_importado(const char *de, const char *caminho) {
    size_t pasta = tamanho_raiz(de);
    for (size_t i = pasta; de[i]; i++) if (eh_separador(de[i])) pasta = i + 1;
    if (tamanho_raiz(caminho)) pasta = 0;
    size_t tam = pasta + strlen(caminho) + 1;
    char *r = xmalloc(tam);
    snprintf(r, tam, "%.*s%s", (int)pasta, de, caminho);
    normalizar_caminho(r);
    return r;
}

static int eh_alias_importado(const char *nome) {
    for (int i = inicio_aliases; i < n_aliases_importados; i++) if (strcmp(aliases_importados[i], nome) == 0) return 1;
    return 0;
}
static char *nome_qualificado(const char *apelido, const char *nome) {
    size_t tam = strlen(apelido) + strlen(nome) + 2;
    char *r = xmalloc(tam);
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

static char *nome_privado(const char *apelido, const char *nome) {
    size_t tam = strlen(apelido) + strlen(nome) + 3;
    char *r = xmalloc(tam);
    snprintf(r, tam, "%s::%s", apelido, nome);
    return r;
}
static const char *nome_novo(const Renomeacao *r, const char *nome) {
    for (int i = 0; i < r->n; i++) if (strcmp(r->de[i], nome) == 0) return r->para[i];
    return NULL;
}
static void trocar_nome(char **nome, const Renomeacao *r) {
    const char *novo = *nome ? nome_novo(r, *nome) : NULL;
    if (novo) { free(*nome); *nome = xstrdup(novo); }
}
/* troca, num Tipo e nos seus parâmetros, os nomes do arquivo importado pelos novos */
static void renomear_tipo(Tipo *t, const Renomeacao *r) {
    if (!t) return;
    if (t->base == TB_NOMEADO) trocar_nome(&t->nome, r);
    renomear_tipo(t->p1, r);
    renomear_tipo(t->p2, r);
}

/* variáveis locais visíveis no ponto atual da renomeação: escondem uma função de mesmo nome */
static char **sombras; static int n_sombras = 0, cap_sombras = 0;
static void sombra_push(char *nome) { CRESCER(sombras, n_sombras, cap_sombras); sombras[n_sombras++] = nome; }
static int eh_sombra(const char *nome) {
    for (int i = n_sombras - 1; i >= 0; i--) if (strcmp(sombras[i], nome) == 0) return 1;
    return 0;
}
static void sombras_do_padrao(Node *pat) {
    if (pat->tipo == ND_PAT_BIND) sombra_push(pat->str);
    for (int i = 0; i < pat->list_len; i++) sombras_do_padrao(pat->list[i]);
}
static void renomear_nos(Node *n, const Renomeacao *r);
static void renomear_lista(Node **itens, int len, const Renomeacao *r) {
    for (int i = 0; i < len; i++) renomear_nos(itens[i], r);
}
/* mesma troca no código, respeitando o escopo das variáveis locais */
static void renomear_nos(Node *n, const Renomeacao *r) {
    if (!n) return;
    checar_aninhamento(n->linha);
    int marca = n_sombras;
    renomear_tipo(n->tipo1, r);
    for (int i = 0; i < n->tipos_lista_len; i++) renomear_tipo(n->tipos_lista[i], r);
    switch (n->tipo) {
        case ND_IDENT:
            if (!eh_tag_construtora(n->str) && !eh_sombra(n->str)) trocar_nome(&n->str, r);
            return;
        case ND_FIELD:
            /* 'apelido.nome' vira um identificador só, "apelido.nome", e segue o despacho de
               função e de tipo que já existe: o apelido não é um valor em tempo de execução.
               Uma variável local com o nome do apelido o esconde. */
            if (r->apelidos && n->a->tipo == ND_IDENT && eh_alias_importado(n->a->str) && !eh_sombra(n->a->str)) {
                char *q = nome_qualificado(n->a->str, n->str);
                free(n->str);
                n->str = q;
                n->tipo = ND_IDENT;
                n->a = NULL;
                return;
            }
            renomear_nos(n->a, r);
            break;
        case ND_FUNC_DECL: case ND_FUNC_LIT:
            for (int i = 0; i < n->names_len; i++) {
                if (n->defaults) renomear_nos(n->defaults[i], r);
                sombra_push(n->names[i]);
            }
            renomear_lista(n->list, n->list_len, r);
            break;
        case ND_VAR_DECL:
            renomear_nos(n->a, r);
            sombra_push(n->str);   /* vale até o fim do bloco que contém a declaração */
            return;
        case ND_FOREACH:
            renomear_nos(n->a, r);
            sombra_push(n->str);
            renomear_lista(n->list, n->list_len, r);
            break;
        case ND_TRY:
            renomear_lista(n->list, n->list_len, r);
            n_sombras = marca;
            sombra_push(n->str);
            renomear_lista(n->b->list, n->b->list_len, r);
            break;
        case ND_MATCH_CASE:
            sombras_do_padrao(n->a);
            renomear_nos(n->b, r);
            renomear_lista(n->list, n->list_len, r);
            break;
        case ND_IF:
            renomear_nos(n->a, r);
            renomear_lista(n->list, n->list_len, r);
            n_sombras = marca;
            renomear_nos(n->b, r);
            break;
        default:
            renomear_nos(n->a, r);
            renomear_nos(n->b, r);
            renomear_lista(n->list, n->list_len, r);
            break;
    }
    n_sombras = marca;
}

static void mesclar_importado(Node *prog, const char *pedido, const char *apelido, int linha) {
    const char *de = pilha_importacao[n_pilha_importacao - 1];
    char *caminho = caminho_importado(de, pedido);
    for (int i = 0; i < n_pilha_importacao; i++)
        if (strcmp(pilha_importacao[i], caminho) == 0) erro_arquivo("E6001", linha, "importação cíclica envolvendo '%s'", caminho);
    FILE *f = abrir_arquivo(caminho, "rb");
    if (!f && modo == EXECUTAR) erro_fatal("%s, linha %d: não foi possível abrir '%s'", de, linha, caminho);
    if (!f) erro_arquivo("E6002", linha, "não foi possível abrir '%s'", caminho);
    fclose(f);
    char *fonte = ler_arquivo(caminho, linha);
    pilha_importacao_push(caminho);
    int arquivo_de_quem_importa = arquivo_atual;
    arquivo_atual = registrar_arquivo(caminho);
    free(caminho);
    conferir_utf8(fonte);
    Tokens toks = lexar(fonte, 1);
    free(fonte);
    int inicio_de_quem_importa = inicio_aliases;
    inicio_aliases = n_aliases_importados;
    Node *sub = parse(toks);
    while (n_aliases_importados > inicio_aliases) free(aliases_importados[--n_aliases_importados]);
    inicio_aliases = inicio_de_quem_importa;
    CRESCER(aliases_importados, n_aliases_importados, cap_aliases_importados);
    aliases_importados[n_aliases_importados++] = xstrdup(apelido);
    n_pilha_importacao--;

    /* métodos ficam de fora: são acessados pela instância, nunca por nome livre. Os nomes são
       cópias, porque o laço seguinte troca os originais. */
    Renomeacao r = {0};
    for (int i = 0; i < sub->list_len; i++) {
        Node *d = sub->list[i];
        if (d->tipo == ND_FUNC_DECL && d->dono) continue;
        CRESCER(r.de, r.n, r.cap_de);
        CRESCER(r.para, r.n, r.cap_para);
        r.de[r.n] = xstrdup(d->str);
        r.para[r.n++] = d->bval ? nome_privado(apelido, d->str) : nome_qualificado(apelido, d->str);
    }
    for (int i = 0; i < sub->list_len; i++) {
        Node *d = sub->list[i];
        renomear_nos(d, &r);
        if (d->tipo == ND_FUNC_DECL && d->dono) trocar_nome(&d->dono, &r);
        else trocar_nome(&d->str, &r);
        list_add(&prog->list, &prog->list_len, d);
    }
    arquivo_atual = arquivo_de_quem_importa;
    for (int i = 0; i < r.n; i++) { free(r.de[i]); free(r.para[i]); }
    free(r.de); free(r.para);
}

static void parse_importar(Parser *p, Node *prog) {
    avanca(p); /* importar */
    Token *caminho_tok = espera(p, T_STR, "caminho do arquivo (texto)");
    espera(p, T_COMO, "'como'");
    Token *apelido_tok = espera(p, T_IDENT, "apelido do módulo");
    espera(p, T_NEWLINE, "quebra de linha");
    mesclar_importado(prog, caminho_tok->texto, apelido_tok->texto, caminho_tok->linha);
}

static Node *parse_programa(Parser *p) {
    Node *prog = node_new(ND_PROGRAM, 1);
    pula_newlines(p);
    while (!checa(p, T_EOF)) {
        if (checa(p, T_IMPORTAR)) parse_importar(p, prog);
        else {
            Node *d = parse_declaracao_topo(p);
            if (n_aliases_importados > inicio_aliases) renomear_nos(d, &(Renomeacao){ .apelidos = 1 });
            list_add(&prog->list, &prog->list_len, d);
        }
        pula_newlines(p);
    }
    return prog;
}

/* lista de parâmetros: 'nome : tipo [= default]' repetido por vírgula, com um opcional
   '...' antes do ÚLTIMO nome marcando parâmetro variádico (coleta o resto dos argumentos
   posicionais numa Lista<tipo_declarado>). Compartilhado por 'func nome(...)' de topo e
   por lambdas 'func(...)'. */
static void parse_parametros(Parser *p, Node *n) {
    if (checa(p, T_FECHA_P)) return;
    for (;;) {
        int este_variadico = 0;
        if (checa(p, T_RETICENCIAS)) { avanca(p); este_variadico = 1; }
        names_add(&n->names, &n->names_len, xstrdup(espera(p, T_IDENT, "nome de parâmetro")->texto));
        espera(p, T_DOISPONTOS, "':'");
        list_add((Node ***)&n->tipos_lista, &n->tipos_lista_len, (Node *)parse_tipo(p));
        Node *def = NULL;
        if (checa(p, T_ATRIB)) { avanca(p); def = parse_expressao(p); }
        n->defaults = xrealloc(n->defaults, n->names_len * sizeof(Node *));
        n->defaults[n->names_len - 1] = def;
        if (este_variadico) {
            n->variadico = 1;
            if (checa(p, T_VIRGULA)) erro_fonte("E2003", pk(p)->linha, "parâmetro '...' variádico precisa ser o último");
            break;
        }
        if (!checa(p, T_VIRGULA)) break;
        avanca(p);
    }
}

static Node *parse_funcao(Parser *p) {
    int linha = pk(p)->linha;
    avanca(p); /* func */
    Node *n = node_new(ND_FUNC_DECL, linha);
    n->str = xstrdup(espera(p, T_IDENT, "nome da função")->texto);
    espera(p, T_ABRE_P, "'('");
    parse_parametros(p, n);
    espera(p, T_FECHA_P, "')'");
    if (checa(p, T_SETA)) { avanca(p); n->tipo1 = parse_tipo(p); }
    /* 'em TipoNome' marca a função como MÉTODO de TipoNome — primeiro parâmetro é a
       instância (self), chamado como 'instancia.nome(resto)' em vez de por nome livre */
    if (checa(p, T_EM)) { avanca(p); n->dono = xstrdup(espera(p, T_IDENT, "nome do escopo")->texto); }
    espera(p, T_DOISPONTOS, "':'");
    espera(p, T_NEWLINE, "quebra de linha");
    n->list = parse_bloco(p, &n->list_len);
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
static Node *parse_func_lit(Parser *p) {
    int linha = pk(p)->linha;
    avanca(p); /* func */
    Node *n = node_new(ND_FUNC_LIT, linha);
    espera(p, T_ABRE_P, "'('");
    parse_parametros(p, n);
    espera(p, T_FECHA_P, "')'");
    if (checa(p, T_SETA)) { avanca(p); n->tipo1 = parse_tipo(p); }
    espera(p, T_DOISPONTOS, "':'");
    Node *corpo = parse_expressao(p);
    Node *ret = node_new(ND_RETURN, corpo->linha);
    ret->a = corpo;
    list_add(&n->list, &n->list_len, ret);
    return n;
}

static Node *parse_tipo_decl(Parser *p) {
    int linha = pk(p)->linha;
    avanca(p); /* tipo */
    if (checa(p, T_ESCOPO)) avanca(p);
    Node *n = node_new(ND_TIPO_DECL, linha);
    n->str = xstrdup(espera(p, T_IDENT, "nome do tipo")->texto);
    int n_generics_deste_tipo = 0;
    if (checa(p, T_MENOR)) {
        /* parâmetros genéricos ('tipo Pilha<T>(...)'): 'T'/'U' ficam ativos enquanto os
           campos são parseados logo abaixo, então viram TB_DESCONHECIDO (compatível com
           qualquer coisa) em vez de TB_NOMEADO literal — sem checagem de substituição real
           ainda (ver LINGUAGEM.md, "genéricos definidos pelo usuário") */
        avanca(p);
        generic_param_ativar(espera(p, T_IDENT, "parâmetro genérico")->texto);
        n_generics_deste_tipo++;
        while (checa(p, T_VIRGULA)) {
            avanca(p);
            generic_param_ativar(espera(p, T_IDENT, "parâmetro genérico")->texto);
            n_generics_deste_tipo++;
        }
        espera(p, T_MAIOR, "'>' fechando parâmetros genéricos");
    }
    espera(p, T_ABRE_P, "'('");
    names_add(&n->names, &n->names_len, xstrdup(espera(p, T_IDENT, "campo")->texto));
    espera(p, T_DOISPONTOS, "':'");
    list_add((Node ***)&n->tipos_lista, &n->tipos_lista_len, (Node *)parse_tipo(p));
    while (checa(p, T_VIRGULA)) {
        avanca(p);
        names_add(&n->names, &n->names_len, xstrdup(espera(p, T_IDENT, "campo")->texto));
        espera(p, T_DOISPONTOS, "':'");
        list_add((Node ***)&n->tipos_lista, &n->tipos_lista_len, (Node *)parse_tipo(p));
    }
    espera(p, T_FECHA_P, "')'");
    espera(p, T_NEWLINE, "quebra de linha");
    n_generic_params_ativos -= n_generics_deste_tipo;
    return n;
}

static Node *parse_declaracao_topo(Parser *p) {
    /* 'privado' marca a declaração como não-exportável quando o arquivo é importado (ver
       'importar', mesclar_importado) — reaproveita 'bval' (não usado em ND_FUNC_DECL/
       ND_TIPO_DECL) como flag. Continua chamável por nome não-qualificado dentro do
       próprio arquivo, só não vira 'apelido.nome' pra quem importa. */
    int privado = 0;
    if (checa(p, T_PRIVADO)) { avanca(p); privado = 1; }
    Node *n;
    if (checa(p, T_FUNC)) n = parse_funcao(p);
    else if (checa(p, T_TIPO)) n = parse_tipo_decl(p);
    else { erro_fonte("E2004", pk(p)->linha, "declaração de topo inesperada"); }
    n->bval = privado;
    return n;
}

static Node **parse_corpo(Parser *p, int *out_len) {
    checar_aninhamento(pk(p)->linha);
    if (checa(p, T_NEWLINE)) {
        avanca(p);
        return parse_bloco(p, out_len);
    }
    Node **corpo = xmalloc(sizeof(Node *));
    corpo[0] = parse_instrucao(p);
    *out_len = 1;
    return corpo;
}

static Node **parse_bloco(Parser *p, int *out_len) {
    checar_aninhamento(pk(p)->linha);
    espera(p, T_INDENT, "aumento de indentação");
    Node **lst = NULL; int len = 0;
    while (!checa(p, T_DEDENT)) {
        list_add(&lst, &len, parse_instrucao(p));
    }
    espera(p, T_DEDENT, "fim de bloco");
    *out_len = len;
    return lst;
}

static Node *parse_var_decl(Parser *p) {
    int linha = pk(p)->linha;
    avanca(p); /* var */
    Node *n = node_new(ND_VAR_DECL, linha);
    n->str = xstrdup(espera(p, T_IDENT, "nome de variável")->texto);
    if (checa(p, T_DOISPONTOS)) { avanca(p); n->tipo1 = parse_tipo(p); }
    if (checa(p, T_DEFINE)) avanca(p); else espera(p, T_ATRIB, "'=' ou ':='");
    n->a = parse_expressao(p);
    espera(p, T_NEWLINE, "quebra de linha");
    return n;
}

static Node *parse_se(Parser *p) {
    int linha = pk(p)->linha;
    avanca(p); /* se */
    Node *n = node_new(ND_IF, linha);
    n->a = parse_expressao(p);
    espera(p, T_DOISPONTOS, "':'");
    Node **entao; int entao_len;
    entao = parse_corpo(p, &entao_len);
    n->list = entao; n->list_len = entao_len;
    if (checa(p, T_SENAOSE)) {
        n->b = parse_se_continuacao(p); /* declarado abaixo */
    } else if (checa(p, T_SENAO)) {
        avanca(p); espera(p, T_DOISPONTOS, "':'");
        Node *bloco = node_new(ND_BLOCK, linha);
        bloco->list = parse_corpo(p, &bloco->list_len);
        n->b = bloco;
    }
    return n;
}

/* 'tentar: bloco capturar nome: bloco' — captura exceções lançadas (por 'lancar_erro' no
   avaliador, ver seção de erros) dentro do bloco 'tentar', inclusive as lançadas várias
   chamadas de função abaixo, não só diretamente no bloco. 'nome' é ligado ao valor lançado
   (hoje sempre um 'texto' com a mensagem) dentro do bloco 'capturar'. */
static Node *parse_tentar(Parser *p) {
    int linha = pk(p)->linha;
    avanca(p); /* tentar */
    Node *n = node_new(ND_TRY, linha);
    espera(p, T_DOISPONTOS, "':'");
    n->list = parse_corpo(p, &n->list_len);
    espera(p, T_CAPTURAR, "'capturar'");
    n->str = xstrdup(espera(p, T_IDENT, "nome da variável de erro")->texto);
    espera(p, T_DOISPONTOS, "':'");
    Node *bloco = node_new(ND_BLOCK, linha);
    bloco->list = parse_corpo(p, &bloco->list_len);
    n->b = bloco;
    return n;
}

static Node *parse_se_continuacao(Parser *p) {
    int linha = pk(p)->linha;
    checar_aninhamento(linha);
    avanca(p); /* senaose */
    Node *n = node_new(ND_IF, linha);
    n->a = parse_expressao(p);
    espera(p, T_DOISPONTOS, "':'");
    n->list = parse_corpo(p, &n->list_len);
    if (checa(p, T_SENAOSE)) {
        n->b = parse_se_continuacao(p);
    } else if (checa(p, T_SENAO)) {
        avanca(p); espera(p, T_DOISPONTOS, "':'");
        Node *bloco = node_new(ND_BLOCK, linha);
        bloco->list = parse_corpo(p, &bloco->list_len);
        n->b = bloco;
    }
    return n;
}

static Node *parse_clausula_caso(Parser *p) {
    int linha = pk(p)->linha;
    avanca(p); /* caso */
    Node *n = node_new(ND_MATCH_CASE, linha);
    n->a = parse_padrao(p);
    if (checa(p, T_SE)) { avanca(p); n->b = parse_expressao(p); }
    espera(p, T_DOISPONTOS, "':'");
    n->list = parse_corpo(p, &n->list_len);
    return n;
}

static Node *parse_combinar(Parser *p) {
    int linha = pk(p)->linha;
    avanca(p); /* combinar */
    Node *n = node_new(ND_MATCH, linha);
    n->a = parse_expressao(p);
    espera(p, T_DOISPONTOS, "':'");
    espera(p, T_NEWLINE, "quebra de linha");
    espera(p, T_INDENT, "bloco de casos");
    while (checa(p, T_CASO)) list_add(&n->list, &n->list_len, parse_clausula_caso(p));
    espera(p, T_DEDENT, "fim do 'combinar'");
    return n;
}

static Node *parse_retornar(Parser *p) {
    int linha = pk(p)->linha;
    avanca(p);
    Node *n = node_new(ND_RETURN, linha);
    if (!checa(p, T_NEWLINE)) n->a = parse_expressao(p);
    espera(p, T_NEWLINE, "quebra de linha");
    return n;
}

static Node *parse_enquanto(Parser *p) {
    int linha = pk(p)->linha;
    avanca(p);
    Node *n = node_new(ND_WHILE, linha);
    n->a = parse_expressao(p);
    espera(p, T_DOISPONTOS, "':'");
    n->list = parse_corpo(p, &n->list_len);
    return n;
}

static Node *parse_para_cada(Parser *p) {
    int linha = pk(p)->linha;
    avanca(p); /* para */
    espera(p, T_CADA, "'cada'");
    Node *n = node_new(ND_FOREACH, linha);
    n->str = xstrdup(espera(p, T_IDENT, "variável do laço")->texto);
    espera(p, T_EM, "'em'");
    n->a = parse_expressao(p);
    espera(p, T_DOISPONTOS, "':'");
    n->list = parse_corpo(p, &n->list_len);
    return n;
}

static Node *parse_instrucao(Parser *p) {
    if (checa(p, T_VAR)) return parse_var_decl(p);
    if (checa(p, T_SE)) return parse_se(p);
    if (checa(p, T_COMBINAR)) return parse_combinar(p);
    if (checa(p, T_RETORNAR)) return parse_retornar(p);
    if (checa(p, T_ENQUANTO)) return parse_enquanto(p);
    if (checa(p, T_PARA)) return parse_para_cada(p);
    if (checa(p, T_TENTAR)) return parse_tentar(p);
    if (checa(p, T_CEDER)) {
        int linha = pk(p)->linha;
        avanca(p);
        espera(p, T_NEWLINE, "quebra de linha");
        return node_new(ND_CEDER, linha);
    }
    if (checa(p, T_RELANCAR)) {
        int linha = pk(p)->linha;
        avanca(p);
        espera(p, T_NEWLINE, "quebra de linha");
        return node_new(ND_RELANCAR, linha);
    }
    if (checa(p, T_TAREFA)) {
        int linha = pk(p)->linha;
        avanca(p);
        Node *n = node_new(ND_TASK, linha);
        n->a = parse_expressao(p);
        espera(p, T_NEWLINE, "quebra de linha");
        return n;
    }
    int linha = pk(p)->linha;
    Node *expr = parse_expressao(p);
    if (checa(p, T_ATRIB)) {
        avanca(p);
        Node *n = node_new(ND_ASSIGN, linha);
        n->a = expr;
        n->b = parse_expressao(p);
        espera(p, T_NEWLINE, "quebra de linha");
        return n;
    }
    espera(p, T_NEWLINE, "quebra de linha");
    Node *n = node_new(ND_EXPR_STMT, linha);
    n->a = expr;
    return n;
}

/* ---------------- expressões ---------------- */

static Node *parse_ou(Parser *p);

static Node *parse_expressao(Parser *p) { checar_aninhamento(pk(p)->linha); return parse_ou(p); }

static Node *parse_e(Parser *p);
static Node *parse_ou(Parser *p) {
    Node *esq = parse_e(p);
    while (checa(p, T_OU)) { int l = pk(p)->linha; avanca(p);
        Node *n = node_new(ND_BINARY, l); n->str = xstrdup("ou"); n->a = esq; n->b = parse_e(p); esq = n; }
    return esq;
}
static Node *parse_igualdade(Parser *p);
static Node *parse_e(Parser *p) {
    Node *esq = parse_igualdade(p);
    while (checa(p, T_E)) { int l = pk(p)->linha; avanca(p);
        Node *n = node_new(ND_BINARY, l); n->str = xstrdup("e"); n->a = esq; n->b = parse_igualdade(p); esq = n; }
    return esq;
}
static Node *parse_relacional(Parser *p);
static Node *parse_igualdade(Parser *p) {
    Node *esq = parse_relacional(p);
    while (checa(p, T_IGUAL) || checa(p, T_DIFERENTE)) {
        int l = pk(p)->linha; TipoToken op = avanca(p)->tipo;
        Node *n = node_new(ND_BINARY, l); n->str = xstrdup(op == T_IGUAL ? "==" : "!=");
        n->a = esq; n->b = parse_relacional(p); esq = n;
    }
    return esq;
}
static Node *parse_aditiva(Parser *p);
static Node *parse_relacional(Parser *p) {
    Node *esq = parse_aditiva(p);
    while (checa(p, T_MENOR) || checa(p, T_MAIOR) || checa(p, T_LE) || checa(p, T_GE)) {
        int l = pk(p)->linha; TipoToken op = avanca(p)->tipo;
        const char *s = op == T_MENOR ? "<" : op == T_MAIOR ? ">" : op == T_LE ? "<=" : ">=";
        Node *n = node_new(ND_BINARY, l); n->str = xstrdup(s); n->a = esq; n->b = parse_aditiva(p); esq = n;
    }
    return esq;
}
static Node *parse_mult(Parser *p);
static Node *parse_aditiva(Parser *p) {
    Node *esq = parse_mult(p);
    while (checa(p, T_MAIS) || checa(p, T_MENOS)) {
        int l = pk(p)->linha; TipoToken op = avanca(p)->tipo;
        Node *n = node_new(ND_BINARY, l); n->str = xstrdup(op == T_MAIS ? "+" : "-");
        n->a = esq; n->b = parse_mult(p); esq = n;
    }
    return esq;
}
static Node *parse_unaria(Parser *p);
static Node *parse_mult(Parser *p) {
    Node *esq = parse_unaria(p);
    while (checa(p, T_VEZES) || checa(p, T_DIV) || checa(p, T_MOD)) {
        int l = pk(p)->linha; TipoToken op = avanca(p)->tipo;
        const char *s = op == T_VEZES ? "*" : op == T_DIV ? "/" : "%";
        Node *n = node_new(ND_BINARY, l); n->str = xstrdup(s); n->a = esq; n->b = parse_unaria(p); esq = n;
    }
    return esq;
}
static Node *parse_postfixa(Parser *p);
static Node *parse_unaria(Parser *p) {
    checar_aninhamento(pk(p)->linha);
    /* o menor inteiro64 não cabe como "menos o maior": o número sozinho já passaria do limite */
    if (checa(p, T_MENOS) && p->t[p->pos + 1].tipo == T_INT && strcmp(p->t[p->pos + 1].texto, "9223372036854775808") == 0) {
        Node *n = node_new(ND_LIT_INT, avanca(p)->linha);
        avanca(p);
        n->ival = LLONG_MIN;
        return n;
    }
    if (checa(p, T_NAO) || checa(p, T_NEGACAO) || checa(p, T_MENOS)) {
        int l = pk(p)->linha; TipoToken op = avanca(p)->tipo;
        Node *n = node_new(ND_UNARY, l);
        n->str = xstrdup(op == T_MENOS ? "-" : "nao");
        n->a = parse_unaria(p);
        return n;
    }
    return parse_postfixa(p);
}

static Node *parse_texto_interpolado(const char *bruto, int linha) {
    Node *n = node_new(ND_STR_INTERP, linha);
    size_t len = strlen(bruto);
    char *lit = xmalloc(len + 1); size_t lit_len = 0;   /* trecho literal, já sem escapes */
    for (size_t i = 0; ; i++) {
        if ((i >= len || bruto[i] == '{') && lit_len > 0) {
            Node *parte = node_new(ND_LIT_STR_PART, linha);
            parte->str = xstrndup(lit, lit_len);
            list_add(&n->list, &n->list_len, parte);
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
                default: erro_fonte("E1005", linha, "'\\%c' não é um escape conhecido (use \\\\ para uma barra invertida)", c ? c : ' ');
            }
        } else if (c == '{') {
            size_t fim = i + 1;
            for (int prof = 1; fim < len; fim++) {
                if (bruto[fim] == '{') prof++;
                else if (bruto[fim] == '}' && --prof == 0) break;
            }
            if (fim >= len) erro_fonte("E1006", linha, "falta '}' no texto (use \\{ para uma chave literal)");
            char *sub = xmalloc(fim - i); size_t k = 0;
            for (size_t j = i + 1; j < fim; j++) {
                if (bruto[j] == '\\' && bruto[j + 1] == '"') continue;       /* aspas dentro da expressão */
                if (k == 0 && (bruto[j] == ' ' || bruto[j] == '\t')) continue; /* não é indentação */
                sub[k++] = bruto[j];
            }
            sub[k] = 0;
            Tokens toks = lexar(sub, linha);
            Parser sub_p = { toks.itens, toks.len, 0 };
            if (checa(&sub_p, T_EOF)) erro_fonte("E1007", linha, "'{}' vazio no texto (use \\{ para uma chave literal)");
            list_add(&n->list, &n->list_len, parse_expressao(&sub_p));
            pula_newlines(&sub_p);
            if (!checa(&sub_p, T_EOF)) erro_fonte("E1008", linha, "só uma expressão é aceita entre '{' e '}'");
            for (size_t j = i; j < fim; j++) if (bruto[j] == '\n') linha++;
            free(sub);
            i = fim;
            continue;
        }
        lit[lit_len++] = c;
    }
    free(lit);
    return n;
}

static Node *parse_primaria(Parser *p) {
    Token *t = pk(p);
    if (checa(p, T_INT)) {
        avanca(p);
        Node *n = node_new(ND_LIT_INT, t->linha); errno = 0; n->ival = strtoll(t->texto, NULL, 10);
        if (errno == ERANGE) erro_fonte("E1009", t->linha, "número grande demais para inteiro64: %s", t->texto);
        return n;
    }
    if (checa(p, T_DEC)) {
        avanca(p);
        Node *n = node_new(ND_LIT_DEC, t->linha); n->dval = strtod(t->texto, NULL);
        if (isinf(n->dval)) erro_fonte("E1010", t->linha, "número grande demais: %s", t->texto);
        return n;
    }
    if (checa(p, T_STR)) { avanca(p); return parse_texto_interpolado(t->texto, t->linha); }
    if (checa(p, T_VERDADEIRO)) { avanca(p); Node *n = node_new(ND_LIT_BOOL, t->linha); n->bval = 1; return n; }
    if (checa(p, T_FALSO)) { avanca(p); Node *n = node_new(ND_LIT_BOOL, t->linha); n->bval = 0; return n; }
    if (checa(p, T_ABRE_P)) {
        avanca(p);
        Node *e = parse_expressao(p);
        espera(p, T_FECHA_P, "')'");
        return e;
    }
    if (checa(p, T_ABRE_C)) {
        avanca(p);
        Node *n = node_new(ND_LIST_LIT, t->linha);
        if (!checa(p, T_FECHA_C)) {
            list_add(&n->list, &n->list_len, parse_expressao(p));
            while (checa(p, T_VIRGULA)) { avanca(p); list_add(&n->list, &n->list_len, parse_expressao(p)); }
        }
        espera(p, T_FECHA_C, "']'");
        return n;
    }
    if (checa(p, T_IDENT)) {
        avanca(p);
        Node *n = node_new(ND_IDENT, t->linha);
        n->str = xstrdup(t->texto);
        return n;
    }
    if (checa(p, T_FUNC)) return parse_func_lit(p);
    erro_fonte("E2005", t->linha, "expressão inesperada");
}

/* um argumento de chamada: 'nome: expr' (nomeado) ou 'expr' (posicional). 'n->names[i]'
   fica paralelo a 'n->list[i]' — NULL quando o argumento é posicional. */
#define MAX_ARGUMENTOS 1000   /* os argumentos ficam na pilha (alloca): têm que caber em TAREFA_FOLGA_PILHA */
static void parse_argumento_chamada(Parser *p, Node *n) {
    if (n->list_len >= MAX_ARGUMENTOS) erro_fonte("E2006", pk(p)->linha, "chamada com mais de %d argumentos", MAX_ARGUMENTOS);
    char *nome = NULL;
    if (checa(p, T_IDENT) && p->t[p->pos + 1].tipo == T_DOISPONTOS) {
        nome = xstrdup(pk(p)->texto);
        avanca(p); avanca(p); /* nome ':' */
    }
    list_add(&n->list, &n->list_len, parse_expressao(p));
    n->names = xrealloc(n->names, n->list_len * sizeof(char *));
    n->names[n->list_len - 1] = nome;
}

static Node *parse_postfixa(Parser *p) {
    Node *expr = parse_primaria(p);
    for (;;) {
        if (checa(p, T_ABRE_P)) {
            int l = pk(p)->linha; avanca(p);
            Node *n = node_new(ND_CALL, l);
            n->a = expr;
            if (!checa(p, T_FECHA_P)) {
                parse_argumento_chamada(p, n);
                while (checa(p, T_VIRGULA)) { avanca(p); parse_argumento_chamada(p, n); }
            }
            espera(p, T_FECHA_P, "')'");
            expr = n;
        } else if (checa(p, T_PONTO)) {
            int l = pk(p)->linha; avanca(p);
            const char *campo = espera(p, T_IDENT, "nome de campo")->texto;
            Node *n = node_new(ND_FIELD, l);   /* 'apelido.nome' é resolvido em parse_programa */
            n->a = expr;
            n->str = xstrdup(campo);
            expr = n;
        } else if (checa(p, T_ABRE_C)) {
            /* índice único 'lista[i]' ou slice 'lista[ini:fim]' (qualquer um dos dois lados
               do ':' pode faltar: 'lista[:fim]', 'lista[ini:]', 'lista[:]') */
            int l = pk(p)->linha; avanca(p);
            Node *ini = NULL, *fim = NULL;
            int eh_slice = 0;
            if (!checa(p, T_DOISPONTOS)) ini = parse_expressao(p);
            if (checa(p, T_DOISPONTOS)) {
                eh_slice = 1;
                avanca(p);
                if (!checa(p, T_FECHA_C)) fim = parse_expressao(p);
            }
            espera(p, T_FECHA_C, "']'");
            if (eh_slice) {
                Node *n = node_new(ND_SLICE, l);
                n->a = expr;
                n->b = ini;
                if (fim) list_add(&n->list, &n->list_len, fim);
                expr = n;
            } else {
                Node *n = node_new(ND_INDEX, l);
                n->a = expr;
                n->b = ini;
                expr = n;
            }
        } else if (checa(p, T_INTERR)) {
            int l = pk(p)->linha; avanca(p);
            Node *n = node_new(ND_PROPAGATE, l);
            n->a = expr;
            expr = n;
        } else break;
    }
    return expr;
}

static Node *parse(Tokens toks) {
    Parser p = { toks.itens, toks.len, 0 };
    return parse_programa(&p);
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
    struct Value (*builtin)(struct Value *args, int nargs);
} Value;

static char *rcstr_new(const char *s) {
    size_t n = strlen(s);
    StrHdr *h = xmalloc(sizeof(StrHdr) + n + 1);
    h->rc = 1;
    char *str = (char *)(h + 1);
    memcpy(str, s, n + 1);
    return str;
}
static char *rcstr_retain(char *s) { if (s) STR_HDR(s)->rc++; return s; }
static void rcstr_release(char *s) { if (!s) return; StrHdr *h = STR_HDR(s); if (--h->rc <= 0) free(h); }

static Value v_nulo(void) { Value v = {0}; v.tipo = V_NULO; return v; }
static Value v_int(long long i) { Value v = {0}; v.tipo = V_INT; v.ival = i; return v; }
static Value v_dec(double d) { Value v = {0}; v.tipo = V_DEC; v.dval = d; return v; }
static Value v_bool(int b) { Value v = {0}; v.tipo = V_BOOL; v.bval = b; return v; }
static Value v_str(const char *s) { Value v = {0}; v.tipo = V_STR; v.str = rcstr_new(s); return v; }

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
static void value_release(Value v);
static void env_retain(Env *e);
static void env_release(Env *e);

static RcList *rclist_new(void) {
    RcList *l = xmalloc(sizeof(RcList));
    memset(l, 0, sizeof *l);
    l->rc = 1;
    return l;
}
static RcList *rclist_retain(RcList *l) { if (l) l->rc++; return l; }
/* O que chega a zero referências entra numa fila, e só o laço de enterrar() libera. Liberar
   direto, por recursão, estourava a pilha C numa estrutura encadeada longa. */
static RcList *listas_mortas;
static Env *envs_mortos;
static void enterrar(void);
static void rclist_release(RcList *l) {
    if (!l || --l->rc > 0) return;
    l->prox_morta = listas_mortas; listas_mortas = l;
    enterrar();
}
/* posse de 'item' é consumida */
static void rclist_push(RcList *l, Value item) {
    if (l->len >= l->cap) { l->cap = l->cap ? l->cap * 2 : 4; l->itens = xrealloc(l->itens, l->cap * sizeof(Value *)); }
    Value *slot = xmalloc(sizeof(Value));
    *slot = item;
    l->itens[l->len++] = slot;
}
/* remove e devolve o item — posse transferida pra quem chamou, a lista libera só o slot interno */
static Value rclist_remove_at(RcList *l, int idx) {
    Value v = *l->itens[idx];
    free(l->itens[idx]);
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
static void value_release(Value v) {
    switch (v.tipo) {
        case V_STR: rcstr_release(v.str); break;
        case V_LIST: case V_TAGGED: case V_STRUCT: rclist_release(v.list); break;
        case V_FUNC: env_release(v.closure); break;
        default: break;
    }
}

static Env *env_new(Env *pai) {
    Env *e = xmalloc(sizeof(Env));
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
static void desfaz_autorreferencia(Env *e, Value v) {
    if (v.tipo == V_FUNC && v.closure == e) env_release(v.closure);
}
/* solta o valor de um slot de 'e' — menos o fecho sobre o próprio 'e', que nunca foi contado */
static void soltar_slot(Env *e, Value v) {
    if (!(v.tipo == V_FUNC && v.closure == e)) value_release(v);
}
static void env_release(Env *e) {
    if (!e || --e->rc > 0) return;
    e->prox_morto = envs_mortos; envs_mortos = e;
    enterrar();
}
static void enterrar(void) {
    static int ocupado = 0;
    if (ocupado) return;   /* chamada de dentro do laço abaixo: ele mesmo chega lá */
    ocupado = 1;
    while (listas_mortas || envs_mortos) {
        if (listas_mortas) {
            RcList *l = listas_mortas; listas_mortas = l->prox_morta;
            for (int i = 0; i < l->len; i++) { value_release(*l->itens[i]); free(l->itens[i]); }
            free(l->itens);
            free(l);
        } else {
            Env *e = envs_mortos; envs_mortos = e->prox_morto;
            for (int i = 0; i < e->len; i++) { soltar_slot(e, e->entradas[i].valor); free(e->entradas[i].nome); }
            free(e->entradas);
            env_release(e->pai);
            free(e);
        }
    }
    ocupado = 0;
}
/* 'v' é consumido (posse passa pro slot do escopo) */
static void env_definir(Env *e, const char *nome, Value v) {
    desfaz_autorreferencia(e, v);
    for (int i = 0; i < e->len; i++)
        if (strcmp(e->entradas[i].nome, nome) == 0) { Value velho = e->entradas[i].valor; e->entradas[i].valor = v; soltar_slot(e, velho); return; }
    if (e->len >= e->cap) { e->cap = e->cap ? e->cap * 2 : 8; e->entradas = xrealloc(e->entradas, e->cap * sizeof(EnvEntry)); }
    e->entradas[e->len].nome = xstrdup(nome);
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
static int env_atribuir(Env *e, const char *nome, Value v) {
    for (Env *a = e; a; a = a->pai)
        for (int i = 0; i < a->len; i++)
            if (strcmp(a->entradas[i].nome, nome) == 0) {
                desfaz_autorreferencia(a, v);
                Value velho = a->entradas[i].valor;
                a->entradas[i].valor = v;
                soltar_slot(a, velho);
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

static Tarefa *tarefa_atual;
static void agendar_tarefa(Node *n, Env *env);
static void enfileirar_tarefa(Tarefa *t);
static void trocar_para_escalonador(void);

/* Erro limpo ANTES de a pilha C da tarefa estourar. Contar chamadas (MAX_PROFUNDIDADE) não
   basta: o gasto por chamada depende de quanta expressão/bloco há aninhado em cada nível.
   Chamada na entrada de avaliar/executar/chamar_funcao, por onde toda recursão do programa
   passa. Supõe pilha crescendo pra baixo (verdade em x86/ARM). */
static inline void checar_pilha(void) {
    if (AQUI_NA_PILHA < tarefa_atual->limite_pilha)
        erro_fatal("pilha de chamadas excedida (recursão profunda demais)");
}

/* abre um escopo dentro de 'pai', solto por soltar_vivos() */
static Env *abrir_escopo(Env *pai) {
    Tarefa *t = tarefa_atual;
    Env *e = env_new(pai);
    CRESCER(t->vivos, t->n_vivos, t->cap_vivos);
    t->vivos[t->n_vivos++] = (Vivo){ .env = e };
    return e;
}
/* a posse de 'v' passa pra pilha de vivos */
static void guardar_vivo(Value v) {
    Tarefa *t = tarefa_atual;
    CRESCER(t->vivos, t->n_vivos, t->cap_vivos);
    t->vivos[t->n_vivos++] = (Vivo){ .valor = v };
}
static void soltar_vivos(int marca) {
    Tarefa *t = tarefa_atual;
    while (t->n_vivos > marca) {
        Vivo v = t->vivos[--t->n_vivos];
        if (v.env) env_release(v.env); else value_release(v.valor);
    }
}
/* descarta os 'tentar' acima da marca, com o erro guardado pelos que estavam em 'capturar' */
static void soltar_tratadores(int marca) {
    Tarefa *t = tarefa_atual;
    while (t->pilha_excecao_topo > marca) {
        int i = --t->pilha_excecao_topo;
        if (t->capturando[i]) { t->capturando[i] = 0; value_release(t->valor_excecao[i]); }
    }
}

/* entrega 'v' (consumido) ao 'tentar' mais próximo que ainda não recebeu erro */
static _Noreturn void lancar_valor(Value v) {
    Tarefa *t = tarefa_atual;
    for (int i = t->pilha_excecao_topo - 1; i >= 0; i--)
        if (!t->capturando[i]) {
            t->valor_excecao[i] = v;
            longjmp(t->pilha_excecao[i], 1);
        }
    erro_fatal("%s", v.str);   /* ninguém captura */
}
static _Noreturn void lancar_erro(const char *fmt, ...) {
    char buf[512];
    va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    lancar_valor(v_str(buf));
}

/* erro de quem foi chamado (função embutida, ou argumentos que não servem): a linha é a da chamada */
static _Noreturn void lancar_erro_na_chamada(const char *fmt, ...) {
    char buf[512];
    va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    lancar_erro("linha %d: %s", tarefa_atual->linha_chamada, buf);
}

static Env *globais;
static Node **decls_tipos; static int n_decls_tipos = 0, cap_decls_tipos = 0;
static Node **metodos_decls; static int n_metodos_decls = 0, cap_metodos_decls = 0;

static Value avaliar(Node *n, Env *env);
static void executar(Node *n, Env *env);
static void executar_bloco(Node **stmts, int len, Env *env);

static Node *achar_tipo_decl(const char *nome) {
    for (int i = 0; i < n_decls_tipos; i++)
        if (strcmp(decls_tipos[i]->str, nome) == 0) return decls_tipos[i];
    return NULL;
}
/* método de 'tipo_nome' chamado 'metodo_nome' (declarado com 'func ... em tipo_nome:') */
static Node *achar_metodo(const char *tipo_nome, const char *metodo_nome) {
    for (int i = 0; i < n_metodos_decls; i++)
        if (strcmp(metodos_decls[i]->dono, tipo_nome) == 0 && strcmp(metodos_decls[i]->str, metodo_nome) == 0)
            return metodos_decls[i];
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
static int valores_iguais(Value a, Value b) {
    checar_pilha();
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
    for (int i = 0; i < na; i++) if (!valores_iguais(*a.list->itens[i], *b.list->itens[i])) return 0;
    return 1;
}

static void sb_append(char **buf, size_t *len, size_t *cap, const char *s) {
    size_t n = strlen(s);
    if (*len + n + 1 > *cap) { *cap = (*len + n + 1) * 2; *buf = xrealloc(*buf, *cap); }
    memcpy(*buf + *len, s, n + 1);
    *len += n;
}
/* texto de um valor, usado por imprimir() e pela interpolação */
static void valor_para_texto_sb(Value v, char **buf, size_t *len, size_t *cap) {
    char tmp[64];
    checar_pilha();
    switch (v.tipo) {
        case V_INT: snprintf(tmp, sizeof tmp, "%lld", v.ival); sb_append(buf, len, cap, tmp); return;
        case V_DEC: snprintf(tmp, sizeof tmp, "%.15g", v.dval); sb_append(buf, len, cap, tmp); return;
        case V_BOOL: sb_append(buf, len, cap, v.bval ? "verdadeiro" : "falso"); return;
        case V_STR: sb_append(buf, len, cap, v.str); return;
        case V_NULO: sb_append(buf, len, cap, "nulo"); return;
        case V_LIST: case V_TAGGED: case V_STRUCT: break;
        default: sb_append(buf, len, cap, "<função>"); return;
    }
    int n = v.list ? v.list->len : 0;
    if (v.tipo != V_LIST) sb_append(buf, len, cap, v.str);
    if (v.tipo == V_TAGGED && n == 0) return;
    const char *abre = v.tipo == V_LIST ? "[" : "(", *fecha = v.tipo == V_LIST ? "]" : ")";
    sb_append(buf, len, cap, abre);
    if (v.list && v.list->visitando) sb_append(buf, len, cap, "...");
    else if (v.list) {
        v.list->visitando = 1;
        for (int i = 0; i < n; i++) {
            if (i) sb_append(buf, len, cap, ", ");
            valor_para_texto_sb(*v.list->itens[i], buf, len, cap);
        }
        v.list->visitando = 0;
    }
    sb_append(buf, len, cap, fecha);
}
static char *valor_para_texto(Value v) {
    char *buf = xmalloc(1); buf[0] = 0;
    size_t len = 0, cap = 1;
    valor_para_texto_sb(v, &buf, &len, &cap);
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
static Value chamar_funcao(Node *decl, Env *closure, Value *args, char **arg_nomes, int nargs) {
    checar_pilha();
    if (tarefa_atual->profundidade >= MAX_PROFUNDIDADE) erro_fatal("pilha de chamadas excedida (recursão profunda demais)");
    /* 'volatile': lida no ramo pós-longjmp de 'retornar'/'?' mais abaixo — mesmo motivo do
       'volatile' em ND_TRY (ver comentário lá): sem isso, um longjmp encadeado (ex.:
       'relancar' saindo de dentro de uma chamada de função) podia corromper o valor em -O2. */
    volatile int minha_prof = tarefa_atual->profundidade++;
    volatile int vivos_marca = tarefa_atual->n_vivos;
    volatile int tratadores_marca = tarefa_atual->pilha_excecao_topo;
    Env *local = abrir_escopo(closure);

    int n_fixos = decl->variadico ? decl->names_len - 1 : decl->names_len;
    int cap = n_fixos > 0 ? n_fixos : 1;
    Value *resolved = alloca(cap * sizeof(Value));
    int *preenchido = alloca(cap * sizeof(int));
    for (int i = 0; i < n_fixos; i++) preenchido[i] = 0;
    RcList *extra = decl->variadico ? rclist_new() : NULL;

    int linha = tarefa_atual->linha_chamada;
    int pos_fixo = 0;
    for (int j = 0; j < nargs; j++) {
        const char *nome = arg_nomes ? arg_nomes[j] : NULL;
        int idx = -1;
        if (nome) for (int i = 0; i < n_fixos; i++) if (strcmp(decl->names[i], nome) == 0) { idx = i; break; }
        if (nome) {
            if (idx < 0) lancar_erro_na_chamada("argumento nomeado '%s' não existe nesta função", nome);
            if (preenchido[idx]) lancar_erro_na_chamada("parâmetro '%s' informado duas vezes", nome);
            resolved[idx] = args[j]; preenchido[idx] = 1;
        } else if (pos_fixo < n_fixos) {
            if (preenchido[pos_fixo]) lancar_erro_na_chamada("parâmetro '%s' informado duas vezes", decl->names[pos_fixo]);
            resolved[pos_fixo] = args[j]; preenchido[pos_fixo] = 1; pos_fixo++;
        } else if (decl->variadico) {
            rclist_push(extra, args[j]);
        } else lancar_erro_na_chamada("função chamada com argumentos demais: espera %d, recebeu %d", n_fixos, nargs);
    }
    for (int i = 0; i < n_fixos; i++) {
        if (!preenchido[i]) {
            tarefa_atual->linha_chamada = linha;   /* o valor padrão de outro parâmetro pode ter feito chamadas */
            if (decl->defaults && decl->defaults[i]) resolved[i] = avaliar(decl->defaults[i], local);
            else lancar_erro_na_chamada("parâmetro '%s' não informado", decl->names[i]);
        }
        env_definir(local, decl->names[i], resolved[i]);
    }
    if (decl->variadico) {
        Value v = {0}; v.tipo = V_LIST; v.list = extra;
        env_definir(local, decl->names[decl->names_len - 1], v);
    }

    Value resultado = v_nulo();
    if (setjmp(tarefa_atual->pilha_retorno[minha_prof]) == 0) {
        executar_bloco(decl->list, decl->list_len, local);
    } else {
        resultado = tarefa_atual->valor_retorno[minha_prof];
        soltar_tratadores(tratadores_marca);   /* 'retornar' de dentro de 'tentar'/'capturar' */
    }
    soltar_vivos(vivos_marca);
    tarefa_atual->profundidade = minha_prof;
    return resultado;
}

static Value chamar_valor(Value alvo, Value *args, char **arg_nomes, int nargs) {
    if (alvo.tipo == V_FUNC) return chamar_funcao(alvo.func_decl, alvo.closure, args, arg_nomes, nargs);
    if (alvo.tipo == V_BUILTIN) return alvo.builtin(args, nargs);
    lancar_erro_na_chamada("valor não é chamável");
}

/* casamento de padrão: retorna 1 se casou (e liga variáveis em env). 'valor' é emprestado —
   quem chama continua dono; só o caso BIND retém sua própria cópia antes de guardar no env. */
static int casa_padrao(Node *pat, Value valor, Env *env) {
    if (pat->tipo == ND_PAT_WILDCARD) return 1;
    if (pat->tipo == ND_PAT_BIND) { value_retain(valor); env_definir(env, pat->str, valor); return 1; }
    if (pat->tipo == ND_PAT_LITERAL) {
        Value lit = avaliar(pat->a, env);
        int casou = lit.tipo == valor.tipo && valores_iguais(lit, valor);
        value_release(lit);
        return casou;
    }
    if (pat->tipo == ND_PAT_CTOR) {
        if (valor.tipo != V_TAGGED || strcmp(valor.str, pat->str) != 0) return 0;
        if (pat->bval) return 1;   /* sem parênteses: qualquer conteúdo */
        if (pat->list_len != (valor.list ? valor.list->len : 0)) return 0;
        for (int i = 0; i < pat->list_len; i++)
            if (!casa_padrao(pat->list[i], *valor.list->itens[i], env)) return 0;
        return 1;
    }
    return 0;
}

/* consome 'v' */
static int condicao(Value v, int linha) {
    if (v.tipo != V_BOOL) { value_release(v); lancar_erro("linha %d: a condição precisa ser booleana", linha); }
    return v.bval;
}
static long long indice(Value v, int linha) {
    if (v.tipo != V_INT) { value_release(v); lancar_erro("linha %d: o índice precisa ser inteiro", linha); }
    return v.ival;
}
static _Noreturn void erro_limite(int linha) {
    lancar_erro("linha %d: o resultado passa do limite de inteiro64", linha);
}
static Value aritmetica(char op, Value a, Value b, int linha) {
    if (!eh_numerico(a) || !eh_numerico(b)) {
        value_release(a); value_release(b);
        lancar_erro("linha %d: '%c' só se aplica a números", linha, op);
    }
    if (a.tipo == V_DEC || b.tipo == V_DEC) {
        double x = to_double(a), y = to_double(b);
        if ((op == '/' || op == '%') && y == 0) lancar_erro("linha %d: divisão por zero", linha);
        return v_dec(op == '+' ? x + y : op == '-' ? x - y : op == '*' ? x * y : op == '/' ? x / y : fmod(x, y));
    }
    long long x = a.ival, y = b.ival, res = 0;
    int passou = 0;
    switch (op) {
        case '+': passou = __builtin_add_overflow(x, y, &res); break;
        case '-': passou = __builtin_sub_overflow(x, y, &res); break;
        case '*': passou = __builtin_mul_overflow(x, y, &res); break;
        default:
            if (y == 0) lancar_erro("linha %d: divisão por zero", linha);
            if (op == '%') res = y == -1 ? 0 : x % y;
            else if (x == LLONG_MIN && y == -1) passou = 1;
            else res = x / y;
    }
    if (passou) erro_limite(linha);
    return v_int(res);
}

/* Os vetores de argumentos de ND_CALL usam alloca, com o tamanho exato da chamada: um vetor
   fixo aqui entraria no quadro de TODA avaliação recursiva (já foi assim: ~12 KB por nível),
   e malloc vazaria quando uma exceção pula este quadro via longjmp. */
static Value avaliar(Node *n, Env *env) {
    checar_pilha();
    switch (n->tipo) {
        case ND_LIT_INT: return v_int(n->ival);
        case ND_LIT_DEC: return v_dec(n->dval);
        case ND_LIT_BOOL: return v_bool(n->bval);
        case ND_LIT_STR_PART: return v_str(n->str);
        case ND_STR_INTERP: {
            char *acc = xstrdup("");
            for (int i = 0; i < n->list_len; i++) {
                Value v = avaliar(n->list[i], env);
                char *parte = valor_para_texto(v);
                value_release(v);
                size_t nl = strlen(acc) + strlen(parte) + 1;
                char *novo = xmalloc(nl);
                snprintf(novo, nl, "%s%s", acc, parte);
                free(acc); free(parte);
                acc = novo;
            }
            Value v = v_str(acc);
            free(acc);
            return v;
        }
        case ND_IDENT: {
            if (eh_tag_construtora(n->str)) { Value v = {0}; v.tipo = V_TAGGED; v.str = n->str; return v; }
            Value v;
            if (!env_obter(env, n->str, &v)) erro_fatal("linha %d: variável não definida: %s", n->linha, n->str);
            return v;
        }
        case ND_BINARY: {
            const char *op = n->str;
            Value a = avaliar(n->a, env);
            if (strcmp(op, "e") == 0) return v_bool(condicao(a, n->linha) && condicao(avaliar(n->b, env), n->linha));
            if (strcmp(op, "ou") == 0) return v_bool(condicao(a, n->linha) || condicao(avaliar(n->b, env), n->linha));
            Value b = avaliar(n->b, env);
            Value r;
            if (strcmp(op, "==") == 0) r = v_bool(valores_iguais(a, b));
            else if (strcmp(op, "!=") == 0) r = v_bool(!valores_iguais(a, b));
            else if (op[0] == '<' || op[0] == '>') {
                int c;
                if (eh_numerico(a) && eh_numerico(b)) c = comparar_numeros(a, b);
                else if (a.tipo == V_STR && b.tipo == V_STR) c = strcmp(a.str, b.str);
                else {
                    value_release(a); value_release(b);
                    lancar_erro("linha %d: '%s' só compara números entre si ou textos entre si", n->linha, op);
                }
                r = v_bool(op[0] == '<' ? (op[1] ? c <= 0 : c < 0) : (op[1] ? c >= 0 : c > 0));
            }
            else if (op[0] == '+' && (a.tipo == V_STR) != (b.tipo == V_STR)) {
                value_release(a); value_release(b);
                lancar_erro("linha %d: '+' só junta texto com texto; para juntar outro valor, use \"{valor}\"", n->linha);
            }
            else if (op[0] == '+' && a.tipo == V_STR) {
                char *sa = valor_para_texto(a), *sb = valor_para_texto(b);
                size_t na = strlen(sa), nb = strlen(sb);
                sa = xrealloc(sa, na + nb + 1);
                memcpy(sa + na, sb, nb + 1);
                r = v_str(sa); free(sa); free(sb);
            }
            else return aritmetica(op[0], a, b, n->linha);
            value_release(a); value_release(b);
            return r;
        }
        case ND_UNARY: {
            Value a = avaliar(n->a, env);
            if (n->str[0] != '-') return v_bool(!condicao(a, n->linha));
            return a.tipo == V_DEC ? v_dec(-a.dval) : aritmetica('-', v_int(0), a, n->linha);
        }
        case ND_LIST_LIT: {
            Value v = {0}; v.tipo = V_LIST; v.list = rclist_new();
            for (int i = 0; i < n->list_len; i++) rclist_push(v.list, avaliar(n->list[i], env));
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
                        if (n->names && n->names[i]) erro_fatal("linha %d: '%s' não aceita argumento nomeado", n->linha, nome);
                    Value v = {0}; v.tipo = V_TAGGED; v.str = n->a->str;
                    if (n->list_len) v.list = rclist_new();
                    for (int i = 0; i < n->list_len; i++) rclist_push(v.list, avaliar(n->list[i], env));
                    return v;
                }
                Node *tdecl = achar_tipo_decl(nome);
                if (tdecl) {
                    Value v = {0}; v.tipo = V_STRUCT; v.str = tdecl->str;
                    v.field_names = tdecl->names;
                    if (tdecl->names_len) v.list = rclist_new();
                    int cap = tdecl->names_len ? tdecl->names_len : 1;
                    Value *campos = alloca(cap * sizeof(Value));
                    int *preenchido = alloca(cap * sizeof(int));
                    for (int i = 0; i < tdecl->names_len; i++) preenchido[i] = 0;
                    int pos = 0;
                    for (int i = 0; i < n->list_len; i++) {
                        Value val = avaliar(n->list[i], env);
                        const char *argnome = n->names ? n->names[i] : NULL;
                        int idx;
                        if (argnome) {
                            idx = -1;
                            for (int k = 0; k < tdecl->names_len; k++) if (strcmp(tdecl->names[k], argnome) == 0) { idx = k; break; }
                            if (idx < 0) erro_fatal("linha %d: '%s' não tem campo '%s'", n->linha, nome, argnome);
                        } else idx = pos++;
                        if (idx >= tdecl->names_len) erro_fatal("linha %d: '%s' recebeu argumentos demais", n->linha, nome);
                        if (preenchido[idx]) erro_fatal("linha %d: campo '%s' de '%s' informado duas vezes", n->linha, tdecl->names[idx], nome);
                        campos[idx] = val; preenchido[idx] = 1;
                    }
                    for (int i = 0; i < tdecl->names_len; i++) {
                        if (!preenchido[i]) erro_fatal("linha %d: '%s' faltam campo(s)", n->linha, nome);
                        rclist_push(v.list, campos[i]);
                    }
                    return v;
                }
            }
            if (n->a->tipo == ND_FIELD) {
                /* 'receptor.nome(args)' — se 'nome' não é um campo de dado do struct, mas
                   bate com um método declarado 'em TipoDono', despacha como método (self =
                   receptor). Avalia o receptor UMA vez só aqui — não reavalia via ND_FIELD
                   normal depois, pra não duplicar efeito colateral. */
                Value alvo = avaliar(n->a->a, env);
                if (alvo.tipo == V_STRUCT) {
                    int n_campos = alvo.list ? alvo.list->len : 0;
                    int idx_campo = -1;
                    for (int i = 0; i < n_campos; i++) if (strcmp(alvo.field_names[i], n->a->str) == 0) { idx_campo = i; break; }
                    if (idx_campo < 0) {
                        Node *m = achar_metodo(alvo.str, n->a->str);
                        if (!m) { value_release(alvo); lancar_erro("linha %d: '%s' não tem campo nem método '%s'", n->linha, alvo.str, n->a->str); }
                        int nargs = n->list_len;
                        Value *args = alloca((nargs + 1) * sizeof(Value));
                        char **arg_nomes = alloca((nargs + 1) * sizeof(char *));
                        args[0] = alvo; arg_nomes[0] = NULL;
                        for (int i = 0; i < nargs; i++) { args[i + 1] = avaliar(n->list[i], env); arg_nomes[i + 1] = n->names ? n->names[i] : NULL; }
                        tarefa_atual->linha_chamada = n->linha;
                        return chamar_funcao(m, globais, args, arg_nomes, nargs + 1);
                    }
                    /* é campo de dado normal — extrai o valor chamável sem reavaliar o receptor */
                    Value alvo_chamavel = *alvo.list->itens[idx_campo];
                    value_retain(alvo_chamavel);
                    value_release(alvo);
                    int nargs = n->list_len;
                    Value *args = alloca((nargs + 1) * sizeof(Value));
                    char **arg_nomes = alloca((nargs + 1) * sizeof(char *));
                    for (int i = 0; i < nargs; i++) { args[i] = avaliar(n->list[i], env); arg_nomes[i] = n->names ? n->names[i] : NULL; }
                    tarefa_atual->linha_chamada = n->linha;
                    Value r = chamar_valor(alvo_chamavel, args, arg_nomes, nargs);
                    if (alvo_chamavel.tipo == V_BUILTIN) for (int i = 0; i < nargs; i++) value_release(args[i]);
                    value_release(alvo_chamavel);
                    return r;
                }
                value_release(alvo);
                lancar_erro("linha %d: campo '%s' não encontrado", n->linha, n->a->str);
            }
            Value alvo = avaliar(n->a, env);
            int nargs = n->list_len;
            Value *args = alloca((nargs + 1) * sizeof(Value));   /* +1: alloca(0) não é portável */
            char **arg_nomes = alloca((nargs + 1) * sizeof(char *));
            for (int i = 0; i < nargs; i++) { args[i] = avaliar(n->list[i], env); arg_nomes[i] = n->names ? n->names[i] : NULL; }
            tarefa_atual->linha_chamada = n->linha;
            Value r = chamar_valor(alvo, args, arg_nomes, nargs);
            /* chamadas de função definida pelo usuário consomem args via env_definir dentro de
               chamar_funcao; builtins não guardam args em lugar nenhum, então a chamada aqui é
               que precisa devolver essas referências */
            if (alvo.tipo == V_BUILTIN) for (int i = 0; i < nargs; i++) value_release(args[i]);
            value_release(alvo);
            return r;
        }
        case ND_FIELD: {
            Value alvo = avaliar(n->a, env);
            if (alvo.tipo == V_STRUCT) {
                int n_campos = alvo.list ? alvo.list->len : 0;
                for (int i = 0; i < n_campos; i++)
                    if (strcmp(alvo.field_names[i], n->str) == 0) {
                        Value r = *alvo.list->itens[i];
                        value_retain(r);
                        value_release(alvo);
                        return r;
                    }
            }
            value_release(alvo);
            lancar_erro("linha %d: campo '%s' não encontrado", n->linha, n->str);
        }
        case ND_INDEX: {
            Value alvo = avaliar(n->a, env);
            Value idx = avaliar(n->b, env);
            int n_itens = alvo.list ? alvo.list->len : 0;
            if (idx.tipo != V_INT) value_release(alvo);
            indice(idx, n->linha);
            if (alvo.tipo == V_LIST && idx.ival >= 0 && idx.ival < n_itens) {
                Value r = *alvo.list->itens[idx.ival];
                value_retain(r);
                value_release(alvo);
                return r;
            }
            value_release(alvo);
            lancar_erro("linha %d: índice fora dos limites", n->linha);
        }
        case ND_SLICE: {
            Value alvo = avaliar(n->a, env);
            if (alvo.tipo != V_LIST) { value_release(alvo); lancar_erro("linha %d: slice requer lista", n->linha); }
            long long n_itens = alvo.list ? alvo.list->len : 0;
            long long ini = 0, fim = n_itens;
            if (n->b) { Value vi = avaliar(n->b, env); ini = indice(vi, n->linha); }
            if (n->list_len) { Value vf = avaliar(n->list[0], env); fim = indice(vf, n->linha); }
            if (ini < 0) ini = 0;
            if (fim > n_itens) fim = n_itens;
            if (ini > fim) ini = fim;
            Value r = {0}; r.tipo = V_LIST; r.list = rclist_new();
            for (long long i = ini; i < fim; i++) {
                Value item = *alvo.list->itens[i];
                value_retain(item);
                rclist_push(r.list, item);
            }
            value_release(alvo);
            return r;
        }
        case ND_PROPAGATE: {
            Value v = avaliar(n->a, env);
            if (v.tipo != V_TAGGED) { value_release(v); lancar_erro("linha %d: operador '?' requer Opcional/Resultado", n->linha); }
            if (strcmp(v.str, "Ok") == 0 || strcmp(v.str, "Algo") == 0) {
                Value r = (v.list && v.list->len) ? *v.list->itens[0] : v_nulo();
                value_retain(r);
                value_release(v);
                return r;
            }
            /* Erro/Nada: propaga como retorno imediato da função atual — 'v' é consumido pelo mecanismo de retorno */
            if (tarefa_atual->profundidade == 0) { value_release(v); lancar_erro("linha %d: '?' só pode ser usado dentro de uma função", n->linha); }
            tarefa_atual->valor_retorno[tarefa_atual->profundidade - 1] = v;
            longjmp(tarefa_atual->pilha_retorno[tarefa_atual->profundidade - 1], 1);
        }
        default:
            erro_fatal("nó de expressão inesperado (tipo %d)", n->tipo);
    }
}

static void executar_bloco(Node **stmts, int len, Env *env) {
    for (int i = 0; i < len; i++) executar(stmts[i], env);
}

static Value builtin_imprimir(Value *args, int nargs) {
    for (int i = 0; i < nargs; i++) {
        char *t = valor_para_texto(args[i]);
        if (i) putchar(' ');
        fputs(t, stdout);
        free(t);
    }
    putchar('\n');
    return v_nulo();
}
static Value builtin_tamanho(Value *args, int nargs) {
    if (nargs != 1) lancar_erro_na_chamada("tamanho() espera 1 argumento");
    if (args[0].tipo == V_LIST) return v_int(args[0].list ? args[0].list->len : 0);
    if (args[0].tipo == V_STR) {
        long long n = 0;   /* caracteres, não bytes: os bytes 10xxxxxx continuam um caractere UTF-8 */
        for (const char *p = args[0].str; *p; p++) n += ((unsigned char)*p & 0xC0) != 0x80;
        return v_int(n);
    }
    lancar_erro_na_chamada("tamanho() espera uma lista ou um texto");
}
static Value builtin_adicionar(Value *args, int nargs) {
    if (nargs != 2 || args[0].tipo != V_LIST) lancar_erro_na_chamada("adicionar() espera (lista, valor)");
    value_retain(args[1]);
    rclist_push(args[0].list, args[1]);
    return v_nulo();
}
static Value builtin_remover(Value *args, int nargs) {
    if (nargs != 2 || args[0].tipo != V_LIST || args[1].tipo != V_INT) lancar_erro_na_chamada("remover() espera (lista, indice)");
    int n = args[0].list ? args[0].list->len : 0;
    if (args[1].ival < 0 || args[1].ival >= n) lancar_erro_na_chamada("remover(): índice fora dos limites");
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
static Value builtin_maiusculo(Value *args, int nargs) {
    if (nargs != 1 || args[0].tipo != V_STR) lancar_erro_na_chamada("maiusculo() espera 1 argumento texto");
    char *buf = xstrdup(args[0].str);
    trocar_caixa((unsigned char *)buf, 1);
    Value r = v_str(buf); free(buf); return r;
}
static Value builtin_minusculo(Value *args, int nargs) {
    if (nargs != 1 || args[0].tipo != V_STR) lancar_erro_na_chamada("minusculo() espera 1 argumento texto");
    char *buf = xstrdup(args[0].str);
    trocar_caixa((unsigned char *)buf, 0);
    Value r = v_str(buf); free(buf); return r;
}
static Value builtin_aparar(Value *args, int nargs) {
    if (nargs != 1 || args[0].tipo != V_STR) lancar_erro_na_chamada("aparar() espera 1 argumento texto");
    const char *s = args[0].str;
    while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r') s++;
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\n' || s[n - 1] == '\r')) n--;
    char *buf = xstrndup(s, n);
    Value r = v_str(buf); free(buf); return r;
}
static Value builtin_contem(Value *args, int nargs) {
    if (nargs != 2 || args[0].tipo != V_STR || args[1].tipo != V_STR) lancar_erro_na_chamada("contem() espera (texto, texto)");
    return v_bool(strstr(args[0].str, args[1].str) != NULL);
}
static Value builtin_substituir(Value *args, int nargs) {
    if (nargs != 3 || args[0].tipo != V_STR || args[1].tipo != V_STR || args[2].tipo != V_STR)
        lancar_erro_na_chamada("substituir() espera (texto, de, para)");
    const char *s = args[0].str, *de = args[1].str, *para = args[2].str;
    size_t de_len = strlen(de), para_len = strlen(para);
    if (de_len == 0) return v_str(s);
    size_t cap = strlen(s) + 1, out_len = 0;
    char *buf = xmalloc(cap);
    for (const char *p = s; *p; ) {
        if (strncmp(p, de, de_len) == 0) {
            if (out_len + para_len + 1 > cap) { cap = (out_len + para_len + 1) * 2; buf = xrealloc(buf, cap); }
            memcpy(buf + out_len, para, para_len); out_len += para_len; p += de_len;
        } else {
            if (out_len + 2 > cap) { cap *= 2; buf = xrealloc(buf, cap); }
            buf[out_len++] = *p++;
        }
    }
    buf[out_len] = 0;
    Value r = v_str(buf); free(buf); return r;
}
static Value builtin_dividir_texto(Value *args, int nargs) {
    if (nargs != 2 || args[0].tipo != V_STR || args[1].tipo != V_STR) lancar_erro_na_chamada("dividir_texto() espera (texto, separador)");
    Value r = {0}; r.tipo = V_LIST; r.list = rclist_new();
    const char *s = args[0].str, *sep = args[1].str;
    size_t sep_len = strlen(sep);
    if (sep_len == 0) { rclist_push(r.list, v_str(s)); return r; }
    const char *ini = s;
    for (const char *p = s; *p; ) {
        if (strncmp(p, sep, sep_len) == 0) {
            char *parte = xstrndup(ini, (size_t)(p - ini));
            rclist_push(r.list, v_str(parte)); free(parte);
            p += sep_len; ini = p;
        } else p++;
    }
    char *parte = xstrndup(ini, (size_t)(s + strlen(s) - ini));
    rclist_push(r.list, v_str(parte)); free(parte);
    return r;
}
static Value builtin_unir_texto(Value *args, int nargs) {
    if (nargs != 2 || args[0].tipo != V_LIST || args[1].tipo != V_STR) lancar_erro_na_chamada("unir_texto() espera (lista, separador)");
    int n = args[0].list ? args[0].list->len : 0;
    size_t cap = 1, len = 0;
    char *buf = xmalloc(cap); buf[0] = 0;
    for (int i = 0; i < n; i++) {
        char *texto = valor_para_texto(*args[0].list->itens[i]);
        size_t add = strlen(texto) + (i > 0 ? strlen(args[1].str) : 0);
        if (len + add + 1 > cap) { cap = (len + add + 1) * 2; buf = xrealloc(buf, cap); }
        if (i > 0) { strcpy(buf + len, args[1].str); len += strlen(args[1].str); }
        strcpy(buf + len, texto); len += strlen(texto);
        free(texto);
    }
    Value r = v_str(buf); free(buf); return r;
}

/* ---- stdlib básica: matemática ---- */
static Value builtin_abs(Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) lancar_erro_na_chamada("abs() espera 1 argumento numérico");
    if (args[0].tipo == V_DEC) return v_dec(fabs(args[0].dval));
    if (args[0].ival == LLONG_MIN) lancar_erro_na_chamada("abs(): o resultado passa do limite de inteiro64");
    return v_int(args[0].ival < 0 ? -args[0].ival : args[0].ival);
}
static Value inteiro_de(double d, const char *nome) {
    /* 2^63 é exato em double; o maior inteiro64, não. NaN também cai no erro. */
    if (!(d >= -9223372036854775808.0 && d < 9223372036854775808.0))
        lancar_erro_na_chamada("%s(): o resultado passa do limite de inteiro64", nome);
    return v_int((long long)d);
}
static Value builtin_piso(Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) lancar_erro_na_chamada("piso() espera 1 argumento numérico");
    return args[0].tipo == V_INT ? args[0] : inteiro_de(floor(args[0].dval), "piso");
}
static Value builtin_teto(Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) lancar_erro_na_chamada("teto() espera 1 argumento numérico");
    return args[0].tipo == V_INT ? args[0] : inteiro_de(ceil(args[0].dval), "teto");
}
static Value builtin_arredondar(Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) lancar_erro_na_chamada("arredondar() espera 1 argumento numérico");
    return args[0].tipo == V_INT ? args[0] : inteiro_de(round(args[0].dval), "arredondar");
}
static Value builtin_decimal(Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) lancar_erro_na_chamada("decimal() espera 1 argumento numérico");
    return v_dec(to_double(args[0]));
}
static Value builtin_raiz(Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) lancar_erro_na_chamada("raiz() espera 1 argumento numérico");
    return v_dec(sqrt(to_double(args[0])));
}
static Value builtin_potencia(Value *args, int nargs) {
    if (nargs != 2 || !eh_numerico(args[0]) || !eh_numerico(args[1])) lancar_erro_na_chamada("potencia() espera 2 argumentos numéricos");
    return v_dec(pow(to_double(args[0]), to_double(args[1])));
}
static Value builtin_minimo(Value *args, int nargs) {
    if (nargs != 2 || !eh_numerico(args[0]) || !eh_numerico(args[1])) lancar_erro_na_chamada("minimo() espera 2 argumentos numéricos");
    return comparar_numeros(args[0], args[1]) <= 0 ? args[0] : args[1];
}
static Value builtin_maximo(Value *args, int nargs) {
    if (nargs != 2 || !eh_numerico(args[0]) || !eh_numerico(args[1])) lancar_erro_na_chamada("maximo() espera 2 argumentos numéricos");
    return comparar_numeros(args[0], args[1]) >= 0 ? args[0] : args[1];
}

/* ---- stdlib básica: lista (complementa adicionar/remover) ---- */
static int cmp_value_asc(const void *a, const void *b) {
    Value *va = *(Value *const *)a, *vb = *(Value *const *)b;
    return va->tipo == V_STR ? strcmp(va->str, vb->str) : comparar_numeros(*va, *vb);
}
static Value builtin_ordenar(Value *args, int nargs) {
    if (nargs != 1 || args[0].tipo != V_LIST) lancar_erro_na_chamada("ordenar() espera 1 argumento lista");
    int n = args[0].list ? args[0].list->len : 0, textos = 0, numeros = 0;
    for (int i = 0; i < n; i++) {
        textos += args[0].list->itens[i]->tipo == V_STR;
        numeros += eh_numerico(*args[0].list->itens[i]);
    }
    if (textos != n && numeros != n) lancar_erro_na_chamada("ordenar(): a lista precisa ter só números ou só textos");
    if (n > 1) qsort(args[0].list->itens, args[0].list->len, sizeof(Value *), cmp_value_asc);
    return v_nulo();
}
static Value builtin_inverter(Value *args, int nargs) {
    if (nargs != 1 || args[0].tipo != V_LIST) lancar_erro_na_chamada("inverter() espera 1 argumento lista");
    if (args[0].list) {
        Value **it = args[0].list->itens; int n = args[0].list->len;
        for (int i = 0; i < n / 2; i++) { Value *tmp = it[i]; it[i] = it[n - 1 - i]; it[n - 1 - i] = tmp; }
    }
    return v_nulo();
}

/* ---- stdlib básica: arquivo, tempo, aleatório, matemática extra (Fase 7.4) ---- */
/* Lê até o fim, sem perguntar o tamanho antes: canais e dispositivos não têm um. NULL se a
   leitura falhar (no Linux, abrir uma pasta funciona e só a leitura falha). */
static char *ler_tudo(FILE *f, size_t *n) {
    size_t cap = 0, len = 0, lido;
    char *buf = NULL;
    do {
        if (cap - len < 4096) { cap = cap ? cap * 2 : 8192; buf = xrealloc(buf, cap); }
        lido = fread(buf + len, 1, cap - len - 1, f);
        len += lido;
    } while (lido > 0);
    if (ferror(f)) { free(buf); return NULL; }
    buf[len] = 0;
    *n = len;
    return buf;
}
/* fopen com caminho em UTF-8. No Windows o fopen lê o caminho na página de código do sistema:
   'relatório.txt' viraria 'relatÃ³rio.txt'. */
static FILE *abrir_arquivo(const char *caminho, const char *modo) {
#ifdef _WIN32
    wchar_t wmodo[8];
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, caminho, -1, NULL, 0);
    if (n <= 0 || !MultiByteToWideChar(CP_UTF8, 0, modo, -1, wmodo, 8)) return NULL;
    wchar_t *wcaminho = xmalloc((size_t)n * sizeof(wchar_t));
    MultiByteToWideChar(CP_UTF8, 0, caminho, -1, wcaminho, n);
    FILE *f = _wfopen(wcaminho, wmodo);
    free(wcaminho);
    return f;
#else
    return fopen(caminho, modo);
#endif
}
static Value builtin_ler_arquivo_texto(Value *args, int nargs) {
    if (nargs != 1 || args[0].tipo != V_STR) lancar_erro_na_chamada("ler_arquivo_texto() espera 1 argumento texto");
    FILE *f = abrir_arquivo(args[0].str, "rb");
    if (!f) lancar_erro_na_chamada("não foi possível abrir '%s' pra leitura", args[0].str);
    size_t n = 0;
    char *buf = ler_tudo(f, &n);
    fclose(f);
    if (!buf) lancar_erro_na_chamada("falha ao ler '%s'", args[0].str);
    if (memchr(buf, 0, n)) { free(buf); lancar_erro_na_chamada("'%s' não é um arquivo de texto", args[0].str); }
    Value r = v_str(buf);
    free(buf);
    return r;
}
static Value builtin_escrever_arquivo_texto(Value *args, int nargs) {
    if (nargs != 2 || args[0].tipo != V_STR || args[1].tipo != V_STR) lancar_erro_na_chamada("escrever_arquivo_texto() espera (caminho, conteudo)");
    FILE *f = abrir_arquivo(args[0].str, "wb");
    if (!f) lancar_erro_na_chamada("não foi possível abrir '%s' pra escrita", args[0].str);
    size_t n = strlen(args[1].str);
    int gravou = fwrite(args[1].str, 1, n, f) == n;
    if (fclose(f) != 0 || !gravou) lancar_erro_na_chamada("falha ao gravar '%s'", args[0].str);
    return v_nulo();
}
static Value builtin_agora_ms(Value *args, int nargs) {
    (void)args;
    if (nargs != 0) lancar_erro_na_chamada("agora_ms() não espera argumentos");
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
static uint64_t estado_aleatorio;
static uint64_t sortear(void) {
    uint64_t z = (estado_aleatorio += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}
static Value builtin_aleatorio(Value *args, int nargs) {
    (void)args;
    if (nargs != 0) lancar_erro_na_chamada("aleatorio() não espera argumentos");
    return v_dec((double)(sortear() >> 11) / 9007199254740992.0);   /* 53 bits / 2^53 */
}
static Value builtin_aleatorio_inteiro(Value *args, int nargs) {
    if (nargs != 2 || args[0].tipo != V_INT || args[1].tipo != V_INT) lancar_erro_na_chamada("aleatorio_inteiro() espera (min, max)");
    long long minv = args[0].ival, maxv = args[1].ival;
    if (maxv < minv) lancar_erro_na_chamada("aleatorio_inteiro(): max menor que min");
    uint64_t faixa = (uint64_t)maxv - (uint64_t)minv + 1;   /* 0 = todos os 2^64 valores */
    uint64_t x = sortear();
    if (faixa) {
        uint64_t sobra = (0 - faixa) % faixa;   /* descarta o começo que favoreceria alguns valores */
        while (x < sobra) x = sortear();
        x %= faixa;
    }
    return v_int((long long)((uint64_t)minv + x));
}
static Value builtin_seno(Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) lancar_erro_na_chamada("seno() espera 1 argumento numérico");
    return v_dec(sin(to_double(args[0])));
}
static Value builtin_cosseno(Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) lancar_erro_na_chamada("cosseno() espera 1 argumento numérico");
    return v_dec(cos(to_double(args[0])));
}
static Value builtin_log(Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) lancar_erro_na_chamada("log() espera 1 argumento numérico");
    return v_dec(log(to_double(args[0])));
}
static Value builtin_log10(Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) lancar_erro_na_chamada("log10() espera 1 argumento numérico");
    return v_dec(log10(to_double(args[0])));
}

/* ---- tabela central de builtins: um único ponto de registro, usado tanto
   pelo checador de tipos (checar_call) quanto pelo runtime (main). Adicionar
   um builtin novo é só acrescentar uma linha aqui — nada mais precisa mudar. ---- */
static Tipo *bc_desconhecido(Tipo **a, int n) { (void)a; (void)n; return tipo_new(TB_DESCONHECIDO); }
static Tipo *bc_int(Tipo **a, int n) { (void)a; (void)n; return tipo_new(TB_INT); }
static Tipo *bc_decimal(Tipo **a, int n) { (void)a; (void)n; return tipo_new(TB_DECIMAL); }
static Tipo *bc_texto(Tipo **a, int n) { (void)a; (void)n; return tipo_new(TB_TEXTO); }
static Tipo *bc_booleano(Tipo **a, int n) { (void)a; (void)n; return tipo_new(TB_BOOLEANO); }
static Tipo *bc_lista_texto(Tipo **a, int n) { (void)a; (void)n; Tipo *r = tipo_new(TB_LISTA); r->p1 = tipo_new(TB_TEXTO); return r; }
static Tipo *bc_remover(Tipo **a, int n) { return (n > 0 && a[0] && a[0]->base == TB_LISTA) ? a[0]->p1 : tipo_new(TB_DESCONHECIDO); }
static Tipo *bc_mesmo_arg0(Tipo **a, int n) { return (n > 0 && a[0]) ? a[0] : tipo_new(TB_DESCONHECIDO); }

typedef struct {
    const char *nome;
    const char *params;   /* uma letra por argumento, conferida antes da execução: i inteiro,
                             n número, t texto, l lista, m lista ou texto, q qualquer.
                             "*" = quantos vierem, de qualquer tipo */
    Tipo *(*checar)(Tipo **args, int nargs);
    Value (*fn)(Value *args, int nargs);
} BuiltinDef;

static BuiltinDef BUILTINS[] = {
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
static BuiltinDef *achar_builtin(const char *nome) {
    for (BuiltinDef *b = BUILTINS; b->nome; b++) if (strcmp(b->nome, nome) == 0) return b;
    return NULL;
}

/* Escopos de bloco são abertos e soltos aqui mesmo, logo após o uso, então um laço longo não
   acumula um Env por iteração. Quando o bloco é abandonado por longjmp, quem recebe o salto
   os solta (ver Vivo). */
#if defined(__GNUC__) && !defined(__clang__)
__attribute__((optimize("O0")))
#endif
static void executar(Node *n, Env *env) {
    checar_pilha();
    switch (n->tipo) {
        case ND_VAR_DECL: env_definir(env, n->str, avaliar(n->a, env)); return;
        case ND_ASSIGN: {
            Value v = avaliar(n->b, env);
            if (n->a->tipo == ND_IDENT) {
                if (!env_atribuir(env, n->a->str, v)) erro_fatal("linha %d: variável não definida: %s", n->linha, n->a->str);
            } else if (n->a->tipo == ND_FIELD) {
                Value alvo = avaliar(n->a->a, env);
                int n_campos = alvo.list ? alvo.list->len : 0;
                int achou = 0;
                for (int i = 0; i < n_campos; i++)
                    if (strcmp(alvo.field_names[i], n->a->str) == 0) {
                        Value velho = *alvo.list->itens[i];
                        *alvo.list->itens[i] = v;
                        value_release(velho);
                        achou = 1;
                        break;
                    }
                value_release(alvo);
                if (!achou) { value_release(v); lancar_erro("linha %d: campo '%s' não encontrado", n->linha, n->a->str); }
            } else if (n->a->tipo == ND_INDEX) {
                Value alvo = avaliar(n->a->a, env);
                Value idx = avaliar(n->a->b, env);
                int n_itens = alvo.list ? alvo.list->len : 0;
                if (idx.tipo != V_INT) { value_release(alvo); value_release(v); }
                indice(idx, n->linha);
                if (alvo.tipo != V_LIST || idx.ival < 0 || idx.ival >= n_itens) {
                    value_release(alvo); value_release(v);
                    lancar_erro("linha %d: índice fora dos limites", n->linha);
                }
                Value velho = *alvo.list->itens[idx.ival];
                *alvo.list->itens[idx.ival] = v;
                value_release(velho);
                value_release(alvo);
            } else { value_release(v); erro_fatal("linha %d: alvo de atribuição inválido", n->linha); }
            return;
        }
        case ND_IF: {
            int marca = tarefa_atual->n_vivos;
            if (condicao(avaliar(n->a, env), n->linha)) executar_bloco(n->list, n->list_len, abrir_escopo(env));
            else if (n->b && n->b->tipo == ND_IF) executar(n->b, env);
            else if (n->b) executar_bloco(n->b->list, n->b->list_len, abrir_escopo(env));
            soltar_vivos(marca);
            return;
        }
        case ND_MATCH: {
            int marca = tarefa_atual->n_vivos;
            Value alvo = avaliar(n->a, env);
            guardar_vivo(alvo);
            for (int i = 0; i < n->list_len; i++) {
                Node *clausula = n->list[i];
                Env *local = abrir_escopo(env);
                if (casa_padrao(clausula->a, alvo, local) &&
                    (!clausula->b || condicao(avaliar(clausula->b, local), clausula->linha))) {
                    executar_bloco(clausula->list, clausula->list_len, local);
                    soltar_vivos(marca);
                    return;
                }
                soltar_vivos(marca + 1);
            }
            soltar_vivos(marca);
            lancar_erro("linha %d: 'combinar' não exaustivo", n->linha);
        }
        case ND_RETURN: {
            tarefa_atual->valor_retorno[tarefa_atual->profundidade - 1] = n->a ? avaliar(n->a, env) : v_nulo();
            longjmp(tarefa_atual->pilha_retorno[tarefa_atual->profundidade - 1], 1);
        }
        case ND_WHILE:
            while (condicao(avaliar(n->a, env), n->linha)) {
                int marca = tarefa_atual->n_vivos;
                executar_bloco(n->list, n->list_len, abrir_escopo(env));
                soltar_vivos(marca);
            }
            return;
        case ND_FOREACH: {
            int marca = tarefa_atual->n_vivos;
            Value it = avaliar(n->a, env);
            if (it.tipo != V_LIST) { value_release(it); lancar_erro("linha %d: 'para cada' requer uma lista", n->linha); }
            guardar_vivo(it);
            /* itens acrescentados durante o laço ficam de fora; removidos encurtam o laço */
            int n_itens = it.list ? it.list->len : 0;
            for (int i = 0; i < n_itens && i < it.list->len; i++) {
                Env *local = abrir_escopo(env);
                Value item = *it.list->itens[i]; value_retain(item);
                env_definir(local, n->str, item);
                executar_bloco(n->list, n->list_len, local);
                soltar_vivos(marca + 1);
            }
            soltar_vivos(marca);
            return;
        }
        case ND_TRY: {
            Tarefa *const volatile t = tarefa_atual;
            if (t->pilha_excecao_topo >= MAX_PROFUNDIDADE) erro_fatal("pilha de tratamento de erro excedida");
            /* 'volatile': lidas depois do longjmp, quando o padrão C só garante o valor de
               variáveis automáticas voláteis */
            volatile int minha_exc = t->pilha_excecao_topo++;
            volatile int prof_salva = t->profundidade;
            volatile int marca = t->n_vivos;
            Node *const volatile n_v = n;
            Env *const volatile env_v = env;
            t->capturando[minha_exc] = 0;
            if (setjmp(t->pilha_excecao[minha_exc]) == 0) {
                executar_bloco(n_v->list, n_v->list_len, abrir_escopo(env_v));
            } else {
                /* o salto pode ter abandonado chamadas, blocos e outros 'tentar' */
                soltar_tratadores(minha_exc + 1);
                soltar_vivos(marca);
                t->profundidade = prof_salva;
                /* este 'tentar' continua na pilha durante o 'capturar', marcado: assim um
                   'tentar' aninhado ali usa a posição seguinte, em vez de sobrescrever esta */
                t->capturando[minha_exc] = 1;
                Env *local = abrir_escopo(env_v);
                value_retain(t->valor_excecao[minha_exc]);
                env_definir(local, n_v->str, t->valor_excecao[minha_exc]);
                executar_bloco(n_v->b->list, n_v->b->list_len, local);
            }
            soltar_vivos(marca);
            soltar_tratadores(minha_exc);
            return;
        }
        case ND_TASK: agendar_tarefa(n, env); return;   /* enfileira, não roda na hora — ver escalonador */
        case ND_CEDER: trocar_para_escalonador(); return;
        case ND_RELANCAR: {
            Tarefa *t = tarefa_atual;
            for (int i = t->pilha_excecao_topo - 1; i >= 0; i--)
                if (t->capturando[i]) { value_retain(t->valor_excecao[i]); lancar_valor(t->valor_excecao[i]); }
            erro_fatal("linha %d: 'relancar' só pode ser usado dentro de um bloco 'capturar'", n->linha);
        }
        case ND_EXPR_STMT: { Value v = avaliar(n->a, env); value_release(v); return; }
        default: erro_fatal("linha %d: instrução inesperada (tipo %d)", n->linha, n->tipo);
    }
}

/* arquivo de código-fonte; 'linha' é a do 'importar' que o pediu, ou 0 no arquivo principal */
static char *ler_arquivo(const char *caminho, int linha) {
    FILE *f = abrir_arquivo(caminho, "rb");
    if (!f) erro_arquivo("E6002", linha, "não foi possível abrir '%s'", caminho);
    size_t n = 0;
    char *buf = ler_tudo(f, &n);
    fclose(f);
    if (!buf) erro_arquivo("E6003", linha, "falha ao ler '%s'", caminho);
    if (memchr(buf, 0, n)) erro_arquivo("E6004", linha, "'%s' não é um arquivo de texto", caminho);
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

static EscopoTipo *esc_new(EscopoTipo *pai) {
    EscopoTipo *e = xmalloc(sizeof(EscopoTipo));
    memset(e, 0, sizeof *e);
    e->pai = pai;
    return e;
}
static void esc_definir(EscopoTipo *e, const char *nome, Tipo *t) {
    /* tipo NULL (ex.: item de uma lista criada com '[]') é "não sei", mas esc_buscar usa NULL
       pra "não existe" — sem isso, a variável era acusada de não definida */
    if (!t) t = tipo_new(TB_DESCONHECIDO);
    for (int i = 0; i < e->len; i++) if (strcmp(e->nomes[i], nome) == 0) { e->tipos[i] = t; return; }
    CRESCER(e->nomes, e->len, e->cap_nomes);
    CRESCER(e->tipos, e->len, e->cap_tipos);
    e->nomes[e->len] = xstrdup(nome);
    e->tipos[e->len++] = t;
}
static Tipo *esc_buscar(EscopoTipo *e, const char *nome) {
    for (EscopoTipo *a = e; a; a = a->pai)
        for (int i = 0; i < a->len; i++)
            if (strcmp(a->nomes[i], nome) == 0) return a->tipos[i];
    return NULL;
}

static Node **funcoes_decls; static int n_funcoes_decls = 0, cap_funcoes_decls = 0;
static Node *achar_funcao_decl(const char *nome) {
    for (int i = 0; i < n_funcoes_decls; i++) if (strcmp(funcoes_decls[i]->str, nome) == 0) return funcoes_decls[i];
    return NULL;
}

static void erro_tipo(const char *codigo, int linha, const char *fmt, ...) {
    char corpo[512];
    va_list ap;
    va_start(ap, fmt); vsnprintf(corpo, sizeof corpo, fmt, ap); va_end(ap);
    diagnosticar(codigo, linha, corpo);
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
static const char *voce_quis_dizer(const char *certo) {
    static char texto[300];
    if (!certo) return "";
    snprintf(texto, sizeof texto, ". Você quis dizer '%s'?", certo);
    return texto;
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
static const char *parecido_visivel(EscopoTipo *esc, const char *nome) {
    const char *achado = parecido_no_escopo(esc, nome);
    if (!achado) achado = parecido_decl(funcoes_decls, n_funcoes_decls, nome);
    for (BuiltinDef *b = BUILTINS; !achado && b->nome; b++) if (so_muda_acento(b->nome, nome)) achado = b->nome;
    return achado;
}
/* 'tipo' com esse nome declarado no arquivo em conferência; os de um módulo têm prefixo no nome */
static int tipo_do_arquivo(const char *nome) {
    for (int i = 0; i < n_decls_tipos; i++) {
        const char *t = decls_tipos[i]->str, *fim = strrchr(t, '.'), *privado = strrchr(t, ':');
        if (privado > fim) fim = privado;
        if (decls_tipos[i]->arquivo == arquivo_atual && strcmp(fim ? fim + 1 : t, nome) == 0) return 1;
    }
    return 0;
}
/* define uma variável escrita pelo usuário; recusa a que só difere no acento de outra visível e a
   que tem o nome de um 'tipo', porque 'Nome(...)' ficaria ambíguo */
static void declarar_variavel(EscopoTipo *esc, const char *nome, Tipo *t, int linha) {
    const char *outro = esc_buscar(esc, nome) ? NULL : parecido_no_escopo(esc, nome);
    if (tipo_do_arquivo(nome)) erro_tipo("E3017", linha, "'%s' é o nome de um tipo; escolha outro nome para a variável", nome);
    if (eh_tag_construtora(nome)) erro_tipo("E3018", linha, "'%s' é um construtor da linguagem; escolha outro nome para a variável", nome);
    if (outro) erro_tipo("E3001", linha, "já existe '%s'; '%s' só muda o acento", outro, nome);
    esc_definir(esc, nome, t);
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

#define TAM_NOME_TIPO 240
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
static const char *tipo_nome_legivel(Tipo *t) {
    static char textos[4][TAM_NOME_TIPO];
    static int vez;
    if (!t || t->base == TB_DESCONHECIDO) return "desconhecido";
    char *out = textos[vez = (vez + 1) % 4];
    out[0] = 0;
    escrever_tipo(out, t, 0);
    return out;
}

static Tipo *checar_expr(Node *n, EscopoTipo *esc);
static void checar_stmt(Node *n, EscopoTipo *esc, Tipo *retorno_esperado);
static void checar_stmt_lista(Node **stmts, int len, EscopoTipo *esc, Tipo *retorno_esperado);
static void checar_corpo(Node *f, EscopoTipo *esc);

/* função cujo corpo está sendo checado: tipo de retorno declarado (NULL = nenhum) e se a
   expressão atual é a de um 'tarefa', que roda fora de qualquer função */
static Tipo *retorno_atual;
static int em_tarefa;
static int em_capturar;   /* dentro de um bloco 'capturar' da função atual */

static int eh_funcao(Tipo *t) { return t && t->base == TB_NOMEADO && strcmp(t->nome, "Funcao") == 0; }
static int tipo_conhecido(Tipo *t) { return t && t->base != TB_DESCONHECIDO; }

static void exigir_booleano(Tipo *t, int linha, const char *onde) {
    if (tipo_conhecido(t) && t->base != TB_BOOLEANO)
        erro_tipo("E4001", linha, "%s precisa ser booleano, mas é %s", onde, tipo_nome_legivel(t));
}
static void exigir_inteiro(Tipo *t, int linha, const char *onde) {
    if (tipo_conhecido(t) && t->base != TB_INT)
        erro_tipo("E4002", linha, "%s precisa ser inteiro, mas é %s", onde, tipo_nome_legivel(t));
}

/* confere os nomes de tipo escritos numa anotação */
static void checar_tipo_existe(Tipo *t, int linha) {
    if (!t) return;
    if (t->base == TB_NOMEADO && !eh_funcao(t) && !achar_tipo_decl(t->nome)) {
        int generico = 0;
        for (int i = 0; i < n_nomes_genericos; i++) if (strcmp(nomes_genericos[i], t->nome) == 0) generico = 1;
        if (!generico) erro_tipo("E3002", linha, "tipo não existe: '%s'%s", t->nome,
                                  voce_quis_dizer(parecido_decl(decls_tipos, n_decls_tipos, t->nome)));
    }
    checar_tipo_existe(t->p1, linha);
    checar_tipo_existe(t->p2, linha);
}

/* Confere os argumentos de uma chamada contra os parâmetros de 'decl' (função, método ou
   campos de um 'tipo'), do mesmo jeito que chamar_funcao os distribui. 'pula' é 1 em método:
   o primeiro parâmetro é a instância. */
static void checar_argumentos(Node *n, Tipo **args, Node *decl, int pula, const char *oque, const char *nome) {
    int n_fixos = decl->variadico ? decl->names_len - 1 : decl->names_len;
    char *preenchido = xmalloc(n_fixos + 1);
    memset(preenchido, 0, n_fixos + 1);
    int pos = pula, sobras = 0, nomeado_errado = 0;
    for (int i = 0; i < n->list_len; i++) {
        const char *argnome = n->names ? n->names[i] : NULL;
        int idx = -1;
        if (argnome) {
            for (int k = pula; k < n_fixos; k++) if (strcmp(decl->names[k], argnome) == 0) { idx = k; break; }
            if (idx < 0) {
                erro_tipo("E3003", n->list[i]->linha, "%s '%s' não tem '%s'%s", oque, nome, argnome,
                          voce_quis_dizer(parecido_em(decl->names + pula, n_fixos - pula, argnome)));
                nomeado_errado = 1;
                continue;
            }
        } else if (pos < n_fixos) idx = pos++;
        else if (decl->variadico) idx = n_fixos;
        else { sobras++; continue; }
        if (idx < n_fixos) {
            if (preenchido[idx]) erro_tipo("E5001", n->list[i]->linha, "'%s' de '%s' informado duas vezes", decl->names[idx], nome);
            preenchido[idx] = 1;
        }
        if (!tipos_compativeis(decl->tipos_lista[idx], args[i]))
            erro_tipo("E5002", n->list[i]->linha, "'%s' de '%s' espera %s, recebeu %s",
                      decl->names[idx], nome, tipo_nome_legivel(decl->tipos_lista[idx]), tipo_nome_legivel(args[i]));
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
            erro_tipo("E5003", n->linha, "falta '%s' na chamada de '%s'", decl->names[falta], nome);
        else if (decl->variadico)
            erro_tipo("E5004", n->linha, "%s '%s' espera pelo menos %d argumento(s), recebeu %d", oque, nome, minimo, n->list_len);
        else if (minimo == maximo)
            erro_tipo("E5005", n->linha, "%s '%s' espera %d argumento(s), recebeu %d", oque, nome, maximo, n->list_len);
        else
            erro_tipo("E5006", n->linha, "%s '%s' espera entre %d e %d argumentos, recebeu %d", oque, nome, minimo, maximo, n->list_len);
    }
    free(preenchido);
}

static Tipo *checar_builtin(Node *n, Tipo **args, BuiltinDef *b) {
    int nargs = n->list_len;
    for (int i = 0; i < nargs; i++)
        if (n->names && n->names[i]) erro_tipo("E5007", n->list[i]->linha, "'%s' não aceita argumento nomeado", b->nome);
    if (b->params[0] == '*') return b->checar(args, nargs);
    int esperados = (int)strlen(b->params);
    if (nargs != esperados) {
        erro_tipo("E5008", n->linha, "função '%s' espera %d argumento(s), recebeu %d", b->nome, esperados, nargs);
        return b->checar(args, nargs);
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
        if (quer) erro_tipo("E5009", n->list[i]->linha, "argumento %d de '%s' espera %s, recebeu %s", i + 1, b->nome, quer, tipo_nome_legivel(args[i]));
    }
    if (b->fn == builtin_adicionar && args[0] && args[0]->base == TB_LISTA && !tipos_compativeis(args[0]->p1, args[1]))
        erro_tipo("E4003", n->linha, "a lista guarda %s, mas recebeu %s", tipo_nome_legivel(args[0]->p1), tipo_nome_legivel(args[1]));
    if ((b->fn == builtin_minimo || b->fn == builtin_maximo) && !tipos_compativeis(args[0], args[1]))
        erro_tipo("E5010", n->linha, "'%s' precisa de dois números do mesmo tipo — use decimal(x)", b->nome);
    return b->checar(args, nargs);
}

static Tipo *checar_call(Node *n, EscopoTipo *esc) {
    if (n->a->tipo == ND_FIELD) {
        Tipo *alvo = checar_expr(n->a->a, esc);
        Node *tdecl = alvo && alvo->base == TB_NOMEADO ? achar_tipo_decl(alvo->nome) : NULL;
        int eh_campo = 0;
        if (tdecl) for (int i = 0; i < tdecl->names_len; i++) if (strcmp(tdecl->names[i], n->a->str) == 0) eh_campo = 1;
        Tipo **args = alloca((n->list_len + 1) * sizeof(Tipo *));
        for (int i = 0; i < n->list_len; i++) args[i] = checar_expr(n->list[i], esc);
        if (!eh_campo && tipo_conhecido(alvo) && !eh_funcao(alvo)) {
            Node *m = alvo->base == TB_NOMEADO ? achar_metodo(alvo->nome, n->a->str) : NULL;
            if (m) {
                checar_argumentos(n, args, m, 1, "método", n->a->str);
                return m->tipo1 ? m->tipo1 : tipo_new(TB_DESCONHECIDO);
            }
            const char *certo = tdecl ? parecido_em(tdecl->names, tdecl->names_len, n->a->str) : NULL;
            for (int i = 0; tdecl && !certo && i < n_metodos_decls; i++)
                if (strcmp(metodos_decls[i]->dono, alvo->nome) == 0) certo = parecido_decl(&metodos_decls[i], 1, n->a->str);
            erro_tipo("E3004", n->linha, "tipo '%s' não tem campo nem método '%s'%s", tipo_nome_legivel(alvo), n->a->str, voce_quis_dizer(certo));
        }
        return tipo_new(TB_DESCONHECIDO);   /* campo que guarda função, ou tipo desconhecido */
    }
    Tipo *alvo = n->a->tipo == ND_IDENT ? NULL : checar_expr(n->a, esc);
    Tipo **args = alloca((n->list_len + 1) * sizeof(Tipo *));
    for (int i = 0; i < n->list_len; i++) args[i] = checar_expr(n->list[i], esc);
    if (n->a->tipo == ND_IDENT) {
        const char *nome = n->a->str;
        if (eh_tag_construtora(nome)) {
            int opcional = strcmp(nome, "Algo") == 0 || strcmp(nome, "Nada") == 0;
            int maximo = strcmp(nome, "Nada") != 0;
            if (n->list_len > maximo) erro_tipo("E5011", n->linha, "'%s' aceita no máximo %d valor(es), recebeu %d", nome, maximo, n->list_len);
            Tipo *r = tipo_new(opcional ? TB_OPCIONAL : TB_RESULTADO);
            Tipo *conteudo = n->list_len ? args[0] : NULL;
            if (strcmp(nome, "Erro") == 0) r->p2 = conteudo; else r->p1 = conteudo;
            return r;
        }
        Node *decl = achar_tipo_decl(nome);
        if (decl) {
            checar_argumentos(n, args, decl, 0, "tipo", nome);
            Tipo *r = tipo_new(TB_NOMEADO); r->nome = xstrdup(nome); return r;
        }
        alvo = esc_buscar(esc, nome);   /* variável local esconde função de mesmo nome */
        if (!alvo) {
            if ((decl = achar_funcao_decl(nome))) {
                checar_argumentos(n, args, decl, 0, "função", nome);
                return decl->tipo1 ? decl->tipo1 : tipo_new(TB_DESCONHECIDO);
            }
            BuiltinDef *b = achar_builtin(nome);
            if (b) return checar_builtin(n, args, b);
            const char *certo = parecido_visivel(esc, nome);
            if (!certo) certo = parecido_decl(decls_tipos, n_decls_tipos, nome);
            erro_tipo("E3005", n->linha, "função ou variável não definida: '%s'%s", nome, voce_quis_dizer(certo));
        }
    }
    if (tipo_conhecido(alvo) && !eh_funcao(alvo)) erro_tipo("E5012", n->linha, "valor do tipo %s não pode ser chamado como função", tipo_nome_legivel(alvo));
    return tipo_new(TB_DESCONHECIDO);
}

static Tipo *checar_expr(Node *n, EscopoTipo *esc) {
    checar_aninhamento(n->linha);
    switch (n->tipo) {
        case ND_LIT_INT: return tipo_new(TB_INT);
        case ND_LIT_DEC: return tipo_new(TB_DECIMAL);
        case ND_LIT_BOOL: return tipo_new(TB_BOOLEANO);
        case ND_STR_INTERP:
            for (int i = 0; i < n->list_len; i++)
                if (n->list[i]->tipo != ND_LIT_STR_PART) checar_expr(n->list[i], esc);
            return tipo_new(TB_TEXTO);
        case ND_IDENT: {
            if (strcmp(n->str, "Nada") == 0) return tipo_new(TB_OPCIONAL);
            if (eh_tag_construtora(n->str)) return tipo_new(TB_DESCONHECIDO);
            Tipo *t = esc_buscar(esc, n->str);
            if (!t && !achar_funcao_decl(n->str) && !achar_builtin(n->str))
                erro_tipo("E3006", n->linha, "variável não definida: '%s'%s", n->str, voce_quis_dizer(parecido_visivel(esc, n->str)));
            return t ? t : tipo_new(TB_DESCONHECIDO);
        }
        case ND_BINARY: {
            Tipo *a = checar_expr(n->a, esc);
            Tipo *b = checar_expr(n->b, esc);
            const char *op = n->str;
            if (strcmp(op, "e") == 0 || strcmp(op, "ou") == 0) {
                exigir_booleano(a, n->linha, "cada lado de 'e'/'ou'");
                exigir_booleano(b, n->linha, "cada lado de 'e'/'ou'");
                return tipo_new(TB_BOOLEANO);
            }
            if (strcmp(op, "==") == 0 || strcmp(op, "!=") == 0) {
                if (!(tipo_eh_numerico(a) && tipo_eh_numerico(b)) && !tipos_compativeis(a, b))
                    erro_tipo("E4004", n->linha, "'%s' entre %s e %s: os tipos são diferentes", op, tipo_nome_legivel(a), tipo_nome_legivel(b));
                return tipo_new(TB_BOOLEANO);
            }
            if (op[0] == '<' || op[0] == '>') {
                int serve = !tipo_conhecido(a) || !tipo_conhecido(b)
                          || (tipo_eh_numerico(a) && tipo_eh_numerico(b)) || (a->base == TB_TEXTO && b->base == TB_TEXTO);
                if (!serve) erro_tipo("E4005", n->linha, "'%s' só compara números entre si ou textos entre si, não %s e %s", op, tipo_nome_legivel(a), tipo_nome_legivel(b));
                return tipo_new(TB_BOOLEANO);
            }
            /* + - * / % : aritmética só entre mesmo tipo numérico, ou '+' entre texto */
            if (a && b && a->base == TB_TEXTO && b->base == TB_TEXTO && strcmp(n->str, "+") == 0)
                return tipo_new(TB_TEXTO);
            if (tipo_eh_numerico(a) && tipo_eh_numerico(b)) {
                if (a->base != b->base)
                    erro_tipo("E4006", n->linha, "'%s' entre %s e %s sem conversão explícita — use decimal(x) ou trate um dos dois",
                        n->str, tipo_nome_legivel(a), tipo_nome_legivel(b));
                return a->base == TB_DECIMAL || b->base == TB_DECIMAL ? tipo_new(TB_DECIMAL) : tipo_new(TB_INT);
            }
            if (a && b && a->base != TB_DESCONHECIDO && b->base != TB_DESCONHECIDO)
                erro_tipo("E4007", n->linha, "operador '%s' não se aplica entre %s e %s", n->str, tipo_nome_legivel(a), tipo_nome_legivel(b));
            return tipo_new(TB_DESCONHECIDO);
        }
        case ND_UNARY: {
            Tipo *a = checar_expr(n->a, esc);
            if (strcmp(n->str, "nao") == 0) { exigir_booleano(a, n->linha, "o valor negado"); return tipo_new(TB_BOOLEANO); }
            if (tipo_conhecido(a) && !tipo_eh_numerico(a)) erro_tipo("E4008", n->linha, "'-' não se aplica a %s", tipo_nome_legivel(a));
            return a;
        }
        case ND_LIST_LIT: {
            Tipo *elem = NULL;
            for (int i = 0; i < n->list_len; i++) {
                Tipo *t = checar_expr(n->list[i], esc);
                if (!elem) elem = t;
                else if (!tipos_compativeis(elem, t))
                    erro_tipo("E4009", n->list[i]->linha, "lista de %s com um item %s", tipo_nome_legivel(elem), tipo_nome_legivel(t));
            }
            Tipo *r = tipo_new(TB_LISTA); r->p1 = elem; return r;
        }
        case ND_FUNC_LIT: {
            /* corrente com 'esc' (não esc_new(NULL)) porque a closure pode referenciar
               variáveis do escopo que a envolve — checagem real do corpo, mas o tipo estático
               da função-valor em si fica DESCONHECIDO (sem representação de "tipo função"
               ainda, ver LINGUAGEM.md — evita falso positivo em vez de modelar tipo função) */
            EscopoTipo *local = esc_new(esc);
            checar_corpo(n, local);
            return tipo_new(TB_DESCONHECIDO);
        }
        case ND_CALL: return checar_call(n, esc);
        case ND_FIELD: {
            Tipo *alvo = checar_expr(n->a, esc);
            if (alvo && alvo->base == TB_NOMEADO) {
                Node *tdecl = achar_tipo_decl(alvo->nome);
                if (tdecl) {
                    for (int i = 0; i < tdecl->names_len; i++)
                        if (strcmp(tdecl->names[i], n->str) == 0) return tdecl->tipos_lista[i];
                    erro_tipo("E3007", n->linha, "tipo '%s' não tem campo '%s'%s", alvo->nome, n->str,
                              voce_quis_dizer(parecido_em(tdecl->names, tdecl->names_len, n->str)));
                }
            } else if (tipo_conhecido(alvo)) erro_tipo("E3008", n->linha, "%s não tem campo '%s'", tipo_nome_legivel(alvo), n->str);
            return tipo_new(TB_DESCONHECIDO);
        }
        case ND_INDEX: {
            Tipo *alvo = checar_expr(n->a, esc);
            exigir_inteiro(checar_expr(n->b, esc), n->linha, "o índice");
            if (tipo_conhecido(alvo) && alvo->base != TB_LISTA) erro_tipo("E4010", n->linha, "%s não aceita índice, só lista", tipo_nome_legivel(alvo));
            if (alvo && alvo->base == TB_LISTA) return alvo->p1 ? alvo->p1 : tipo_new(TB_DESCONHECIDO);
            return tipo_new(TB_DESCONHECIDO);
        }
        case ND_SLICE: {
            Tipo *alvo = checar_expr(n->a, esc);
            if (n->b) exigir_inteiro(checar_expr(n->b, esc), n->linha, "o início da fatia");
            if (n->list_len) exigir_inteiro(checar_expr(n->list[0], esc), n->linha, "o fim da fatia");
            if (tipo_conhecido(alvo) && alvo->base != TB_LISTA) erro_tipo("E4011", n->linha, "%s não aceita fatia, só lista", tipo_nome_legivel(alvo));
            return (alvo && alvo->base == TB_LISTA) ? alvo : tipo_new(TB_DESCONHECIDO);
        }
        case ND_PROPAGATE: {
            Tipo *alvo = checar_expr(n->a, esc);
            if (alvo && alvo->base != TB_DESCONHECIDO && alvo->base != TB_OPCIONAL && alvo->base != TB_RESULTADO) {
                erro_tipo("E4012", n->linha, "operador '?' requer Opcional/Resultado, mas expressão é do tipo %s", tipo_nome_legivel(alvo));
                return tipo_new(TB_DESCONHECIDO);
            }
            if (em_tarefa) erro_tipo("E4013", n->linha, "'?' não pode ser usado direto em 'tarefa': não há função de onde retornar");
            else if (tipo_conhecido(retorno_atual) && retorno_atual->base != TB_OPCIONAL && retorno_atual->base != TB_RESULTADO)
                erro_tipo("E4014", n->linha, "'?' exige que a função devolva Opcional ou Resultado, mas ela declara -> %s", tipo_nome_legivel(retorno_atual));
            else if (tipo_conhecido(retorno_atual) && tipo_conhecido(alvo) &&
                     (retorno_atual->base != alvo->base || !tipos_compativeis(retorno_atual->p2, alvo->p2)))
                erro_tipo("E4015", n->linha, "'?' sobre %s numa função que devolve %s", tipo_nome_legivel(alvo), tipo_nome_legivel(retorno_atual));
            return alvo && alvo->p1 ? alvo->p1 : tipo_new(TB_DESCONHECIDO);
        }
        default: return tipo_new(TB_DESCONHECIDO);
    }
}

/* 1 se o padrão casa com qualquer valor */
static int padrao_aceita_tudo(Node *pat) { return pat->tipo == ND_PAT_WILDCARD || pat->tipo == ND_PAT_BIND; }

/* confere os construtores de um padrão e define as variáveis que ele cria */
static void checar_padrao(Node *pat, Tipo *alvo, EscopoTipo *esc) {
    if (pat->tipo == ND_PAT_BIND) { declarar_variavel(esc, pat->str, alvo, pat->linha); return; }
    if (pat->tipo == ND_PAT_LITERAL) {
        Tipo *t = checar_expr(pat->a, esc);
        if (!tipos_compativeis(alvo, t)) erro_tipo("E4016", pat->linha, "caso %s nunca casa com %s", tipo_nome_legivel(t), tipo_nome_legivel(alvo));
        return;
    }
    if (pat->tipo != ND_PAT_CTOR) return;
    int opcional = strcmp(pat->str, "Algo") == 0 || strcmp(pat->str, "Nada") == 0;
    if (!eh_tag_construtora(pat->str)) erro_tipo("E3009", pat->linha, "'%s' não pode ser usado como padrão; os construtores são Algo, Nada, Ok e Erro", pat->str);
    else if (tipo_conhecido(alvo) && alvo->base != (opcional ? TB_OPCIONAL : TB_RESULTADO))
        erro_tipo("E4017", pat->linha, "caso '%s' nunca casa com %s", pat->str, tipo_nome_legivel(alvo));
    else if (!pat->bval && pat->list_len != (strcmp(pat->str, "Nada") != 0))
        erro_tipo("E5013", pat->linha, "caso '%s' recebeu %d nome(s) entre parênteses", pat->str, pat->list_len);
    Tipo *conteudo = !alvo ? NULL : strcmp(pat->str, "Erro") == 0 ? alvo->p2 : alvo->p1;
    for (int i = 0; i < pat->list_len; i++) checar_padrao(pat->list[i], conteudo, esc);
}

/* exaustividade de 'combinar': para Opcional exige Algo+Nada (ou curinga/variável), para
   Resultado exige Ok+Erro. Um caso com guarda, ou que só aceita certos conteúdos, não conta. */
static void checar_exaustividade(Node *match, Tipo *alvo) {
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
        erro_tipo("E4018", match->linha, "'combinar' não exaustivo: faltam os casos '%s' e/ou '%s' (ou um curinga '_')", nome_a, nome_b);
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

static void checar_stmt(Node *n, EscopoTipo *esc, Tipo *retorno_esperado) {
    checar_aninhamento(n->linha);
    switch (n->tipo) {
        case ND_VAR_DECL: {
            Tipo *vt = checar_expr(n->a, esc);
            checar_tipo_existe(n->tipo1, n->linha);
            if (n->tipo1 && !tipos_compativeis(n->tipo1, vt))
                erro_tipo("E4019", n->linha, "'%s' declarada como %s, mas recebeu %s", n->str, tipo_nome_legivel(n->tipo1), tipo_nome_legivel(vt));
            declarar_variavel(esc, n->str, n->tipo1 ? n->tipo1 : vt, n->linha);
            return;
        }
        case ND_ASSIGN: {
            Tipo *alvo = checar_expr(n->a, esc), *valor = checar_expr(n->b, esc);
            if (n->a->tipo != ND_IDENT && n->a->tipo != ND_FIELD && n->a->tipo != ND_INDEX)
                erro_tipo("E4020", n->linha, "só é possível atribuir a uma variável, um campo ou um item de lista");
            else if (n->a->tipo == ND_IDENT && !esc_buscar(esc, n->a->str) && (achar_funcao_decl(n->a->str) || achar_builtin(n->a->str)))
                erro_tipo("E3010", n->linha, "'%s' é uma função e não pode ser trocada", n->a->str);
            else if (!tipos_compativeis(alvo, valor))
                erro_tipo("E4021", n->linha, "%s%s%s é %s, mas recebeu %s", n->a->str ? "'" : "", n->a->str ? n->a->str : "o item", n->a->str ? "'" : "",
                          tipo_nome_legivel(alvo), tipo_nome_legivel(valor));
            return;
        }
        case ND_IF: {
            exigir_booleano(checar_expr(n->a, esc), n->linha, "a condição de 'se'");
            checar_stmt_lista(n->list, n->list_len, esc_new(esc), retorno_esperado);
            if (n->b) {
                if (n->b->tipo == ND_IF) checar_stmt(n->b, esc, retorno_esperado);
                else checar_stmt_lista(n->b->list, n->b->list_len, esc_new(esc), retorno_esperado);
            }
            return;
        }
        case ND_MATCH: {
            Tipo *alvo = checar_expr(n->a, esc);
            checar_exaustividade(n, alvo);
            for (int i = 0; i < n->list_len; i++) {
                Node *clausula = n->list[i];
                EscopoTipo *local = esc_new(esc);
                checar_padrao(clausula->a, alvo, local);
                if (clausula->b) exigir_booleano(checar_expr(clausula->b, local), clausula->linha, "a condição do 'caso'");
                checar_stmt_lista(clausula->list, clausula->list_len, local, retorno_esperado);
            }
            return;
        }
        case ND_RETURN: {
            Tipo *rt = n->a ? checar_expr(n->a, esc) : tipo_new(TB_DESCONHECIDO);
            if (retorno_esperado && n->a && !tipos_compativeis(retorno_esperado, rt))
                erro_tipo("E4022", n->linha, "'retornar' devolve %s, mas a função declara -> %s", tipo_nome_legivel(rt), tipo_nome_legivel(retorno_esperado));
            if (retorno_esperado && !n->a)
                erro_tipo("E4023", n->linha, "'retornar' sem valor, mas a função declara -> %s", tipo_nome_legivel(retorno_esperado));
            return;
        }
        case ND_WHILE:
            exigir_booleano(checar_expr(n->a, esc), n->linha, "a condição de 'enquanto'");
            checar_stmt_lista(n->list, n->list_len, esc_new(esc), retorno_esperado);
            return;
        case ND_FOREACH: {
            Tipo *it = checar_expr(n->a, esc);
            if (tipo_conhecido(it) && it->base != TB_LISTA) erro_tipo("E4027", n->linha, "'para cada' percorre uma lista, mas recebeu %s", tipo_nome_legivel(it));
            EscopoTipo *local = esc_new(esc);
            declarar_variavel(local, n->str, it && it->base == TB_LISTA ? it->p1 : tipo_new(TB_DESCONHECIDO), n->linha);
            checar_stmt_lista(n->list, n->list_len, local, retorno_esperado);
            return;
        }
        case ND_TRY: {
            checar_stmt_lista(n->list, n->list_len, esc_new(esc), retorno_esperado);
            EscopoTipo *esc_captura = esc_new(esc);
            declarar_variavel(esc_captura, n->str, tipo_new(TB_TEXTO), n->linha); /* valor lançado é sempre texto (mensagem) */
            em_capturar++;
            checar_stmt_lista(n->b->list, n->b->list_len, esc_captura, retorno_esperado);
            em_capturar--;
            return;
        }
        case ND_TASK: em_tarefa = 1; checar_expr(n->a, esc); em_tarefa = 0; return;
        case ND_CEDER: return;
        case ND_RELANCAR:
            if (!em_capturar) erro_tipo("E4024", n->linha, "'relancar' só pode ser usado dentro de um bloco 'capturar'");
            return;
        case ND_EXPR_STMT: checar_expr(n->a, esc); return;
        default: return;
    }
}
static void checar_stmt_lista(Node **stmts, int len, EscopoTipo *esc, Tipo *retorno_esperado) {
    for (int i = 0; i < len; i++) checar_stmt(stmts[i], esc, retorno_esperado);
}

/* define os parâmetros de 'decl' no escopo de checagem 'esc' — o último parâmetro de uma
   função variádica entra como Lista<tipo_declarado>, não o tipo do elemento, porque é
   assim que ele existe dentro do corpo (ver chamar_funcao). */
static void esc_definir_parametros(EscopoTipo *esc, Node *decl) {
    for (int j = 0; j < decl->names_len; j++) {
        checar_tipo_existe(decl->tipos_lista[j], decl->linha);
        for (int k = 0; k < j; k++)
            if (strcmp(decl->names[k], decl->names[j]) == 0) erro_tipo("E3011", decl->linha, "parâmetro repetido: '%s'", decl->names[j]);
        if (decl->defaults && decl->defaults[j]) {
            Tipo *t = checar_expr(decl->defaults[j], esc);
            if (!tipos_compativeis(decl->tipos_lista[j], t))
                erro_tipo("E4025", decl->linha, "valor padrão de '%s' deveria ser %s, mas é %s", decl->names[j], tipo_nome_legivel(decl->tipos_lista[j]), tipo_nome_legivel(t));
        }
        Tipo *t = decl->tipos_lista[j];
        if (decl->variadico && j == decl->names_len - 1) { t = tipo_new(TB_LISTA); t->p1 = decl->tipos_lista[j]; }
        declarar_variavel(esc, decl->names[j], t, decl->linha);
    }
}

/* parâmetros e corpo de uma função, método ou função anônima */
static void checar_corpo(Node *f, EscopoTipo *esc) {
    Tipo *retorno_salvo = retorno_atual;
    int tarefa_salva = em_tarefa, capturar_salvo = em_capturar;
    retorno_atual = f->tipo1;
    em_tarefa = em_capturar = 0;
    checar_tipo_existe(f->tipo1, f->linha);
    esc_definir_parametros(esc, f);
    checar_stmt_lista(f->list, f->list_len, esc, f->tipo1);
    if (f->tipo1 && !sempre_termina(f->list, f->list_len))
        erro_tipo("E4026", f->linha, "função '%s' declara -> %s, mas pode terminar sem 'retornar'", f->str, tipo_nome_legivel(f->tipo1));
    retorno_atual = retorno_salvo;
    em_tarefa = tarefa_salva;
    em_capturar = capturar_salvo;
}

/* o mesmo nome declarado duas vezes (no programa inteiro a segunda venceria em silêncio) ou
   dois nomes que só diferem no acento */
static void checar_repetidos(Node **decls, int n, const char *oque) {
    for (int i = 0; i < n; i++) {
        arquivo_atual = decls[i]->arquivo;
        for (int k = 0; k < i; k++) {
            if (decls[i]->dono && strcmp(decls[i]->dono, decls[k]->dono) != 0) continue;
            if (strcmp(decls[i]->str, decls[k]->str) == 0)
                erro_tipo("E3012", decls[i]->linha, "%s '%s' repete o nome usado na linha %d", oque, decls[i]->str, decls[k]->linha);
            else if (so_muda_acento(decls[i]->str, decls[k]->str))
                erro_tipo("E3013", decls[i]->linha, "%s '%s' só muda o acento de '%s', da linha %d", oque, decls[i]->str, decls[k]->str, decls[k]->linha);
            else continue;
            break;
        }
    }
}

static void checar_programa(Node *programa) {
    for (int i = 0; i < programa->list_len; i++)
        if (programa->list[i]->tipo == ND_FUNC_DECL && !programa->list[i]->dono) {
            CRESCER(funcoes_decls, n_funcoes_decls, cap_funcoes_decls);
            funcoes_decls[n_funcoes_decls++] = programa->list[i];
        }
    checar_repetidos(funcoes_decls, n_funcoes_decls, "função");
    checar_repetidos(decls_tipos, n_decls_tipos, "tipo");
    checar_repetidos(metodos_decls, n_metodos_decls, "método");

    for (int i = 0; i < n_decls_tipos; i++) {
        Node *t = decls_tipos[i];
        arquivo_atual = t->arquivo;
        for (int j = 0; j < t->names_len; j++) {
            checar_tipo_existe(t->tipos_lista[j], t->linha);
            for (int k = 0; k < j; k++)
                if (strcmp(t->names[k], t->names[j]) == 0) erro_tipo("E3014", t->linha, "campo repetido em '%s': '%s'", t->str, t->names[j]);
                else if (so_muda_acento(t->names[k], t->names[j])) erro_tipo("E3015", t->linha, "campos de '%s' só diferem no acento: '%s' e '%s'", t->str, t->names[k], t->names[j]);
        }
    }
    for (int i = 0; i < n_funcoes_decls; i++) {
        Node *f = funcoes_decls[i];
        arquivo_atual = f->arquivo;
        if (strcmp(f->str, "principal") == 0 && f->names_len > 0) erro_tipo("E5014", f->linha, "'principal' não recebe parâmetros");
        checar_corpo(f, esc_new(NULL));
    }
    /* métodos já foram coletados por main() */
    for (int i = 0; i < n_metodos_decls; i++) {
        Node *m = metodos_decls[i];
        arquivo_atual = m->arquivo;
        if (!achar_tipo_decl(m->dono))
            erro_tipo("E3016", m->linha, "método '%s' declarado 'em %s', mas '%s' não é um tipo conhecido", m->str, m->dono, m->dono);
        if (m->names_len == 0) erro_tipo("E5015", m->linha, "método '%s' precisa receber a instância como primeiro parâmetro", m->str);
        checar_corpo(m, esc_new(NULL));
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

static Tarefa *fila_pronta_ini = NULL, *fila_pronta_fim = NULL;

static void enfileirar_tarefa(Tarefa *t) {
    t->prox = NULL;
    if (fila_pronta_fim) fila_pronta_fim->prox = t; else fila_pronta_ini = t;
    fila_pronta_fim = t;
}
static Tarefa *desenfileirar_tarefa(void) {
    if (!fila_pronta_ini) return NULL;
    Tarefa *t = fila_pronta_ini;
    fila_pronta_ini = t->prox;
    if (!fila_pronta_ini) fila_pronta_fim = NULL;
    t->prox = NULL;
    return t;
}

/* Três implementações da mesma interface:
     trocar_para(t)               escalonador -> tarefa
     trocar_para_escalonador()    tarefa atual -> escalonador
     contexto_criar/liberar(t)    prepara/desfaz t->ctx; a tarefa começa em tarefa_corpo()
     escalonador_preparar()       chamada uma vez, antes de tudo */
static void tarefa_corpo(void);

#if defined(TAREFAS_FIBER)
static LPVOID ctx_escalonador;

static void trocar_para(Tarefa *t) { SwitchToFiber(t->ctx); }
static void trocar_para_escalonador(void) { SwitchToFiber(ctx_escalonador); }
static VOID CALLBACK tarefa_entrada(LPVOID param) {
    (void)param;
    tarefa_corpo();
    for (;;) trocar_para_escalonador();   /* uma fiber que retorna encerraria a thread */
}
static void contexto_criar(Tarefa *t) {
    /* CreateFiber só recebe o tamanho inicial; o reservado viria do cabeçalho do .exe */
    t->ctx = CreateFiberEx(TAREFA_PILHA_INICIAL, TAREFA_TAM_PILHA, 0, tarefa_entrada, NULL);
    if (!t->ctx) erro_fatal("falha ao criar fiber pra tarefa");
}
static void contexto_liberar(Tarefa *t) { DeleteFiber(t->ctx); }
static void escalonador_preparar(void) {
    ctx_escalonador = ConvertThreadToFiber(NULL);
    if (!ctx_escalonador) erro_fatal("falha ao converter thread principal em fiber");
}

#elif defined(TAREFAS_ASM)
/* Empilha os registradores que a convenção de chamada manda preservar, guarda o topo da pilha
   em *salvo e continua na pilha 'nova', desempilhando os dela. Pro compilador é uma chamada
   de função comum: tudo que não é salvo aqui ele já considera perdido. */
void enlace_trocar_pilha(void **salvo, void *nova) __asm__("enlace_trocar_pilha");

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
);
/* controles FP, 6 registradores, endereço de entrada e um "endereço de retorno" nulo: ao
   entrar em tarefa_entrada, rsp fica em 8 (mod 16), como depois de um call de verdade */
#define QUADRO_PALAVRAS 9
#define QUADRO_ENTRADA 7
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
);
#define QUADRO_PALAVRAS 20
#define QUADRO_ENTRADA 11   /* x30, pra onde o ret salta */
#endif

static void *ctx_escalonador;

static void trocar_para(Tarefa *t) { enlace_trocar_pilha(&ctx_escalonador, t->ctx); }
static void trocar_para_escalonador(void) { enlace_trocar_pilha(&tarefa_atual->ctx, ctx_escalonador); }
static void tarefa_entrada(void) {
    tarefa_corpo();
    for (;;) trocar_para_escalonador();   /* não há pra onde retornar */
}
static void contexto_criar(Tarefa *t) {
    t->pilha_c = xmalloc(TAREFA_TAM_PILHA);
    uintptr_t topo = ((uintptr_t)t->pilha_c + TAREFA_TAM_PILHA) & ~(uintptr_t)15;
    uint64_t *quadro = (uint64_t *)topo - QUADRO_PALAVRAS;
    memset(quadro, 0, QUADRO_PALAVRAS * sizeof *quadro);
#if defined(__x86_64__)
    /* a tarefa herda os controles de ponto flutuante de quem a criou */
    uint32_t mxcsr; uint16_t fcw;
    __asm__ volatile("stmxcsr %0\n\tfnstcw %1" : "=m"(mxcsr), "=m"(fcw));
    quadro[0] = mxcsr | (uint64_t)fcw << 32;
#endif
    quadro[QUADRO_ENTRADA] = (uint64_t)(uintptr_t)tarefa_entrada;
    t->ctx = quadro;
}
static void contexto_liberar(Tarefa *t) { free(t->pilha_c); }
static void escalonador_preparar(void) {}

#else /* TAREFAS_PTHREAD */
/* Uma thread por tarefa, mas só a dona da 'vez' anda; as outras (e o escalonador) dormem.
   Continua cooperativo: o mutex serve pra passar a vez, não pra dividir trabalho. */
typedef struct { pthread_t thread; pthread_cond_t acorda; } TarefaThread;
static pthread_mutex_t trava_vez = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t acorda_escalonador = PTHREAD_COND_INITIALIZER;
static Tarefa *vez = NULL;   /* NULL = escalonador */

static void esperar_vez(Tarefa *t) {
    while (vez != t) pthread_cond_wait(&((TarefaThread *)t->ctx)->acorda, &trava_vez);
}
static void trocar_para(Tarefa *t) {
    pthread_mutex_lock(&trava_vez);
    vez = t;
    pthread_cond_signal(&((TarefaThread *)t->ctx)->acorda);
    while (vez) pthread_cond_wait(&acorda_escalonador, &trava_vez);
    pthread_mutex_unlock(&trava_vez);
}
static void trocar_para_escalonador(void) {
    Tarefa *eu = tarefa_atual;
    pthread_mutex_lock(&trava_vez);
    vez = NULL;
    pthread_cond_signal(&acorda_escalonador);
    esperar_vez(eu);
    pthread_mutex_unlock(&trava_vez);
}
static void *tarefa_entrada(void *param) {
    pthread_mutex_lock(&trava_vez);
    esperar_vez(param);
    pthread_mutex_unlock(&trava_vez);
    tarefa_corpo();
    pthread_mutex_lock(&trava_vez);
    vez = NULL;
    pthread_cond_signal(&acorda_escalonador);
    pthread_mutex_unlock(&trava_vez);
    return NULL;
}
static void contexto_criar(Tarefa *t) {
    TarefaThread *tt = xmalloc(sizeof *tt);
    pthread_attr_t attr;
    t->ctx = tt;
    pthread_cond_init(&tt->acorda, NULL);
    pthread_attr_init(&attr);
    if (pthread_attr_setstacksize(&attr, TAREFA_TAM_PILHA) != 0 ||
        pthread_create(&tt->thread, &attr, tarefa_entrada, t) != 0)
        erro_fatal("falha ao criar thread pra tarefa");
    pthread_attr_destroy(&attr);
}
static void contexto_liberar(Tarefa *t) {
    TarefaThread *tt = t->ctx;
    pthread_join(tt->thread, NULL);
    pthread_cond_destroy(&tt->acorda);
    free(tt);
}
static void escalonador_preparar(void) {}
#endif

/* roda a chamada guardada na tarefa (setada pelo escalonador em 'tarefa_atual' logo antes
   de trocar pra cá — tanto na primeira vez quanto em toda retomada depois de um 'ceder')
   até ela terminar; quem chama (tarefa_entrada) devolve o controle pro escalonador */
static void tarefa_corpo(void) {
    Tarefa *t = tarefa_atual;
    t->limite_pilha = AQUI_NA_PILHA - TAREFA_TAM_PILHA + TAREFA_FOLGA_PILHA;
    Value v = t->eh_principal ? chamar_funcao(t->chamada, globais, NULL, NULL, 0)
                               : avaliar(t->chamada, t->env);
    value_release(v);
    t->concluida = 1;
}

static Tarefa *tarefa_alocar_base(void) {
    Tarefa *t = xmalloc(sizeof(Tarefa));
    memset(t, 0, sizeof(Tarefa));
    t->pilha_retorno = xmalloc(MAX_PROFUNDIDADE * sizeof(jmp_buf));
    t->valor_retorno = xmalloc(MAX_PROFUNDIDADE * sizeof(Value));
    t->pilha_excecao = xmalloc(MAX_PROFUNDIDADE * sizeof(jmp_buf));
    t->capturando = xmalloc(MAX_PROFUNDIDADE);
    t->valor_excecao = xmalloc(MAX_PROFUNDIDADE * sizeof(Value));
    contexto_criar(t);
    return t;
}
static Tarefa *tarefa_criar(Node *chamada, Env *env) {
    Tarefa *t = tarefa_alocar_base();
    t->chamada = chamada;
    t->env = env;
    env_retain(env); /* a tarefa pode rodar bem depois de quem a criou já ter saído de escopo */
    return t;
}
static Node *ident_oculto(int i, int linha) {
    char nome[24];
    snprintf(nome, sizeof nome, "tarefa:%d", i);   /* ':' não existe em nome de variável */
    Node *n = node_new(ND_IDENT, linha);
    n->str = xstrdup(nome);
    return n;
}
/* 'tarefa f(x)' calcula 'f' e 'x' já, e deixa pra depois só a chamada: a tarefa recebe os
   valores de quando foi agendada. Eles ficam num escopo próprio dela, e 'n->b' é a mesma chamada
   lendo desse escopo (montada uma vez por 'tarefa' do código). */
static void agendar_tarefa(Node *n, Env *env) {
    Node *c = n->a;
    if (c->tipo != ND_CALL) { enfileirar_tarefa(tarefa_criar(c, env)); return; }
    int construtor = c->a->tipo == ND_IDENT && (eh_tag_construtora(c->a->str) || achar_tipo_decl(c->a->str));
    int metodo = c->a->tipo == ND_FIELD;
    if (!n->b) {
        Node *d = node_new(ND_CALL, c->linha);
        d->names = c->names;
        for (int i = 0; i < c->list_len; i++) list_add(&d->list, &d->list_len, ident_oculto(i, c->linha));
        Node *alvo = construtor ? c->a : ident_oculto(-1, c->linha);
        if (metodo) {
            d->a = node_new(ND_FIELD, c->a->linha);
            d->a->str = c->a->str;
            d->a->a = alvo;
        } else d->a = alvo;
        n->b = d;
    }
    int marca = tarefa_atual->n_vivos;
    Env *valores = abrir_escopo(env);
    if (!construtor) env_definir(valores, "tarefa:-1", avaliar(metodo ? c->a->a : c->a, env));
    for (int i = 0; i < c->list_len; i++) env_definir(valores, n->b->list[i]->str, avaliar(c->list[i], env));
    enfileirar_tarefa(tarefa_criar(n->b, valores));
    soltar_vivos(marca);
}
static Tarefa *tarefa_criar_principal(Node *decl_principal) {
    Tarefa *t = tarefa_alocar_base();
    t->chamada = decl_principal;
    t->eh_principal = 1;
    return t;
}
static void tarefa_liberar(Tarefa *t) {
    free(t->pilha_retorno); free(t->valor_retorno);
    free(t->pilha_excecao); free(t->valor_excecao); free(t->capturando);
    free(t->vivos);
    env_release(t->env);
    contexto_liberar(t);
    free(t);
}

/* laço principal do escalonador: roda até a tarefa 'principal' terminar. Tarefas que cedem
   voltam pro fim da fila; tarefas que terminam são liberadas (exceto a 'principal', que fica
   pro chamador liberar/ignorar — o processo sai logo depois de qualquer forma). */
static void escalonador_rodar(Tarefa *principal) {
    enfileirar_tarefa(principal);
    while (!principal->concluida) {
        Tarefa *prox = desenfileirar_tarefa();
        if (!prox) break; /* fila vazia sem 'principal' concluída não deveria acontecer */
        tarefa_atual = prox;
        trocar_para(prox);
        if (prox->concluida) { if (prox != principal) tarefa_liberar(prox); }
        else enfileirar_tarefa(prox);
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
        argv[i] = xmalloc((size_t)tam);
        WideCharToMultiByte(CP_UTF8, 0, w[i], -1, argv[i], tam, NULL, NULL);
    }
    LocalFree(w);
}
#endif

static int uso(const char *programa) {
    fprintf(stderr, "uso: %s <arquivo.enlace>\n"
                    "     %s --verificar [--biblioteca] [--formato json] <arquivo.enlace>\n"
                    "     %s --versao\n", programa, programa, programa);
    return modo == EXECUTAR ? 1 : 2;
}

int main(int argc, char **argv) {
#ifdef _WIN32
    /* sem isso, o console do Windows mostra acentos como lixo (Ã©, Ã¡ etc.)
       porque o cmd/PowerShell por padrão usa CP850/1252, não UTF-8 */
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    argumentos_utf8(argc, argv);
#endif
    base_pilha_analise = AQUI_NA_PILHA;
    const char *arquivo = argc == 2 ? argv[1] : NULL;
    int biblioteca = 0;   /* conferir um módulo, que não precisa de 'principal' */
    if (argc == 2 && (strcmp(argv[1], "--versao") == 0 || strcmp(argv[1], "--versão") == 0)) { printf("Enlace " ENLACE_VERSAO "\n"); return 0; }
    if (argc >= 2 && strcmp(argv[1], "--verificar") == 0) {
        modo = VERIFICAR_TEXTO;
        arquivo = NULL;
        for (int i = 2; i < argc; i++) {
            if (strcmp(argv[i], "--biblioteca") == 0) biblioteca = 1;
            else if (strcmp(argv[i], "--formato") == 0 && i + 1 < argc && strcmp(argv[i + 1], "json") == 0) { modo = VERIFICAR_JSON; i++; }
            else if (strncmp(argv[i], "--", 2) == 0 || arquivo) return uso(argv[0]);
            else arquivo = argv[i];
        }
    }
    if (!arquivo) return uso(argv[0]);
    /* registra o arquivo raiz na pilha/cache de importação ANTES de parseá-lo, senão um
       'importar' que forma ciclo de volta pro próprio arquivo raiz não seria detectado
       (só arquivos que passaram por mesclar_importado ficavam na pilha) */
    pilha_importacao_push(arquivo);
    normalizar_caminho(pilha_importacao[0]);
    arquivo_atual = registrar_arquivo(pilha_importacao[0]);
    char *fonte = ler_arquivo(arquivo, 0);
    conferir_utf8(fonte);
    Tokens toks = lexar(fonte, 1);
    Node *programa = parse(toks);
    n_pilha_importacao--;

    globais = env_new(NULL);
    estado_aleatorio = (uint64_t)builtin_agora_ms(NULL, 0).ival ^ (uint64_t)(uintptr_t)globais;
    for (BuiltinDef *b = BUILTINS; b->nome; b++) {
        Value f = {0}; f.tipo = V_BUILTIN; f.builtin = b->fn;
        env_definir(globais, b->nome, f);
    }

    Node *principal = NULL;
    for (int i = 0; i < programa->list_len; i++) {
        Node *d = programa->list[i];
        if (d->tipo == ND_FUNC_DECL && d->dono) {
            CRESCER(metodos_decls, n_metodos_decls, cap_metodos_decls);
            metodos_decls[n_metodos_decls++] = d;
        } else if (d->tipo == ND_FUNC_DECL) {
            Value f = {0}; f.tipo = V_FUNC; f.func_decl = d; f.closure = globais; env_retain(globais);
            env_definir(globais, d->str, f);
            if (strcmp(d->str, "principal") == 0) principal = d;
        } else if (d->tipo == ND_TIPO_DECL) {
            CRESCER(decls_tipos, n_decls_tipos, cap_decls_tipos);
            decls_tipos[n_decls_tipos++] = d;
        }
    }
    if (!principal && !biblioteca) {
        const char *falta = "função 'principal' não encontrada";
        if (modo == EXECUTAR) erro_fatal("%s", falta);
        diagnosticar("E6005", 1, falta);
    }

    checar_programa(programa);
    if (modo != EXECUTAR) terminar_verificacao();
    if (n_diagnosticos > 0) {
        fprintf(stderr, "%d erro(s) de tipo -- o programa não foi executado:\n", n_diagnosticos);
        for (int i = 0; i < n_diagnosticos; i++) fprintf(stderr, "  linha %d: %s\n", diagnosticos[i].linha, diagnosticos[i].mensagem);
        return 1;
    }

    escalonador_preparar();
    escalonador_rodar(tarefa_criar_principal(principal));
    return 0;
}

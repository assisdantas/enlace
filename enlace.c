/* ============================================================
   ENLACE — interpretador de referência em C puro (sem libs externas
   além da libc). Substitui o protótipo em Python pelo mesmo motivo
   que o compilador final será em C/LLVM: nenhuma dependência de
   runtime pra rodar o binário final.

   Uso:  ./enlace caminho/arquivo.enlace
   Build: gcc -std=c11 -O2 -o enlace enlace.c

   Este arquivo cobre lexador, AST e parser. A interpretação (avaliador)
   está em enlace_interp.c, compilado junto (ver final do arquivo p/
   nota de organização) — na prática, por simplicidade de build,
   TUDO está neste único arquivo enlace.c.
   ============================================================ */

/* -std=c11 esconde clock_gettime e alloca nos cabeçalhos da glibc. Precisa vir antes de
   qualquer #include. */
#ifndef _WIN32
#define _DEFAULT_SOURCE 1
#endif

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

static void *xmalloc(size_t n) {
    void *p = malloc(n);
    if (!p) { fprintf(stderr, "erro: sem memória\n"); exit(1); }
    return p;
}
static void *xrealloc(void *p, size_t n) {
    void *q = realloc(p, n);
    if (!q) { fprintf(stderr, "erro: sem memória\n"); exit(1); }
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

static _Noreturn void erro_fatal(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "erro: ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
    exit(1);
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
    {NULL, 0}
};

static int indent_largura(const char *s, int n) {
    int w = 0;
    for (int i = 0; i < n; i++) w += (s[i] == '\t') ? 4 : 1;
    return w;
}

static Tokens lexar(const char *fonte) {
    Tokens toks = {0};
    int pilha[256]; int topo = 0; pilha[0] = 0;
    int linha = 1;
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
                if (topo + 1 >= 256) erro_fatal("indentação profunda demais na linha %d", linha);
                pilha[++topo] = indent;
                tokens_push(&toks, T_INDENT, NULL, linha);
            }
            while (indent < pilha[topo]) {
                topo--;
                tokens_push(&toks, T_DEDENT, NULL, linha);
            }
            if (indent != pilha[topo]) erro_fatal("indentação inconsistente na linha %d", linha);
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
                    char *txt = xstrndup(ini, p - ini);
                    tokens_push(&toks, T_DEC, txt, linha);
                    free(txt);
                } else {
                    char *txt = xstrndup(ini, p - ini);
                    tokens_push(&toks, T_INT, txt, linha);
                    free(txt);
                }
                continue;
            }
            if (*p == '"') {
                p++;
                const char *ini = p;
                while (*p && *p != '"') {
                    if (*p == '\\' && p[1]) p++;
                    p++;
                }
                char *txt = xstrndup(ini, p - ini);
                tokens_push(&toks, T_STR, txt, linha);
                free(txt);
                if (*p == '"') p++;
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
            if (!achou) erro_fatal("caractere inesperado '%c' na linha %d", *p, linha);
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
    int linha;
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
    if (!checa(p, t)) erro_fatal("linha %d: esperado %s", pk(p)->linha, desc);
    return avanca(p);
}
static void pula_newlines(Parser *p) { while (checa(p, T_NEWLINE)) avanca(p); }

static char *ler_arquivo(const char *caminho);
static int eh_tag_construtora(const char *nome);

static Node *parse_expressao(Parser *p);
static Node **parse_bloco(Parser *p, int *out_len);
static Node **parse_corpo(Parser *p, int *out_len);
static Node *parse_instrucao(Parser *p);
static Node *parse_primaria(Parser *p);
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
static char *generic_params_ativos[8];
static int n_generic_params_ativos = 0;
static int eh_generic_param_ativo(const char *nome) {
    for (int i = 0; i < n_generic_params_ativos; i++) if (strcmp(generic_params_ativos[i], nome) == 0) return 1;
    return 0;
}

static Tipo *parse_tipo(Parser *p) {
    Token *t = avanca(p); /* nome base (IDENT ou palavra de tipo primitivo) */
    char *nome = t->texto ? xstrdup(t->texto) : xstrdup("?");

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
    if (strcmp(nome, "decimal") == 0 && checa(p, T_ABRE_P)) {
        avanca(p);
        espera(p, T_INT, "precisão do decimal");
        espera(p, T_VIRGULA, "','");
        espera(p, T_INT, "escala do decimal");
        espera(p, T_FECHA_P, "')'");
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
    if (checa(p, T_INT) || checa(p, T_DEC) || checa(p, T_STR) || checa(p, T_VERDADEIRO) || checa(p, T_FALSO)) {
        Node *n = node_new(ND_PAT_LITERAL, linha);
        n->a = parse_primaria(p);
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
    Node *n = node_new(ND_PAT_BIND, linha);
    n->str = xstrdup(id->texto);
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
   'apelido.Tipo(...)'). Caminho é resolvido relativo ao diretório de trabalho do processo,
   não ao arquivo que importa — ver LINGUAGEM.md.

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
static char *aliases_importados[64]; static int n_aliases_importados = 0;
static char *pilha_importacao[64]; static int n_pilha_importacao = 0;

static int eh_alias_importado(const char *nome) {
    for (int i = 0; i < n_aliases_importados; i++) if (strcmp(aliases_importados[i], nome) == 0) return 1;
    return 0;
}
static char *nome_qualificado(const char *apelido, const char *nome) {
    size_t tam = strlen(apelido) + strlen(nome) + 2;
    char *r = xmalloc(tam);
    snprintf(r, tam, "%s.%s", apelido, nome);
    return r;
}

static int eh_nome_local(const char *nome, char **locais, int n_locais) {
    for (int i = 0; i < n_locais; i++) if (strcmp(locais[i], nome) == 0) return 1;
    return 0;
}
/* percorre um Tipo (e seus p1/p2, pra genéricos tipo Lista<Vetor2>) trocando toda menção a
   um nome LOCAL do arquivo importado pelo nome qualificado — sem isso, a assinatura de um
   método/função do próprio arquivo importado (que referencia seus tipos pelo nome original,
   sem saber que vai ser importado) para de bater com o tipo já renomeado */
static void renomear_tipo(Tipo *t, const char *apelido, char **locais, int n_locais) {
    if (!t) return;
    if (t->base == TB_NOMEADO && t->nome && eh_nome_local(t->nome, locais, n_locais)) {
        char *novo = nome_qualificado(apelido, t->nome);
        free(t->nome); t->nome = novo;
    }
    renomear_tipo(t->p1, apelido, locais, n_locais);
    renomear_tipo(t->p2, apelido, locais, n_locais);
}
/* percorre TODA a subárvore (corpo de função/método, expressões, padrões) trocando
   identificadores/chamadas que referenciam um nome LOCAL (função ou tipo) pelo qualificado —
   mesma razão do renomear_tipo, mas pro CÓDIGO em vez da assinatura. Tags embutidas
   (Algo/Nada/Ok/Erro) nunca são tocadas. */
static void renomear_nos(Node *n, const char *apelido, char **locais, int n_locais) {
    if (!n) return;
    if (n->tipo == ND_IDENT && n->str && !eh_tag_construtora(n->str) && eh_nome_local(n->str, locais, n_locais)) {
        char *novo = nome_qualificado(apelido, n->str);
        free(n->str); n->str = novo;
    }
    renomear_tipo(n->tipo1, apelido, locais, n_locais);
    for (int i = 0; i < n->tipos_lista_len; i++) renomear_tipo(n->tipos_lista[i], apelido, locais, n_locais);
    renomear_nos(n->a, apelido, locais, n_locais);
    renomear_nos(n->b, apelido, locais, n_locais);
    for (int i = 0; i < n->list_len; i++) renomear_nos(n->list[i], apelido, locais, n_locais);
    if (n->defaults) for (int i = 0; i < n->names_len; i++) renomear_nos(n->defaults[i], apelido, locais, n_locais);
}

static void mesclar_importado(Node *prog, const char *caminho, const char *apelido) {
    for (int i = 0; i < n_pilha_importacao; i++)
        if (strcmp(pilha_importacao[i], caminho) == 0) erro_fatal("importação cíclica envolvendo '%s'", caminho);
    aliases_importados[n_aliases_importados++] = xstrdup(apelido);

    pilha_importacao[n_pilha_importacao++] = xstrdup(caminho);
    char *fonte = ler_arquivo(caminho);
    Tokens toks = lexar(fonte);
    free(fonte);
    Node *sub = parse(toks);
    n_pilha_importacao--;

    /* nomes locais do arquivo importado ANTES de renomear (funções livres e tipos — métodos
       não contam, são acessados via '.', nunca por nome livre). CÓPIAS, não ponteiros pro
       'str' original — o laço abaixo faz free()+substitui 'd->str' de dentro dessa mesma
       lista de declarações, então um ponteiro emprestado ficaria pendurado assim que a
       primeira declaração fosse renomeada. */
    /* declarações 'privado' ficam de fora — não são qualificadas com "apelido.", continuam
       com o nome original (só acessível por chamada não-qualificada dentro do próprio
       arquivo, que também não é reescrita — ver renomear_nos abaixo) */
    char *locais[256]; int n_locais = 0;
    for (int i = 0; i < sub->list_len; i++) {
        Node *d = sub->list[i];
        if (d->bval) continue; /* privado */
        if ((d->tipo == ND_FUNC_DECL && !d->dono) || d->tipo == ND_TIPO_DECL)
            if (n_locais < 256) locais[n_locais++] = xstrdup(d->str);
    }

    for (int i = 0; i < sub->list_len; i++) {
        Node *d = sub->list[i];
        /* mesmo privado, o CORPO precisa ser reescrito — pode chamar coisa pública do mesmo
           arquivo, e essa referência tem que virar qualificada igual qualquer outra */
        renomear_nos(d, apelido, locais, n_locais);
        if (!d->bval) {
            if (d->tipo == ND_FUNC_DECL) {
                if (d->dono) { char *nd = nome_qualificado(apelido, d->dono); free(d->dono); d->dono = nd; }
                else { char *nn = nome_qualificado(apelido, d->str); free(d->str); d->str = nn; }
            } else if (d->tipo == ND_TIPO_DECL) {
                char *nn = nome_qualificado(apelido, d->str); free(d->str); d->str = nn;
            }
        }
        list_add(&prog->list, &prog->list_len, d);
    }
}

static void parse_importar(Parser *p, Node *prog) {
    avanca(p); /* importar */
    Token *caminho_tok = espera(p, T_STR, "caminho do arquivo (texto)");
    espera(p, T_COMO, "'como'");
    Token *apelido_tok = espera(p, T_IDENT, "apelido do módulo");
    espera(p, T_NEWLINE, "quebra de linha");
    mesclar_importado(prog, caminho_tok->texto, apelido_tok->texto);
}

static Node *parse_programa(Parser *p) {
    Node *prog = node_new(ND_PROGRAM, 1);
    pula_newlines(p);
    while (!checa(p, T_EOF)) {
        if (checa(p, T_IMPORTAR)) parse_importar(p, prog);
        else list_add(&prog->list, &prog->list_len, parse_declaracao_topo(p));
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
            if (checa(p, T_VIRGULA)) erro_fatal("linha %d: parâmetro '...' variádico precisa ser o último", pk(p)->linha);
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
        generic_params_ativos[n_generic_params_ativos++] = xstrdup(espera(p, T_IDENT, "parâmetro genérico")->texto);
        n_generics_deste_tipo++;
        while (checa(p, T_VIRGULA)) {
            avanca(p);
            generic_params_ativos[n_generic_params_ativos++] = xstrdup(espera(p, T_IDENT, "parâmetro genérico")->texto);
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
    else { erro_fatal("linha %d: declaração de topo inesperada", pk(p)->linha); }
    n->bval = privado;
    return n;
}

static Node **parse_corpo(Parser *p, int *out_len) {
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

static Node *parse_expressao(Parser *p) { return parse_ou(p); }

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
    size_t i = 0, buf_ini = 0;
    while (i < len) {
        if (bruto[i] == '{') {
            if (i > buf_ini) {
                Node *lit = node_new(ND_LIT_STR_PART, linha);
                lit->str = xstrndup(bruto + buf_ini, i - buf_ini);
                list_add(&n->list, &n->list_len, lit);
            }
            size_t fim = i + 1;
            int prof = 1;
            while (fim < len && prof > 0) {
                if (bruto[fim] == '{') prof++;
                else if (bruto[fim] == '}') prof--;
                if (prof > 0) fim++;
            }
            char *sub_fonte = xstrndup(bruto + i + 1, fim - i - 1);
            Tokens sub_toks = lexar(sub_fonte);
            Parser sub_p = { sub_toks.itens, sub_toks.len, 0 };
            list_add(&n->list, &n->list_len, parse_expressao(&sub_p));
            free(sub_fonte);
            i = fim + 1;
            buf_ini = i;
        } else {
            i++;
        }
    }
    if (i > buf_ini) {
        Node *lit = node_new(ND_LIT_STR_PART, linha);
        lit->str = xstrndup(bruto + buf_ini, i - buf_ini);
        list_add(&n->list, &n->list_len, lit);
    }
    return n;
}

static Node *parse_primaria(Parser *p) {
    Token *t = pk(p);
    if (checa(p, T_INT)) { avanca(p); Node *n = node_new(ND_LIT_INT, t->linha); n->ival = atoll(t->texto); return n; }
    if (checa(p, T_DEC)) { avanca(p); Node *n = node_new(ND_LIT_DEC, t->linha); n->dval = atof(t->texto); return n; }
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
    erro_fatal("linha %d: expressão inesperada", t->linha);
}

/* um argumento de chamada: 'nome: expr' (nomeado) ou 'expr' (posicional). 'n->names[i]'
   fica paralelo a 'n->list[i]' — NULL quando o argumento é posicional. */
static void parse_argumento_chamada(Parser *p, Node *n) {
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
            if (expr->tipo == ND_IDENT && eh_alias_importado(expr->str)) {
                /* 'apelido.nome' — reescreve pra um único ND_IDENT com nome qualificado
                   "apelido.nome", reaproveitando 100% do despacho de função/tipo/construtor
                   que já existe pra identificador simples (apelido não é uma variável em
                   tempo de execução, é só um marcador reconhecido em tempo de parse) */
                Node *n = node_new(ND_IDENT, l);
                n->str = nome_qualificado(expr->str, campo);
                expr = n;
            } else {
                Node *n = node_new(ND_FIELD, l);
                n->a = expr;
                n->str = xstrdup(campo);
                expr = n;
            }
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

typedef struct RcList { int rc, len, cap; struct Value **itens; } RcList;

typedef struct Value {
    ValueType tipo;
    long long ival;
    double dval;
    int bval;
    char *str;                 /* V_STR, V_TAGGED.tag, V_STRUCT.nome — StrHdr oculto antes do buffer */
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
    l->rc = 1; l->len = 0; l->cap = 0; l->itens = NULL;
    return l;
}
static RcList *rclist_retain(RcList *l) { if (l) l->rc++; return l; }
static void rclist_release(RcList *l) {
    if (!l) return;
    if (--l->rc > 0) return;
    for (int i = 0; i < l->len; i++) { value_release(*l->itens[i]); free(l->itens[i]); }
    free(l->itens);
    free(l);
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
static void env_release(Env *e) {
    if (!e) return;
    if (--e->rc > 0) return;
    for (int i = 0; i < e->len; i++) {
        Value v = e->entradas[i].valor;
        if (!(v.tipo == V_FUNC && v.closure == e)) value_release(v);
        free(e->entradas[i].nome);
    }
    free(e->entradas);
    Env *pai = e->pai;
    free(e);
    env_release(pai);
}
/* 'v' é consumido (posse passa pro slot do escopo) */
static void env_definir(Env *e, const char *nome, Value v) {
    desfaz_autorreferencia(e, v);
    for (int i = 0; i < e->len; i++)
        if (strcmp(e->entradas[i].nome, nome) == 0) { value_release(e->entradas[i].valor); e->entradas[i].valor = v; return; }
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
                value_release(a->entradas[i].valor);
                a->entradas[i].valor = v;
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
    jmp_buf *pilha_excecao;
    Value *valor_excecao;
    int pilha_excecao_topo;
    jmp_buf *pilha_relancar; /* trampolim de 'relancar' — ver comentário em ND_TRY */
    Env **pilha_envs;    /* pilha_envs[i] = 'local' de chamar_funcao no nível de profundidade i —
                             deixa o catch de 'tentar' liberar os Envs de frames abandonados pelo
                             longjmp de uma exceção (ver Fase 7.1) */
    int profundidade_captura; /* >0 enquanto dentro de algum bloco 'capturar' — 'relancar' exige isso */
} Tarefa;

static Tarefa *tarefa_atual;
static Tarefa *tarefa_criar(Node *chamada, Env *env);
static void enfileirar_tarefa(Tarefa *t);
static void trocar_para_escalonador(void);

/* Erro limpo ANTES de a pilha C da tarefa estourar. Contar chamadas (MAX_PROFUNDIDADE) não
   basta: o gasto por chamada depende de quanta expressão/bloco há aninhado em cada nível.
   Chamada na entrada de avaliar/executar/chamar_funcao, por onde toda recursão do programa
   passa. Supõe pilha crescendo pra baixo (verdade em x86/ARM). */
static inline void checar_pilha(void) {
    volatile char marca = 0;
    if ((uintptr_t)&marca < tarefa_atual->limite_pilha)
        erro_fatal("pilha de chamadas excedida (recursão profunda demais)");
}

static _Noreturn void lancar_erro(const char *fmt, ...) {
    char buf[512];
    va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    if (tarefa_atual->pilha_excecao_topo > 0) {
        tarefa_atual->valor_excecao[tarefa_atual->pilha_excecao_topo - 1] = v_str(buf);
        longjmp(tarefa_atual->pilha_excecao[tarefa_atual->pilha_excecao_topo - 1], 1);
    }
    erro_fatal("%s", buf); /* sem 'tentar' ativo: mesmo comportamento de sempre, exit(1) */
}

static Env *globais;
static Node *decls_tipos[256]; static int n_decls_tipos = 0;
static Node *metodos_decls[256]; static int n_metodos_decls = 0;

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

static void imprimir_valor(Value v) {
    switch (v.tipo) {
        case V_NULO: printf("nulo"); break;
        case V_INT: printf("%lld", v.ival); break;
        case V_DEC: printf("%g", v.dval); break;
        case V_BOOL: printf("%s", v.bval ? "verdadeiro" : "falso"); break;
        case V_STR: printf("%s", v.str); break;
        case V_LIST: {
            printf("[");
            int n = v.list ? v.list->len : 0;
            for (int i = 0; i < n; i++) { if (i) printf(", "); imprimir_valor(*v.list->itens[i]); }
            printf("]");
            break;
        }
        case V_TAGGED: {
            printf("%s", v.str);
            int n = v.list ? v.list->len : 0;
            if (n) {
                printf("(");
                for (int i = 0; i < n; i++) { if (i) printf(", "); imprimir_valor(*v.list->itens[i]); }
                printf(")");
            }
            break;
        }
        case V_STRUCT: {
            printf("%s(", v.str);
            int n = v.list ? v.list->len : 0;
            for (int i = 0; i < n; i++) { if (i) printf(", "); imprimir_valor(*v.list->itens[i]); }
            printf(")");
            break;
        }
        default: printf("<função>"); break;
    }
}

static void sb_append(char **buf, size_t *len, size_t *cap, const char *s) {
    size_t n = strlen(s);
    if (*len + n + 1 > *cap) { *cap = (*len + n + 1) * 2; *buf = xrealloc(*buf, *cap); }
    memcpy(*buf + *len, s, n + 1);
    *len += n;
}
/* espelha imprimir_valor, mas constrói texto em vez de imprimir — usado na interpolação
   de string ("{lista}"/"{struct}" agora mostram o conteúdo, não só "<valor>") */
static void valor_para_texto_sb(Value v, char **buf, size_t *len, size_t *cap) {
    char tmp[64];
    switch (v.tipo) {
        case V_INT: snprintf(tmp, sizeof tmp, "%lld", v.ival); sb_append(buf, len, cap, tmp); break;
        case V_DEC: snprintf(tmp, sizeof tmp, "%g", v.dval); sb_append(buf, len, cap, tmp); break;
        case V_BOOL: sb_append(buf, len, cap, v.bval ? "verdadeiro" : "falso"); break;
        case V_STR: sb_append(buf, len, cap, v.str); break;
        case V_NULO: sb_append(buf, len, cap, "nulo"); break;
        case V_LIST: {
            sb_append(buf, len, cap, "[");
            int n = v.list ? v.list->len : 0;
            for (int i = 0; i < n; i++) { if (i) sb_append(buf, len, cap, ", "); valor_para_texto_sb(*v.list->itens[i], buf, len, cap); }
            sb_append(buf, len, cap, "]");
            break;
        }
        case V_TAGGED: {
            sb_append(buf, len, cap, v.str);
            int n = v.list ? v.list->len : 0;
            if (n) {
                sb_append(buf, len, cap, "(");
                for (int i = 0; i < n; i++) { if (i) sb_append(buf, len, cap, ", "); valor_para_texto_sb(*v.list->itens[i], buf, len, cap); }
                sb_append(buf, len, cap, ")");
            }
            break;
        }
        case V_STRUCT: {
            sb_append(buf, len, cap, v.str); sb_append(buf, len, cap, "(");
            int n = v.list ? v.list->len : 0;
            for (int i = 0; i < n; i++) { if (i) sb_append(buf, len, cap, ", "); valor_para_texto_sb(*v.list->itens[i], buf, len, cap); }
            sb_append(buf, len, cap, ")");
            break;
        }
        default: sb_append(buf, len, cap, "<função>"); break;
    }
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
   dos parâmetros fixos vira uma Lista no último parâmetro (mesmo que zero itens). Cada
   'args[j]' é consumido em exatamente um destino — se um posicional sobra sem ter pra onde
   ir (função não variádica recebendo demais), é liberado (o checador cobre a contagem
   quando os tipos são conhecidos; isso é só a rede de segurança em runtime). */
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
    Env *local = env_new(closure);
    tarefa_atual->pilha_envs[minha_prof] = local; /* ver ND_TRY: catch libera isso se uma exceção pular este frame */

    int n_fixos = decl->variadico ? decl->names_len - 1 : decl->names_len;
    int cap = n_fixos > 0 ? n_fixos : 1;
    Value *resolved = xmalloc(cap * sizeof(Value));
    int *preenchido = xmalloc(cap * sizeof(int));
    for (int i = 0; i < n_fixos; i++) preenchido[i] = 0;
    RcList *extra = decl->variadico ? rclist_new() : NULL;

    int pos_fixo = 0;
    for (int j = 0; j < nargs; j++) {
        const char *nome = arg_nomes ? arg_nomes[j] : NULL;
        int idx = -1;
        if (nome) for (int i = 0; i < n_fixos; i++) if (strcmp(decl->names[i], nome) == 0) { idx = i; break; }
        if (nome) {
            if (idx < 0) erro_fatal("argumento nomeado '%s' não existe nesta função", nome);
            resolved[idx] = args[j]; preenchido[idx] = 1;
        } else if (pos_fixo < n_fixos) {
            resolved[pos_fixo] = args[j]; preenchido[pos_fixo] = 1; pos_fixo++;
        } else if (decl->variadico) {
            rclist_push(extra, args[j]);
        } else {
            value_release(args[j]);
        }
    }
    for (int i = 0; i < n_fixos; i++) {
        if (!preenchido[i]) {
            if (decl->defaults && decl->defaults[i]) resolved[i] = avaliar(decl->defaults[i], local);
            else erro_fatal("parâmetro '%s' não informado", decl->names[i]);
        }
        env_definir(local, decl->names[i], resolved[i]);
    }
    free(resolved); free(preenchido);
    if (decl->variadico) {
        Value v = {0}; v.tipo = V_LIST; v.list = extra;
        env_definir(local, decl->names[decl->names_len - 1], v);
    }

    Value resultado = v_nulo();
    if (setjmp(tarefa_atual->pilha_retorno[minha_prof]) == 0) {
        executar_bloco(decl->list, decl->list_len, local);
    } else {
        resultado = tarefa_atual->valor_retorno[minha_prof];
    }
    env_release(local);
    tarefa_atual->profundidade--;
    return resultado;
}

static Value chamar_valor(Value alvo, Value *args, char **arg_nomes, int nargs) {
    if (alvo.tipo == V_FUNC) return chamar_funcao(alvo.func_decl, alvo.closure, args, arg_nomes, nargs);
    if (alvo.tipo == V_BUILTIN) return alvo.builtin(args, nargs);
    lancar_erro("valor não é chamável");
}

/* casamento de padrão: retorna 1 se casou (e liga variáveis em env). 'valor' é emprestado —
   quem chama continua dono; só o caso BIND retém sua própria cópia antes de guardar no env. */
static int casa_padrao(Node *pat, Value valor, Env *env) {
    if (pat->tipo == ND_PAT_WILDCARD) return 1;
    if (pat->tipo == ND_PAT_BIND) { value_retain(valor); env_definir(env, pat->str, valor); return 1; }
    if (pat->tipo == ND_PAT_LITERAL) {
        Value lit = avaliar(pat->a, env);
        if (lit.tipo != valor.tipo) return 0;
        switch (lit.tipo) {
            case V_INT: return lit.ival == valor.ival;
            case V_DEC: return lit.dval == valor.dval;
            case V_BOOL: return lit.bval == valor.bval;
            case V_STR: return strcmp(lit.str, valor.str) == 0;
            default: return 0;
        }
    }
    if (pat->tipo == ND_PAT_CTOR) {
        if (valor.tipo != V_TAGGED || strcmp(valor.str, pat->str) != 0) return 0;
        for (int i = 0; i < pat->list_len; i++)
            if (!casa_padrao(pat->list[i], *valor.list->itens[i], env)) return 0;
        return 1;
    }
    return 0;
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
            if (eh_tag_construtora(n->str)) { Value v = {0}; v.tipo = V_TAGGED; v.str = rcstr_new(n->str); return v; }
            Value v;
            if (!env_obter(env, n->str, &v)) erro_fatal("linha %d: variável não definida: %s", n->linha, n->str);
            return v;
        }
        case ND_BINARY: {
            Value a = avaliar(n->a, env);
            if (strcmp(n->str, "e") == 0) {
                if (!a.bval) { value_release(a); return v_bool(0); }
                Value r = v_bool(avaliar(n->b, env).bval); value_release(a); return r;
            }
            if (strcmp(n->str, "ou") == 0) {
                if (a.bval) { value_release(a); return v_bool(1); }
                Value r = v_bool(avaliar(n->b, env).bval); value_release(a); return r;
            }
            Value b = avaliar(n->b, env);
            int dec = (a.tipo == V_DEC || b.tipo == V_DEC);
            Value r;
            if (strcmp(n->str, "+") == 0) {
                if (a.tipo == V_STR || b.tipo == V_STR) {
                    char *sa = valor_para_texto(a), *sb = valor_para_texto(b);
                    size_t tam = strlen(sa) + strlen(sb) + 1;
                    char *buf = xmalloc(tam);
                    snprintf(buf, tam, "%s%s", sa, sb);
                    r = v_str(buf); free(sa); free(sb); free(buf);
                } else r = dec ? v_dec(to_double(a) + to_double(b)) : v_int(a.ival + b.ival);
            }
            else if (strcmp(n->str, "-") == 0) r = dec ? v_dec(to_double(a) - to_double(b)) : v_int(a.ival - b.ival);
            else if (strcmp(n->str, "*") == 0) r = dec ? v_dec(to_double(a) * to_double(b)) : v_int(a.ival * b.ival);
            else if (strcmp(n->str, "/") == 0) {
                if (!dec && b.ival == 0) { value_release(a); value_release(b); lancar_erro("linha %d: divisão por zero", n->linha); }
                r = dec ? v_dec(to_double(a) / to_double(b)) : v_int(a.ival / b.ival);
            }
            else if (strcmp(n->str, "%") == 0) {
                if (b.ival == 0) { value_release(a); value_release(b); lancar_erro("linha %d: divisão por zero (%%)", n->linha); }
                r = v_int(a.ival % b.ival);
            }
            else if (strcmp(n->str, "==") == 0 || strcmp(n->str, "!=") == 0) {
                int igual;
                if (eh_numerico(a) && eh_numerico(b)) igual = (to_double(a) == to_double(b));
                else if (a.tipo == V_STR && b.tipo == V_STR) igual = (strcmp(a.str, b.str) == 0);
                else if (a.tipo == V_BOOL && b.tipo == V_BOOL) igual = (a.bval == b.bval);
                else igual = 0;
                r = v_bool(strcmp(n->str, "==") == 0 ? igual : !igual);
            }
            else if (strcmp(n->str, "<") == 0) r = v_bool(to_double(a) < to_double(b));
            else if (strcmp(n->str, ">") == 0) r = v_bool(to_double(a) > to_double(b));
            else if (strcmp(n->str, "<=") == 0) r = v_bool(to_double(a) <= to_double(b));
            else if (strcmp(n->str, ">=") == 0) r = v_bool(to_double(a) >= to_double(b));
            else erro_fatal("operador desconhecido: %s", n->str);
            value_release(a); value_release(b);
            return r;
        }
        case ND_UNARY: {
            Value a = avaliar(n->a, env);
            Value r = a.tipo == V_DEC ? v_dec(-a.dval) : (strcmp(n->str, "-") == 0 ? v_int(-a.ival) : v_bool(!a.bval));
            value_release(a);
            return r;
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
                    Value v = {0}; v.tipo = V_TAGGED; v.str = rcstr_new(nome);
                    if (n->list_len) v.list = rclist_new();
                    for (int i = 0; i < n->list_len; i++) rclist_push(v.list, avaliar(n->list[i], env));
                    return v;
                }
                Node *tdecl = achar_tipo_decl(nome);
                if (tdecl) {
                    Value v = {0}; v.tipo = V_STRUCT; v.str = rcstr_new(nome);
                    v.field_names = tdecl->names;
                    if (tdecl->names_len) v.list = rclist_new();
                    int cap = tdecl->names_len ? tdecl->names_len : 1;
                    Value *campos = xmalloc(cap * sizeof(Value));
                    int *preenchido = xmalloc(cap * sizeof(int));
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
                        campos[idx] = val; preenchido[idx] = 1;
                    }
                    for (int i = 0; i < tdecl->names_len; i++) {
                        if (!preenchido[i]) erro_fatal("linha %d: '%s' faltam campo(s)", n->linha, nome);
                        rclist_push(v.list, campos[i]);
                    }
                    free(campos); free(preenchido);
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
            if (n->b) { Value vi = avaliar(n->b, env); ini = vi.ival; value_release(vi); }
            if (n->list_len) { Value vf = avaliar(n->list[0], env); fim = vf.ival; value_release(vf); }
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
            if (v.tipo != V_TAGGED) erro_fatal("linha %d: operador '?' requer Opcional/Resultado", n->linha);
            if (strcmp(v.str, "Ok") == 0 || strcmp(v.str, "Algo") == 0) {
                Value r = (v.list && v.list->len) ? *v.list->itens[0] : v_nulo();
                value_retain(r);
                value_release(v);
                return r;
            }
            /* Erro/Nada: propaga como retorno imediato da função atual — 'v' é consumido pelo mecanismo de retorno */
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
    for (int i = 0; i < nargs; i++) { if (i) printf(" "); imprimir_valor(args[i]); }
    printf("\n");
    return v_nulo();
}
static Value builtin_tamanho(Value *args, int nargs) {
    if (nargs != 1) erro_fatal("tamanho() espera 1 argumento");
    if (args[0].tipo == V_LIST) return v_int(args[0].list ? args[0].list->len : 0);
    if (args[0].tipo == V_STR) return v_int((long long)strlen(args[0].str));
    erro_fatal("tamanho() não suportado para este tipo");
}
static Value builtin_adicionar(Value *args, int nargs) {
    if (nargs != 2 || args[0].tipo != V_LIST) erro_fatal("adicionar() espera (lista, valor)");
    value_retain(args[1]);
    rclist_push(args[0].list, args[1]);
    return v_nulo();
}
static Value builtin_remover(Value *args, int nargs) {
    if (nargs != 2 || args[0].tipo != V_LIST || args[1].tipo != V_INT) erro_fatal("remover() espera (lista, indice)");
    int n = args[0].list ? args[0].list->len : 0;
    if (args[1].ival < 0 || args[1].ival >= n) lancar_erro("remover(): índice fora dos limites");
    return rclist_remove_at(args[0].list, (int)args[1].ival);
}

/* ---- stdlib básica: texto ---- */
static Value builtin_maiusculo(Value *args, int nargs) {
    if (nargs != 1 || args[0].tipo != V_STR) erro_fatal("maiusculo() espera 1 argumento texto");
    char *buf = xstrdup(args[0].str);
    for (char *p = buf; *p; p++) *p = (char)toupper((unsigned char)*p);
    Value r = v_str(buf); free(buf); return r;
}
static Value builtin_minusculo(Value *args, int nargs) {
    if (nargs != 1 || args[0].tipo != V_STR) erro_fatal("minusculo() espera 1 argumento texto");
    char *buf = xstrdup(args[0].str);
    for (char *p = buf; *p; p++) *p = (char)tolower((unsigned char)*p);
    Value r = v_str(buf); free(buf); return r;
}
static Value builtin_aparar(Value *args, int nargs) {
    if (nargs != 1 || args[0].tipo != V_STR) erro_fatal("aparar() espera 1 argumento texto");
    const char *s = args[0].str;
    while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r') s++;
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\n' || s[n - 1] == '\r')) n--;
    char *buf = xstrndup(s, n);
    Value r = v_str(buf); free(buf); return r;
}
static Value builtin_contem(Value *args, int nargs) {
    if (nargs != 2 || args[0].tipo != V_STR || args[1].tipo != V_STR) erro_fatal("contem() espera (texto, texto)");
    return v_bool(strstr(args[0].str, args[1].str) != NULL);
}
static Value builtin_substituir(Value *args, int nargs) {
    if (nargs != 3 || args[0].tipo != V_STR || args[1].tipo != V_STR || args[2].tipo != V_STR)
        erro_fatal("substituir() espera (texto, de, para)");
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
    if (nargs != 2 || args[0].tipo != V_STR || args[1].tipo != V_STR) erro_fatal("dividir_texto() espera (texto, separador)");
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
    if (nargs != 2 || args[0].tipo != V_LIST || args[1].tipo != V_STR) erro_fatal("unir_texto() espera (lista, separador)");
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
    if (nargs != 1 || !eh_numerico(args[0])) erro_fatal("abs() espera 1 argumento numérico");
    return args[0].tipo == V_DEC ? v_dec(fabs(args[0].dval)) : v_int(args[0].ival < 0 ? -args[0].ival : args[0].ival);
}
static Value builtin_piso(Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) erro_fatal("piso() espera 1 argumento numérico");
    return v_int((long long)floor(to_double(args[0])));
}
static Value builtin_teto(Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) erro_fatal("teto() espera 1 argumento numérico");
    return v_int((long long)ceil(to_double(args[0])));
}
static Value builtin_arredondar(Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) erro_fatal("arredondar() espera 1 argumento numérico");
    return v_int((long long)round(to_double(args[0])));
}
static Value builtin_decimal(Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) erro_fatal("decimal() espera 1 argumento numérico");
    return v_dec(to_double(args[0]));
}
static Value builtin_raiz(Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) erro_fatal("raiz() espera 1 argumento numérico");
    return v_dec(sqrt(to_double(args[0])));
}
static Value builtin_potencia(Value *args, int nargs) {
    if (nargs != 2 || !eh_numerico(args[0]) || !eh_numerico(args[1])) erro_fatal("potencia() espera 2 argumentos numéricos");
    return v_dec(pow(to_double(args[0]), to_double(args[1])));
}
static Value builtin_minimo(Value *args, int nargs) {
    if (nargs != 2 || !eh_numerico(args[0]) || !eh_numerico(args[1])) erro_fatal("minimo() espera 2 argumentos numéricos");
    return to_double(args[0]) <= to_double(args[1]) ? args[0] : args[1];
}
static Value builtin_maximo(Value *args, int nargs) {
    if (nargs != 2 || !eh_numerico(args[0]) || !eh_numerico(args[1])) erro_fatal("maximo() espera 2 argumentos numéricos");
    return to_double(args[0]) >= to_double(args[1]) ? args[0] : args[1];
}

/* ---- stdlib básica: lista (complementa adicionar/remover) ---- */
static int cmp_value_asc(const void *a, const void *b) {
    Value *va = *(Value *const *)a, *vb = *(Value *const *)b;
    if (va->tipo == V_STR && vb->tipo == V_STR) return strcmp(va->str, vb->str);
    double da = to_double(*va), db = to_double(*vb);
    return da < db ? -1 : (da > db ? 1 : 0);
}
static Value builtin_ordenar(Value *args, int nargs) {
    if (nargs != 1 || args[0].tipo != V_LIST) erro_fatal("ordenar() espera 1 argumento lista");
    if (args[0].list) qsort(args[0].list->itens, args[0].list->len, sizeof(Value *), cmp_value_asc);
    return v_nulo();
}
static Value builtin_inverter(Value *args, int nargs) {
    if (nargs != 1 || args[0].tipo != V_LIST) erro_fatal("inverter() espera 1 argumento lista");
    if (args[0].list) {
        Value **it = args[0].list->itens; int n = args[0].list->len;
        for (int i = 0; i < n / 2; i++) { Value *tmp = it[i]; it[i] = it[n - 1 - i]; it[n - 1 - i] = tmp; }
    }
    return v_nulo();
}

/* ---- stdlib básica: arquivo, tempo, aleatório, matemática extra (Fase 7.4) ---- */
static Value builtin_ler_arquivo_texto(Value *args, int nargs) {
    if (nargs != 1 || args[0].tipo != V_STR) erro_fatal("ler_arquivo_texto() espera 1 argumento texto");
    FILE *f = fopen(args[0].str, "rb");
    if (!f) lancar_erro("não foi possível abrir '%s' pra leitura", args[0].str);
    fseek(f, 0, SEEK_END); long tam = ftell(f); fseek(f, 0, SEEK_SET);
    char *buf = xmalloc((size_t)tam + 1);
    size_t lido = fread(buf, 1, (size_t)tam, f);
    buf[lido] = 0;
    fclose(f);
    Value r = v_str(buf);
    free(buf);
    return r;
}
static Value builtin_escrever_arquivo_texto(Value *args, int nargs) {
    if (nargs != 2 || args[0].tipo != V_STR || args[1].tipo != V_STR) erro_fatal("escrever_arquivo_texto() espera (caminho, conteudo)");
    FILE *f = fopen(args[0].str, "wb");
    if (!f) lancar_erro("não foi possível abrir '%s' pra escrita", args[0].str);
    fwrite(args[1].str, 1, strlen(args[1].str), f);
    fclose(f);
    return v_nulo();
}
static Value builtin_agora_ms(Value *args, int nargs) {
    (void)args;
    if (nargs != 0) erro_fatal("agora_ms() não espera argumentos");
#ifdef _WIN32
    return v_int((long long)GetTickCount64());
#else
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return v_int((long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
#endif
}
static Value builtin_aleatorio(Value *args, int nargs) {
    (void)args;
    if (nargs != 0) erro_fatal("aleatorio() não espera argumentos");
    return v_dec((double)rand() / ((double)RAND_MAX + 1.0));
}
static Value builtin_aleatorio_inteiro(Value *args, int nargs) {
    if (nargs != 2 || args[0].tipo != V_INT || args[1].tipo != V_INT) erro_fatal("aleatorio_inteiro() espera (min, max)");
    long long minv = args[0].ival, maxv = args[1].ival;
    if (maxv < minv) erro_fatal("aleatorio_inteiro(): max menor que min");
    unsigned long long faixa = (unsigned long long)(maxv - minv) + 1;
    return v_int(minv + (long long)((unsigned long long)rand() % faixa)); /* rand() simples, não criptográfico */
}
static Value builtin_seno(Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) erro_fatal("seno() espera 1 argumento numérico");
    return v_dec(sin(to_double(args[0])));
}
static Value builtin_cosseno(Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) erro_fatal("cosseno() espera 1 argumento numérico");
    return v_dec(cos(to_double(args[0])));
}
static Value builtin_log(Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) erro_fatal("log() espera 1 argumento numérico");
    return v_dec(log(to_double(args[0])));
}
static Value builtin_log10(Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) erro_fatal("log10() espera 1 argumento numérico");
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
    Tipo *(*checar)(Tipo **args, int nargs);
    Value (*fn)(Value *args, int nargs);
} BuiltinDef;

static BuiltinDef BUILTINS[] = {
    {"imprimir", bc_desconhecido, builtin_imprimir},
    {"tamanho", bc_int, builtin_tamanho},
    {"adicionar", bc_desconhecido, builtin_adicionar},
    {"remover", bc_remover, builtin_remover},
    {"maiusculo", bc_texto, builtin_maiusculo},
    {"minusculo", bc_texto, builtin_minusculo},
    {"aparar", bc_texto, builtin_aparar},
    {"contem", bc_booleano, builtin_contem},
    {"substituir", bc_texto, builtin_substituir},
    {"dividir_texto", bc_lista_texto, builtin_dividir_texto},
    {"unir_texto", bc_texto, builtin_unir_texto},
    {"abs", bc_mesmo_arg0, builtin_abs},
    {"piso", bc_int, builtin_piso},
    {"teto", bc_int, builtin_teto},
    {"arredondar", bc_int, builtin_arredondar},
    {"decimal", bc_decimal, builtin_decimal},
    {"raiz", bc_decimal, builtin_raiz},
    {"potencia", bc_decimal, builtin_potencia},
    {"minimo", bc_mesmo_arg0, builtin_minimo},
    {"maximo", bc_mesmo_arg0, builtin_maximo},
    {"ordenar", bc_desconhecido, builtin_ordenar},
    {"inverter", bc_desconhecido, builtin_inverter},
    {"ler_arquivo_texto", bc_texto, builtin_ler_arquivo_texto},
    {"escrever_arquivo_texto", bc_desconhecido, builtin_escrever_arquivo_texto},
    {"agora_ms", bc_int, builtin_agora_ms},
    {"aleatorio", bc_decimal, builtin_aleatorio},
    {"aleatorio_inteiro", bc_int, builtin_aleatorio_inteiro},
    {"seno", bc_decimal, builtin_seno},
    {"cosseno", bc_decimal, builtin_cosseno},
    {"log", bc_decimal, builtin_log},
    {"log10", bc_decimal, builtin_log10},
    {NULL, NULL, NULL}
};
static BuiltinDef *achar_builtin(const char *nome) {
    for (BuiltinDef *b = BUILTINS; b->nome; b++) if (strcmp(b->nome, nome) == 0) return b;
    return NULL;
}

/* Escopos de bloco (se/enquanto/para cada/combinar) são criados e liberados aqui mesmo, logo
   após o uso — não dependem do fim da chamada de função. Isso é o que impede um laço de
   milhares de iterações de acumular um Env por iteração. A única lacuna conhecida: um
   'retornar'/'?' early-return de dentro de um bloco pula, via longjmp, a linha de
   env_release() correspondente àquele bloco (e só àquele — blocos de iterações já concluídas
   já foram liberados normalmente) — ver LINGUAGEM.md. */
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
                        value_release(*alvo.list->itens[i]);
                        *alvo.list->itens[i] = v;
                        achou = 1;
                        break;
                    }
                value_release(alvo);
                if (!achou) { value_release(v); lancar_erro("linha %d: campo '%s' não encontrado", n->linha, n->a->str); }
            } else if (n->a->tipo == ND_INDEX) {
                Value alvo = avaliar(n->a->a, env);
                Value idx = avaliar(n->a->b, env);
                int n_itens = alvo.list ? alvo.list->len : 0;
                if (alvo.tipo != V_LIST || idx.ival < 0 || idx.ival >= n_itens) {
                    value_release(alvo); value_release(v);
                    lancar_erro("linha %d: índice fora dos limites", n->linha);
                }
                value_release(*alvo.list->itens[idx.ival]);
                *alvo.list->itens[idx.ival] = v;
                value_release(alvo);
            } else { value_release(v); erro_fatal("linha %d: alvo de atribuição inválido", n->linha); }
            return;
        }
        case ND_IF: {
            Value c = avaliar(n->a, env);
            if (c.bval) {
                Env *local = env_new(env);
                executar_bloco(n->list, n->list_len, local);
                env_release(local);
                return;
            }
            if (n->b) {
                if (n->b->tipo == ND_IF) executar(n->b, env);
                else {
                    Env *local = env_new(env);
                    executar_bloco(n->b->list, n->b->list_len, local);
                    env_release(local);
                }
            }
            return;
        }
        case ND_MATCH: {
            Value alvo = avaliar(n->a, env);
            for (int i = 0; i < n->list_len; i++) {
                Node *clausula = n->list[i];
                Env *local = env_new(env);
                if (casa_padrao(clausula->a, alvo, local)) {
                    if (clausula->b && !avaliar(clausula->b, local).bval) { env_release(local); continue; }
                    executar_bloco(clausula->list, clausula->list_len, local);
                    env_release(local);
                    value_release(alvo);
                    return;
                }
                env_release(local);
            }
            value_release(alvo);
            lancar_erro("linha %d: 'combinar' não exaustivo", n->linha);
        }
        case ND_RETURN: {
            tarefa_atual->valor_retorno[tarefa_atual->profundidade - 1] = n->a ? avaliar(n->a, env) : v_nulo();
            longjmp(tarefa_atual->pilha_retorno[tarefa_atual->profundidade - 1], 1);
        }
        case ND_WHILE:
            while (avaliar(n->a, env).bval) {
                Env *local = env_new(env);
                executar_bloco(n->list, n->list_len, local);
                env_release(local);
            }
            return;
        case ND_FOREACH: {
            Value it = avaliar(n->a, env);
            if (it.tipo != V_LIST) { value_release(it); lancar_erro("linha %d: 'para cada' requer uma lista", n->linha); }
            int n_itens = it.list ? it.list->len : 0;
            for (int i = 0; i < n_itens; i++) {
                Env *local = env_new(env);
                Value item = *it.list->itens[i]; value_retain(item);
                env_definir(local, n->str, item);
                executar_bloco(n->list, n->list_len, local);
                env_release(local);
            }
            value_release(it);
            return;
        }
        case ND_TRY: {
            if (tarefa_atual->pilha_excecao_topo >= MAX_PROFUNDIDADE) erro_fatal("pilha de tratamento de erro excedida");
            /* 'volatile' é necessário aqui (não só estilo): estas três variáveis são lidas no
               ramo pós-longjmp do 'else' abaixo, e com 'relancar' encadeando um SEGUNDO
               longjmp (de dentro de um 'capturar' que já foi alcançado por um primeiro
               longjmp) o GCC em -O2 pode mantê-las em registrador em vez de reler da pilha,
               violando a garantia do padrão C só vale pra automáticas não-voláteis "não
               modificadas" — na prática, sem 'volatile', valores ficavam corrompidos de forma
               intermitente (~30% das execuções) especificamente no caminho de 'relancar'. */
            volatile int minha_exc = tarefa_atual->pilha_excecao_topo++;
            volatile int prof_salva = tarefa_atual->profundidade;
            volatile int captura_salva = tarefa_atual->profundidade_captura;
            Node *const volatile n_v = n;
            Env *const volatile env_v = env;
            if (setjmp(tarefa_atual->pilha_excecao[minha_exc]) == 0) {
                Env *local = env_new(env_v);
                executar_bloco(n_v->list, n_v->list_len, local);
                env_release(local);
                tarefa_atual->pilha_excecao_topo--;
            } else {
                tarefa_atual->pilha_excecao_topo = minha_exc; /* handlers internos ao 'tentar' já se foram */
                /* frames de chamar_funcao abandonados pelo longjmp (entre o 'tentar' e o ponto do
                   erro) nunca rodaram seu env_release normal — libera aqui antes de restaurar
                   'profundidade', senão esses Envs vazam pra sempre (ver LINGUAGEM.md seção 14) */
                for (int i = prof_salva; i < tarefa_atual->profundidade; i++) env_release(tarefa_atual->pilha_envs[i]);
                tarefa_atual->profundidade = prof_salva;
                /* idem 'profundidade': se o erro veio de dentro de um 'capturar' mais interno
                   (relançado ou não), o longjmp pulou o '--' correspondente — restaura aqui */
                tarefa_atual->profundidade_captura = captura_salva;
                /* retém uma cópia própria em valor_excecao[minha_exc] pra 'relancar' poder usar
                   depois — env_definir consome a cópia que ELE recebe, não a original */
                Value erro_v = tarefa_atual->valor_excecao[minha_exc];
                value_retain(erro_v);
                Env *local = env_new(env_v);
                env_definir(local, n_v->str, erro_v);
                tarefa_atual->profundidade_captura++;
                /* 'relancar' NÃO salta direto pro handler avô a partir de código arbitrariamente
                   fundo (isso causava corrupção intermitente em -O1/-O2 nos testes desta fase —
                   aparentemente específico deste alvo/toolchain, não reproduzido isoladamente,
                   mas eliminado de forma confiável por este redesenho). Em vez disso, 'relancar'
                   só dá um salto CURTO até este trampolim aqui (mesmo nível de profundidade de
                   pilha que o já validado 'lancar_erro'); dele, o segundo salto pro pai também
                   sai de um contexto raso, nunca encadeado a partir de dentro do primeiro. */
                if (setjmp(tarefa_atual->pilha_relancar[minha_exc]) == 0) {
                    executar_bloco(n_v->b->list, n_v->b->list_len, local);
                    tarefa_atual->profundidade_captura--;
                    value_release(tarefa_atual->valor_excecao[minha_exc]); /* ninguém relançou — solta a cópia guardada */
                    env_release(local);
                } else {
                    tarefa_atual->profundidade_captura--;
                    if (minha_exc == 0) {
                        char *msg = xstrdup(tarefa_atual->valor_excecao[0].str);
                        value_release(tarefa_atual->valor_excecao[0]);
                        erro_fatal("%s", msg);
                    }
                    tarefa_atual->valor_excecao[minha_exc - 1] = tarefa_atual->valor_excecao[minha_exc]; /* transfere posse, sem retain novo */
                    longjmp(tarefa_atual->pilha_excecao[minha_exc - 1], 1);
                }
            }
            return;
        }
        case ND_TASK: enfileirar_tarefa(tarefa_criar(n->a, env)); return;   /* enfileira, não roda na hora — ver escalonador */
        case ND_CEDER: trocar_para_escalonador(); return;
        case ND_RELANCAR: {
            if (tarefa_atual->profundidade_captura == 0)
                erro_fatal("linha %d: 'relancar' só pode ser usado dentro de um bloco 'capturar'", n->linha);
            /* salto CURTO até o trampolim do 'tentar' atual (mesma profundidade de pilha que um
               'lancar_erro' comum alcançaria) — o repasse pro handler pai acontece de lá, num
               contexto raso, não encadeado a partir daqui. Ver comentário em ND_TRY. */
            longjmp(tarefa_atual->pilha_relancar[tarefa_atual->pilha_excecao_topo], 1);
        }
        case ND_EXPR_STMT: { Value v = avaliar(n->a, env); value_release(v); return; }
        default: erro_fatal("linha %d: instrução inesperada (tipo %d)", n->linha, n->tipo);
    }
}

static char *ler_arquivo(const char *caminho) {
    FILE *f = fopen(caminho, "rb");
    if (!f) erro_fatal("não foi possível abrir '%s'", caminho);
    fseek(f, 0, SEEK_END); long tam = ftell(f); fseek(f, 0, SEEK_SET);
    char *buf = xmalloc(tam + 1);
    size_t lido = fread(buf, 1, tam, f);
    buf[lido] = 0;
    fclose(f);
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

typedef struct EscopoTipo { struct EscopoTipo *pai; char *nomes[64]; Tipo *tipos[64]; int len; } EscopoTipo;

static EscopoTipo *esc_new(EscopoTipo *pai) {
    EscopoTipo *e = xmalloc(sizeof(EscopoTipo));
    e->pai = pai; e->len = 0;
    return e;
}
static void esc_definir(EscopoTipo *e, const char *nome, Tipo *t) {
    /* tipo NULL (ex.: item de uma lista criada com '[]') é "não sei", mas esc_buscar usa NULL
       pra "não existe" — sem isso, a variável era acusada de não definida */
    if (!t) t = tipo_new(TB_DESCONHECIDO);
    for (int i = 0; i < e->len; i++) if (strcmp(e->nomes[i], nome) == 0) { e->tipos[i] = t; return; }
    if (e->len < 64) { e->nomes[e->len] = xstrdup(nome); e->tipos[e->len] = t; e->len++; }
}
static Tipo *esc_buscar(EscopoTipo *e, const char *nome) {
    for (EscopoTipo *a = e; a; a = a->pai)
        for (int i = 0; i < a->len; i++)
            if (strcmp(a->nomes[i], nome) == 0) return a->tipos[i];
    return NULL;
}

static Node *funcoes_decls[256]; static int n_funcoes_decls = 0;
static Node *achar_funcao_decl(const char *nome) {
    for (int i = 0; i < n_funcoes_decls; i++) if (strcmp(funcoes_decls[i]->str, nome) == 0) return funcoes_decls[i];
    return NULL;
}

#define MAX_ERROS_TIPO 256
static char *erros_tipo[MAX_ERROS_TIPO]; static int n_erros_tipo = 0;
static void erro_tipo(int linha, const char *fmt, ...) {
    if (n_erros_tipo >= MAX_ERROS_TIPO) return;
    char corpo[512];
    va_list ap; va_start(ap, fmt);
    vsnprintf(corpo, sizeof corpo, fmt, ap);
    va_end(ap);
    char *msg = xmalloc(600);
    snprintf(msg, 600, "linha %d: %s", linha, corpo);
    erros_tipo[n_erros_tipo++] = msg;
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

static const char *tipo_nome_legivel(Tipo *t) {
    if (!t) return "desconhecido";
    switch (t->base) {
        case TB_INT: return "inteiro";
        case TB_DECIMAL: return "decimal";
        case TB_TEXTO: return "texto";
        case TB_BOOLEANO: return "booleano";
        case TB_LISTA: return "Lista<...>";
        case TB_OPCIONAL: return "Opcional<...>";
        case TB_RESULTADO: return "Resultado<...>";
        case TB_NOMEADO: return t->nome;
        default: return "desconhecido";
    }
}

static Tipo *checar_expr(Node *n, EscopoTipo *esc);
static void checar_stmt(Node *n, EscopoTipo *esc, Tipo *retorno_esperado);
static void checar_stmt_lista(Node **stmts, int len, EscopoTipo *esc, Tipo *retorno_esperado);
static void esc_definir_parametros(EscopoTipo *esc, Node *decl);

static Tipo *checar_call(Node *n, EscopoTipo *esc) {
    if (n->a->tipo == ND_FIELD) {
        Tipo *alvo = checar_expr(n->a->a, esc);
        if (alvo && alvo->base == TB_NOMEADO) {
            Node *tdecl = achar_tipo_decl(alvo->nome);
            int eh_campo = 0;
            if (tdecl) for (int i = 0; i < tdecl->names_len; i++) if (strcmp(tdecl->names[i], n->a->str) == 0) { eh_campo = 1; break; }
            if (!eh_campo) {
                Node *m = achar_metodo(alvo->nome, n->a->str);
                if (m) {
                    int nargs = n->list_len;
                    Tipo **args = alloca((nargs + 1) * sizeof(Tipo *));
                    for (int i = 0; i < nargs; i++) args[i] = checar_expr(n->list[i], esc);
                    int n_params = m->names_len - 1; /* sem contar self */
                    if (n->list_len != n_params)
                        erro_tipo(n->linha, "método '%s' espera %d argumento(s), recebeu %d", n->a->str, n_params, n->list_len);
                    else
                        for (int i = 0; i < n->list_len; i++)
                            if (!tipos_compativeis(m->tipos_lista[i + 1], args[i]))
                                erro_tipo(n->list[i]->linha, "argumento %d de '%s' espera %s, recebeu %s",
                                          i + 1, n->a->str, tipo_nome_legivel(m->tipos_lista[i + 1]), tipo_nome_legivel(args[i]));
                    return m->tipo1 ? m->tipo1 : tipo_new(TB_DESCONHECIDO);
                }
                erro_tipo(n->linha, "tipo '%s' não tem campo nem método '%s'", alvo->nome, n->a->str);
                return tipo_new(TB_DESCONHECIDO);
            }
        }
        /* campo comum (guarda uma função) ou tipo desconhecido — cai no caminho padrão abaixo */
    }
    if (n->a->tipo == ND_IDENT) {
        const char *nome = n->a->str;
        int nargs = n->list_len;
        Tipo **args = alloca((nargs + 1) * sizeof(Tipo *));
        for (int i = 0; i < nargs; i++) args[i] = checar_expr(n->list[i], esc);

        if (eh_tag_construtora(nome)) {
            if (strcmp(nome, "Algo") == 0) { Tipo *r = tipo_new(TB_OPCIONAL); r->p1 = n->list_len ? args[0] : NULL; return r; }
            if (strcmp(nome, "Nada") == 0) { return tipo_new(TB_OPCIONAL); }
            if (strcmp(nome, "Ok") == 0) { Tipo *r = tipo_new(TB_RESULTADO); r->p1 = n->list_len ? args[0] : NULL; return r; }
            if (strcmp(nome, "Erro") == 0) { Tipo *r = tipo_new(TB_RESULTADO); r->p2 = n->list_len ? args[0] : NULL; return r; }
        }
        int tem_nomeados = 0;
        for (int i = 0; i < nargs; i++) if (n->names && n->names[i]) tem_nomeados = 1;

        Node *tdecl = achar_tipo_decl(nome);
        if (tdecl) {
            if (!tem_nomeados) {
                if (n->list_len != tdecl->names_len)
                    erro_tipo(n->linha, "'%s' espera %d campo(s), recebeu %d", nome, tdecl->names_len, n->list_len);
                else
                    for (int i = 0; i < n->list_len; i++)
                        if (!tipos_compativeis(tdecl->tipos_lista[i], args[i]))
                            erro_tipo(n->list[i]->linha, "campo '%s.%s' espera %s, recebeu %s",
                                      nome, tdecl->names[i], tipo_nome_legivel(tdecl->tipos_lista[i]), tipo_nome_legivel(args[i]));
            } else {
                /* construção com campo nomeado: valida nome/tipo de cada um; contagem exata de
                   campos preenchidos fica pro runtime (evita falso positivo aqui) */
                for (int i = 0; i < n->list_len; i++) {
                    const char *argnome = n->names[i];
                    if (!argnome) continue;
                    int idx = -1;
                    for (int k = 0; k < tdecl->names_len; k++) if (strcmp(tdecl->names[k], argnome) == 0) { idx = k; break; }
                    if (idx < 0) erro_tipo(n->list[i]->linha, "'%s' não tem campo '%s'", nome, argnome);
                    else if (!tipos_compativeis(tdecl->tipos_lista[idx], args[i]))
                        erro_tipo(n->list[i]->linha, "campo '%s.%s' espera %s, recebeu %s",
                                  nome, argnome, tipo_nome_legivel(tdecl->tipos_lista[idx]), tipo_nome_legivel(args[i]));
                }
            }
            Tipo *r = tipo_new(TB_NOMEADO); r->nome = xstrdup(nome); return r;
        }
        BuiltinDef *bdef = achar_builtin(nome);
        if (bdef) return bdef->checar(args, nargs);
        Node *fdecl = achar_funcao_decl(nome);
        if (fdecl) {
            int n_fixos = fdecl->variadico ? fdecl->names_len - 1 : fdecl->names_len;
            if (tem_nomeados) {
                /* tem argumento nomeado: valida nome/tipo de cada um; sem checagem de contagem
                   exata (não sabemos aqui quantos obrigatórios ficaram sem default nem nome) */
                for (int i = 0; i < n->list_len; i++) {
                    const char *argnome = n->names[i];
                    if (!argnome) continue;
                    int idx = -1;
                    for (int k = 0; k < n_fixos; k++) if (strcmp(fdecl->names[k], argnome) == 0) { idx = k; break; }
                    if (idx < 0) erro_tipo(n->list[i]->linha, "argumento nomeado '%s' não existe em '%s'", argnome, nome);
                    else if (!tipos_compativeis(fdecl->tipos_lista[idx], args[i]))
                        erro_tipo(n->list[i]->linha, "argumento '%s' de '%s' espera %s, recebeu %s",
                                  argnome, nome, tipo_nome_legivel(fdecl->tipos_lista[idx]), tipo_nome_legivel(args[i]));
                }
            } else if (fdecl->variadico) {
                if (n->list_len < n_fixos)
                    erro_tipo(n->linha, "função '%s' espera pelo menos %d argumento(s), recebeu %d", nome, n_fixos, n->list_len);
                else {
                    for (int i = 0; i < n_fixos; i++)
                        if (!tipos_compativeis(fdecl->tipos_lista[i], args[i]))
                            erro_tipo(n->list[i]->linha, "argumento %d de '%s' espera %s, recebeu %s",
                                      i + 1, nome, tipo_nome_legivel(fdecl->tipos_lista[i]), tipo_nome_legivel(args[i]));
                    Tipo *tvar = fdecl->tipos_lista[fdecl->names_len - 1];
                    for (int i = n_fixos; i < n->list_len; i++)
                        if (!tipos_compativeis(tvar, args[i]))
                            erro_tipo(n->list[i]->linha, "argumento variádico de '%s' espera %s, recebeu %s",
                                      nome, tipo_nome_legivel(tvar), tipo_nome_legivel(args[i]));
                }
            } else {
                int n_obrigatorios = n_fixos;
                for (int i = 0; i < n_fixos; i++) if (fdecl->defaults && fdecl->defaults[i]) { n_obrigatorios = i; break; }
                if (n->list_len < n_obrigatorios || n->list_len > n_fixos)
                    erro_tipo(n->linha, "função '%s' espera entre %d e %d argumento(s), recebeu %d",
                              nome, n_obrigatorios, n_fixos, n->list_len);
                else
                    for (int i = 0; i < n->list_len; i++)
                        if (!tipos_compativeis(fdecl->tipos_lista[i], args[i]))
                            erro_tipo(n->list[i]->linha, "argumento %d de '%s' espera %s, recebeu %s",
                                      i + 1, nome, tipo_nome_legivel(fdecl->tipos_lista[i]), tipo_nome_legivel(args[i]));
            }
            return fdecl->tipo1 ? fdecl->tipo1 : tipo_new(TB_DESCONHECIDO);
        }
        if (!esc_buscar(esc, nome)) erro_tipo(n->linha, "função ou variável não definida: '%s'", nome);
        return tipo_new(TB_DESCONHECIDO);
    }
    checar_expr(n->a, esc);
    for (int i = 0; i < n->list_len; i++) checar_expr(n->list[i], esc);
    return tipo_new(TB_DESCONHECIDO);
}

static Tipo *checar_expr(Node *n, EscopoTipo *esc) {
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
            if (!t && !achar_funcao_decl(n->str) && strcmp(n->str, "imprimir") != 0 && strcmp(n->str, "tamanho") != 0)
                erro_tipo(n->linha, "variável não definida: '%s'", n->str);
            return t ? t : tipo_new(TB_DESCONHECIDO);
        }
        case ND_BINARY: {
            Tipo *a = checar_expr(n->a, esc);
            Tipo *b = checar_expr(n->b, esc);
            if (strcmp(n->str, "e") == 0 || strcmp(n->str, "ou") == 0) return tipo_new(TB_BOOLEANO);
            if (strcmp(n->str, "==") == 0 || strcmp(n->str, "!=") == 0 ||
                strcmp(n->str, "<") == 0 || strcmp(n->str, ">") == 0 ||
                strcmp(n->str, "<=") == 0 || strcmp(n->str, ">=") == 0) return tipo_new(TB_BOOLEANO);
            /* + - * / % : aritmética só entre mesmo tipo numérico, ou '+' entre texto */
            if (a && b && a->base == TB_TEXTO && b->base == TB_TEXTO && strcmp(n->str, "+") == 0)
                return tipo_new(TB_TEXTO);
            if (tipo_eh_numerico(a) && tipo_eh_numerico(b)) {
                if (a->base != b->base)
                    erro_tipo(n->linha,
                        "'%s' entre %s e %s sem conversão explícita — use decimal(x) ou trate um dos dois",
                        n->str, tipo_nome_legivel(a), tipo_nome_legivel(b));
                return a->base == TB_DECIMAL || b->base == TB_DECIMAL ? tipo_new(TB_DECIMAL) : tipo_new(TB_INT);
            }
            if (a && b && a->base != TB_DESCONHECIDO && b->base != TB_DESCONHECIDO)
                erro_tipo(n->linha, "operador '%s' não se aplica entre %s e %s", n->str, tipo_nome_legivel(a), tipo_nome_legivel(b));
            return tipo_new(TB_DESCONHECIDO);
        }
        case ND_UNARY: {
            Tipo *a = checar_expr(n->a, esc);
            if (strcmp(n->str, "nao") == 0) return tipo_new(TB_BOOLEANO);
            return a;
        }
        case ND_LIST_LIT: {
            Tipo *elem = NULL;
            for (int i = 0; i < n->list_len; i++) { Tipo *t = checar_expr(n->list[i], esc); if (!elem) elem = t; }
            Tipo *r = tipo_new(TB_LISTA); r->p1 = elem; return r;
        }
        case ND_FUNC_LIT: {
            /* corrente com 'esc' (não esc_new(NULL)) porque a closure pode referenciar
               variáveis do escopo que a envolve — checagem real do corpo, mas o tipo estático
               da função-valor em si fica DESCONHECIDO (sem representação de "tipo função"
               ainda, ver LINGUAGEM.md — evita falso positivo em vez de modelar tipo função) */
            EscopoTipo *local = esc_new(esc);
            esc_definir_parametros(local, n);
            checar_stmt_lista(n->list, n->list_len, local, n->tipo1);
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
                    erro_tipo(n->linha, "tipo '%s' não tem campo '%s'", alvo->nome, n->str);
                }
            }
            return tipo_new(TB_DESCONHECIDO);
        }
        case ND_INDEX: {
            Tipo *alvo = checar_expr(n->a, esc);
            checar_expr(n->b, esc);
            if (alvo && alvo->base == TB_LISTA) return alvo->p1 ? alvo->p1 : tipo_new(TB_DESCONHECIDO);
            return tipo_new(TB_DESCONHECIDO);
        }
        case ND_SLICE: {
            Tipo *alvo = checar_expr(n->a, esc);
            if (n->b) checar_expr(n->b, esc);
            if (n->list_len) checar_expr(n->list[0], esc);
            return (alvo && alvo->base == TB_LISTA) ? alvo : tipo_new(TB_DESCONHECIDO);
        }
        case ND_PROPAGATE: {
            Tipo *alvo = checar_expr(n->a, esc);
            if (alvo && alvo->base != TB_DESCONHECIDO && alvo->base != TB_OPCIONAL && alvo->base != TB_RESULTADO) {
                erro_tipo(n->linha, "operador '?' requer Opcional/Resultado, mas expressão é do tipo %s", tipo_nome_legivel(alvo));
                return tipo_new(TB_DESCONHECIDO);
            }
            return alvo ? alvo->p1 : NULL;
        }
        default: return tipo_new(TB_DESCONHECIDO);
    }
}

/* exhaustividade de 'combinar': para Opcional exige Algo+Nada (ou curinga/bind),
   para Resultado exige Ok+Erro (ou curinga/bind) */
static void checar_exaustividade(Node *match, Tipo *alvo) {
    if (!alvo || (alvo->base != TB_OPCIONAL && alvo->base != TB_RESULTADO)) return;
    int tem_curinga = 0, tem_a = 0, tem_b = 0;
    const char *nome_a = alvo->base == TB_OPCIONAL ? "Algo" : "Ok";
    const char *nome_b = alvo->base == TB_OPCIONAL ? "Nada" : "Erro";
    for (int i = 0; i < match->list_len; i++) {
        Node *pat = match->list[i]->a;
        if (pat->tipo == ND_PAT_WILDCARD || pat->tipo == ND_PAT_BIND) tem_curinga = 1;
        if (pat->tipo == ND_PAT_CTOR && strcmp(pat->str, nome_a) == 0) tem_a = 1;
        if (pat->tipo == ND_PAT_CTOR && strcmp(pat->str, nome_b) == 0) tem_b = 1;
    }
    if (!tem_curinga && !(tem_a && tem_b))
        erro_tipo(match->linha, "'combinar' não exaustivo: faltam os casos '%s' e/ou '%s' (ou um curinga '_')", nome_a, nome_b);
}

static void checar_stmt(Node *n, EscopoTipo *esc, Tipo *retorno_esperado) {
    switch (n->tipo) {
        case ND_VAR_DECL: {
            Tipo *vt = checar_expr(n->a, esc);
            if (n->tipo1 && !tipos_compativeis(n->tipo1, vt))
                erro_tipo(n->linha, "'%s' declarada como %s, mas recebeu %s", n->str, tipo_nome_legivel(n->tipo1), tipo_nome_legivel(vt));
            esc_definir(esc, n->str, n->tipo1 ? n->tipo1 : vt);
            return;
        }
        case ND_ASSIGN:
            checar_expr(n->a, esc);
            checar_expr(n->b, esc);
            return;
        case ND_IF: {
            checar_expr(n->a, esc);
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
                if (clausula->a->tipo == ND_PAT_CTOR && alvo) {
                    Tipo *payload = strcmp(clausula->a->str, "Erro") == 0 ? alvo->p2 : alvo->p1;
                    for (int j = 0; j < clausula->a->list_len; j++)
                        if (clausula->a->list[j]->tipo == ND_PAT_BIND)
                            esc_definir(local, clausula->a->list[j]->str, payload);
                } else if (clausula->a->tipo == ND_PAT_BIND) {
                    esc_definir(local, clausula->a->str, alvo);
                }
                if (clausula->b) checar_expr(clausula->b, local);
                checar_stmt_lista(clausula->list, clausula->list_len, local, retorno_esperado);
            }
            return;
        }
        case ND_RETURN: {
            Tipo *rt = n->a ? checar_expr(n->a, esc) : tipo_new(TB_DESCONHECIDO);
            if (retorno_esperado && n->a && !tipos_compativeis(retorno_esperado, rt))
                erro_tipo(n->linha, "'retornar' devolve %s, mas a função declara -> %s", tipo_nome_legivel(rt), tipo_nome_legivel(retorno_esperado));
            return;
        }
        case ND_WHILE:
            checar_expr(n->a, esc);
            checar_stmt_lista(n->list, n->list_len, esc_new(esc), retorno_esperado);
            return;
        case ND_FOREACH: {
            Tipo *it = checar_expr(n->a, esc);
            EscopoTipo *local = esc_new(esc);
            esc_definir(local, n->str, it && it->base == TB_LISTA ? it->p1 : tipo_new(TB_DESCONHECIDO));
            checar_stmt_lista(n->list, n->list_len, local, retorno_esperado);
            return;
        }
        case ND_TRY: {
            checar_stmt_lista(n->list, n->list_len, esc_new(esc), retorno_esperado);
            EscopoTipo *esc_captura = esc_new(esc);
            esc_definir(esc_captura, n->str, tipo_new(TB_TEXTO)); /* valor lançado é sempre texto (mensagem) */
            checar_stmt_lista(n->b->list, n->b->list_len, esc_captura, retorno_esperado);
            return;
        }
        case ND_TASK: checar_expr(n->a, esc); return;
        case ND_CEDER: return;
        case ND_RELANCAR: return; /* validação de "só dentro de capturar" é em runtime, ver executar() */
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
        if (decl->variadico && j == decl->names_len - 1) {
            Tipo *lt = tipo_new(TB_LISTA); lt->p1 = decl->tipos_lista[j];
            esc_definir(esc, decl->names[j], lt);
        } else {
            esc_definir(esc, decl->names[j], decl->tipos_lista[j]);
        }
    }
}

static void checar_programa(Node *programa) {
    for (int i = 0; i < programa->list_len; i++)
        if (programa->list[i]->tipo == ND_FUNC_DECL && !programa->list[i]->dono)
            funcoes_decls[n_funcoes_decls++] = programa->list[i];
    /* métodos (dono != NULL) já foram coletados em metodos_decls por main(), antes desta
       chamada — checados aqui embaixo junto com as funções livres, só que separado porque
       não entram em funcoes_decls/achar_funcao_decl (não são chamáveis por nome livre) */

    for (int i = 0; i < n_funcoes_decls; i++) {
        Node *f = funcoes_decls[i];
        EscopoTipo *esc = esc_new(NULL);
        esc_definir_parametros(esc, f);
        checar_stmt_lista(f->list, f->list_len, esc, f->tipo1);
    }
    for (int i = 0; i < n_metodos_decls; i++) {
        Node *m = metodos_decls[i];
        if (!achar_tipo_decl(m->dono))
            erro_tipo(m->linha, "método '%s' declarado 'em %s', mas '%s' não é um tipo conhecido", m->str, m->dono, m->dono);
        EscopoTipo *esc = esc_new(NULL);
        esc_definir_parametros(esc, m);
        checar_stmt_lista(m->list, m->list_len, esc, m->tipo1);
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
    volatile char base = 0;   /* praticamente o topo da pilha desta tarefa */
    t->limite_pilha = (uintptr_t)&base - TAREFA_TAM_PILHA + TAREFA_FOLGA_PILHA;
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
    t->pilha_relancar = xmalloc(MAX_PROFUNDIDADE * sizeof(jmp_buf));
    t->valor_excecao = xmalloc(MAX_PROFUNDIDADE * sizeof(Value));
    t->pilha_envs = xmalloc(MAX_PROFUNDIDADE * sizeof(Env *));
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
static Tarefa *tarefa_criar_principal(Node *decl_principal) {
    Tarefa *t = tarefa_alocar_base();
    t->chamada = decl_principal;
    t->eh_principal = 1;
    return t;
}
static void tarefa_liberar(Tarefa *t) {
    free(t->pilha_retorno); free(t->valor_retorno);
    free(t->pilha_excecao); free(t->valor_excecao); free(t->pilha_relancar);
    free(t->pilha_envs);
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

int main(int argc, char **argv) {
#ifdef _WIN32
    /* sem isso, o console do Windows mostra acentos como lixo (Ã©, Ã¡ etc.)
       porque o cmd/PowerShell por padrão usa CP850/1252, não UTF-8 */
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif
    srand((unsigned)time(NULL)); /* semente pra aleatorio()/aleatorio_inteiro() */
    if (argc != 2) { fprintf(stderr, "uso: %s <arquivo.enlace>\n", argv[0]); return 1; }
    /* registra o arquivo raiz na pilha/cache de importação ANTES de parseá-lo, senão um
       'importar' que forma ciclo de volta pro próprio arquivo raiz não seria detectado
       (só arquivos que passaram por mesclar_importado ficavam na pilha) */
    pilha_importacao[n_pilha_importacao++] = xstrdup(argv[1]);
    char *fonte = ler_arquivo(argv[1]);
    Tokens toks = lexar(fonte);
    Node *programa = parse(toks);
    n_pilha_importacao--;

    globais = env_new(NULL);
    for (BuiltinDef *b = BUILTINS; b->nome; b++) {
        Value f = {0}; f.tipo = V_BUILTIN; f.builtin = b->fn;
        env_definir(globais, b->nome, f);
    }

    Node *principal = NULL;
    for (int i = 0; i < programa->list_len; i++) {
        Node *d = programa->list[i];
        if (d->tipo == ND_FUNC_DECL && d->dono) {
            metodos_decls[n_metodos_decls++] = d;
        } else if (d->tipo == ND_FUNC_DECL) {
            Value f = {0}; f.tipo = V_FUNC; f.func_decl = d; f.closure = globais; env_retain(globais);
            env_definir(globais, d->str, f);
            if (strcmp(d->str, "principal") == 0) principal = d;
        } else if (d->tipo == ND_TIPO_DECL) {
            decls_tipos[n_decls_tipos++] = d;
        }
    }
    if (!principal) erro_fatal("função 'principal' não encontrada");

    checar_programa(programa);
    if (n_erros_tipo > 0) {
        fprintf(stderr, "%d erro(s) de tipo -- o programa nao foi executado:\n", n_erros_tipo);
        for (int i = 0; i < n_erros_tipo; i++) fprintf(stderr, "  %s\n", erros_tipo[i]);
        return 1;
    }

    escalonador_preparar();
    escalonador_rodar(tarefa_criar_principal(principal));
    return 0;
}

/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* Do texto do programa aos tokens; a indentação vira início e fim de bloco. */

#include "enlace.h"

static void tokens_push(Enlace *en, Tokens *t, TipoToken tipo, const char *texto, Lugar onde) {
    passo(en, NULL);
    if (t->len >= t->cap) {
        t->cap = t->cap ? t->cap * 2 : 64;
        t->itens = xrealloc(en, t->itens, t->cap * sizeof(Token));
    }
    t->itens[t->len].tipo = tipo;
    t->itens[t->len].texto = texto ? xstrdup(en, texto) : NULL;
    t->itens[t->len].onde = onde;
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
    /* só têm sentido especial onde o parser as espera, e continuam servindo de nome */
    {"fixo", T_IDENT}, {"interface", T_IDENT}, {"parar", T_IDENT}, {"continuar", T_IDENT},
    {NULL, 0}
};

const char *palavra_chave(int i) { return KEYWORDS[i].palavra; }

static int indent_largura(const char *s, int n) {
    int w = 0;
    for (int i = 0; i < n; i++) w += (s[i] == '\t') ? 4 : 1;
    return w;
}

/* token de número, sem os separadores '_' */
static void tokens_push_numero(Enlace *en, Tokens *t, TipoToken tipo, const char *ini, size_t n, Lugar onde) {
    char *txt = xmalloc(en, n + 1); size_t k = 0;
    for (size_t i = 0; i < n; i++) if (ini[i] != '_') txt[k++] = ini[i];
    txt[k] = 0;
    tokens_push(en, t, tipo, txt, onde);
    xfree(en, txt);
}

/* Um arquivo salvo em outra codificação (comum no Windows) teria os textos estragados na saída. */
void conferir_utf8(Enlace *en, const char *fonte) {
    int linha = 1;
    const char *inicio = fonte;   /* da linha */
    for (const unsigned char *s = (const unsigned char *)fonte; *s; ) {
        int n = tamanho_utf8(s);
        if (n == 0) erro_fonte(en, "E1011", (Lugar){linha, (int)((const char *)s - inicio), (int)((const char *)s - inicio) + 1}, "o arquivo precisa ser salvo em UTF-8");
        if (*s == '\n') { linha++; inicio = (const char *)s + 1; }
        s += n;
    }
}

/* A linha começa por uma palavra que nunca aparece dentro de '(' ou '['? Então falta fechar o que está
   aberto: sem reconhecer isso, um ')' esquecido esconderia todo o resto do arquivo. */
static int comeca_instrucao(const char *s) {
    while (*s == ' ' || *s == '\t') s++;
    const char *ini = s;
    while (isalnum((unsigned char)*s) || *s == '_' || (unsigned char)*s >= 0x80) s++;
    size_t n = (size_t)(s - ini);
    for (const Keyword *k = KEYWORDS; k->palavra; k++) {
        if (strlen(k->palavra) != n || memcmp(k->palavra, ini, n) != 0) continue;
        switch (k->tipo) {
            case T_FUNC:   /* sem nome, é uma função anônima, que pode ser argumento */
                while (*s == ' ' || *s == '\t') s++;
                return *s != '(';
            /* 'tarefa' não entra: 'tarefa f(x)' também é um valor, que pode ser item ou argumento */
            case T_VAR: case T_TIPO: case T_SE: case T_SENAO: case T_SENAOSE: case T_COMBINAR: case T_CASO:
            case T_RETORNAR: case T_ENQUANTO: case T_PARA: case T_IMPORTAR: case T_TENTAR:
            case T_CAPTURAR: case T_CEDER: case T_RELANCAR: case T_PRIVADO: return 1;
            default: return 0;
        }
    }
    return 0;
}

/* 'linha' e 'coluna' são as do começo de 'fonte'. 'interpolado': é uma expressão dentro de um texto, sem
   indentação, e a quebra de linha só separa. */
Tokens lexar(Enlace *en, const char *fonte, int linha, int coluna, int interpolado) {
    Tokens toks = {0};
    int pilha[256]; int topo = 0; pilha[0] = 0;
    int profundidade_parenteses = interpolado;   /* () e [] abertos e ainda não fechados */
    const char *p = fonte, *comeco = fonte;   /* da linha */
#define AQUI(ini) ((Lugar){linha, (int)((ini) - comeco) + coluna, (int)(p - comeco) + coluna})
#define NOVA_LINHA(depois) (linha++, comeco = (depois), coluna = 0)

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
                passo(en, NULL);
                p = fim_linha;
                if (*p == '\n') { p++; NOVA_LINHA(p); }
                continue;
            }

            int indent = indent_largura(inicio_linha, (int)(conteudo - inicio_linha));
            if (indent > pilha[topo]) {
                if (topo + 1 >= 256) erro_fonte(en, "E1001", AQUI(inicio_linha), "indentação profunda demais");
                pilha[++topo] = indent;
                tokens_push(en, &toks, T_INDENT, NULL, AQUI(p));
            }
            int nivel = topo;
            while (indent < pilha[nivel]) nivel--;
            if (indent != pilha[nivel]) {
                anotar_erro(en, "E1002", AQUI(inicio_linha), "indentação inconsistente");
                nivel++;   /* continua como se a linha fosse do bloco mais próximo */
            }
            for (; topo > nivel; topo--) tokens_push(en, &toks, T_DEDENT, NULL, AQUI(p));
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
                    tokens_push_numero(en, &toks, T_DEC, ini, p - ini, AQUI(ini));
                } else {
                    tokens_push_numero(en, &toks, T_INT, ini, p - ini, AQUI(ini));
                }
                continue;
            }
            if (*p == '"') {
                p++;
                const char *ini = p;
                Lugar onde = AQUI(p - 1);
                while (*p && *p != '"') {
                    if (*p == '\\' && p[1]) p++;
                    if (*p == '\n') NOVA_LINHA(p + 1);
                    p++;
                }
                if (!*p) erro_fonte(en, "E1003", onde, "texto sem aspas de fechamento");
                char *txt = xstrndup(en, ini, p - ini);
                p++;
                if (linha == onde.linha) onde.fim = AQUI(p).fim;
                tokens_push(en, &toks, T_STR, txt, onde);
                xfree(en, txt);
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
                tokens_push(en, &toks, kw, kw == T_IDENT ? txt : NULL, AQUI(ini));
                xfree(en, txt);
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
                    p += l;
                    tokens_push(en, &toks, ops[i].t, NULL, AQUI(p - l));
                    achou = 1; break;
                }
            }
            if (!achou) { p++; anotar_erro(en, "E1004", AQUI(p - 1), "caractere inesperado '%c'", p[-1]); }
        }

        if (profundidade_parenteses > 0 && *p == '\n' && comeca_instrucao(p + 1)) profundidade_parenteses = 0;
        if (profundidade_parenteses > 0 && *p == '\n') {
            /* dentro de () ou []: quebra de linha é só um separador visual —
               não fecha a linha lógica, não emite NEWLINE nem indenta de novo */
            p++; NOVA_LINHA(p);
            continue;
        }
        tokens_push(en, &toks, T_NEWLINE, NULL, AQUI(p));
        if (*p == '\n') { p++; NOVA_LINHA(p); }
    }
    while (topo > 0) { topo--; tokens_push(en, &toks, T_DEDENT, NULL, AQUI(p)); }
    tokens_push(en, &toks, T_EOF, NULL, AQUI(p));
    return toks;
#undef AQUI
#undef NOVA_LINHA
}

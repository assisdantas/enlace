/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* Formatador (--formatar): reescreve só o espaço entre os tokens, que é onde ficam os comentários. */

#include "enlace.h"

typedef struct {
    TipoToken tipo;
    int recuo;     /* da linha em que abriu */
    int params;    /* parâmetros ou campos: ':' começa um tipo */
    int indice;    /* a[i] ou a[i:j] */
    int de_tipo;   /* parte de um tipo: decimal(10, 2) ou func(inteiro) */
    int angulos;   /* em torno dele */
    int lambda;    /* funções anônimas cujo ':' ainda não apareceu */
} Aberta;

typedef struct {
    Enlace *en;
    char *buf; size_t len, cap;
    int recuo;             /* da linha atual */
    Aberta *abertas; int n, cap_abertas;
    int lambda_fora;       /* como Aberta.lambda, fora de () e [] */
    int decl, var, em_tipo, angulos;
    TipoToken ant;         /* último token escrito */
    int ant_unario, ant_fatia, ant_generico;
} Formatador;

static void por(Formatador *f, const char *s, size_t n) {
    if (f->len + n + 1 > f->cap) {
        f->cap = (f->len + n + 1) * 2;
        f->buf = xrealloc(f->en, f->buf, f->cap);
    }
    memcpy(f->buf + f->len, s, n);
    f->len += n;
    f->buf[f->len] = 0;
}
static void nova_linha(Formatador *f, int em_branco, int recuo) {
    if (f->len) por(f, "\n\n", em_branco ? 2 : 1);
    f->recuo = recuo;
    for (int i = 0; i < recuo; i++) por(f, " ", 1);
}

static int termina_valor(TipoToken t) {
    return t == T_IDENT || t == T_INT || t == T_DEC || t == T_STR || t == T_VERDADEIRO || t == T_FALSO ||
           t == T_FECHA_P || t == T_FECHA_C || t == T_INTERR;
}
/* vai um espaço entre o último token e 't'? */
static int tem_espaco(const Formatador *f, TipoToken t) {
    TipoToken a = f->ant;
    if (t == T_FECHA_P || t == T_FECHA_C || t == T_VIRGULA || t == T_PONTO || t == T_INTERR || t == T_DOISPONTOS) return 0;
    if (a == T_ABRE_P || a == T_ABRE_C || a == T_PONTO || a == T_NEGACAO || a == T_RETICENCIAS) return 0;
    if (f->ant_unario || f->ant_fatia) return 0;
    if (t == T_ABRE_P) return !(a == T_FUNC || f->ant_generico || termina_valor(a));
    if (t == T_ABRE_C) return !termina_valor(a);
    if (f->em_tipo && (t == T_MENOR || t == T_MAIOR || a == T_MENOR)) return 0;
    return 1;
}
/* o que 't' muda no contexto dos próximos */
static void avancar(Formatador *f, TipoToken t) {
    Enlace *en = f->en;
    Aberta *topo = f->n ? &f->abertas[f->n - 1] : NULL;
    int *lambda = topo ? &topo->lambda : &f->lambda_fora;
    int unario = t == T_MENOS && !termina_valor(f->ant), fatia = 0, generico = 0;
    switch (t) {
        case T_FUNC: if (!f->em_tipo) { f->decl = f->em_tipo = 1; f->angulos = 0; } break;
        case T_TIPO: f->decl = 1; f->em_tipo = 1; f->angulos = 0; break;
        case T_VAR: f->var = 1; break;
        case T_SETA: if (!f->em_tipo) f->angulos = 0; f->em_tipo = 1; break;
        case T_ATRIB: case T_DEFINE: f->var = f->em_tipo = 0; break;
        case T_EM: f->em_tipo = 0; break;
        case T_MENOR: if (f->em_tipo) f->angulos++; break;
        case T_MAIOR: if (f->em_tipo) { f->angulos--; generico = 1; } break;
        case T_VIRGULA: if (f->angulos <= 0 && !(topo && topo->de_tipo)) f->em_tipo = 0; break;
        case T_DOISPONTOS:
            if (f->em_tipo && f->angulos > 0) break;   /* <T: Interface> */
            f->em_tipo = 0;
            if (*lambda > 0) (*lambda)--;
            else if ((topo && topo->params) || (!topo && f->var)) { f->em_tipo = 1; f->angulos = 0; f->var = 0; }
            else fatia = topo && topo->indice;
            break;
        case T_ABRE_P: case T_ABRE_C: {
            int de_tipo = t == T_ABRE_P && f->em_tipo && !f->decl;
            if (t == T_ABRE_P && f->ant == T_FUNC && !de_tipo) (*lambda)++;
            CRESCER(f->abertas, f->n, f->cap_abertas);
            f->abertas[f->n++] = (Aberta){ .tipo = t, .recuo = f->recuo, .params = t == T_ABRE_P && f->decl,
                                           .indice = t == T_ABRE_C && termina_valor(f->ant), .de_tipo = de_tipo, .angulos = f->angulos };
            f->decl = 0; f->em_tipo = de_tipo; f->angulos = 0;
            break;
        }
        case T_FECHA_P: case T_FECHA_C: 
            f->em_tipo = topo && topo->de_tipo;
            if (topo) { f->angulos = topo->angulos; f->n--; }
            break;
        default: break;
    }
    f->ant = t; f->ant_unario = unario; f->ant_fatia = fatia; f->ant_generico = generico;
}

static int largura(const char *ini, const char *fim) {
    int w = 0;
    for (; ini < fim; ini++) w += *ini == '\t' ? 4 : 1;
    return w;
}

/* escreve o que há entre dois tokens: comentários e linhas em branco. Devolve se o próximo token começa
   uma linha, e em *branco se há uma linha em branco antes dele. 'larguras' são as originais de cada nível. */
static int por_intervalo(Formatador *f, const char *p, const char *fim, int nivel_ant, int nivel, const int *larguras, int *branco) {
    int quebras = 0;
    const char *linha = p, *espaco = p;
    while (p < fim) {
        if (*p == '\n') { quebras++; linha = ++p; continue; }
        if (*p != '/') { p++; continue; }
        const char *ini = p;
        while (p < fim && *p != '\n') p++;
        const char *f_com = p;
        while (isspace((unsigned char)f_com[-1])) f_com--;
        if (!quebras && f->len) {   /* depois do código; o espaço pode alinhar com o da linha de cima */
            if (memchr(espaco, '\t', (size_t)(ini - espaco)) || ini == espaco) por(f, "  ", 2);
            else por(f, espaco, (size_t)(ini - espaco));
        } else {
            int recuo;
            if (f->n) recuo = f->abertas[f->n - 1].recuo + 4;
            else {   /* no fim de um bloco, o recuo original diz a qual deles o comentário pertence */
                int n = nivel_ant > nivel ? nivel_ant : nivel, w = largura(linha, ini);
                while (n > nivel && larguras[n] > w) n--;
                recuo = 4 * n;
            }
            nova_linha(f, quebras > 1, recuo);
        }
        por(f, ini, (size_t)(f_com - ini));
        quebras = 0;
        /* a quebra que termina o comentário */
        if (p < fim) { quebras = 1; linha = ++p; }
    }
    *branco = quebras > 1;
    return quebras > 0;
}

/* a saída tem os mesmos tokens e os mesmos comentários? */
static int equivalentes(Enlace *en, const char *a, Tokens ta, const char *b) {
    Tokens tb = lexar(en, b, 1, 0, 0);
    if (ta.len != tb.len) return 0;
    for (int i = 0; i < ta.len; i++) {
        const char *x = ta.itens[i].texto, *y = tb.itens[i].texto;
        if (ta.itens[i].tipo != tb.itens[i].tipo || !x != !y || (x && strcmp(x, y) != 0)) return 0;
    }
    for (;;) {
        while (isspace((unsigned char)*a)) a++;
        while (isspace((unsigned char)*b)) b++;
        if (*a != *b) return 0;
        if (!*a) return 1;
        a++; b++;
    }
}

static char *formatar(Enlace *en, const char *fonte) {
    Tokens toks = lexar(en, fonte, 1, 0, 0);
    Formatador f = { .en = en };
    por(&f, "", 0);
    int n_linhas = 0, cap_linhas = 0;
    const char **linhas = NULL;
    for (const char *p = fonte; p; p = strchr(p, '\n'), p = p ? p + 1 : NULL) {
        CRESCER(linhas, n_linhas, cap_linhas);
        linhas[n_linhas++] = p;
    }
    int larguras[257] = {0}, nivel = 0, nivel_ant = 0;   /* o lexador aceita até 256 níveis */
    const char *pos = fonte;
    f.ant = T_NEWLINE;
    for (int i = 0; i < toks.len; i++) {
        Token *t = &toks.itens[i];
        if (t->tipo == T_INDENT) { nivel++; continue; }
        if (t->tipo == T_DEDENT) { nivel--; continue; }
        if (t->tipo == T_NEWLINE) { f.var = f.decl = f.em_tipo = f.lambda_fora = 0; continue; }
        const char *linha = linhas[t->onde.linha - 1], *ini = t->tipo == T_EOF ? fonte + strlen(fonte) : linha + t->onde.coluna;
        int branco, comeca = por_intervalo(&f, pos, ini, nivel_ant, nivel, larguras, &branco);
        if (t->tipo == T_EOF) break;
        if (comeca || !f.len) {
            int fecha = t->tipo == T_FECHA_P || t->tipo == T_FECHA_C;
            if (!f.n) larguras[nivel] = largura(linha, ini);
            nova_linha(&f, branco, f.n ? f.abertas[f.n - 1].recuo + (fecha ? 0 : 4) : 4 * nivel);
        } else if (tem_espaco(&f, t->tipo)) por(&f, " ", 1);
        const char *fim = linha + t->onde.fim;
        if (t->tipo == T_STR)   /* pode ter várias linhas, que não mudam */
            for (fim = ini + 1; *fim++ != '"'; ) if (fim[-1] == '\\' && *fim) fim++;
        por(&f, ini, (size_t)(fim - ini));
        int declara = t->tipo == T_IDENT && toks.itens[i + 1].tipo == T_IDENT;
        avancar(&f, declara && strcmp(t->texto, "fixo") == 0 ? T_VAR : declara && strcmp(t->texto, "interface") == 0 ? T_TIPO : t->tipo);
        nivel_ant = nivel;
        pos = fim;
    }
    if (f.len) por(&f, "\n", 1);
    if (!equivalentes(en, fonte, toks, f.buf)) erro_fatal(en, "o formatador mudaria o programa, e por isso nada foi gravado; avise o projeto");
    return f.buf;
}

/* Formata 'arquivo', ou o que vier de 'entrada' se não for NULL; nesse caso, o resultado vai para a saída.
   Devolve o código de saída. */
int formatar_arquivo(Enlace *en, const char *arquivo, FILE *entrada) {
    size_t tam = 0;
    FILE *orig = entrada ? entrada : abrir_arquivo(en, arquivo, "rb");
    if (!orig) erro_arquivo(en, "E6002", (Lugar){0}, "não foi possível abrir '%s'", arquivo);
    char *original = ler_tudo(en, orig, &tam);
    if (!entrada) fechar_arquivo(en);
    if (!original) erro_arquivo(en, "E6003", (Lugar){0}, "falha ao ler '%s'", arquivo);
    CRESCER(en->abertos, en->n_abertos, en->cap_abertos);
    en->abertos[en->n_abertos++] = (Aberto){ .caminho = arquivo, .texto = original, .tam = tam };

    char *fonte = ler_fonte(en, &en->abertos[en->n_abertos - 1], NULL, arquivo, (Lugar){0});
    conferir_utf8(en, fonte);
    parse(en, lexar(en, fonte, 1, 0, 0));
    if (en->n_diagnosticos > 0) terminar_leitura(en);
    char *novo = formatar(en, fonte);

    /* a marca do começo e o tipo de quebra de linha continuam como estavam */
    const char *quebra = memchr(original, '\n', tam);
    int crlf = quebra && quebra > original && quebra[-1] == '\r', bom = tam >= 3 && memcmp(original, "\xEF\xBB\xBF", 3) == 0;
    Formatador s = { .en = en };
    por(&s, "\xEF\xBB\xBF", bom ? 3 : 0);
    for (const char *p = novo; *p; ) {
        size_t n = strcspn(p, "\n");
        por(&s, p, n);
        p += n;
        if (*p) { por(&s, crlf ? "\r\n" : "\n", crlf ? 2 : 1); p++; }
    }

    int igual = s.len == tam && memcmp(s.buf, original, tam) == 0;
    if (entrada) return fwrite(s.buf, 1, s.len, en->saida) == s.len ? 0 : 2;
    if (igual) return 0;
    if (en->modo == CONFERIR_FORMATO) { fprintf(en->saida, "%s: fora do formato\n", arquivo); return 1; }
    FILE *g = abrir_arquivo(en, arquivo, "wb");
    if (!g) erro_arquivo(en, "E6006", (Lugar){0}, "não foi possível abrir '%s' para gravar", arquivo);
    int gravou = fwrite(s.buf, 1, s.len, g) == s.len;
    if (fechar_arquivo(en) != 0 || !gravou) erro_arquivo(en, "E6007", (Lugar){0}, "falha ao gravar '%s'", arquivo);
    fprintf(en->saida, "%s: formatado\n", arquivo);
    return 0;
}

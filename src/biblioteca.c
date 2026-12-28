/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* Funções embutidas. */

#include "enlace.h"

static Value builtin_imprimir(Enlace *en, Value *args, int nargs) {
    char *buf = xmalloc(en, 1); buf[0] = 0;
    size_t len = 0, cap = 1;
    for (int i = 0; i < nargs; i++) {
        if (i) sb_append(en, &buf, &len, &cap, " ");
        valor_para_texto_sb(en, args[i], &buf, &len, &cap);
    }
    sb_append(en, &buf, &len, &cap, "\n");
    fwrite(buf, 1, len, en->saida);   /* de uma vez: outra instância pode usar a mesma saída */
    fflush(en->saida);   /* quem lê a saída vê a linha na hora, e um programa interrompido não a perde */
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
Value builtin_adicionar(Enlace *en, Value *args, int nargs) {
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
Value builtin_minimo(Enlace *en, Value *args, int nargs) {
    if (nargs != 2 || !eh_numerico(args[0]) || !eh_numerico(args[1])) lancar_erro_na_chamada(en, "minimo() espera 2 argumentos numéricos");
    return comparar_numeros(args[0], args[1]) <= 0 ? args[0] : args[1];
}
Value builtin_maximo(Enlace *en, Value *args, int nargs) {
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

/* ---- stdlib básica: arquivo, tempo, aleatório, matemática extra ---- */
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
Value builtin_agora_ms(Enlace *en, Value *args, int nargs) {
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

const BuiltinDef BUILTINS[] = {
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
const BuiltinDef *achar_builtin(const char *nome) {
    for (const BuiltinDef *b = BUILTINS; b->nome; b++) if (strcmp(b->nome, nome) == 0) return b;
    return NULL;
}

/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* Funções embutidas. */

#include "enlace.h"
#ifdef _WIN32
#include <io.h>
#endif

static Value resultado(Enlace *en, const char *tag, Value v);

static Value builtin_imprimir(Enlace *en, Value *args, int nargs) {
    if (!en->saida) {   /* na biblioteca, quem a usa lê o texto depois */
        for (int i = 0; i < nargs; i++) {
            if (i) sb_append(en, &en->texto_saida, &en->tam_saida, &en->cap_saida, " ");
            valor_para_texto_sb(en, args[i], &en->texto_saida, &en->tam_saida, &en->cap_saida);
        }
        sb_append(en, &en->texto_saida, &en->tam_saida, &en->cap_saida, "\n");
        return v_nulo();
    }
    char *buf = xmalloc(en, 1); buf[0] = 0;
    size_t len = 0, cap = 1;
    for (int i = 0; i < nargs; i++) {
        if (i) sb_append(en, &buf, &len, &cap, " ");
        valor_para_texto_sb(en, args[i], &buf, &len, &cap);
    }
    sb_append(en, &buf, &len, &cap, "\n");
    fwrite(buf, 1, len, en->saida);   /* de uma vez: outra instância pode usar a mesma saída */
    fflush(en->saida);   /* quem lê a saída vê a linha na hora, e um programa interrompido não a perde */
    xfree(en, buf);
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
    if (args[0].list->fixo) lancar_erro_na_chamada(en, "%s", VALOR_FIXO);
    Value v = args[1];
    value_retain(v);
    if (args[0].list->limite) no_limite(en, args[0].list->limite->p1, &v, en->tarefa_atual->no_chamada);
    rclist_push(en, args[0].list, v);
    return v_nulo();
}
static Value builtin_remover(Enlace *en, Value *args, int nargs) {
    if (nargs != 2 || args[0].tipo != V_LIST || args[1].tipo != V_INT) lancar_erro_na_chamada(en, "remover() espera (lista, indice)");
    if (args[0].list->fixo) lancar_erro_na_chamada(en, "%s", VALOR_FIXO);
    int n = args[0].list ? args[0].list->len : 0;
    if (args[1].ival < 0 || args[1].ival >= n) lancar_erro_na_chamada(en, "remover(): índice fora dos limites");
    return rclist_remove_at(en, args[0].list, (int)args[1].ival);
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
    Value r = v_str(en, buf); xfree(en, buf); return r;
}
static Value builtin_minusculo(Enlace *en, Value *args, int nargs) {
    if (nargs != 1 || args[0].tipo != V_STR) lancar_erro_na_chamada(en, "minusculo() espera 1 argumento texto");
    char *buf = xstrdup(en, args[0].str);
    trocar_caixa((unsigned char *)buf, 0);
    Value r = v_str(en, buf); xfree(en, buf); return r;
}
static Value builtin_aparar(Enlace *en, Value *args, int nargs) {
    if (nargs != 1 || args[0].tipo != V_STR) lancar_erro_na_chamada(en, "aparar() espera 1 argumento texto");
    const char *s = args[0].str;
    while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r') s++;
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\n' || s[n - 1] == '\r')) n--;
    char *buf = xstrndup(en, s, n);
    Value r = v_str(en, buf); xfree(en, buf); return r;
}
static Value builtin_contem(Enlace *en, Value *args, int nargs) {
    if (nargs != 2 || args[0].tipo != V_STR || args[1].tipo != V_STR) lancar_erro_na_chamada(en, "contem() espera (texto, texto)");
    const char *s = args[0].str, *parte = args[1].str;
    if (!en->uso.segundos) return v_bool(strstr(s, parte) != NULL);
    for (size_t n = strlen(parte); s && strncmp(s, parte, n) != 0; ) { passo(en, NULL); s = *s ? strchr(s + 1, *parte) : NULL; }
    return v_bool(s != NULL);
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
        passo(en, NULL);
        if (strncmp(p, de, de_len) == 0) {
            if (out_len + para_len + 1 > cap) { cap = (out_len + para_len + 1) * 2; buf = xrealloc(en, buf, cap); }
            memcpy(buf + out_len, para, para_len); out_len += para_len; p += de_len;
        } else {
            if (out_len + 2 > cap) { cap *= 2; buf = xrealloc(en, buf, cap); }
            buf[out_len++] = *p++;
        }
    }
    buf[out_len] = 0;
    Value r = v_str(en, buf); xfree(en, buf); return r;
}
static Value builtin_dividir_texto(Enlace *en, Value *args, int nargs) {
    if (nargs != 2 || args[0].tipo != V_STR || args[1].tipo != V_STR) lancar_erro_na_chamada(en, "dividir_texto() espera (texto, separador)");
    Value r = {0}; r.tipo = V_LIST; r.list = rclist_new(en);
    const char *s = args[0].str, *sep = args[1].str;
    size_t sep_len = strlen(sep);
    if (sep_len == 0) { rclist_push(en, r.list, v_str(en, s)); return r; }
    const char *ini = s;
    for (const char *p = s; *p; ) {
        passo(en, NULL);
        if (strncmp(p, sep, sep_len) == 0) {
            char *parte = xstrndup(en, ini, (size_t)(p - ini));
            rclist_push(en, r.list, v_str(en, parte)); xfree(en, parte);
            p += sep_len; ini = p;
        } else p++;
    }
    char *parte = xstrndup(en, ini, (size_t)(s + strlen(s) - ini));
    rclist_push(en, r.list, v_str(en, parte)); xfree(en, parte);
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
        xfree(en, texto);
    }
    Value r = v_str(en, buf); xfree(en, buf); return r;
}

/* ---- stdlib básica: matemática ---- */
static Value builtin_abs(Enlace *en, Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) lancar_erro_na_chamada(en, "abs() espera 1 argumento numérico");
    if (args[0].tipo == V_DEC) { args[0].dec.neg = 0; return args[0]; }
    if (args[0].ival == LLONG_MIN) lancar_erro_na_chamada(en, "abs(): o resultado passa do limite de inteiro64");
    return v_int(args[0].ival < 0 ? -args[0].ival : args[0].ival);
}
/* x sem casas, como inteiro, ou com até 'casas' casas, como decimal */
static Value arredondar(Enlace *en, Value *args, int nargs, const char *nome, Arredondamento modo) {
    if (nargs < 1 || nargs > 2 || !eh_numerico(args[0]) || (nargs == 2 && args[1].tipo != V_INT))
        lancar_erro_na_chamada(en, "%s() espera um número e, se quiser, a quantidade de casas", nome);
    if (nargs == 2) {
        if (args[1].ival < 0 || args[1].ival > DEC_DIGITOS) lancar_erro_na_chamada(en, "%s(): as casas vão de 0 a %d", nome, DEC_DIGITOS);
        return v_dec(dec_arredondar(em_decimal(args[0]), (int)args[1].ival, modo));
    }
    long long r;
    if (args[0].tipo == V_INT) return args[0];
    if (!dec_para_int(dec_arredondar(args[0].dec, 0, modo), &r)) lancar_erro_na_chamada(en, "%s(): o resultado passa do limite de inteiro64", nome);
    return v_int(r);
}
static Value builtin_piso(Enlace *en, Value *args, int nargs) { return arredondar(en, args, nargs, "piso", ARR_PISO); }
static Value builtin_teto(Enlace *en, Value *args, int nargs) { return arredondar(en, args, nargs, "teto", ARR_TETO); }
static Value builtin_truncar(Enlace *en, Value *args, int nargs) { return arredondar(en, args, nargs, "truncar", ARR_TRUNCAR); }
static Value builtin_arredondar(Enlace *en, Value *args, int nargs) { return arredondar(en, args, nargs, "arredondar", ARR_METADE); }
static Value builtin_arredondar_par(Enlace *en, Value *args, int nargs) { return arredondar(en, args, nargs, "arredondar_par", ARR_PAR); }
static Value builtin_decimal(Enlace *en, Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) lancar_erro_na_chamada(en, "decimal() espera 1 argumento numérico");
    return v_dec(em_decimal(args[0]));
}
static Value builtin_raiz(Enlace *en, Value *args, int nargs) {
    if (nargs != 1 || !eh_numerico(args[0])) lancar_erro_na_chamada(en, "raiz() espera 1 argumento numérico");
    Decimal x = em_decimal(args[0]);
    if (x.neg) lancar_erro_na_chamada(en, "raiz(): um número negativo não tem raiz quadrada");
    return v_dec(dec_raiz(x));
}
static Value builtin_potencia(Enlace *en, Value *args, int nargs) {
    if (nargs != 2 || !eh_numerico(args[0]) || !eh_numerico(args[1])) lancar_erro_na_chamada(en, "potencia() espera 2 argumentos numéricos");
    Decimal base = em_decimal(args[0]), expoente = em_decimal(args[1]), r;
    if (dec_zero(base) && expoente.neg) lancar_erro_na_chamada(en, "potencia(): divisão por zero");
    if (base.neg && expoente.escala) lancar_erro_na_chamada(en, "potencia(): base negativa com expoente que não é inteiro");
    if (!(expoente.escala ? dec_de_double(pow(dec_para_double(base), dec_para_double(expoente)), &r) : dec_potencia(base, expoente, &r)))
        lancar_erro_na_chamada(en, "potencia(): o resultado passa do limite de decimal, que é de %d dígitos", DEC_DIGITOS);
    return v_dec(r);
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
/* Junta trechos já em ordem, cada vez maiores. O qsort de cada sistema deixa os iguais em uma ordem, e não dá para interromper. */
static void ordenar_itens(Enlace *en, Value **itens, int n) {
    Value **de = itens, **para = xmalloc(en, (size_t)n * sizeof *para), **outro = para;
    for (size_t t = 1, total = (size_t)n; t < total; t *= 2) {
        for (size_t i = 0; i < total; i += 2 * t) {
            size_t meio = i + t < total ? i + t : total, fim = i + 2 * t < total ? i + 2 * t : total, a = i, b = meio;
            for (size_t k = i; k < fim; k++) {
                passo(en, NULL);
                para[k] = a < meio && (b == fim || comparar_valores(*de[a], *de[b]) <= 0) ? de[a++] : de[b++];
            }
        }
        Value **troca = de; de = para; para = troca;
    }
    if (de != itens) memcpy(itens, de, (size_t)n * sizeof *itens);
    xfree(en, outro);
}
static Value builtin_ordenar(Enlace *en, Value *args, int nargs) {
    if (nargs != 1 || args[0].tipo != V_LIST) lancar_erro_na_chamada(en, "ordenar() espera 1 argumento lista");
    if (args[0].list->fixo) lancar_erro_na_chamada(en, "%s", VALOR_FIXO);
    int n = args[0].list ? args[0].list->len : 0, textos = 0, numeros = 0, datas = 0;
    for (int i = 0; i < n; i++) {
        textos += args[0].list->itens[i]->tipo == V_STR;
        numeros += eh_numerico(*args[0].list->itens[i]);
        datas += args[0].list->itens[i]->tipo == V_DATA;
    }
    if (textos != n && numeros != n && datas != n) lancar_erro_na_chamada(en, "ordenar(): a lista precisa ter só números, só textos ou só datas");
    args[0].list->mudancas++;   /* mesmo se já estava em ordem: o laço não pode dar erro só com alguns dados */
    if (n > 1) ordenar_itens(en, args[0].list->itens, n);
    return v_nulo();
}
static Value builtin_inverter(Enlace *en, Value *args, int nargs) {
    if (nargs != 1 || args[0].tipo != V_LIST) lancar_erro_na_chamada(en, "inverter() espera 1 argumento lista");
    if (args[0].list->fixo) lancar_erro_na_chamada(en, "%s", VALOR_FIXO);
    if (args[0].list) {
        args[0].list->mudancas++;
        Value **it = args[0].list->itens; int n = args[0].list->len;
        for (int i = 0; i < n / 2; i++) { Value *tmp = it[i]; it[i] = it[n - 1 - i]; it[n - 1 - i] = tmp; }
    }
    return v_nulo();
}

Value builtin_copiar(Enlace *en, Value *args, int nargs) {
    int dividido = 0;   /* a função copiada continua com as mesmas variáveis, e a tarefa é a mesma execução */
    if (nargs != 1) lancar_erro_na_chamada(en, "copiar() espera 1 argumento");
    return copiar_valor(en, args[0], &dividido);
}

/* ---- stdlib básica: arquivo, tempo, aleatório, matemática extra ---- */
static Value builtin_ler_arquivo_texto(Enlace *en, Value *args, int nargs) {
    if (nargs != 1 || args[0].tipo != V_STR) lancar_erro_na_chamada(en, "ler_arquivo_texto() espera 1 argumento texto");
    int negado;
    FILE *f = abrir_autorizado(en, args[0].str, LER, &negado);
    if (negado) lancar_erro_na_chamada(en, "sem permissão para ler '%s'", args[0].str);
    if (!f) lancar_erro_na_chamada(en, "não foi possível abrir '%s' pra leitura", args[0].str);
    size_t n = 0;
    char *buf = ler_tudo(en, f, &n);
    fechar_arquivo(en);
    if (!buf) lancar_erro_na_chamada(en, "falha ao ler '%s'", args[0].str);
    if (memchr(buf, 0, n)) { xfree(en, buf); lancar_erro_na_chamada(en, "'%s' não é um arquivo de texto", args[0].str); }
    Value r = v_str(en, buf);
    xfree(en, buf);
    return r;
}
static Value builtin_escrever_arquivo_texto(Enlace *en, Value *args, int nargs) {
    if (nargs != 2 || args[0].tipo != V_STR || args[1].tipo != V_STR) lancar_erro_na_chamada(en, "escrever_arquivo_texto() espera (caminho, conteudo)");
    int negado;
    FILE *f = abrir_autorizado(en, args[0].str, GRAVAR, &negado);
    if (negado) lancar_erro_na_chamada(en, "sem permissão para gravar '%s'", args[0].str);
    if (!f) lancar_erro_na_chamada(en, "não foi possível abrir '%s' pra escrita", args[0].str);
    size_t n = strlen(args[1].str);
    int gravou = fwrite(args[1].str, 1, n, f) == n;
    if (fechar_arquivo(en) != 0 || !gravou) lancar_erro_na_chamada(en, "falha ao gravar '%s'", args[0].str);
    return v_nulo();
}

/* ---- o que quem executa entrega ao programa ---- */
static Value builtin_argumentos(Enlace *en, Value *args, int nargs) {
    (void)args;
    if (nargs != 0) lancar_erro_na_chamada(en, "argumentos() não espera argumentos");
    Value r = {0}; r.tipo = V_LIST; r.list = rclist_new(en);
    for (int i = 0; i < en->uso.n_argumentos; i++) rclist_push(en, r.list, v_str(en, en->uso.argumentos[i]));
    return r;
}
#ifdef _WIN32
/* Em UTF-16, o console entrega qualquer letra. Lido como arquivo, em UTF-8, só funciona nos Windows mais novos: os outros trocam por zero toda
   letra fora do ASCII. Devolve a linha em UTF-8, com a quebra, ou NULL se a leitura falhou. */
static char *ler_do_console(Enlace *en, HANDLE console, size_t *n) {
    size_t cap = 0, len = 0;
    wchar_t *w = NULL;
    do {
        if (cap - len < 512) { cap = cap ? cap * 2 : 1024; w = xrealloc(en, w, cap * sizeof(wchar_t)); }
        DWORD lidos = 0;
        if (!ReadConsoleW(console, w + len, (DWORD)(cap - len), &lidos, NULL)) { xfree(en, w); return NULL; }
        if (!lidos) break;
        len += lidos;
    } while (w[len - 1] != L'\n');
    if (len && w[0] == 0x1A) len = 0;   /* Ctrl+Z no começo da linha: a entrada acabou */
    char *buf = xmalloc(en, len * 3 + 1);
    *n = len ? (size_t)WideCharToMultiByte(CP_UTF8, 0, w, (int)len, buf, (int)(len * 3), NULL, NULL) : 0;
    xfree(en, w);
    return buf;
}
#endif
/* até a quebra de linha, com ela, ou até o fim; NULL se a leitura falhou */
static char *ler_ate_a_quebra(Enlace *en, FILE *f, size_t *n) {
#ifdef _WIN32
    DWORD modo;
    HANDLE h = (HANDLE)_get_osfhandle(_fileno(f));
    if (GetConsoleMode(h, &modo)) return ler_do_console(en, h, n);
#endif
    size_t cap = 256, len = 0;
    char *buf = xmalloc(en, cap);
    for (int c = 0; c != '\n' && (c = getc(f)) != EOF; ) {
        if (len + 1 >= cap) buf = xrealloc(en, buf, cap *= 2);
        buf[len++] = (char)c;
        passo(en, NULL);
    }
    if (ferror(f)) { xfree(en, buf); return NULL; }
    *n = len;
    return buf;
}
/* Algo(linha), sem a quebra, ou Nada quando a entrada acaba. Enquanto espera, nenhuma tarefa anda. */
static Value builtin_ler_linha(Enlace *en, Value *args, int nargs) {
    (void)args;
    if (nargs != 0) lancar_erro_na_chamada(en, "ler_linha() não espera argumentos");
    size_t n = 0;
    char *buf = NULL;
    if (en->uso.entrada && !en->entrada_acabou) {
        buf = ler_ate_a_quebra(en, en->uso.entrada, &n);
        conferir_tempo(en, NULL);   /* a espera também conta */
        if (!buf) lancar_erro_na_chamada(en, "ler_linha(): falha ao ler a entrada");
    }
    if (n == 0) {
        xfree(en, buf);
        en->entrada_acabou = 1;
        Value r = {0}; r.tipo = V_TAGGED; r.str = "Nada";
        return r;
    }
    if (buf[n - 1] == '\n') n--;
    if (n && buf[n - 1] == '\r') n--;
    buf[n] = 0;
    /* marca invisível (BOM) que alguns programas põem no começo do que escrevem */
    const char *linha = buf + (!en->entrada_comecou && strncmp(buf, "\xEF\xBB\xBF", 3) == 0 ? 3 : 0);
    en->entrada_comecou = 1;
    int certo = strlen(buf) == n;
    for (const unsigned char *s = (const unsigned char *)linha; certo && *s; ) { int t = tamanho_utf8(s); certo = t > 0; s += t; }
    Value v = certo ? v_str(en, linha) : v_nulo();
    xfree(en, buf);
    if (!certo) lancar_erro_na_chamada(en, "ler_linha(): a linha não é um texto em UTF-8");
    return resultado(en, "Algo", v);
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
/* de 0 a faixa - 1, sem favorecer nenhum valor; faixa 0 = todos os 2^64 */
static uint64_t sortear_ate(Enlace *en, uint64_t faixa) {
    uint64_t x = sortear(en);
    if (!faixa) return x;
    uint64_t sobra = (0 - faixa) % faixa;   /* descarta o começo que favoreceria alguns valores */
    while (x < sobra) x = sortear(en);
    return x % faixa;
}
static Value builtin_aleatorio(Enlace *en, Value *args, int nargs) {
    (void)args;
    if (nargs != 0) lancar_erro_na_chamada(en, "aleatorio() não espera argumentos");
    Decimal r;
    dec_multiplicar(dec_de_int((long long)sortear_ate(en, 1000000000000000000ULL)), (Decimal){ .baixo = 1, .escala = 18 }, &r);
    return v_dec(r);
}
static Value builtin_aleatorio_inteiro(Enlace *en, Value *args, int nargs) {
    if (nargs != 2 || args[0].tipo != V_INT || args[1].tipo != V_INT) lancar_erro_na_chamada(en, "aleatorio_inteiro() espera (min, max)");
    long long minv = args[0].ival, maxv = args[1].ival;
    if (maxv < minv) lancar_erro_na_chamada(en, "aleatorio_inteiro(): max menor que min");
    return v_int((long long)((uint64_t)minv + sortear_ate(en, (uint64_t)maxv - (uint64_t)minv + 1)));
}
/* funções que só existem aproximadas: 15 dígitos significativos */
static Value aproximada(Enlace *en, Value *args, int nargs, const char *nome, double (*f)(double), int so_positivo) {
    if (nargs != 1 || !eh_numerico(args[0])) lancar_erro_na_chamada(en, "%s() espera 1 argumento numérico", nome);
    Decimal x = em_decimal(args[0]), r;
    if (so_positivo && (x.neg || dec_zero(x))) lancar_erro_na_chamada(en, "%s(): só existe para número maior que zero", nome);
    if (!dec_de_double(f(dec_para_double(x)), &r)) lancar_erro_na_chamada(en, "%s(): sem resultado para esse número", nome);
    return v_dec(r);
}
static Value builtin_seno(Enlace *en, Value *args, int nargs) { return aproximada(en, args, nargs, "seno", sin, 0); }
static Value builtin_cosseno(Enlace *en, Value *args, int nargs) { return aproximada(en, args, nargs, "cosseno", cos, 0); }
static Value builtin_log(Enlace *en, Value *args, int nargs) { return aproximada(en, args, nargs, "log", log, 1); }
static Value builtin_log10(Enlace *en, Value *args, int nargs) { return aproximada(en, args, nargs, "log10", log10, 1); }

/* ---- texto para número, e o contrário ---- */
static Value resultado(Enlace *en, const char *tag, Value v) {
    Value r = {0}; r.tipo = V_TAGGED; r.str = (char *)tag; r.list = rclist_new(en);
    rclist_push(en, r.list, v);
    return r;
}
/* Erro com o começo do texto recusado, sem cortar uma letra ao meio */
static Value recusar_texto(Enlace *en, const char *s, const char *motivo) {
    char buf[256];
    size_t n = strlen(s);
    int cortou = n > 40;
    if (cortou) for (n = 40; n && ((unsigned char)s[n] & 0xC0) == 0x80; ) n--;
    snprintf(buf, sizeof buf, "'%.*s%s' %s", (int)n, s, cortou ? "..." : "", motivo);
    return resultado(en, "Erro", v_str(en, buf));
}
static Value builtin_inteiro_de_texto(Enlace *en, Value *args, int nargs) {
    if (nargs != 1 || args[0].tipo != V_STR) lancar_erro_na_chamada(en, "inteiro_de_texto() espera 1 argumento texto");
    const char *s = args[0].str, *p = *s == '-' ? s + 1 : s;
    if (!*p || p[strspn(p, "0123456789")]) return recusar_texto(en, s, "não é um número inteiro");
    errno = 0;
    long long n = strtoll(s, NULL, 10);
    if (errno == ERANGE) return recusar_texto(en, s, "não cabe em inteiro64");
    return resultado(en, "Ok", v_int(n));
}
static Value builtin_decimal_de_texto(Enlace *en, Value *args, int nargs) {
    if (nargs != 1 || args[0].tipo != V_STR) lancar_erro_na_chamada(en, "decimal_de_texto() espera 1 argumento texto");
    Decimal d;
    int leu = dec_ler(args[0].str, &d);
    if (leu < 0) return recusar_texto(en, args[0].str, "tem mais de 38 dígitos");
    return leu ? resultado(en, "Ok", v_dec(d)) : recusar_texto(en, args[0].str, "não é um número");
}
/* formatar(x, casas, sinal decimal, separador de milhar) */
static Value builtin_formatar(Enlace *en, Value *args, int nargs) {
    if (nargs < 2 || nargs > 4 || !eh_numerico(args[0]) || args[1].tipo != V_INT || (nargs > 2 && args[2].tipo != V_STR) || (nargs > 3 && args[3].tipo != V_STR))
        lancar_erro_na_chamada(en, "formatar() espera (número, casas, sinal decimal, separador de milhar)");
    if (args[1].ival < 0 || args[1].ival > DEC_DIGITOS) lancar_erro_na_chamada(en, "formatar(): as casas vão de 0 a %d", DEC_DIGITOS);
    const char *virgula = nargs > 2 ? args[2].str : ",", *milhar = nargs > 3 ? args[3].str : nargs > 2 ? "" : ".";
    int casas = (int)args[1].ival;
    char num[DEC_TEXTO];
    dec_texto(dec_arredondar(em_decimal(args[0]), casas, ARR_METADE), num);
    char *buf = xmalloc(en, 1), letra[2] = {0}; buf[0] = 0;
    size_t len = 0, cap = 1;
    int inteiros = (int)strcspn(num, "."), escritas = 0;
    for (int i = 0; i < inteiros; i++) {
        letra[0] = num[i];
        sb_append(en, &buf, &len, &cap, letra);
        if (num[i] != '-' && i < inteiros - 1 && (inteiros - 1 - i) % 3 == 0) sb_append(en, &buf, &len, &cap, milhar);
    }
    if (casas) sb_append(en, &buf, &len, &cap, virgula);
    for (const char *p = num[inteiros] ? num + inteiros + 1 : ""; escritas < casas; escritas++) {
        letra[0] = *p ? *p++ : '0';
        sb_append(en, &buf, &len, &cap, letra);
    }
    Value r = v_str(en, buf);
    xfree(en, buf);
    return r;
}

/* ---- datas ---- */
static Value builtin_data(Enlace *en, Value *args, int nargs) {
    if (nargs != 3 || args[0].tipo != V_INT || args[1].tipo != V_INT || args[2].tipo != V_INT) lancar_erro_na_chamada(en, "data() espera (ano, mes, dia)");
    long long n = data_montar(args[0].ival, args[1].ival, args[2].ival);
    if (!n) lancar_erro_na_chamada(en, "data(): não existe o dia %lld do mês %lld de %lld", args[2].ival, args[1].ival, args[0].ival);
    return v_data(n);
}
static Value builtin_hoje(Enlace *en, Value *args, int nargs) {
    (void)args;
    if (nargs != 0) lancar_erro_na_chamada(en, "hoje() não espera argumentos");
    long long n = data_hoje();
    if (!n) lancar_erro_na_chamada(en, "hoje(): o relógio do computador está fora dos anos 1 a 9999");
    return v_data(n);
}
static Value builtin_somar_dias(Enlace *en, Value *args, int nargs) {
    if (nargs != 2 || args[0].tipo != V_DATA || args[1].tipo != V_INT) lancar_erro_na_chamada(en, "somar_dias() espera (data, dias)");
    long long n = args[1].ival;
    if (n < -DATA_MAX || n > DATA_MAX || !data_valida(args[0].ival + n)) lancar_erro_na_chamada(en, "somar_dias(): o resultado sai dos anos 1 a 9999");
    return v_data(args[0].ival + n);
}
static Value builtin_somar_meses(Enlace *en, Value *args, int nargs) {
    if (nargs != 2 || args[0].tipo != V_DATA || args[1].tipo != V_INT) lancar_erro_na_chamada(en, "somar_meses() espera (data, meses)");
    long long n = data_somar_meses(args[0].ival, args[1].ival);
    if (!n) lancar_erro_na_chamada(en, "somar_meses(): o resultado sai dos anos 1 a 9999");
    return v_data(n);
}
static Value builtin_dias_entre(Enlace *en, Value *args, int nargs) {
    if (nargs != 2 || args[0].tipo != V_DATA || args[1].tipo != V_DATA) lancar_erro_na_chamada(en, "dias_entre() espera 2 datas");
    return v_int(args[1].ival - args[0].ival);
}
static Value builtin_data_de_texto(Enlace *en, Value *args, int nargs) {
    if (nargs != 1 || args[0].tipo != V_STR) lancar_erro_na_chamada(en, "data_de_texto() espera 1 argumento texto");
    long long n = data_ler(args[0].str);
    return n ? resultado(en, "Ok", v_data(n)) : recusar_texto(en, args[0].str, "não é uma data que existe, no formato aaaa-mm-dd");
}
/* 'aaaa', 'aa', 'mm' e 'dd' dão lugar às partes da data; o resto do modelo fica como está */
static Value builtin_formatar_data(Enlace *en, Value *args, int nargs) {
    if (nargs != 2 || args[0].tipo != V_DATA || args[1].tipo != V_STR) lancar_erro_na_chamada(en, "formatar_data() espera (data, modelo)");
    int ano, mes, dia;
    data_partes(args[0].ival, &ano, &mes, &dia);
    char *buf = xmalloc(en, 1), parte[16]; buf[0] = 0;
    size_t len = 0, cap = 1;
    for (const char *p = args[1].str; *p; ) {
        if (strncmp(p, "aaaa", 4) == 0) { snprintf(parte, sizeof parte, "%04d", ano); p += 4; }
        else if (strncmp(p, "aa", 2) == 0) { snprintf(parte, sizeof parte, "%02d", ano % 100); p += 2; }
        else if (strncmp(p, "mm", 2) == 0) { snprintf(parte, sizeof parte, "%02d", mes); p += 2; }
        else if (strncmp(p, "dd", 2) == 0) { snprintf(parte, sizeof parte, "%02d", dia); p += 2; }
        else { parte[0] = *p++; parte[1] = 0; }
        sb_append(en, &buf, &len, &cap, parte);
    }
    Value r = v_str(en, buf);
    xfree(en, buf);
    return r;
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
static Tipo *bc_opcional_texto(Enlace *en, Tipo **a, int n) { (void)a; (void)n; Tipo *r = tipo_new(en, TB_OPCIONAL); r->p1 = tipo_new(en, TB_TEXTO); return r; }
static Tipo *bc_data(Enlace *en, Tipo **a, int n) { (void)a; (void)n; return tipo_new(en, TB_DATA); }
static Tipo *bc_arredondar(Enlace *en, Tipo **a, int n) { (void)a; return tipo_new(en, n > 1 ? TB_DECIMAL : TB_INT); }
static Tipo *resultado_de(Enlace *en, TipoBase base) { Tipo *r = tipo_new(en, TB_RESULTADO); r->p1 = tipo_new(en, base); r->p2 = tipo_new(en, TB_TEXTO); return r; }
static Tipo *bc_resultado_int(Enlace *en, Tipo **a, int n) { (void)a; (void)n; return resultado_de(en, TB_INT); }
static Tipo *bc_resultado_decimal(Enlace *en, Tipo **a, int n) { (void)a; (void)n; return resultado_de(en, TB_DECIMAL); }
static Tipo *bc_resultado_data(Enlace *en, Tipo **a, int n) { (void)a; (void)n; return resultado_de(en, TB_DATA); }
static Tipo *bc_remover(Enlace *en, Tipo **a, int n) { return (n > 0 && a[0] && a[0]->base == TB_LISTA) ? a[0]->p1 : tipo_new(en, TB_DESCONHECIDO); }
static Tipo *bc_esperar(Enlace *en, Tipo **a, int n) { return n > 0 && a[0] && a[0]->base == TB_TAREFA && a[0]->p1 ? a[0]->p1 : tipo_new(en, TB_DESCONHECIDO); }
static Tipo *bc_mesmo_arg0(Enlace *en, Tipo **a, int n) { return (n > 0 && a[0]) ? a[0] : tipo_new(en, TB_DESCONHECIDO); }

/* os parâmetros: uma letra por argumento (ver checar_builtin), e depois de '|' os que podem faltar */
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
    {"piso", "n|i", bc_arredondar, builtin_piso},
    {"teto", "n|i", bc_arredondar, builtin_teto},
    {"truncar", "n|i", bc_arredondar, builtin_truncar},
    {"arredondar", "n|i", bc_arredondar, builtin_arredondar},
    {"arredondar_par", "n|i", bc_arredondar, builtin_arredondar_par},
    {"decimal", "n", bc_decimal, builtin_decimal},
    {"raiz", "n", bc_decimal, builtin_raiz},
    {"potencia", "nn", bc_decimal, builtin_potencia},
    {"minimo", "nn", bc_mesmo_arg0, builtin_minimo},
    {"maximo", "nn", bc_mesmo_arg0, builtin_maximo},
    {"ordenar", "l", bc_desconhecido, builtin_ordenar},
    {"inverter", "l", bc_desconhecido, builtin_inverter},
    {"copiar", "q", bc_mesmo_arg0, builtin_copiar},
    {"esperar", "T", bc_esperar, builtin_esperar},
    {"cancelar", "T", bc_desconhecido, builtin_cancelar},
    {"ler_arquivo_texto", "t", bc_texto, builtin_ler_arquivo_texto},
    {"escrever_arquivo_texto", "tt", bc_desconhecido, builtin_escrever_arquivo_texto},
    {"argumentos", "", bc_lista_texto, builtin_argumentos},
    {"ler_linha", "", bc_opcional_texto, builtin_ler_linha},
    {"agora_ms", "", bc_int, builtin_agora_ms},
    {"aleatorio", "", bc_decimal, builtin_aleatorio},
    {"aleatorio_inteiro", "ii", bc_int, builtin_aleatorio_inteiro},
    {"seno", "n", bc_decimal, builtin_seno},
    {"cosseno", "n", bc_decimal, builtin_cosseno},
    {"log", "n", bc_decimal, builtin_log},
    {"log10", "n", bc_decimal, builtin_log10},
    {"inteiro_de_texto", "t", bc_resultado_int, builtin_inteiro_de_texto},
    {"decimal_de_texto", "t", bc_resultado_decimal, builtin_decimal_de_texto},
    {"formatar", "ni|tt", bc_texto, builtin_formatar},
    {"data", "iii", bc_data, builtin_data},
    {"hoje", "", bc_data, builtin_hoje},
    {"somar_dias", "di", bc_data, builtin_somar_dias},
    {"somar_meses", "di", bc_data, builtin_somar_meses},
    {"dias_entre", "dd", bc_int, builtin_dias_entre},
    {"data_de_texto", "t", bc_resultado_data, builtin_data_de_texto},
    {"formatar_data", "dt", bc_texto, builtin_formatar_data},
    {NULL, NULL, NULL, NULL}
};
const BuiltinDef *achar_builtin(const char *nome) {
    if (strncmp(nome, "::", 2) == 0) nome += 2;   /* ver separar_embutidas */
    for (const BuiltinDef *b = BUILTINS; b->nome; b++) if (strcmp(b->nome, nome) == 0) return b;
    return NULL;
}

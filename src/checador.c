/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "enlace.h"

/* ============================================================
   CHECADOR DE TIPOS ESTÁTICO
   Roda inteiramente ANTES de qualquer instrução ser executada — pega
   variáveis/funções não definidas, contagem errada de argumentos,
   'combinar' não exaustivo, uso de '?' fora de Opcional/Resultado,
   e mistura de decimal+inteiro sem conversão explícita. Não faz
   verificação de ownership (isso fica pra próxima iteração).
   ============================================================ */

typedef struct EscopoTipo {
    struct EscopoTipo *pai;
    char **nomes; Tipo **tipos; int *simbolos;
    int len, cap_nomes, cap_tipos, cap_simbolos;
    int fim;   /* primeira linha depois dele */
} EscopoTipo;

static Tipo *checar_expr(Enlace *en, Node *n, EscopoTipo *esc);
static void checar_stmt_lista(Enlace *en, Node **stmts, int len, EscopoTipo *esc, Tipo *retorno_esperado);
static void checar_corpo(Enlace *en, Node *f, EscopoTipo *esc);

static EscopoTipo *esc_new(Enlace *en, EscopoTipo *pai, int fim) {
    EscopoTipo *e = xmalloc(en, sizeof(EscopoTipo));
    memset(e, 0, sizeof *e);
    e->pai = pai;
    e->fim = fim;
    return e;
}
static void esc_definir(Enlace *en, EscopoTipo *e, const char *nome, Tipo *t, int simbolo) {
    /* tipo NULL (ex.: item de uma lista criada com '[]') é "não sei", mas esc_buscar usa NULL
       pra "não existe" — sem isso, a variável era acusada de não definida */
    if (!t) t = tipo_new(en, TB_DESCONHECIDO);
    for (int i = 0; i < e->len; i++) if (strcmp(e->nomes[i], nome) == 0) { e->tipos[i] = t; e->simbolos[i] = simbolo; return; }
    CRESCER(e->nomes, e->len, e->cap_nomes);
    CRESCER(e->tipos, e->len, e->cap_tipos);
    CRESCER(e->simbolos, e->len, e->cap_simbolos);
    e->simbolos[e->len] = simbolo;
    e->nomes[e->len] = xstrdup(en, nome);
    e->tipos[e->len++] = t;
}
static Tipo *esc_buscar(EscopoTipo *e, const char *nome) {
    for (EscopoTipo *a = e; a; a = a->pai)
        for (int i = 0; i < a->len; i++)
            if (strcmp(a->nomes[i], nome) == 0) return a->tipos[i];
    return NULL;
}

static int esc_simbolo(EscopoTipo *e, const char *nome) {
    for (EscopoTipo *a = e; a; a = a->pai)
        for (int i = 0; i < a->len; i++)
            if (strcmp(a->nomes[i], nome) == 0) return a->simbolos[i];
    return 0;
}

static Node *achar_funcao_decl(Enlace *en, const char *nome) {
    for (int i = 0; i < en->n_funcoes_decls; i++) if (strcmp(en->funcoes_decls[i]->str, nome) == 0) return en->funcoes_decls[i];
    return NULL;
}

static void erro_tipo(Enlace *en, const char *codigo, Lugar onde, const char *fmt, ...) {
    char corpo[512];
    if (en->ha_erro_de_escrita) return;   /* metade seria consequência dele */
    va_list ap;
    va_start(ap, fmt); vsnprintf(corpo, sizeof corpo, fmt, ap); va_end(ap);
    diagnosticar(en, codigo, onde, corpo);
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
/* o que se sabe do tipo de um símbolo; o prefixo de um tipo privado de um módulo não é mostrado como tal */
static void simbolo_tipo(Enlace *en, int simbolo, Tipo *t) {
    if (!simbolo || !t || t->base == TB_DESCONHECIDO) return;
    Simbolo *s = &en->simbolos[simbolo - 1];
    if (s->tipo) return;
    s->tipo = xstrdup(en, tipo_nome_legivel(en, t));
    char *dst = s->tipo;
    for (const char *p = s->tipo; *p; p++) { if (p[0] == ':' && p[1] == ':') { *dst++ = '.'; p++; } else *dst++ = *p; }
    *dst = 0;
    Node *decl = t->base == TB_NOMEADO ? achar_tipo_decl(en, t->nome) : NULL;
    if (decl) s->simbolo_do_tipo = decl->simbolo;
}
/* define uma variável escrita pelo usuário; recusa a que só difere no acento de outra visível e a
   que tem o nome de um 'tipo', porque 'Nome(...)' ficaria ambíguo */
static void declarar_variavel(Enlace *en, EscopoTipo *esc, const char *nome, Tipo *t, Lugar onde, int simbolo) {
    const char *outro = esc_buscar(esc, nome) ? NULL : parecido_no_escopo(esc, nome);
    if (tipo_do_arquivo(en, nome)) erro_tipo(en, "E3017", onde, "'%s' é o nome de um tipo; escolha outro nome para a variável", nome);
    if (eh_tag_construtora(nome)) erro_tipo(en, "E3018", onde, "'%s' é um construtor da linguagem; escolha outro nome para a variável", nome);
    if (outro) erro_tipo(en, "E3001", onde, "já existe '%s'; '%s' só muda o acento", outro, nome);
    if (!simbolo) simbolo = criar_simbolo(en, "variavel", nome, onde, 0);
    simbolo_tipo(en, simbolo, t);
    if (simbolo) en->simbolos[simbolo - 1].ate = esc->fim;
    esc_definir(en, esc, nome, t, simbolo);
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

/* o tipo do valor lido de uma variável ou campo: o limite escrito na anotação vale para o que é guardado
   ali, e não acompanha o valor */
static Tipo *sem_limite(Enlace *en, Tipo *t) { return t && t->precisao ? tipo_new(en, t->base) : t; }

/* acrescenta a 'out' o tipo como se escreve no código; o que não se sabe, ou está fundo demais, vira "..." */
static void escrever_tipo(char *out, Tipo *t, int nivel) {
    char com_limite[24];
    const char *nome = "...";
    Tipo *p1 = NULL, *p2 = NULL;
    if (t && nivel < 5) switch (t->base) {
        case TB_INT: nome = t->precisao ? "inteiro32" : "inteiro"; break;
        case TB_DECIMAL:
            nome = "decimal";
            if (t->precisao) { snprintf(com_limite, sizeof com_limite, "decimal(%d, %d)", t->precisao % 100, t->escala % 100); nome = com_limite; }
            break;
        case TB_DATA: nome = "data"; break;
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
const char *tipo_nome_legivel(Enlace *en, Tipo *t) {
    if (!t || t->base == TB_DESCONHECIDO) return "desconhecido";
    char *out = en->textos_tipo[en->vez_texto_tipo = (en->vez_texto_tipo + 1) % 4];
    out[0] = 0;
    escrever_tipo(out, t, 0);
    return out;
}

static int eh_funcao(Tipo *t) { return t && t->base == TB_NOMEADO && strcmp(t->nome, "Funcao") == 0; }
static int tipo_conhecido(Tipo *t) { return t && t->base != TB_DESCONHECIDO; }

static void exigir_booleano(Enlace *en, Tipo *t, Lugar onde, const char *oque) {
    if (tipo_conhecido(t) && t->base != TB_BOOLEANO)
        erro_tipo(en, "E4001", onde, "%s precisa ser booleano, mas é %s", oque, tipo_nome_legivel(en, t));
}
static void exigir_inteiro(Enlace *en, Tipo *t, Lugar onde, const char *oque) {
    if (tipo_conhecido(t) && t->base != TB_INT)
        erro_tipo(en, "E4002", onde, "%s precisa ser inteiro, mas é %s", oque, tipo_nome_legivel(en, t));
}

/* os tipos dos parâmetros ou campos; em 'a, b: tipo', o tipo está escrito uma vez só */
static void checar_tipo_existe(Enlace *en, Tipo *t);
static void checar_tipo_do_nome(Enlace *en, Node *decl, int j) {
    Tipo **t = decl->tipos_lista + j;
    if (j > 0 && t[0]->onde.linha == t[-1]->onde.linha && t[0]->onde.coluna == t[-1]->onde.coluna) return;
    checar_tipo_existe(en, *t);
}
/* confere os nomes de tipo escritos numa anotação */
static void checar_tipo_existe(Enlace *en, Tipo *t) {
    if (!t) return;
    Node *decl = t->base == TB_NOMEADO && !eh_funcao(t) ? achar_tipo_decl(en, t->nome) : NULL;
    if (decl) usar_simbolo(en, decl->simbolo, t->onde);
    if (t->base == TB_NOMEADO && !eh_funcao(t) && !decl) {
        int generico = 0;
        for (int i = 0; i < en->n_nomes_genericos; i++) if (strcmp(en->nomes_genericos[i], t->nome) == 0) generico = 1;
        if (!generico) erro_tipo(en, "E3002", t->onde, "tipo não existe: '%s'%s", t->nome,
                                  voce_quis_dizer(en, parecido_decl(en->decls_tipos, en->n_decls_tipos, t->nome)));
    }
    Tipo *dentro[] = {t->p1, t->p2};
    for (int i = 0; i < 2; i++) {
        checar_tipo_existe(en, dentro[i]);
        if (dentro[i] && dentro[i]->precisao)
            erro_tipo(en, "E4028", dentro[i]->onde, "%s não pode ser usado entre '<' e '>'; use %s", tipo_nome_legivel(en, dentro[i]),
                      dentro[i]->base == TB_INT ? "inteiro" : "decimal");
    }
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
                erro_tipo(en, "E3003", n->list[i]->onde, "%s '%s' não tem '%s'%s", oque, nome, argnome,
                          voce_quis_dizer(en, parecido_em(decl->names + pula, n_fixos - pula, argnome)));
                nomeado_errado = 1;
                continue;
            }
            if (decl->simbolo_nomes) usar_simbolo(en, decl->simbolo_nomes + idx, n->names_onde[i]);
        } else if (pos < n_fixos) idx = pos++;
        else if (decl->variadico) idx = n_fixos;
        else { sobras++; continue; }
        if (idx < n_fixos) {
            if (preenchido[idx]) erro_tipo(en, "E5001", n->list[i]->onde, "'%s' de '%s' informado duas vezes", decl->names[idx], nome);
            preenchido[idx] = 1;
        }
        if (!tipos_compativeis(decl->tipos_lista[idx], args[i]))
            erro_tipo(en, "E5002", n->list[i]->onde, "'%s' de '%s' espera %s, recebeu %s",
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
            erro_tipo(en, "E5003", n->onde, "falta '%s' na chamada de '%s'", decl->names[falta], nome);
        else if (decl->variadico)
            erro_tipo(en, "E5004", n->onde, "%s '%s' espera pelo menos %d argumento(s), recebeu %d", oque, nome, minimo, n->list_len);
        else if (minimo == maximo)
            erro_tipo(en, "E5005", n->onde, "%s '%s' espera %d argumento(s), recebeu %d", oque, nome, maximo, n->list_len);
        else
            erro_tipo(en, "E5006", n->onde, "%s '%s' espera entre %d e %d argumentos, recebeu %d", oque, nome, minimo, maximo, n->list_len);
    }
    xfree(preenchido);
}

static Tipo *checar_builtin(Enlace *en, Node *n, Tipo **args, const BuiltinDef *b) {
    int nargs = n->list_len;
    for (int i = 0; i < nargs; i++)
        if (n->names && n->names[i]) erro_tipo(en, "E5007", n->list[i]->onde, "'%s' não aceita argumento nomeado", b->nome);
    if (b->params[0] == '*') return b->checar(en, args, nargs);
    const char *opcionais = strchr(b->params, '|');
    int esperados = (int)strcspn(b->params, "|"), maximo = opcionais ? esperados + (int)strlen(opcionais + 1) : esperados;
    if (nargs < esperados || nargs > maximo) {
        if (opcionais) erro_tipo(en, "E5016", n->onde, "função '%s' espera entre %d e %d argumentos, recebeu %d", b->nome, esperados, maximo, nargs);
        else erro_tipo(en, "E5008", n->onde, "função '%s' espera %d argumento(s), recebeu %d", b->nome, esperados, nargs);
        return b->checar(en, args, nargs);
    }
    for (int i = 0; i < nargs; i++) {
        if (!tipo_conhecido(args[i])) continue;
        TipoBase t = args[i]->base;
        const char *quer = NULL;
        switch (b->params[i < esperados ? i : i + 1]) {
            case 'i': if (t != TB_INT) quer = "inteiro"; break;
            case 'n': if (!tipo_eh_numerico(args[i])) quer = "número"; break;
            case 't': if (t != TB_TEXTO) quer = "texto"; break;
            case 'd': if (t != TB_DATA) quer = "data"; break;
            case 'l': if (t != TB_LISTA) quer = "lista"; break;
            case 'm': if (t != TB_LISTA && t != TB_TEXTO) quer = "lista ou texto"; break;
        }
        if (quer) erro_tipo(en, "E5009", n->list[i]->onde, "argumento %d de '%s' espera %s, recebeu %s", i + 1, b->nome, quer, tipo_nome_legivel(en, args[i]));
    }
    if (b->fn == builtin_adicionar && args[0] && args[0]->base == TB_LISTA && !tipos_compativeis(args[0]->p1, args[1]))
        erro_tipo(en, "E4003", n->onde, "a lista guarda %s, mas recebeu %s", tipo_nome_legivel(en, args[0]->p1), tipo_nome_legivel(en, args[1]));
    if ((b->fn == builtin_minimo || b->fn == builtin_maximo) && !tipos_compativeis(args[0], args[1]))
        erro_tipo(en, "E5010", n->onde, "'%s' precisa de dois números do mesmo tipo — use decimal(x)", b->nome);
    return b->checar(en, args, nargs);
}

static Tipo *checar_call(Enlace *en, Node *n, EscopoTipo *esc) {
    if (n->a->tipo == ND_FIELD) {
        Tipo *alvo = checar_expr(en, n->a->a, esc);
        Node *tdecl = alvo && alvo->base == TB_NOMEADO ? achar_tipo_decl(en, alvo->nome) : NULL;
        int eh_campo = 0;
        if (tdecl) for (int i = 0; i < tdecl->names_len; i++) if (strcmp(tdecl->names[i], n->a->str) == 0) {
            eh_campo = 1;
            if (tdecl->simbolo_nomes) usar_simbolo(en, tdecl->simbolo_nomes + i, n->a->onde);
        }
        Tipo **args = alloca((n->list_len + 1) * sizeof(Tipo *));
        for (int i = 0; i < n->list_len; i++) args[i] = checar_expr(en, n->list[i], esc);
        if (!eh_campo && tipo_conhecido(alvo) && !eh_funcao(alvo)) {
            Node *m = alvo->base == TB_NOMEADO ? achar_metodo(en, alvo->nome, n->a->str) : NULL;
            if (m) {
                usar_simbolo(en, m->simbolo, n->a->onde);
                checar_argumentos(en, n, args, m, 1, "método", n->a->str);
                return m->tipo1 ? m->tipo1 : tipo_new(en, TB_DESCONHECIDO);
            }
            const char *certo = tdecl ? parecido_em(tdecl->names, tdecl->names_len, n->a->str) : NULL;
            for (int i = 0; tdecl && !certo && i < en->n_metodos_decls; i++)
                if (strcmp(en->metodos_decls[i]->dono, alvo->nome) == 0) certo = parecido_decl(&en->metodos_decls[i], 1, n->a->str);
            erro_tipo(en, "E3004", n->onde, "tipo '%s' não tem campo nem método '%s'%s", tipo_nome_legivel(en, alvo), n->a->str, voce_quis_dizer(en, certo));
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
            if (n->list_len > maximo) erro_tipo(en, "E5011", n->onde, "'%s' aceita no máximo %d valor(es), recebeu %d", nome, maximo, n->list_len);
            Tipo *r = tipo_new(en, opcional ? TB_OPCIONAL : TB_RESULTADO);
            Tipo *conteudo = n->list_len ? args[0] : NULL;
            if (strcmp(nome, "Erro") == 0) r->p2 = conteudo; else r->p1 = conteudo;
            return r;
        }
        Node *decl = achar_tipo_decl(en, nome);
        if (decl) {
            usar_simbolo(en, decl->simbolo, n->a->onde);
            checar_argumentos(en, n, args, decl, 0, "tipo", nome);
            Tipo *r = tipo_new(en, TB_NOMEADO); r->nome = xstrdup(en, nome); return r;
        }
        usar_simbolo(en, esc_simbolo(esc, nome), n->a->onde);
        alvo = esc_buscar(esc, nome);   /* variável local esconde função de mesmo nome */
        if (!alvo) {
            if ((decl = achar_funcao_decl(en, nome))) {
                usar_simbolo(en, decl->simbolo, n->a->onde);
                checar_argumentos(en, n, args, decl, 0, "função", nome);
                return decl->tipo1 ? decl->tipo1 : tipo_new(en, TB_DESCONHECIDO);
            }
            const BuiltinDef *b = achar_builtin(nome);
            if (b) return checar_builtin(en, n, args, b);
            const char *certo = parecido_visivel(en, esc, nome);
            if (!certo) certo = parecido_decl(en->decls_tipos, en->n_decls_tipos, nome);
            erro_tipo(en, "E3005", n->onde, "função ou variável não definida: '%s'%s", nome, voce_quis_dizer(en, certo));
        }
    }
    if (tipo_conhecido(alvo) && !eh_funcao(alvo)) erro_tipo(en, "E5012", n->onde, "valor do tipo %s não pode ser chamado como função", tipo_nome_legivel(en, alvo));
    return tipo_new(en, TB_DESCONHECIDO);
}

static Tipo *checar_expr_com_limite(Enlace *en, Node *n, EscopoTipo *esc) {
    checar_aninhamento(en, n->onde);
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
            Node *f = t ? NULL : achar_funcao_decl(en, n->str);
            usar_simbolo(en, f ? f->simbolo : esc_simbolo(esc, n->str), n->onde);
            if (!t && !f && !achar_builtin(n->str))
                erro_tipo(en, "E3006", n->onde, "variável não definida: '%s'%s", n->str, voce_quis_dizer(en, parecido_visivel(en, esc, n->str)));
            return t ? t : tipo_new(en, TB_DESCONHECIDO);
        }
        case ND_BINARY: {
            Tipo *a = checar_expr(en, n->a, esc);
            Tipo *b = checar_expr(en, n->b, esc);
            const char *op = n->str;
            if (strcmp(op, "e") == 0 || strcmp(op, "ou") == 0) {
                exigir_booleano(en, a, n->onde, "cada lado de 'e'/'ou'");
                exigir_booleano(en, b, n->onde, "cada lado de 'e'/'ou'");
                return tipo_new(en, TB_BOOLEANO);
            }
            if (strcmp(op, "==") == 0 || strcmp(op, "!=") == 0) {
                if (!(tipo_eh_numerico(a) && tipo_eh_numerico(b)) && !tipos_compativeis(a, b))
                    erro_tipo(en, "E4004", n->onde, "'%s' entre %s e %s: os tipos são diferentes", op, tipo_nome_legivel(en, a), tipo_nome_legivel(en, b));
                return tipo_new(en, TB_BOOLEANO);
            }
            if (op[0] == '<' || op[0] == '>') {
                int serve = !tipo_conhecido(a) || !tipo_conhecido(b)
                          || (tipo_eh_numerico(a) && tipo_eh_numerico(b)) || (a->base == b->base && (a->base == TB_TEXTO || a->base == TB_DATA));
                if (!serve) erro_tipo(en, "E4005", n->onde, "'%s' só compara números, textos ou datas entre si, não %s e %s", op, tipo_nome_legivel(en, a), tipo_nome_legivel(en, b));
                return tipo_new(en, TB_BOOLEANO);
            }
            /* + - * / % : aritmética só entre mesmo tipo numérico, ou '+' entre texto */
            if (a && b && a->base == TB_TEXTO && b->base == TB_TEXTO && strcmp(n->str, "+") == 0)
                return tipo_new(en, TB_TEXTO);
            if (tipo_eh_numerico(a) && tipo_eh_numerico(b)) {
                if (a->base != b->base)
                    erro_tipo(en, "E4006", n->onde, "'%s' entre %s e %s sem conversão explícita — use decimal(x) ou trate um dos dois",
                        n->str, tipo_nome_legivel(en, a), tipo_nome_legivel(en, b));
                return a->base == TB_DECIMAL || b->base == TB_DECIMAL ? tipo_new(en, TB_DECIMAL) : tipo_new(en, TB_INT);
            }
            if (a && b && a->base != TB_DESCONHECIDO && b->base != TB_DESCONHECIDO)
                erro_tipo(en, "E4007", n->onde, "operador '%s' não se aplica entre %s e %s", n->str, tipo_nome_legivel(en, a), tipo_nome_legivel(en, b));
            return tipo_new(en, TB_DESCONHECIDO);
        }
        case ND_UNARY: {
            Tipo *a = checar_expr(en, n->a, esc);
            if (strcmp(n->str, "nao") == 0) { exigir_booleano(en, a, n->onde, "o valor negado"); return tipo_new(en, TB_BOOLEANO); }
            if (tipo_conhecido(a) && !tipo_eh_numerico(a)) erro_tipo(en, "E4008", n->onde, "'-' não se aplica a %s", tipo_nome_legivel(en, a));
            return a;
        }
        case ND_LIST_LIT: {
            Tipo *elem = NULL;
            for (int i = 0; i < n->list_len; i++) {
                Tipo *t = checar_expr(en, n->list[i], esc);
                if (!elem) elem = t;
                else if (!tipos_compativeis(elem, t))
                    erro_tipo(en, "E4009", n->list[i]->onde, "lista de %s com um item %s", tipo_nome_legivel(en, elem), tipo_nome_legivel(en, t));
            }
            Tipo *r = tipo_new(en, TB_LISTA); r->p1 = elem; return r;
        }
        case ND_FUNC_LIT: {
            /* corrente com 'esc' (não esc_new(NULL)) porque a closure pode referenciar
               variáveis do escopo que a envolve — checagem real do corpo, mas o tipo estático
               da função-valor em si fica DESCONHECIDO (sem representação de "tipo função"
               ainda, ver LINGUAGEM.md — evita falso positivo em vez de modelar tipo função) */
            EscopoTipo *local = esc_new(en, esc, n->fim);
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
                        if (strcmp(tdecl->names[i], n->str) == 0) {
                            if (tdecl->simbolo_nomes) usar_simbolo(en, tdecl->simbolo_nomes + i, n->onde);
                            return tdecl->tipos_lista[i];
                        }
                    erro_tipo(en, "E3007", n->onde, "tipo '%s' não tem campo '%s'%s", alvo->nome, n->str,
                              voce_quis_dizer(en, parecido_em(tdecl->names, tdecl->names_len, n->str)));
                }
            } else if (alvo && alvo->base == TB_DATA &&
                       (strcmp(n->str, "ano") == 0 || strcmp(n->str, "mes") == 0 || strcmp(n->str, "dia") == 0 || strcmp(n->str, "dia_semana") == 0)) {
                n->bval = 1;   /* parte de uma data, que não pode receber valor */
                return tipo_new(en, TB_INT);
            } else if (tipo_conhecido(alvo)) erro_tipo(en, "E3008", n->onde, "%s não tem campo '%s'", tipo_nome_legivel(en, alvo), n->str);
            return tipo_new(en, TB_DESCONHECIDO);
        }
        case ND_INDEX: {
            Tipo *alvo = checar_expr(en, n->a, esc);
            exigir_inteiro(en, checar_expr(en, n->b, esc), n->onde, "o índice");
            if (tipo_conhecido(alvo) && alvo->base != TB_LISTA) erro_tipo(en, "E4010", n->onde, "%s não aceita índice, só lista", tipo_nome_legivel(en, alvo));
            if (alvo && alvo->base == TB_LISTA) return alvo->p1 ? alvo->p1 : tipo_new(en, TB_DESCONHECIDO);
            return tipo_new(en, TB_DESCONHECIDO);
        }
        case ND_SLICE: {
            Tipo *alvo = checar_expr(en, n->a, esc);
            if (n->b) exigir_inteiro(en, checar_expr(en, n->b, esc), n->onde, "o início da fatia");
            if (n->list_len) exigir_inteiro(en, checar_expr(en, n->list[0], esc), n->onde, "o fim da fatia");
            if (tipo_conhecido(alvo) && alvo->base != TB_LISTA) erro_tipo(en, "E4011", n->onde, "%s não aceita fatia, só lista", tipo_nome_legivel(en, alvo));
            return (alvo && alvo->base == TB_LISTA) ? alvo : tipo_new(en, TB_DESCONHECIDO);
        }
        case ND_PROPAGATE: {
            Tipo *alvo = checar_expr(en, n->a, esc);
            if (alvo && alvo->base != TB_DESCONHECIDO && alvo->base != TB_OPCIONAL && alvo->base != TB_RESULTADO) {
                erro_tipo(en, "E4012", n->onde, "operador '?' requer Opcional/Resultado, mas expressão é do tipo %s", tipo_nome_legivel(en, alvo));
                return tipo_new(en, TB_DESCONHECIDO);
            }
            if (en->em_tarefa) erro_tipo(en, "E4013", n->onde, "'?' não pode ser usado direto em 'tarefa': não há função de onde retornar");
            else if (tipo_conhecido(en->retorno_atual) && en->retorno_atual->base != TB_OPCIONAL && en->retorno_atual->base != TB_RESULTADO)
                erro_tipo(en, "E4014", n->onde, "'?' exige que a função devolva Opcional ou Resultado, mas ela declara -> %s", tipo_nome_legivel(en, en->retorno_atual));
            else if (tipo_conhecido(en->retorno_atual) && tipo_conhecido(alvo) &&
                     (en->retorno_atual->base != alvo->base || !tipos_compativeis(en->retorno_atual->p2, alvo->p2)))
                erro_tipo(en, "E4015", n->onde, "'?' sobre %s numa função que devolve %s", tipo_nome_legivel(en, alvo), tipo_nome_legivel(en, en->retorno_atual));
            return alvo && alvo->p1 ? alvo->p1 : tipo_new(en, TB_DESCONHECIDO);
        }
        default: return tipo_new(en, TB_DESCONHECIDO);
    }
}

static Tipo *checar_expr(Enlace *en, Node *n, EscopoTipo *esc) { return sem_limite(en, checar_expr_com_limite(en, n, esc)); }

/* 1 se o padrão casa com qualquer valor */
static int padrao_aceita_tudo(Node *pat) { return pat->tipo == ND_PAT_WILDCARD || pat->tipo == ND_PAT_BIND; }

/* confere os construtores de um padrão e define as variáveis que ele cria */
static void checar_padrao(Enlace *en, Node *pat, Tipo *alvo, EscopoTipo *esc) {
    if (pat->tipo == ND_PAT_BIND) { declarar_variavel(en, esc, pat->str, alvo, pat->onde, 0); return; }
    if (pat->tipo == ND_PAT_LITERAL) {
        Tipo *t = checar_expr(en, pat->a, esc);
        if (!tipos_compativeis(alvo, t)) erro_tipo(en, "E4016", pat->onde, "caso %s nunca casa com %s", tipo_nome_legivel(en, t), tipo_nome_legivel(en, alvo));
        return;
    }
    if (pat->tipo != ND_PAT_CTOR) return;
    int opcional = strcmp(pat->str, "Algo") == 0 || strcmp(pat->str, "Nada") == 0;
    if (!eh_tag_construtora(pat->str)) erro_tipo(en, "E3009", pat->onde, "'%s' não pode ser usado como padrão; os construtores são Algo, Nada, Ok e Erro", pat->str);
    else if (tipo_conhecido(alvo) && alvo->base != (opcional ? TB_OPCIONAL : TB_RESULTADO))
        erro_tipo(en, "E4017", pat->onde, "caso '%s' nunca casa com %s", pat->str, tipo_nome_legivel(en, alvo));
    else if (!pat->bval && pat->list_len != (strcmp(pat->str, "Nada") != 0))
        erro_tipo(en, "E5013", pat->onde, "caso '%s' recebeu %d nome(s) entre parênteses", pat->str, pat->list_len);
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
        erro_tipo(en, "E4018", match->onde, "'combinar' não exaustivo: faltam os casos '%s' e/ou '%s' (ou um curinga '_')", nome_a, nome_b);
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
    checar_aninhamento(en, n->onde);
    switch (n->tipo) {
        case ND_VAR_DECL: {
            Tipo *vt = checar_expr(en, n->a, esc);
            checar_tipo_existe(en, n->tipo1);
            if (n->tipo1 && !tipos_compativeis(n->tipo1, vt))
                erro_tipo(en, "E4019", n->onde, "'%s' declarada como %s, mas recebeu %s", n->str, tipo_nome_legivel(en, n->tipo1), tipo_nome_legivel(en, vt));
            declarar_variavel(en, esc, n->str, n->tipo1 ? n->tipo1 : vt, n->onde, 0);
            return;
        }
        case ND_ASSIGN: {
            Tipo *alvo = checar_expr(en, n->a, esc), *valor = checar_expr(en, n->b, esc);
            if (n->a->tipo == ND_IDENT) n->tipo1 = esc_buscar(esc, n->a->str);   /* o avaliador aplica o limite */
            if (n->a->tipo != ND_IDENT && n->a->tipo != ND_FIELD && n->a->tipo != ND_INDEX)
                erro_tipo(en, "E4020", n->onde, "só é possível atribuir a uma variável, um campo ou um item de lista");
            else if (n->a->tipo == ND_FIELD && n->a->bval)
                erro_tipo(en, "E4029", n->onde, "uma data não pode ser alterada; crie outra com data(ano, mes, dia)");
            else if (n->a->tipo == ND_IDENT && !esc_buscar(esc, n->a->str) && (achar_funcao_decl(en, n->a->str) || achar_builtin(n->a->str)))
                erro_tipo(en, "E3010", n->onde, "'%s' é uma função e não pode ser trocada", n->a->str);
            else if (!tipos_compativeis(alvo, valor))
                erro_tipo(en, "E4021", n->onde, "%s%s%s é %s, mas recebeu %s", n->a->str ? "'" : "", n->a->str ? n->a->str : "o item", n->a->str ? "'" : "",
                          tipo_nome_legivel(en, alvo), tipo_nome_legivel(en, valor));
            return;
        }
        case ND_IF: {
            exigir_booleano(en, checar_expr(en, n->a, esc), n->onde, "a condição de 'se'");
            checar_stmt_lista(en, n->list, n->list_len, esc_new(en, esc, n->fim), retorno_esperado);
            if (n->b) {
                if (n->b->tipo == ND_IF) checar_stmt(en, n->b, esc, retorno_esperado);
                else checar_stmt_lista(en, n->b->list, n->b->list_len, esc_new(en, esc, n->b->fim), retorno_esperado);
            }
            return;
        }
        case ND_MATCH: {
            Tipo *alvo = checar_expr(en, n->a, esc);
            checar_exaustividade(en, n, alvo);
            for (int i = 0; i < n->list_len; i++) {
                Node *clausula = n->list[i];
                EscopoTipo *local = esc_new(en, esc, clausula->fim);
                checar_padrao(en, clausula->a, alvo, local);
                if (clausula->b) exigir_booleano(en, checar_expr(en, clausula->b, local), clausula->onde, "a condição do 'caso'");
                checar_stmt_lista(en, clausula->list, clausula->list_len, local, retorno_esperado);
            }
            return;
        }
        case ND_RETURN: {
            Tipo *rt = n->a ? checar_expr(en, n->a, esc) : tipo_new(en, TB_DESCONHECIDO);
            n->tipo1 = retorno_esperado;   /* o avaliador aplica o limite */
            if (retorno_esperado && n->a && !tipos_compativeis(retorno_esperado, rt))
                erro_tipo(en, "E4022", n->onde, "'retornar' devolve %s, mas a função declara -> %s", tipo_nome_legivel(en, rt), tipo_nome_legivel(en, retorno_esperado));
            if (retorno_esperado && !n->a)
                erro_tipo(en, "E4023", n->onde, "'retornar' sem valor, mas a função declara -> %s", tipo_nome_legivel(en, retorno_esperado));
            return;
        }
        case ND_WHILE:
            exigir_booleano(en, checar_expr(en, n->a, esc), n->onde, "a condição de 'enquanto'");
            checar_stmt_lista(en, n->list, n->list_len, esc_new(en, esc, n->fim), retorno_esperado);
            return;
        case ND_FOREACH: {
            Tipo *it = checar_expr(en, n->a, esc);
            if (tipo_conhecido(it) && it->base != TB_LISTA) erro_tipo(en, "E4027", n->onde, "'para cada' percorre uma lista, mas recebeu %s", tipo_nome_legivel(en, it));
            EscopoTipo *local = esc_new(en, esc, n->fim);
            declarar_variavel(en, local, n->str, it && it->base == TB_LISTA ? it->p1 : tipo_new(en, TB_DESCONHECIDO), n->onde_nome, 0);
            checar_stmt_lista(en, n->list, n->list_len, local, retorno_esperado);
            return;
        }
        case ND_TRY: {
            checar_stmt_lista(en, n->list, n->list_len, esc_new(en, esc, n->fim), retorno_esperado);
            EscopoTipo *esc_captura = esc_new(en, esc, n->b->fim);
            declarar_variavel(en, esc_captura, n->str, tipo_new(en, TB_TEXTO), n->onde_nome, 0); /* valor lançado é sempre texto (mensagem) */
            en->em_capturar++;
            checar_stmt_lista(en, n->b->list, n->b->list_len, esc_captura, retorno_esperado);
            en->em_capturar--;
            return;
        }
        case ND_TASK: en->em_tarefa = 1; checar_expr(en, n->a, esc); en->em_tarefa = 0; return;
        case ND_CEDER: return;
        case ND_RELANCAR:
            if (!en->em_capturar) erro_tipo(en, "E4024", n->onde, "'relancar' só pode ser usado dentro de um bloco 'capturar'");
            return;
        case ND_EXPR_STMT: checar_expr(en, n->a, esc); return;
        default: return;
    }
}
static void checar_stmt_lista(Enlace *en, Node **stmts, int len, EscopoTipo *esc, Tipo *retorno_esperado) {
    for (int i = 0; i < len; i++) checar_stmt(en, stmts[i], esc, retorno_esperado);
}

/* os parâmetros de uma função ou os campos de um tipo ficam em sequência */
static int criar_simbolos_nomes(Enlace *en, Node *decl, const char *classe) {
    if (en->modo != ANALISAR || decl->simbolo_nomes || !decl->names_len) return decl->simbolo_nomes;
    for (int j = 0; j < decl->names_len; j++) {
        int s = criar_simbolo(en, classe, decl->names[j], decl->names_onde[j], decl->simbolo);
        if (j == 0) decl->simbolo_nomes = s;
        en->simbolos[s - 1].opcional = decl->defaults && decl->defaults[j];
        en->simbolos[s - 1].variadico = decl->variadico && j == decl->names_len - 1;
    }
    return decl->simbolo_nomes;
}
static void criar_simbolos_decl(Enlace *en, Node **decls, int n, const char *classe) {
    for (int i = 0; en->modo == ANALISAR && i < n; i++) {
        Node *d = decls[i], *dono = d->dono ? achar_tipo_decl(en, d->dono) : NULL;
        en->arquivo_atual = d->arquivo;
        d->simbolo = criar_simbolo(en, classe, d->str, d->onde, dono ? dono->simbolo : 0);
        en->simbolos[d->simbolo - 1].privado = d->bval;
        if (dono) usar_simbolo(en, dono->simbolo, d->onde_nome);
        criar_simbolos_nomes(en, d, d->tipo == ND_TIPO_DECL ? "campo" : "parametro");
    }
}

/* define os parâmetros de 'decl' no escopo de checagem 'esc' — o último parâmetro de uma
   função variádica entra como Lista<tipo_declarado>, não o tipo do elemento, porque é
   assim que ele existe dentro do corpo (ver chamar_funcao). */
static void esc_definir_parametros(Enlace *en, EscopoTipo *esc, Node *decl) {
    int simbolos = criar_simbolos_nomes(en, decl, "parametro");
    for (int j = 0; j < decl->names_len; j++) {
        checar_tipo_do_nome(en, decl, j);
        for (int k = 0; k < j; k++)
            if (strcmp(decl->names[k], decl->names[j]) == 0) erro_tipo(en, "E3011", decl->onde, "parâmetro repetido: '%s'", decl->names[j]);
        if (decl->defaults && decl->defaults[j]) {
            Tipo *t = checar_expr(en, decl->defaults[j], esc);
            if (!tipos_compativeis(decl->tipos_lista[j], t))
                erro_tipo(en, "E4025", decl->onde, "valor padrão de '%s' deveria ser %s, mas é %s", decl->names[j], tipo_nome_legivel(en, decl->tipos_lista[j]), tipo_nome_legivel(en, t));
        }
        Tipo *t = decl->tipos_lista[j];
        if (decl->variadico && j == decl->names_len - 1) { t = tipo_new(en, TB_LISTA); t->p1 = decl->tipos_lista[j]; }
        declarar_variavel(en, esc, decl->names[j], t, decl->names_onde[j], simbolos ? simbolos + j : 0);
    }
}

/* parâmetros e corpo de uma função, método ou função anônima */
static void checar_corpo(Enlace *en, Node *f, EscopoTipo *esc) {
    Tipo *retorno_salvo = en->retorno_atual;
    int tarefa_salva = en->em_tarefa, capturar_salvo = en->em_capturar;
    en->retorno_atual = f->tipo1;
    en->em_tarefa = en->em_capturar = 0;
    checar_tipo_existe(en, f->tipo1);
    simbolo_tipo(en, f->simbolo, f->tipo1);
    esc_definir_parametros(en, esc, f);
    checar_stmt_lista(en, f->list, f->list_len, esc, f->tipo1);
    if (f->tipo1 && !sempre_termina(f->list, f->list_len))
        erro_tipo(en, "E4026", f->onde, "função '%s' declara -> %s, mas pode terminar sem 'retornar'", f->str, tipo_nome_legivel(en, f->tipo1));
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
                erro_tipo(en, "E3012", decls[i]->onde, "%s '%s' repete o nome usado na linha %d", oque, decls[i]->str, decls[k]->onde.linha);
            else if (so_muda_acento(decls[i]->str, decls[k]->str))
                erro_tipo(en, "E3013", decls[i]->onde, "%s '%s' só muda o acento de '%s', da linha %d", oque, decls[i]->str, decls[k]->str, decls[k]->onde.linha);
            else continue;
            break;
        }
    }
}

void checar_programa(Enlace *en, Node *programa) {
    for (int i = 0; i < programa->list_len; i++)
        if (programa->list[i]->tipo == ND_FUNC_DECL && !programa->list[i]->dono) {
            CRESCER(en->funcoes_decls, en->n_funcoes_decls, en->cap_funcoes_decls);
            en->funcoes_decls[en->n_funcoes_decls++] = programa->list[i];
        }
    criar_simbolos_decl(en, en->decls_tipos, en->n_decls_tipos, "tipo");
    criar_simbolos_decl(en, en->funcoes_decls, en->n_funcoes_decls, "funcao");
    criar_simbolos_decl(en, en->metodos_decls, en->n_metodos_decls, "metodo");
    checar_repetidos(en, en->funcoes_decls, en->n_funcoes_decls, "função");
    checar_repetidos(en, en->decls_tipos, en->n_decls_tipos, "tipo");
    checar_repetidos(en, en->metodos_decls, en->n_metodos_decls, "método");

    for (int i = 0; i < en->n_decls_tipos; i++) {
        Node *t = en->decls_tipos[i];
        en->arquivo_atual = t->arquivo;
        for (int j = 0; j < t->names_len; j++) {
            checar_tipo_do_nome(en, t, j);
            if (t->simbolo_nomes) simbolo_tipo(en, t->simbolo_nomes + j, t->tipos_lista[j]);
            for (int k = 0; k < j; k++)
                if (strcmp(t->names[k], t->names[j]) == 0) erro_tipo(en, "E3014", t->onde, "campo repetido em '%s': '%s'", t->str, t->names[j]);
                else if (so_muda_acento(t->names[k], t->names[j])) erro_tipo(en, "E3015", t->onde, "campos de '%s' só diferem no acento: '%s' e '%s'", t->str, t->names[k], t->names[j]);
        }
    }
    for (int i = 0; i < en->n_funcoes_decls; i++) {
        Node *f = en->funcoes_decls[i];
        en->arquivo_atual = f->arquivo;
        if (strcmp(f->str, "principal") == 0 && f->names_len > 0) erro_tipo(en, "E5014", f->onde, "'principal' não recebe parâmetros");
        checar_corpo(en, f, esc_new(en, NULL, f->fim));
    }
    /* métodos já foram coletados por main() */
    for (int i = 0; i < en->n_metodos_decls; i++) {
        Node *m = en->metodos_decls[i];
        en->arquivo_atual = m->arquivo;
        if (!achar_tipo_decl(en, m->dono))
            erro_tipo(en, "E3016", m->onde, "método '%s' declarado 'em %s', mas '%s' não é um tipo conhecido", m->str, m->dono, m->dono);
        if (m->names_len == 0) erro_tipo(en, "E5015", m->onde, "método '%s' precisa receber a instância como primeiro parâmetro", m->str);
        checar_corpo(en, m, esc_new(en, NULL, m->fim));
    }
}

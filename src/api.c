/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* A biblioteca para outros programas (D66). O contrato está em enlace_api.h.

   Carregar, chamar e montar um 'tipo' rodam em uma tarefa, com a pilha dela: a de quem chama pode ser pequena, e um erro só precisa
   sair da tarefa. O resto roda na pilha de quem chama, e só pode falhar por falta de memória, que cai em 'en->fim'. */

#include "enlace.h"
#include "enlace_api.h"
#if !defined(__x86_64__) && !defined(__i386__)
#include <fenv.h>
#endif

struct EnlaceValor { EnlaceInstancia *dona; Value v; char *texto, *endereco; int montando; };   /* 'montando': uma lista que ainda não foi usada */

struct EnlaceInstancia {
    Enlace *en;             /* NULL até carregar */
    LimitesDeUso uso;
    int cap_ler, cap_gravar, acabou;
    char erro[600];         /* de ENLACE_USO */
    const char *motivo;     /* 'erro', ou o texto que a instância guardou */
};

const char *enlace_versao(void) { return ENLACE_VERSAO; }

EnlaceInstancia *enlace_criar(void) {
    EnlaceInstancia *i = calloc(1, sizeof *i);
    if (i) { i->motivo = ""; i->uso.restrito = 1; }
    return i;
}
void enlace_destruir(EnlaceInstancia *i) {
    if (!i) return;
    if (i->en) enlace_fechar(i->en);
    for (int k = 0; k < i->uso.n_ler; k++) free((char *)(uintptr_t)i->uso.ler[k]);
    for (int k = 0; k < i->uso.n_gravar; k++) free((char *)(uintptr_t)i->uso.gravar[k]);
    free((void *)(uintptr_t)i->uso.ler); free((void *)(uintptr_t)i->uso.gravar);
    free(i);
}

static int recusar(EnlaceInstancia *i, const char *fmt, ...) {
    if (i->acabou) return ENLACE_ENCERRADA;   /* o motivo continua sendo o que a encerrou */
    va_list ap; va_start(ap, fmt); vsnprintf(i->erro, sizeof i->erro, fmt, ap); va_end(ap);
    /* um nome longo pode ter sido cortado no meio de um caractere */
    size_t n = strlen(i->erro);
    if (n == sizeof i->erro - 1) {
        while (n && ((unsigned char)i->erro[n - 1] & 0xC0) == 0x80) n--;
        if (n && (unsigned char)i->erro[n - 1] >= 0xC0) n--;
        i->erro[n] = 0;
    }
    i->motivo = i->erro;
    return ENLACE_USO;
}
/* a instância não roda mais: o que ela guardou só serve para ser lido e solto */
static int acabar(EnlaceInstancia *i) {
    i->acabou = 1;
    i->motivo = texto_dos_erros(i->en);
    return i->en->codigo == CODIGO_LIMITE ? ENLACE_LIMITE : ENLACE_ENCERRADA;
}
static int pronta(EnlaceInstancia *i) {
    if (!i) return ENLACE_USO;
    if (i->acabou) return ENLACE_ENCERRADA;
    if (!i->en) return recusar(i, "nenhum programa foi carregado");
    return ENLACE_OK;
}
/* Para o que pede memória fora de uma tarefa. Só constantes depois do salto. */
#define SE_FALTAR_MEMORIA(i, devolver) if (setjmp((i)->en->fim) != 0) { acabar(i); return devolver; }

/* ---------------- configuração ---------------- */

int enlace_limitar(EnlaceInstancia *i, int64_t memoria_mb, int64_t segundos) {
    if (!i) return ENLACE_USO;
    if (i->en) return recusar(i, "os limites são dados antes de carregar o programa");
    if (memoria_mb < 0 || memoria_mb > 999999 || segundos < 0 || segundos > 999999) return recusar(i, "cada limite vai de 1 a 999999, ou é 0, sem limite");
    i->uso.memoria_mb = (uint64_t)memoria_mb; i->uso.segundos = (uint64_t)segundos;
    return ENLACE_OK;
}
static int guardar_pasta(const char ***pastas, int *n, int *cap, const char *pasta) {
    if (*n == *cap) {
        const char **mais = realloc((void *)(uintptr_t)*pastas, (size_t)(*cap + 8) * sizeof *mais);
        if (!mais) return 0;
        *pastas = mais; *cap += 8;
    }
    size_t t = strlen(pasta) + 1;
    char *copia = malloc(t);
    if (!copia) return 0;
    (*pastas)[(*n)++] = memcpy(copia, pasta, t);
    return 1;
}
int enlace_autorizar(EnlaceInstancia *i, const char *pasta, int acesso) {
    if (!i) return ENLACE_USO;
    if (i->en) return recusar(i, "as pastas são autorizadas antes de carregar o programa");
    if (!pasta || !*pasta) return recusar(i, "falta a pasta a autorizar");
    if (acesso < 1 || acesso > (ENLACE_LER | ENLACE_GRAVAR)) return recusar(i, "o acesso é ENLACE_LER, ENLACE_GRAVAR ou a soma dos dois");
    if ((acesso & ENLACE_LER && !guardar_pasta(&i->uso.ler, &i->uso.n_ler, &i->cap_ler, pasta)) ||
        (acesso & ENLACE_GRAVAR && !guardar_pasta(&i->uso.gravar, &i->uso.n_gravar, &i->cap_gravar, pasta))) return recusar(i, "sem memória");
    return ENLACE_OK;
}

/* ---------------- execução ---------------- */

/* Se quem chama deixou contas inválidas interromperem o processo (o Lazarus faz isso), durante a execução elas dão infinito
   ou NaN, como o interpretador espera. No Windows, feholdexcept() só cuida do x87, e não do SSE. */
#if defined(__x86_64__) || defined(__i386__)
typedef struct { unsigned short x87; unsigned sse; } Contas;
static void proteger_contas(Contas *antes) {
    unsigned short x87;
    __asm__ volatile("fnstcw %0" : "=m"(antes->x87));
    x87 = antes->x87 | 0x3F;
    __asm__ volatile("fnclex\n\tfldcw %0" : : "m"(x87));
#ifdef __SSE__
    antes->sse = __builtin_ia32_stmxcsr();
    __builtin_ia32_ldmxcsr((antes->sse | 0x1F80u) & ~0x3Fu);
#endif
}
static void restaurar_contas(const Contas *antes) {
    __asm__ volatile("fnclex\n\tfldcw %0" : : "m"(antes->x87));   /* uma marca antiga interromperia a próxima conta */
#ifdef __SSE__
    __builtin_ia32_ldmxcsr(antes->sse);
#endif
}
#else
typedef fenv_t Contas;
static void proteger_contas(Contas *antes) { feholdexcept(antes); }
static void restaurar_contas(const Contas *antes) { fesetenv(antes); }
#endif

/* roda 'fazer' em uma tarefa */
static int executar_aqui(EnlaceInstancia *i, void (*fazer)(Enlace *, void *), void *dado) {
    Contas antes;
    proteger_contas(&antes);
    i->motivo = "";
    int r = enlace_executar(i->en, fazer, dado);
    restaurar_contas(&antes);
    if (i->en->encerrando) return acabar(i);
    if (r) i->motivo = texto_dos_erros(i->en);
    return r ? ENLACE_ERRO : ENLACE_OK;
}

typedef struct { const char *nome, *programa; const LimitesDeUso *uso; } Carga;
static void carregar(Enlace *en, void *dado) {
    Carga *c = dado;
    en->base_pilha_analise = AQUI_NA_PILHA;
    char *nome = xstrdup(en, c->nome);
    if (c->programa) {
        normalizar_caminho(nome);
        CRESCER(en->abertos, en->n_abertos, en->cap_abertos);
        en->abertos[en->n_abertos++] = (Aberto){ .caminho = nome, .texto = c->programa, .tam = strlen(c->programa) };
    }
    aplicar_permissoes(en, c->uso, c->programa ? NULL : nome);
    Node *principal;
    int codigo = carregar_programa(en, nome, 1, NULL, &principal);
    en->n_abertos = 0;   /* o texto é de quem chamou */
    if (codigo) encerrar(en, codigo);
}
static int carregar_na(EnlaceInstancia *i, Carga c) {
    if (i->en || i->acabou) return i->acabou ? ENLACE_ENCERRADA : recusar(i, "esta instância já tem um programa; crie outra");
    c.uso = &i->uso;
    i->en = enlace_abrir(EXECUTAR, &i->uso, NULL, NULL);
    if (!i->en) { recusar(i, "sem memória"); i->acabou = 1; return ENLACE_ERRO; }
    int r = executar_aqui(i, carregar, &c);
    /* 2: uma pasta autorizada que não existe */
    return r == ENLACE_ENCERRADA ? i->en->codigo == 2 ? ENLACE_USO : ENLACE_ERRO : r;
}
int enlace_carregar_arquivo(EnlaceInstancia *i, const char *caminho) {
    if (!i) return ENLACE_USO;
    if (!caminho || !*caminho) return recusar(i, "falta o caminho do programa");
    return carregar_na(i, (Carga){ .nome = caminho });
}
int enlace_carregar_texto(EnlaceInstancia *i, const char *nome, const char *programa) {
    if (!i) return ENLACE_USO;
    if (!programa) return recusar(i, "falta o texto do programa");
    return carregar_na(i, (Carga){ .nome = nome && *nome ? nome : "programa.enlace", .programa = programa });
}

/* ---------------- conferência de valores ----------------
   O checador só conhece o programa. O que vem de fora é conferido aqui, contra os tipos declarados. */

static const char *nome_do_valor(Enlace *en, Value v) {
    static const char *const NOMES[] = { [V_NULO] = "nulo", [V_INT] = "inteiro", [V_DEC] = "decimal", [V_BOOL] = "booleano", [V_DATA] = "data", [V_STR] = "texto",
                                         [V_LIST] = "Lista", [V_FUNC] = "função", [V_BUILTIN] = "função", [V_TAREFA] = "Tarefa" };
    return v.tipo == V_TAGGED || v.tipo == V_STRUCT ? nome_mostrado(en, v.str) : NOMES[v.tipo];
}
typedef struct { Tipo *tipo; Value v; } Resta;   /* o que há dentro de 'v' ainda precisa ser conferido */
typedef struct { Node *decl; Resta *pilha; int n, cap; RcList **vistos; int n_vistos, cap_vistos; Value culpado; Tipo *pedido; } Conferencia;

/* 'v', sem o que há dentro dele, é do tipo 't'? O que há dentro fica para depois, sem recursão. */
static int serve(Enlace *en, Conferencia *c, Tipo *t, Value v) {
    int ok = 1, dentro = 0;
    passo(en, NULL);
    if (t && t->base == TB_PARAM)   /* o T de uma função: qualquer valor, ou um que cumpra a interface pedida */
        for (int k = 0; k < c->decl->n_genericos; k++)
            if (strcmp(c->decl->genericos[k], t->nome) == 0) { t = c->decl->exigencias ? c->decl->exigencias[k] : NULL; break; }
    if (!t) return 1;
    switch (t->base) {
        case TB_INT: ok = v.tipo == V_INT; break;
        case TB_DECIMAL: ok = v.tipo == V_DEC; break;
        case TB_TEXTO: ok = v.tipo == V_STR; break;
        case TB_BOOLEANO: ok = v.tipo == V_BOOL; break;
        case TB_DATA: ok = v.tipo == V_DATA; break;
        case TB_FUNCAO: ok = v.tipo == V_FUNC || v.tipo == V_BUILTIN; break;
        case TB_TAREFA: ok = v.tipo == V_TAREFA; break;
        case TB_LISTA: ok = v.tipo == V_LIST; dentro = t->p1 != NULL; break;
        case TB_OPCIONAL: ok = v.tipo == V_TAGGED && (strcmp(v.str, "Algo") == 0 || strcmp(v.str, "Nada") == 0); dentro = 1; break;
        case TB_RESULTADO: ok = v.tipo == V_TAGGED && (strcmp(v.str, "Ok") == 0 || strcmp(v.str, "Erro") == 0); dentro = 1; break;
        case TB_NOMEADO:
            if (v.tipo != V_STRUCT) ok = 0;
            else if (strcmp(t->nome, v.str) != 0) ok = tipo_cumpre(en, t, v.str);
            else dentro = t->n_args > 0;   /* os campos já foram conferidos ao montar, menos os que dependem do T */
            break;
        default: break;   /* um tipo que o checador também não soube */
    }
    if (!ok) { c->culpado = v; c->pedido = t; return 0; }
    if (dentro && v.list && v.list->len && !v.list->marca) {
        CRESCER(c->pilha, c->n, c->cap);
        c->pilha[c->n++] = (Resta){ t, v };
        CRESCER(c->vistos, c->n_vistos, c->cap_vistos);
        c->vistos[c->n_vistos++] = v.list;
        v.list->marca = 1;   /* uma vez só, mesmo em um valor que contém a si mesmo */
    }
    return 1;
}
static int serve_inteiro(Enlace *en, Conferencia *c, Tipo *t, Value v) {
    int ok = serve(en, c, t, v);
    while (ok && c->n) {
        Resta r = c->pilha[--c->n];
        for (int k = 0; ok && k < r.v.list->len; k++) {
            Tipo *dele = r.tipo->base == TB_NOMEADO ? tipo_do_campo(en, r.v.func_decl, k, r.tipo) :
                         r.tipo->base == TB_RESULTADO && strcmp(r.v.str, "Erro") == 0 ? r.tipo->p2 : r.tipo->p1;
            ok = serve(en, c, dele, *r.v.list->itens[k]);
        }
    }
    for (int k = 0; k < c->n_vistos; k++) c->vistos[k]->marca = 0;
    return ok;
}

/* ---------------- valores ---------------- */

static EnlaceValor *entregar(EnlaceInstancia *i, Value v) {   /* consome 'v' */
    EnlaceValor *r = xmalloc(i->en, sizeof *r);
    *r = (EnlaceValor){ .dona = i, .v = v };
    return r;
}
static int conferir_valores(EnlaceInstancia *i, EnlaceValor *const *valores, int n) {
    if (n < 0 || n > MAX_ARGUMENTOS || (n > 0 && !valores)) return recusar(i, "a quantidade de valores vai de 0 a %d", MAX_ARGUMENTOS);
    for (int k = 0; k < n; k++) {
        if (!valores[k]) return recusar(i, "o valor %d é NULL", k + 1);
        if (valores[k]->dona != i) return recusar(i, "o valor %d é de outra instância", k + 1);
    }
    for (int k = 0; k < n; k++) valores[k]->montando = 0;
    return ENLACE_OK;
}
#define NOVO(i, valor) do { if (pronta(i)) return NULL; SE_FALTAR_MEMORIA(i, NULL); return entregar(i, (valor)); } while (0)

EnlaceValor *enlace_novo_inteiro(EnlaceInstancia *i, int64_t valor) { NOVO(i, v_int(valor)); }
EnlaceValor *enlace_novo_booleano(EnlaceInstancia *i, int valor) { NOVO(i, v_bool(valor != 0)); }
EnlaceValor *enlace_novo_decimal(EnlaceInstancia *i, const char *valor) {
    Decimal d;
    if (pronta(i)) return NULL;
    int leu = valor ? dec_ler(valor, &d) : 0;
    if (leu <= 0) { recusar(i, leu ? "'%s' tem mais de 38 dígitos" : "'%s' não é um número", valor ? valor : ""); return NULL; }
    NOVO(i, v_dec(d));
}
EnlaceValor *enlace_novo_data(EnlaceInstancia *i, const char *valor) {
    if (pronta(i)) return NULL;
    long long n = valor ? data_ler(valor) : 0;
    if (!n) { recusar(i, "'%s' não é uma data que existe, no formato aaaa-mm-dd", valor ? valor : ""); return NULL; }
    NOVO(i, v_data(n));
}
EnlaceValor *enlace_novo_texto(EnlaceInstancia *i, const char *valor) {
    if (pronta(i)) return NULL;
    if (!valor) { recusar(i, "falta o texto"); return NULL; }
    for (const unsigned char *s = (const unsigned char *)valor; *s; ) {
        int n = tamanho_utf8(s);
        if (!n) { recusar(i, "o texto não está em UTF-8"); return NULL; }
        s += n;
    }
    NOVO(i, v_str(i->en, valor));
}
EnlaceValor *enlace_novo_lista(EnlaceInstancia *i) {
    if (pronta(i)) return NULL;
    SE_FALTAR_MEMORIA(i, NULL);
    EnlaceValor *r = entregar(i, (Value){ .tipo = V_LIST, .list = rclist_new(i->en) });
    r->montando = 1;
    return r;
}
int enlace_adicionar(EnlaceValor *lista, EnlaceValor *item) {
    if (!lista) return ENLACE_USO;
    EnlaceInstancia *i = lista->dona;
    int r = pronta(i);
    if (r) return r;
    if (lista->v.tipo != V_LIST) return recusar(i, "o valor é %s, e não uma lista", nome_do_valor(i->en, lista->v));
    if (!lista->montando) return recusar(i, "a lista já foi usada, e só o programa pode mudá-la");
    if (item == lista) return recusar(i, "uma lista não pode ser colocada nela mesma");
    if ((r = conferir_valores(i, &item, 1))) return r;
    if (setjmp(i->en->fim) != 0) return acabar(i);
    value_retain(item->v);
    rclist_push(i->en, lista->v.list, item->v);
    return ENLACE_OK;
}
EnlaceValor *enlace_novo_caso(EnlaceInstancia *i, const char *caso, EnlaceValor *conteudo) {
    static const char *const CASOS[] = {"Nada", "Algo", "Ok", "Erro"};
    if (pronta(i)) return NULL;
    int k = 0;
    while (k < 4 && (!caso || strcmp(caso, CASOS[k]) != 0)) k++;
    if (k == 4) { recusar(i, "os casos são Algo, Nada, Ok e Erro"); return NULL; }
    if (!k != !conteudo) { recusar(i, k ? "'%s' precisa de um conteúdo" : "'%s' não tem conteúdo", CASOS[k]); return NULL; }
    if (conteudo && conferir_valores(i, &conteudo, 1)) return NULL;
    SE_FALTAR_MEMORIA(i, NULL);
    Value v = { .tipo = V_TAGGED, .str = (char *)(uintptr_t)CASOS[k] };
    if (conteudo) {
        v.list = rclist_new(i->en);
        value_retain(conteudo->v);
        rclist_push(i->en, v.list, conteudo->v);
    }
    return entregar(i, v);
}

typedef struct { EnlaceInstancia *i; Node *decl; EnlaceValor *const *valores; int n, uso; EnlaceValor *resultado; } Pedido;

/* Os valores servem para os parâmetros ou campos de 'decl'? Os tipos calculados aqui só servem aqui, e os blocos novos ficam no começo
   da lista da instância: são soltos no fim, para que chamar uma função muitas vezes não acumule memória. */
static int conferir_tipos(Enlace *en, Pedido *p, const char *oque) {
    Node *d = p->decl;
    Bloco *antes = en->blocos.prox;
    for (int k = 0; k < p->n && !p->uso; k++) {
        int onde = d->variadico && k >= d->names_len ? d->names_len - 1 : k;
        Tipo *t = d->tipos_lista[onde];
        Conferencia c = { .decl = d };
        if (serve_inteiro(en, &c, t, p->valores[k]->v)) continue;
        if (t->base == TB_PARAM) t = c.pedido;   /* a interface pedida para o T */
        recusar(p->i, "%s '%s' de '%s' espera %s, mas %s %s%s", oque, d->names[onde], nome_mostrado(en, d->str), tipo_nome_legivel(en, t),
                c.pedido == t ? "recebeu" : "dentro dele há", nome_do_valor(en, c.culpado),
                c.pedido->base == TB_DECIMAL && c.culpado.tipo == V_INT ? "; use enlace_novo_decimal" : "");
        p->uso = 1;
    }
    while (en->blocos.prox != antes) xfree(en, en->blocos.prox + 1);
    return !p->uso;
}
static void montar_tipo(Enlace *en, void *dado) {
    Pedido *p = dado;
    if (!conferir_tipos(en, p, "o campo")) return;
    en->tarefa_atual->no_chamada = p->decl;
    Value v = { .tipo = V_STRUCT, .str = p->decl->str, .field_names = p->decl->names, .func_decl = p->decl };
    if (p->n) v.list = rclist_new(en);
    p->resultado = entregar(p->i, v);   /* já com dono: um campo que não cabe no limite interrompe aqui */
    for (int k = 0; k < p->n; k++) {
        Value campo = p->valores[k]->v;
        value_retain(campo);
        no_limite(en, p->decl->tipos_lista[k], &campo, p->decl);
        rclist_push(en, v.list, campo);
    }
}
EnlaceValor *enlace_novo_tipo(EnlaceInstancia *i, const char *nome, EnlaceValor *const *campos, int n) {
    if (pronta(i) || conferir_valores(i, campos, n)) return NULL;
    Pedido p = { .i = i, .valores = campos, .n = n, .decl = nome && nome_por_caminho(i->en, nome) ? achar_tipo_decl(i->en, nome_por_caminho(i->en, nome)) : NULL };
    if (!p.decl || p.decl->tipo != ND_TIPO_DECL) { recusar(i, "o programa não tem um tipo '%s'", nome ? nome : ""); return NULL; }
    if (n != p.decl->names_len) { recusar(i, "'%s' tem %d campo(s), e não %d", nome, p.decl->names_len, n); return NULL; }
    if (executar_aqui(i, montar_tipo, &p) == ENLACE_OK) return p.resultado;
    enlace_soltar(p.resultado);
    return NULL;
}

static void chamar(Enlace *en, void *dado) {
    Pedido *p = dado;
    if (!conferir_tipos(en, p, "o argumento")) return;
    en->tarefa_atual->no_chamada = p->decl;
    Value *args = alloca((size_t)(p->n + 1) * sizeof *args);
    for (int k = 0; k < p->n; k++) { args[k] = p->valores[k]->v; value_retain(args[k]); }
    Value v = chamar_funcao(en, p->decl, en->globais, args, NULL, p->n);
    p->resultado = entregar(p->i, v);
}
int enlace_chamar(EnlaceInstancia *i, const char *funcao, EnlaceValor *const *argumentos, int n, EnlaceValor **resultado) {
    if (resultado) *resultado = NULL;
    int r = pronta(i);
    if (r || (r = conferir_valores(i, argumentos, n))) return r;
    Value f = v_nulo();
    int achado = 0;
    const char *interno = funcao ? nome_por_caminho(i->en, funcao) : NULL;
    if (interno && env_obter(i->en->globais, interno, &f, &achado)) value_release(i->en, f);
    if (f.tipo != V_FUNC) return recusar(i, "o programa não tem uma função '%s'", funcao ? funcao : "");
    Node *d = f.func_decl;
    if (d->bval) return recusar(i, "a função '%s' é privada", funcao);
    int fixos = d->variadico ? d->names_len - 1 : d->names_len, minimo = 0;
    for (int k = 0; k < fixos; k++) if (!d->defaults || !d->defaults[k]) minimo = k + 1;
    if (n < minimo || (n > fixos && !d->variadico))
        return recusar(i, minimo == fixos && !d->variadico ? "'%s' espera %d argumento(s), e recebeu %d" : "'%s' espera pelo menos %d argumento(s), e recebeu %d", funcao, n > fixos ? fixos : minimo, n);
    Pedido p = { .i = i, .decl = d, .valores = argumentos, .n = n };
    r = executar_aqui(i, chamar, &p);
    if (r == ENLACE_OK && p.uso) return ENLACE_USO;   /* nada foi executado */
    if (r == ENLACE_OK && resultado) *resultado = p.resultado;
    else enlace_soltar(p.resultado);   /* uma tarefa falhou, ou ninguém o quer */
    return r;
}

const char *enlace_erro(EnlaceInstancia *i) { return i ? i->motivo : "falta a instância"; }
const char *enlace_saida(EnlaceInstancia *i) { return i && i->en && i->en->texto_saida ? i->en->texto_saida : ""; }
int enlace_encerrada(EnlaceInstancia *i) { return !i || i->acabou; }

int enlace_tipo(const EnlaceValor *v) {
    static const int TIPOS[] = { [V_NULO] = ENLACE_NULO, [V_INT] = ENLACE_INTEIRO, [V_DEC] = ENLACE_DECIMAL, [V_BOOL] = ENLACE_BOOLEANO, [V_DATA] = ENLACE_DATA,
                                 [V_STR] = ENLACE_TEXTO, [V_LIST] = ENLACE_LISTA, [V_TAGGED] = ENLACE_CASO, [V_STRUCT] = ENLACE_TIPO,
                                 [V_FUNC] = ENLACE_OUTRO, [V_BUILTIN] = ENLACE_OUTRO, [V_TAREFA] = ENLACE_OUTRO };
    return v ? TIPOS[v->v.tipo] : ENLACE_NULO;
}
int64_t enlace_inteiro(const EnlaceValor *v) { return v && v->v.tipo == V_INT ? v->v.ival : 0; }
int enlace_booleano(const EnlaceValor *v) { return v && v->v.tipo == V_BOOL && v->v.bval; }
const char *enlace_nome(const EnlaceValor *v) { return v && (v->v.tipo == V_TAGGED || v->v.tipo == V_STRUCT) ? nome_simples(v->v.str) : ""; }
static int montar_endereco(EnlaceValor *v, const Node *tipo) {
    SE_FALTAR_MEMORIA(v->dona, 0);
    Enlace *en = v->dona->en;
    const char *caminho = caminho_ate(en, tipo->arquivo), *nome = nome_simples(tipo->str);
    size_t tam = (caminho ? strlen(caminho) + 1 : 0) + strlen(nome) + 1;
    char *texto = xmalloc(en, tam);
    snprintf(texto, tam, "%s%s%s", caminho ? caminho : "", caminho ? "." : "", nome);
    v->endereco = texto;
    return 1;
}
int enlace_endereco(EnlaceValor *v, const char **endereco) {
    if (endereco) *endereco = NULL;
    if (!v) return ENLACE_USO;
    EnlaceInstancia *i = v->dona;
    if (!endereco) return i->acabou ? ENLACE_USO : recusar(i, "falta onde pôr o endereço");
    if (i->acabou) return ENLACE_ENCERRADA;
    if (v->v.tipo != V_STRUCT) { recusar(i, "o valor é %s, e só o de um 'tipo' do programa tem endereço", nome_do_valor(i->en, v->v)); return ENLACE_SEM_ENDERECO; }
    const Node *tipo = v->v.func_decl;
    if (tipo->arquivo && tipo->bval) { recusar(i, "o tipo '%s' é privado, e não pode ser criado de fora do módulo", nome_mostrado(i->en, tipo->str)); return ENLACE_PRIVADO; }
    if (!v->endereco && !montar_endereco(v, tipo)) return i->en->codigo == CODIGO_LIMITE ? ENLACE_LIMITE : ENLACE_SEM_MEMORIA;
    *endereco = v->endereco;
    return ENLACE_OK;
}
int enlace_tamanho(const EnlaceValor *v) { return v && (v->v.tipo == V_LIST || v->v.tipo == V_STRUCT) && v->v.list ? v->v.list->len : 0; }
const char *enlace_nome_do_campo(const EnlaceValor *v, int posicao) {
    return v && v->v.tipo == V_STRUCT && posicao >= 0 && posicao < enlace_tamanho(v) ? v->v.field_names[posicao] : "";
}
const char *enlace_texto(EnlaceValor *v) {
    if (!v) return "";
    if (v->v.tipo == V_STR) return v->v.str;
    if (v->dona->acabou) return v->texto ? v->texto : "";
    SE_FALTAR_MEMORIA(v->dona, "");
    char *novo = valor_para_texto(v->dona->en, v->v);   /* de novo a cada vez: o programa pode ter mudado a lista */
    xfree(v->dona->en, v->texto);
    return v->texto = novo;
}
static EnlaceValor *de_dentro(EnlaceValor *v, int posicao) {
    if (v->dona->acabou) return NULL;
    SE_FALTAR_MEMORIA(v->dona, NULL);
    Value item = *v->v.list->itens[posicao];
    EnlaceValor *r = entregar(v->dona, item);
    value_retain(item);
    return r;
}
EnlaceValor *enlace_item(EnlaceValor *v, int posicao) {
    if (!v) return NULL;
    if (v->v.tipo != V_LIST) { recusar(v->dona, "o valor é %s, e não uma lista", nome_do_valor(v->dona->en, v->v)); return NULL; }
    if (posicao < 0 || posicao >= v->v.list->len) { recusar(v->dona, "não há item %d: a lista tem %d", posicao, v->v.list->len); return NULL; }
    return de_dentro(v, posicao);
}
EnlaceValor *enlace_campo(EnlaceValor *v, const char *nome) {
    if (!v) return NULL;
    for (int k = 0; nome && v->v.tipo == V_STRUCT && v->v.list && k < v->v.list->len; k++)
        if (strcmp(v->v.field_names[k], nome) == 0) return de_dentro(v, k);
    recusar(v->dona, "%s não tem um campo '%s'", nome_do_valor(v->dona->en, v->v), nome ? nome : "");
    return NULL;
}
EnlaceValor *enlace_conteudo(EnlaceValor *v) {
    if (!v) return NULL;
    if (v->v.tipo == V_TAGGED && v->v.list && v->v.list->len) return de_dentro(v, 0);
    recusar(v->dona, "%s não tem conteúdo", nome_do_valor(v->dona->en, v->v));
    return NULL;
}
void enlace_soltar(EnlaceValor *v) {
    if (!v || v->dona->acabou) return;   /* o que sobrou de uma instância encerrada sai com ela */
    Enlace *en = v->dona->en;
    value_release(en, v->v);
    xfree(en, v->texto);
    xfree(en, v->endereco);
    xfree(en, v);
}

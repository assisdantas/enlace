/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* Valores e escopos em execução: posse, comparação e texto. */

#include "enlace.h"

static void enterrar(Enlace *en);

static char *rcstr_new(Enlace *en, const char *s) {
    size_t n = strlen(s);
    StrHdr *h = xmalloc(en, sizeof(StrHdr) + n + 1);
    h->rc = 1;
    char *str = (char *)(h + 1);
    memcpy(str, s, n + 1);
    return str;
}

Value v_str(Enlace *en, const char *s) { Value v = {0}; v.tipo = V_STR; v.str = rcstr_new(en, s); return v; }

RcList *rclist_new(Enlace *en) {
    RcList *l = xmalloc(en, sizeof(RcList));
    memset(l, 0, sizeof *l);
    l->rc = 1;
    return l;
}
Registro *registro_new(Enlace *en) {
    Registro *r = xmalloc(en, sizeof *r);
    memset(r, 0, sizeof *r);
    r->caixa.rc = 1;
    r->caixa.elo.eh_tarefa = 1;
    return r;
}
/* O que chega a zero referências entra numa fila, e só o laço de enterrar() libera. Liberar
   direto, por recursão, estourava a pilha C numa estrutura encadeada longa. */
static void morrer(Enlace *en, Elo *e) {
    if (e->ant) { e->ant->prox = e->prox; e->prox->ant = e->ant; }
    e->prox = en->mortos; en->mortos = e;
    enterrar(en);
}
void rclist_release(Enlace *en, RcList *l) {
    if (!l || --l->rc > 0) return;
    morrer(en, &l->elo);
}
static int guarda_lista(Value v) { return (v.tipo == V_LIST || v.tipo == V_TAGGED || v.tipo == V_STRUCT) && v.list; }
/* Quem guarda 'item' pode fazer parte de um círculo? Algo, Ok e Erro não mudam depois de prontos: só podem se já
   guardam algo que pode. */
static int pode_fechar_circulo(Enlace *en, Value item) {
    if (item.tipo == V_FUNC) return item.closure != en->globais;
    if (item.tipo == V_TAREFA) return 1;   /* ainda não se sabe o que ela devolverá */
    return guarda_lista(item) && (item.tipo != V_TAGGED || item.list->elo.ant);
}
/* posse de 'item' é consumida */
void rclist_push(Enlace *en, RcList *l, Value item) {
    if (l->len >= l->cap) { l->cap = l->cap ? l->cap * 2 : 4; l->itens = xrealloc(en, l->itens, l->cap * sizeof(Value *)); }
    Value *slot = xmalloc(en, sizeof(Value));
    *slot = item;
    l->itens[l->len++] = slot;
    if (!l->elo.ant && pode_fechar_circulo(en, item)) acompanhar(en, &l->elo);
}
/* posse de 'v' é consumida; o item que estava lá é solto */
void rclist_trocar(Enlace *en, RcList *l, int idx, Value v) {
    Value velho = *l->itens[idx];
    *l->itens[idx] = v;
    if (!l->elo.ant && pode_fechar_circulo(en, v)) acompanhar(en, &l->elo);
    value_release(en, velho);
}
/* remove e devolve o item — posse transferida pra quem chamou, a lista libera só o slot interno */
Value rclist_remove_at(Enlace *en, RcList *l, int idx) {
    Value v = *l->itens[idx];
    xfree(en, l->itens[idx]);
    for (int i = idx; i < l->len - 1; i++) l->itens[i] = l->itens[i + 1];
    l->len--;
    l->mudancas++;
    return v;
}

/* As listas e os 'tipo's alcançados a partir de um valor. 'marca' é a posição de cada um em 'de'. Sem recursão:
   uma estrutura encadeada pode ser longa. */
typedef struct { RcList **de, **para; int n, cap_de, cap_para; } Copia;

/* a cópia de 'l', com uma referência a mais */
static RcList *copia_de(Enlace *en, Copia *c, RcList *l) {
    if (!l->marca) {
        CRESCER(c->de, c->n, c->cap_de);
        CRESCER(c->para, c->n, c->cap_para);
        c->de[c->n] = l;
        c->para[c->n] = rclist_new(en);
        c->para[c->n]->limite = l->limite;
        c->para[c->n]->rc = 0;
        l->marca = ++c->n;
    }
    return rclist_retain(c->para[l->marca - 1]);
}
/* Cópia completa, que não divide com 'v' nada que possa ser alterado. O que aparece duas vezes, ou contém a si
   mesmo, continua assim na cópia. Uma função e uma tarefa são as mesmas: *dividido diz se há uma tarefa (2), ou uma função
   que guarda variáveis (1). */
static void anotar_dividido(Enlace *en, Value v, int *dividido) {
    if (v.tipo == V_TAREFA) *dividido = 2;
    if (v.tipo == V_FUNC && v.closure != en->globais) *dividido = 1;
}
Value copiar_valor(Enlace *en, Value v, int *dividido) {
    Copia c = {0};
    anotar_dividido(en, v, dividido);
    if (!guarda_lista(v)) { value_retain(v); return v; }
    v.list = copia_de(en, &c, v.list);
    for (int i = 0; i < c.n; i++)
        for (int k = 0; k < c.de[i]->len; k++) {
            Value item = *c.de[i]->itens[k];
            anotar_dividido(en, item, dividido);
            if (guarda_lista(item)) item.list = copia_de(en, &c, item.list); else value_retain(item);
            rclist_push(en, c.para[i], item);
        }
    for (int i = 0; i < c.n; i++) c.de[i]->marca = 0;
    xfree(en, c.de); xfree(en, c.para);
    return v;
}
/* 'v', que é consumido, como um valor que ninguém pode alterar. Se outra variável também o usa, é uma cópia. */
Value congelar(Enlace *en, Value v) {
    if (!guarda_lista(v) || v.list->fixo) return v;
    RcList **todas = NULL; int n = 0, cap = 0, dividido = v.list->rc > 1, ignorado = 0;
    CRESCER(todas, n, cap);
    todas[n++] = v.list; v.list->marca = 1;
    for (int i = 0; i < n; i++)
        for (int k = 0; k < todas[i]->len; k++) {
            Value item = *todas[i]->itens[k];
            if (!guarda_lista(item) || item.list->fixo || item.list->marca) continue;
            if (item.list->rc > 1) dividido = 1;
            CRESCER(todas, n, cap);
            todas[n++] = item.list; item.list->marca = 1;
        }
    for (int i = 0; i < n; i++) { todas[i]->marca = 0; if (!dividido) todas[i]->fixo = 1; }
    xfree(en, todas);
    if (!dividido) return v;
    Copia c = {0};
    Value nova = copiar_valor(en, v, &ignorado);
    value_release(en, v);
    /* só há referências de dentro da cópia, mesmo que sejam várias */
    CRESCER(c.de, c.n, c.cap_de);
    c.de[c.n++] = nova.list; nova.list->fixo = 1;
    for (int i = 0; i < c.n; i++)
        for (int k = 0; k < c.de[i]->len; k++) {
            Value item = *c.de[i]->itens[k];
            if (!guarda_lista(item) || item.list->fixo) continue;
            CRESCER(c.de, c.n, c.cap_de);
            c.de[c.n++] = item.list; item.list->fixo = 1;
        }
    xfree(en, c.de);
    return nova;
}

Env *env_new(Enlace *en, Env *pai) {
    Env *e = xmalloc(en, sizeof(Env));
    e->elo.ant = NULL; e->elo.eh_env = 1; e->elo.eh_tarefa = 0;
    e->pai = pai; e->entradas = NULL; e->len = 0; e->cap = 0; e->rc = 1;
    if (pai) env_retain(pai);
    return e;
}
/* Um fecho guardado no MESMO env que ele fecha sobre (o padrão mais comum de closure —
   'var f := func(...): ...' dentro de um bloco que usa variáveis desse bloco) cria um
   ciclo de posse: env -> entrada 'f' -> closure -> o mesmo env. RC simples nunca zera
   isso sozinho. Como é de longe o caso mais comum (não um caso raro), tratamos esse elo
   específico como referência fraca: não conta pra rc do env nem na ida (aqui, cancelando
   o retain que ND_FUNC_LIT fez ao criar o fecho) nem na volta (em env_release, pulando a
   liberação dessas entradas em vez de tentar soltar uma referência que nunca foi contada).
   Os outros círculos ficam para ciclos.c. */
static void desfaz_autorreferencia(Enlace *en, Env *e, Value v) {
    if (v.tipo == V_FUNC && v.closure == e) env_release(en, v.closure);
}
/* solta o valor de um slot de 'e' — menos o fecho sobre o próprio 'e', que nunca foi contado */
static void soltar_slot(Enlace *en, Env *e, Value v) {
    if (!(v.tipo == V_FUNC && v.closure == e)) value_release(en, v);
}
void env_release(Enlace *en, Env *e) {
    if (!e || --e->rc > 0) return;
    morrer(en, &e->elo);
}
void esvaziar_lista(Enlace *en, RcList *l) {
    for (int i = 0; i < l->len; i++) { value_release(en, *l->itens[i]); xfree(en, l->itens[i]); }
    xfree(en, l->itens);
    l->itens = NULL; l->len = l->cap = 0;
}
void esvaziar_env(Enlace *en, Env *e) {
    for (int i = 0; i < e->len; i++) { soltar_slot(en, e, e->entradas[i].valor); xfree(en, e->entradas[i].nome); }
    xfree(en, e->entradas);
    env_release(en, e->pai);
    e->entradas = NULL; e->len = e->cap = 0; e->pai = NULL;
}
static void enterrar(Enlace *en) {
    if (en->enterrando) return;   /* chamada de dentro do laço abaixo: ele mesmo chega lá */
    en->enterrando = 1;
    while (en->mortos) {
        Elo *e = en->mortos; en->mortos = e->prox;
        e->ant = NULL;
        if (e->eh_tarefa && ((Registro *)e)->na_lista) { relatar_depois(en, (Registro *)e); continue; }
        if (e->eh_env) esvaziar_env(en, (Env *)e); else esvaziar_lista(en, (RcList *)e);
        xfree(en, e);
    }
    en->enterrando = 0;
}
/* 'v' é consumido (posse passa pro slot do escopo) */
void env_definir(Enlace *en, Env *e, const char *nome, Value v) {
    desfaz_autorreferencia(en, e, v);
    for (int i = 0; i < e->len; i++)
        if (strcmp(e->entradas[i].nome, nome) == 0) { Value velho = e->entradas[i].valor; e->entradas[i].valor = v; soltar_slot(en, e, velho); return; }
    if (e->len >= e->cap) { e->cap = e->cap ? e->cap * 2 : 8; e->entradas = xrealloc(en, e->entradas, e->cap * sizeof(EnvEntry)); }
    e->entradas[e->len].nome = xstrdup(en, nome);
    e->entradas[e->len].valor = v;
    e->len++;
}
/* Devolve uma referência retida — quem chama é dono da cópia. O escopo de fora tem todas as funções do programa e as
   embutidas: '*achado' lembra a posição, e o nome é conferido, porque ela é só um palpite. */
int env_obter(Env *e, const char *nome, Value *out, int *achado) {
    for (Env *a = e; a; a = a->pai) {
        int i = 0;
        if (!a->pai && *achado > 0 && *achado <= a->len && strcmp(a->entradas[*achado - 1].nome, nome) == 0) i = *achado - 1;
        for (; i < a->len; i++)
            if (strcmp(a->entradas[i].nome, nome) == 0) {
                if (!a->pai) *achado = i + 1;
                *out = a->entradas[i].valor; value_retain(*out); return 1;
            }
    }
    return 0;
}
/* 'v' é consumido (posse passa pro slot do escopo) */
int env_atribuir(Enlace *en, Env *e, const char *nome, Value v) {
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

/* ---------------- comparação e texto ---------------- */

/* <0, 0 ou >0 */
int comparar_numeros(Value a, Value b) {
    if (a.tipo == V_INT && b.tipo == V_INT) return (a.ival > b.ival) - (a.ival < b.ival);
    return dec_comparar(em_decimal(a), em_decimal(b));
}
/* os dois números, os dois textos ou as duas datas */
int comparar_valores(Value a, Value b) {
    if (a.tipo == V_STR) return strcmp(a.str, b.str);
    if (a.tipo == V_DATA) return (a.ival > b.ival) - (a.ival < b.ival);
    return comparar_numeros(a, b);
}
/* 1 se iguais, 0 se diferentes, -1 se falta comparar os itens das duas listas, que têm a mesma quantidade */
static int iguais_sem_itens(Value a, Value b) {
    if (eh_numerico(a) && eh_numerico(b)) return comparar_numeros(a, b) == 0;
    if (a.tipo != b.tipo) return 0;
    switch (a.tipo) {
        case V_BOOL: return a.bval == b.bval;
        case V_DATA: return a.ival == b.ival;
        case V_STR: return strcmp(a.str, b.str) == 0;
        case V_NULO: return 1;
        case V_FUNC: return a.func_decl == b.func_decl && a.closure == b.closure;
        case V_BUILTIN: return a.builtin == b.builtin;
        case V_TAREFA: return a.list == b.list;
        default: break;   /* lista, tipo, ou Algo/Nada/Ok/Erro: compara o conteúdo */
    }
    if (a.tipo != V_LIST && strcmp(a.str, b.str) != 0) return 0;
    if (a.list == b.list) return 1;
    int na = a.list ? a.list->len : 0, nb = b.list ? b.list->len : 0;
    return na != nb ? 0 : na == 0 ? 1 : -1;
}
/* Grupos de listas que só podem ser iguais entre si, ou a comparação toda já deu diferente. 'marca' é a posição em 'listas',
   e 'pai' leva ao representante do grupo. */
typedef struct { RcList **listas; int *pai; int n, cap_listas, cap_pai; } Grupos;
static int grupo_de(Enlace *en, Grupos *g, RcList *l) {
    if (!l->marca) {
        CRESCER(g->listas, g->n, g->cap_listas);
        CRESCER(g->pai, g->n, g->cap_pai);
        g->listas[g->n] = l;
        g->pai[g->n] = g->n;
        l->marca = ++g->n;
    }
    int i = l->marca - 1;
    while (g->pai[i] != i) i = g->pai[i] = g->pai[g->pai[i]];
    return i;
}
/* junta os grupos das duas; 0 se já eram o mesmo, e não há o que comparar de novo */
static int juntar_grupos(Enlace *en, Grupos *g, RcList *a, RcList *b) {
    int x = grupo_de(en, g, a), y = grupo_de(en, g, b);
    g->pai[x] = y;
    return x != y;
}
/* Quantos pares comparar antes de anotar os já vistos. Anotar custa memória, e só faz falta quando a mesma lista aparece
   muitas vezes, ou contém a si mesma. */
#define PARES_SEM_ANOTAR 1000

/* Sem recursão: o que falta comparar fica em 'pilha', que cresce com o número de níveis. */
static __attribute__((noinline)) int listas_iguais(Enlace *en, RcList *a, RcList *b) {
    typedef struct { RcList *a, *b; int i; } Par;
    Par *pilha = NULL;
    int n = 0, cap = 0, iguais = 1, pares = 0;
    Grupos g = {0};
    CRESCER(pilha, n, cap);
    pilha[n++] = (Par){ a, b, 0 };
    while (n && iguais) {
        Par *p = &pilha[n - 1];
        Value x = *p->a->itens[p->i], y = *p->b->itens[p->i];
        if (++p->i == p->a->len) n--;   /* antes de descer: uma corrente longa não acumula nada */
        passo(en, NULL);
        int r = iguais_sem_itens(x, y);
        if (r >= 0) { iguais = r; continue; }
        if (pares < PARES_SEM_ANOTAR) pares++;
        else if (!juntar_grupos(en, &g, x.list, y.list)) continue;
        CRESCER(pilha, n, cap);
        pilha[n++] = (Par){ x.list, y.list, 0 };
    }
    for (int i = 0; i < g.n; i++) g.listas[i]->marca = 0;
    xfree(en, g.listas); xfree(en, g.pai); xfree(en, pilha);
    return iguais;
}
/* Duas estruturas em círculo são iguais se percorrer uma e outra nunca mostra diferença. */
int valores_iguais(Enlace *en, Value a, Value b) {
    int r = iguais_sem_itens(a, b);
    return r >= 0 ? r : listas_iguais(en, a.list, b.list);
}
void sb_append(Enlace *en, char **buf, size_t *len, size_t *cap, const char *s) {
    size_t n = strlen(s);
    if (*len + n + 1 > *cap) { *cap = (*len + n + 1) * 2; *buf = xrealloc(en, *buf, *cap); }
    memcpy(*buf + *len, s, n + 1);
    *len += n;
}
/* Escreve 'v', ou só o começo, se for uma lista com itens ainda por escrever: então devolve 1. */
static int abrir_texto(Enlace *en, Value v, char **buf, size_t *len, size_t *cap) {
    char tmp[64];
    switch (v.tipo) {
        case V_INT: snprintf(tmp, sizeof tmp, "%lld", v.ival); sb_append(en, buf, len, cap, tmp); return 0;
        case V_DEC: dec_texto(v.dec, tmp); sb_append(en, buf, len, cap, tmp); return 0;
        case V_DATA: data_texto(v.ival, tmp); sb_append(en, buf, len, cap, tmp); return 0;
        case V_BOOL: sb_append(en, buf, len, cap, v.bval ? "verdadeiro" : "falso"); return 0;
        case V_STR: sb_append(en, buf, len, cap, v.str); return 0;
        case V_NULO: sb_append(en, buf, len, cap, "nulo"); return 0;
        case V_TAREFA: sb_append(en, buf, len, cap, "<tarefa>"); return 0;
        case V_LIST: case V_TAGGED: case V_STRUCT: break;
        default: sb_append(en, buf, len, cap, "<função>"); return 0;
    }
    int n = v.list ? v.list->len : 0, lista = v.tipo == V_LIST;
    if (!lista) sb_append(en, buf, len, cap, nome_simples(v.str));
    if (n == 0) { if (v.tipo != V_TAGGED) sb_append(en, buf, len, cap, lista ? "[]" : "()"); return 0; }
    if (v.list->visitando) { sb_append(en, buf, len, cap, lista ? "[...]" : "(...)"); return 0; }
    v.list->visitando = 1;
    sb_append(en, buf, len, cap, lista ? "[" : "(");
    return 1;
}
/* texto de um valor, usado por imprimir() e pela interpolação. Sem recursão, como listas_iguais(). */
void valor_para_texto_sb(Enlace *en, Value v, char **buf, size_t *len, size_t *cap) {
    typedef struct { RcList *l; int i; const char *fecha; } Aberta;
    Aberta *pilha = NULL;
    int n = 0, cap_pilha = 0;
    for (;;) {
        passo(en, NULL);
        if (abrir_texto(en, v, buf, len, cap)) {
            CRESCER(pilha, n, cap_pilha);
            pilha[n++] = (Aberta){ v.list, 0, v.tipo == V_LIST ? "]" : ")" };
        }
        while (n && pilha[n - 1].i == pilha[n - 1].l->len) {
            pilha[--n].l->visitando = 0;
            sb_append(en, buf, len, cap, pilha[n].fecha);
        }
        if (!n) break;
        Aberta *a = &pilha[n - 1];
        if (a->i) sb_append(en, buf, len, cap, ", ");
        v = *a->l->itens[a->i++];
    }
    xfree(en, pilha);
}
char *valor_para_texto(Enlace *en, Value v) {
    char *buf = xmalloc(en, 1); buf[0] = 0;
    size_t len = 0, cap = 1;
    valor_para_texto_sb(en, v, &buf, &len, &cap);
    return buf;
}

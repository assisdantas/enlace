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
    char **nomes; Tipo **tipos; int *simbolos, *fixos;
    int len, cap_nomes, cap_tipos, cap_simbolos, cap_fixos;
    int fim;   /* primeira linha depois dele */
    Node *anonima;   /* a função anônima de que este é o escopo, ou NULL */
} EscopoTipo;

static Tipo *checar_expr(Enlace *en, Node *n, EscopoTipo *esc);
static Tipo *checar_esperando(Enlace *en, Node *n, EscopoTipo *esc, Tipo *esperado);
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
    for (int i = 0; i < e->len; i++) if (strcmp(e->nomes[i], nome) == 0) { e->tipos[i] = t; e->simbolos[i] = simbolo; e->fixos[i] = 0; return; }
    CRESCER(e->nomes, e->len, e->cap_nomes);
    CRESCER(e->tipos, e->len, e->cap_tipos);
    CRESCER(e->simbolos, e->len, e->cap_simbolos);
    CRESCER(e->fixos, e->len, e->cap_fixos);
    e->fixos[e->len] = 0;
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

/* 'nome' é usado aqui: se é uma variável de fora de uma função anônima, ela precisa guardar as variáveis em volta */
static void notar_uso(EscopoTipo *e, const char *nome) {
    EscopoTipo *dono = e;
    for (; dono; dono = dono->pai) {
        int i = 0;
        while (i < dono->len && strcmp(dono->nomes[i], nome) != 0) i++;
        if (i < dono->len) break;
    }
    for (EscopoTipo *a = e; dono && a != dono; a = a->pai) if (a->anonima) a->anonima->bval = 0;
}

static int esc_simbolo(EscopoTipo *e, const char *nome) {
    for (EscopoTipo *a = e; a; a = a->pai)
        for (int i = 0; i < a->len; i++)
            if (strcmp(a->nomes[i], nome) == 0) return a->simbolos[i];
    return 0;
}

/* onde está anotado se a variável é 'fixo'; NULL se ela não existe */
static int *esc_fixo(EscopoTipo *e, const char *nome) {
    for (; e; e = e->pai)
        for (int i = 0; i < e->len; i++)
            if (strcmp(e->nomes[i], nome) == 0) return &e->fixos[i];
    return NULL;
}

static Node *achar_funcao_decl(Enlace *en, const char *nome) {
    passo(en, NULL);
    for (int i = 0; i < en->n_funcoes_decls; i++) if (strcmp(en->funcoes_decls[i]->str, nome) == 0) return visivel(en->funcoes_decls[i], en->arquivo_atual) ? en->funcoes_decls[i] : NULL;
    return NULL;
}

static void erro_tipo(Enlace *en, const char *codigo, Lugar onde, const char *fmt, ...) {
    char corpo[512];
    if (en->ha_erro_de_escrita) return;   /* metade seria consequência dele */
    va_list ap;
    va_start(ap, fmt); vsnprintf(corpo, sizeof corpo, fmt, ap); va_end(ap);
    diagnosticar(en, codigo, onde, corpo);
}

/* ---------------- sugestões ---------------- */
static const char *parecido_em(Enlace *en, char **nomes, int n, const char *nome) {
    Sugestao s = procurar_parecido(nome);
    for (int i = 0; i < n; i++) considerar(en, &s, nomes[i]);
    return s.achado;
}
static void considerar_varios(Enlace *en, Sugestao *s, const char *const *nomes) { for (; *nomes; nomes++) considerar(en, s, *nomes); }
/* as declarações de um arquivo; de um módulo, só o que ele não esconde */
static void considerar_decls(Enlace *en, Sugestao *s, Node **decls, int n, int arquivo) {
    for (int i = 0; i < n; i++)
        if (decls[i]->arquivo == arquivo && !(arquivo != en->arquivo_atual && decls[i]->bval)) considerar(en, s, nome_simples(decls[i]->str));
}
/* O nome mais parecido com 'nome', que não existe: um tipo, se 'esc' for NULL, ou o que pode aparecer em uma expressão. De 'apelido.nome', a
   busca é no módulo, e o resultado também tem o apelido. 'sozinho': o nome é a linha inteira, e podia ser uma instrução. */
static const char *parecido_visivel(Enlace *en, EscopoTipo *esc, const char *nome, int sozinho) {
    static const char *const TIPOS[] = {"inteiro", "decimal", "texto", "booleano", "data", "inteiro32", "inteiro64", "Lista", "Opcional", "Resultado", "Tarefa", NULL};
    static const char *const VALORES[] = {"verdadeiro", "falso", "Nada", "Algo", "Ok", "Erro", NULL};
    static const char *const INSTRUCOES[] = {"parar", "continuar", "ceder", "relancar", NULL};
    const char *ponto = strchr(nome, '.');
    const Apelido *a = ponto ? achar_apelido(en, en->arquivo_atual, nome, (size_t)(ponto - nome)) : NULL;
    if (ponto && (!a || a->modulo < 0)) return NULL;
    int arquivo = a ? a->modulo : en->arquivo_atual;
    Sugestao s = procurar_parecido(a ? ponto + 1 : nome);
    if (esc && !a) for (EscopoTipo *e = esc; e; e = e->pai) for (int i = 0; i < e->len; i++) considerar(en, &s, e->nomes[i]);
    if (esc) considerar_decls(en, &s, en->funcoes_decls, en->n_funcoes_decls, arquivo);
    if (esc && !a) {
        for (const BuiltinDef *b = BUILTINS; b->nome; b++) considerar(en, &s, b->nome);
        const Arquivo *atual = &en->arquivos[arquivo];
        for (int i = 0; i < atual->n_apelidos; i++) considerar(en, &s, atual->apelidos[i].nome);
    }
    considerar_decls(en, &s, en->decls_tipos, en->n_decls_tipos, arquivo);
    if (!a) considerar_varios(en, &s, esc ? VALORES : TIPOS);
    if (sozinho) considerar_varios(en, &s, INSTRUCOES);
    if (!a || !s.achado) return s.achado;
    size_t tam = (size_t)(ponto - nome) + strlen(s.achado) + 2;
    char *r = xmalloc(en, tam);
    snprintf(r, tam, "%.*s.%s", (int)(ponto - nome), nome, s.achado);
    return r;
}
/* campo ou, se 'metodos', também método de um 'tipo' ou interface */
static const char *parecido_no_tipo(Enlace *en, const Node *tdecl, const char *nome, int metodos) {
    Sugestao s = procurar_parecido(nome);
    for (int i = 0; tdecl && i < tdecl->names_len; i++) considerar(en, &s, tdecl->names[i]);
    if (tdecl && metodos && tdecl->tipo == ND_INTERFACE_DECL) for (int i = 0; i < tdecl->list_len; i++) considerar(en, &s, tdecl->list[i]->str);
    for (int i = 0; tdecl && metodos && i < en->n_metodos_decls; i++) {
        const Node *m = en->metodos_decls[i];
        if (strcmp(m->dono, tdecl->str) == 0 && !(m->bval && m->arquivo != en->arquivo_atual)) considerar(en, &s, nome_simples(m->str));
    }
    return s.achado;
}
/* o nome visível em 'esc' que só difere no acento, ou NULL */
static const char *mesmo_sem_acento(EscopoTipo *e, const char *nome) {
    for (; e; e = e->pai) for (int i = 0; i < e->len; i++) if (so_muda_acento(e->nomes[i], nome)) return e->nomes[i];
    return NULL;
}
/* 'tipo' com esse nome declarado no arquivo em conferência */
static int tipo_do_arquivo(Enlace *en, const char *nome) {
    passo(en, NULL);
    for (int i = 0; i < en->n_decls_tipos; i++) {
        const Node *d = en->decls_tipos[i];
        if (d->arquivo == en->arquivo_atual && strcmp(nome_simples(d->str), nome) == 0) return 1;
    }
    return 0;
}
/* o que se sabe do tipo de um símbolo */
static void simbolo_tipo(Enlace *en, int simbolo, Tipo *t) {
    if (!simbolo || !t || (t->base == TB_DESCONHECIDO && !t->aberto)) return;
    Simbolo *s = &en->simbolos[simbolo - 1];
    if (!s->visto) s->visto = t;
}
/* só no fim, quando os tipos em aberto já foram definidos pelo uso */
static void escrever_tipos_dos_simbolos(Enlace *en) {
    for (int i = 0; i < en->n_simbolos; i++) {
        Simbolo *s = &en->simbolos[i];
        Tipo *t = s->visto;
        if (!t || t->base == TB_DESCONHECIDO) continue;
        s->tipo = xstrdup(en, tipo_nome_legivel(en, t));
        Node *decl = t->base == TB_NOMEADO ? achar_tipo_decl(en, t->nome) : NULL;
        if (decl) s->simbolo_do_tipo = decl->simbolo;
    }
}
/* define uma variável escrita pelo usuário; recusa a que só difere no acento de outra visível e a
   que tem o nome de um 'tipo', porque 'Nome(...)' ficaria ambíguo */
static void declarar_variavel(Enlace *en, EscopoTipo *esc, const char *nome, Tipo *t, Lugar onde, int simbolo) {
    const char *outro = esc_buscar(esc, nome) ? NULL : mesmo_sem_acento(esc, nome);
    if (tipo_do_arquivo(en, nome)) erro_tipo(en, "E3017", onde, "'%s' é o nome de um tipo; escolha outro nome para a variável", nome);
    if (eh_tag_construtora(nome)) erro_tipo(en, "E3018", onde, "'%s' é um construtor da linguagem; escolha outro nome para a variável", nome);
    if (outro) erro_tipo(en, "E3001", onde, "já existe '%s'; '%s' só muda o acento", outro, nome);
    if (!simbolo) simbolo = criar_simbolo(en, "variavel", nome, onde, 0);
    simbolo_tipo(en, simbolo, t);
    if (simbolo) en->simbolos[simbolo - 1].ate = esc->fim;
    esc_definir(en, esc, nome, t, simbolo);
}

static int tipo_eh_numerico(Tipo *t) { return t && (t->base == TB_INT || t->base == TB_DECIMAL); }

/* ---------------- tipos em aberto ----------------
   Em 'var p := Pilha([])', o T ainda não se sabe: fica em aberto, e o primeiro uso que diga qual é (um
   argumento, uma atribuição, um 'retornar') o define dali em diante. O próprio Tipo é alterado, e quem já
   apontava para ele vê o resultado. Dois abertos que se encontram entram no mesmo anel. */

/* Tipos se dividem: um programa curto pode montar um tipo que, escrito por extenso, seria enorme. Passado
   este limite, a resposta é a que não acusa nada. */
#define MAX_PASSOS_TIPO 5000

static Tipo *tipo_aberto(Enlace *en) { Tipo *t = tipo_new(en, TB_DESCONHECIDO); t->aberto = 1; return t; }

static int no_mesmo_anel(Tipo *a, Tipo *b) {
    Tipo *t = a;
    do { if (t == b) return 1; t = t->iguais; } while (t && t != a);
    return 0;
}
static int tipo_contem(Tipo *t, Tipo *aberto, int *passos) {
    if (!t) return 0;
    if (++*passos > MAX_PASSOS_TIPO) return 1;
    if (t->aberto) return no_mesmo_anel(t, aberto);
    if (tipo_contem(t->p1, aberto, passos) || tipo_contem(t->p2, aberto, passos)) return 1;
    for (int i = 0; (t->base == TB_NOMEADO || t->base == TB_FUNCAO) && i < t->n_args; i++) if (tipo_contem(t->args[i], aberto, passos)) return 1;
    return 0;
}
/* O limite vem de uma anotação, e vale para o valor que passou por ela. Um valor recém-criado, que ninguém mais
   usa, é flexível: pode ser guardado onde há limite, e se ajusta. */
typedef enum {
    AFROUXAR,         /* o que tem limite, ou é número, fica flexível: o tipo de T, descoberto por um uso */
    AFROUXAR_ITENS,   /* o mesmo, sem entrar em outra lista ou 'tipo', que continua dividida: uma fatia */
    AFROUXAR_LIVRES,  /* só o que não tem limite: uma cópia completa */
    FIRMAR,           /* nada flexível: o tipo de uma variável sem anotação. Ela pode receber depois uma função
                         com outros parâmetros, então de uma função só se sabe que é uma, se o tipo não foi escrito */
    FIRMAR_FIXO       /* o mesmo, para uma variável que nunca recebe outro valor */
} Refeito;
static Tipo *refazer(Enlace *en, Tipo *t, Refeito modo, int *passos) {
    if (!t || t->aberto || ++*passos > MAX_PASSOS_TIPO) return t;
    if (t->base == TB_FUNCAO) return modo == AFROUXAR_LIVRES || modo == FIRMAR_FIXO || t->onde.linha || !t->n_args ? t : tipo_new(en, TB_FUNCAO);
    if (t->base == TB_INT || t->base == TB_DECIMAL) {
        if (modo == AFROUXAR_LIVRES && t->precisao) return t;
        if (!t->precisao && t->flexivel == (modo < FIRMAR)) return t;
        if (modo >= FIRMAR && t->precisao) return t;
        Tipo *r = tipo_new(en, t->base);
        r->flexivel = modo < FIRMAR;
        return r;
    }
    if (modo == AFROUXAR_ITENS && (t->base == TB_LISTA || t->base == TB_NOMEADO)) return t;
    if (modo < FIRMAR && t->base == TB_TAREFA) return t;   /* uma cópia dela é a mesma execução */
    Tipo *p1 = t->n_args ? NULL : refazer(en, t->p1, modo, passos), *p2 = t->n_args ? NULL : refazer(en, t->p2, modo, passos);
    Tipo **args = NULL; int n = 0, mudou = !t->n_args && (p1 != t->p1 || p2 != t->p2);
    for (int i = 0; i < t->n_args; i++) {
        list_add(en, (Node ***)&args, &n, (Node *)refazer(en, t->args[i], modo, passos));
        if (args[i] != t->args[i]) mudou = 1;
    }
    if (!mudou) { xfree(en, args); return t; }
    Tipo *r = tipo_new(en, t->base);
    *r = *t;
    r->args = args; r->canonico = NULL; r->campos = NULL;
    r->p1 = t->n_args ? (t->p1 ? args[0] : NULL) : p1;
    r->p2 = t->n_args ? (t->p2 ? args[1] : NULL) : p2;
    r->limitado = modo == AFROUXAR ? 0 : t->limitado;
    return r;
}
/* Lista<item>; item NULL: não se sabe */
static Tipo *lista_de(Enlace *en, Tipo *item) {
    Tipo *r = tipo_new(en, TB_LISTA);
    r->p1 = item;
    if (item) { list_add(en, (Node ***)&r->args, &r->n_args, (Node *)item); r->limitado = item->limitado; }
    return r;
}
static Tipo *tipo_refeito(Enlace *en, Tipo *t, Refeito modo) { int passos = 0; return refazer(en, t, modo, &passos); }

/* a e b precisam ser iguais, e um dos dois não é conhecido */
static void fixar_tipo(Enlace *en, Tipo *a, Tipo *b) {
    if (!a->aberto) { Tipo *t = a; a = b; b = t; }
    if (!a->aberto || (b->base == TB_DESCONHECIDO && !b->aberto)) return;
    if (b->aberto) {
        if (no_mesmo_anel(a, b)) return;
        Tipo *depois_de_a = a->iguais ? a->iguais : a;
        a->iguais = b->iguais ? b->iguais : b;
        b->iguais = depois_de_a;
        return;
    }
    int passos = 0;
    if (tipo_contem(b, a, &passos)) return;   /* uma pilha dentro dela mesma: sem tipo que se possa escrever */
    b = tipo_refeito(en, b, AFROUXAR);
    for (Tipo *t = a, *proximo; t; t = proximo) {
        proximo = t->iguais;
        *t = *b;
    }
}
/* 'guarda': o valor passa a ser usado como 'esperado'. Os tipos em aberto se definem, e os limites contam.
   'dentro': é o que uma lista ou um 'tipo' contém, que outra variável pode alterar. */
typedef struct Suposto { Node *contrato; const char *tipo; int nivel; struct Suposto *ant; } Suposto;
/* 'exato': o limite precisa já ser o mesmo, porque ninguém o aplicará depois */
typedef struct { int guarda, passos, exato; Suposto *supostos; } Encontro;

static Node *achar_interface(Enlace *en, const Tipo *t) {
    Node *d = t && t->base == TB_NOMEADO ? achar_tipo_decl(en, t->nome) : NULL;
    return d && d->tipo == ND_INTERFACE_DECL ? d : NULL;
}
/* a interface que o T da função ou do tipo em conferência precisa cumprir, ou NULL */
static Tipo *exigencia_de(Enlace *en, const Tipo *t) {
    Node *decls[] = { en->funcao_atual, en->tipo_do_metodo };
    for (int k = 0; k < 2 && t && t->base == TB_PARAM; k++)
        for (int i = 0; decls[k] && i < decls[k]->n_genericos; i++)
            if (strcmp(decls[k]->genericos[i], t->nome) == 0) return decls[k]->exigencias[i];
    return NULL;
}
static int cumpre(Enlace *en, Tipo *contrato, Node *di, Tipo *real, Encontro *e, Node **falta, Tipo **tem, Tipo **pede);
static int tipos_combinam(Enlace *en, Tipo *esperado, Tipo *real, Encontro *e, int dentro) {
    if (!esperado || !real || esperado == real || ++e->passos > MAX_PASSOS_TIPO) return 1;
    if (esperado->base == TB_DESCONHECIDO || real->base == TB_DESCONHECIDO) {
        if (e->guarda) fixar_tipo(en, esperado, real);
        return 1;
    }
    if (real->base == TB_PARAM && esperado->base != TB_PARAM) {   /* de T só se sabe a interface que ele cumpre */
        Tipo *exigida = dentro ? NULL : exigencia_de(en, real);
        return exigida ? tipos_combinam(en, esperado, exigida, e, 0) : 0;
    }
    if (esperado->base != real->base) return 0;
    if (esperado->precisao && e->guarda && dentro && (!real->flexivel || e->exato))
        return esperado->precisao == real->precisao && esperado->escala == real->escala;
    if (esperado->base == TB_PARAM) return strcmp(esperado->nome, real->nome) == 0;
    if (esperado->base == TB_NOMEADO) {
        if (strcmp(esperado->nome, real->nome) != 0) {
            Node *di = achar_interface(en, esperado);
            if (!e->guarda) return di || achar_interface(en, real);
            /* uma lista de Cliente não serve de lista de uma interface: por ela, entraria outro tipo */
            return di && !dentro && cumpre(en, esperado, di, real, e, NULL, NULL, NULL);
        }
        for (int i = 0; i < esperado->n_args && i < real->n_args; i++)
            if (!tipos_combinam(en, esperado->args[i], real->args[i], e, 1)) return 0;
        return 1;
    }
    if (esperado->base == TB_FUNCAO) {
        if (!e->guarda || !esperado->n_args || !real->n_args) return 1;
        int dados = esperado->n_args - 1, recebe = real->n_args - 1;
        if (dados < real->minimos || (dados > recebe && !real->variadico)) return 0;
        for (int i = 0; i < dados; i++)   /* ela vai receber o que 'esperado' promete */
            if (!tipos_combinam(en, real->args[1 + (i < recebe ? i : recebe - 1)], esperado->args[1 + i], e, 0)) return 0;
        return tipos_combinam(en, esperado->args[0], real->args[0], e, 0);
    }
    if (esperado->base == TB_LISTA) dentro = 1;
    if (esperado->base == TB_TAREFA && esperado->p1 && esperado->p1->limitado) {   /* o resultado ainda não existe para ser ajustado */
        int antes = e->exato;
        e->exato = 1;
        int serve = tipos_combinam(en, esperado->p1, real->p1, e, 1);
        e->exato = antes;
        return serve;
    }
    return tipos_combinam(en, esperado->p1, real->p1, e, dentro) && tipos_combinam(en, esperado->p2, real->p2, e, dentro);
}
/* compatibilidade "frouxa": DESCONHECIDO casa com qualquer coisa (não bloqueia
   quando a inferência não sabe o tipo exato — evita falsos positivos) */
static int tipos_compativeis(Enlace *en, Tipo *esperado, Tipo *real) { return tipos_combinam(en, esperado, real, &(Encontro){ .guarda = 1 }, 0); }
/* o mesmo, para comparações: 'p.topo() == 1' não diz o que a pilha guarda */
static int tipos_comparaveis(Enlace *en, Tipo *a, Tipo *b) { return tipos_combinam(en, a, b, &(Encontro){0}, 0); }

/* Quanto vale cada parâmetro em um uso: os do tipo e os da função ou do método, trocados de uma vez só, porque
   o valor de um pode ter, no lugar da chamada, o mesmo nome de outro. args NULL: ninguém disse quais são. */
typedef struct { Node *decl[2]; Tipo **args[2]; } Troca;

/* O tipo 't', escrito na declaração de um tipo, função ou método, com os parâmetros trocados */
static Tipo *trocar_params(Enlace *en, Tipo *t, const Troca *troca) {
    if (!t) return t;
    if (t->base == TB_PARAM) {
        for (int k = 0; k < 2; k++)
            for (int i = 0; troca->decl[k] && i < troca->decl[k]->n_genericos; i++)
                if (strcmp(troca->decl[k]->genericos[i], t->nome) == 0) return troca->args[k] ? troca->args[k][i] : tipo_new(en, TB_DESCONHECIDO);
        return t;
    }
    Tipo *r = t;
    for (int i = 0; i < t->n_args; i++) {
        Tipo *novo = trocar_params(en, t->args[i], troca);
        if (novo == t->args[i]) continue;
        if (r == t) {
            r = tipo_new(en, t->base);
            *r = *t;
            r->args = xmalloc(en, (size_t)t->n_args * sizeof(Tipo *));
            memcpy(r->args, t->args, (size_t)t->n_args * sizeof(Tipo *));
            r->canonico = NULL; r->campos = NULL;
        }
        r->args[i] = novo;
        if (i == 0 && t->p1) r->p1 = novo;
        if (i == 1 && t->p2) r->p2 = novo;
        r->limitado |= novo->limitado;
    }
    return r;
}

static Tipo **params_abertos(Enlace *en, Node *decl);
static Tipo **args_do_tipo(Tipo *t, Node *decl);
static Tipo *sem_limite(Enlace *en, Tipo *t);
static Tipo *tipo_da_funcao(Enlace *en, Node *f, int pula, const Troca *troca, Tipo *devolve);

/* o que é 'privado' de um arquivo não conta para uma interface, que pode estar em qualquer outro */
static Node *metodo_publico(Enlace *en, const char *tipo, const char *nome) { Node *m = achar_metodo(en, tipo, nome); return m && m->bval ? NULL : m; }
/* O tipo 'real' tem todos os métodos da interface? Se não, *falta é o primeiro que não serve; *tem, como ele é em
   'real', ou NULL; e *pede, como devia ser. */
static int cumpre(Enlace *en, Tipo *contrato, Node *di, Tipo *real, Encontro *e, Node **falta, Tipo **tem, Tipo **pede) {
    Node *dr = achar_tipo_decl(en, real->nome);
    if (!dr) return 1;   /* tipo que não existe: já é outro erro */
    int nivel = e->supostos ? e->supostos->nivel + 1 : 0;
    if (nivel > 40) return 1;
    /* métodos que falam da própria interface: enquanto se confere, supõe-se que sim */
    for (Suposto *s = e->supostos; s; s = s->ant) if (s->contrato == di && strcmp(s->tipo, real->nome) == 0) return 1;
    Suposto este = { di, real->nome, nivel, e->supostos };
    int ok = 1;
    Troca da_interface = { { di }, { args_do_tipo(contrato, di) } };
    e->supostos = &este;
    for (int i = 0; ok && i < di->list_len; i++) {
        Node *quer = di->list[i], *m = NULL;
        Tipo *mt = NULL, *qt = tipo_da_funcao(en, quer, 0, &da_interface, quer->tipo1);
        for (int k = 0; dr->tipo == ND_INTERFACE_DECL && k < dr->list_len; k++) if (strcmp(dr->list[k]->str, quer->str) == 0) m = dr->list[k];
        if (dr->tipo != ND_INTERFACE_DECL) m = metodo_publico(en, real->nome, quer->str);
        for (int k = 0; k < dr->names_len; k++) if (strcmp(dr->names[k], quer->str) == 0) m = NULL;   /* na chamada, vale o campo */
        if (m && (dr->tipo == ND_INTERFACE_DECL || m->names_len)) {
            int pula = dr->tipo != ND_INTERFACE_DECL;
            Troca do_tipo = { { dr, m }, { args_do_tipo(real, dr), params_abertos(en, m) } };
            mt = tipo_da_funcao(en, m, pula, &do_tipo, m->tipo1);
            ok = (!quer->tipo1 || m->tipo1) && tipos_combinam(en, qt, mt, e, 0) &&
                 (!pula || tipos_combinam(en, trocar_params(en, m->tipos_lista[0], &do_tipo), real, e, 0));
        } else ok = 0;
        if (!ok && falta) { *falta = quer; *tem = mt; *pede = qt; }
    }
    e->supostos = este.ant;
    return ok;
}
/* em execução: 'contrato' é uma interface que o tipo chamado 'nome' cumpre? */
int tipo_cumpre(Enlace *en, Tipo *contrato, char *nome) {
    Node *di = achar_interface(en, contrato);
    return di && cumpre(en, contrato, di, &(Tipo){ .base = TB_NOMEADO, .nome = nome }, &(Encontro){ .guarda = 1 }, NULL, NULL, NULL);
}
/* em execução: o tipo do campo 'i' de um valor do tipo 't', declarado por 'decl' */
Tipo *tipo_do_campo(Enlace *en, Node *decl, int i, Tipo *t) {
    return trocar_params(en, decl->tipos_lista[i], &(Troca){ { decl }, { t->n_args == decl->n_genericos ? t->args : NULL } });
}
/* os parâmetros de um valor do tipo 't', declarado por 'decl', que falta se a declaração tem erro de escrita */
static Tipo **args_do_tipo(Tipo *t, Node *decl) { return decl && t->n_args && t->n_args == decl->n_genericos ? t->args : NULL; }

/* um tipo em aberto para cada parâmetro de 'decl', que os argumentos definem */
static Tipo **params_abertos(Enlace *en, Node *decl) {
    Tipo **args = NULL;
    for (int i = 0, n = 0; i < decl->n_genericos; i++) list_add(en, (Node ***)&args, &n, (Node *)tipo_aberto(en));
    return args;
}

/* Decide o que é um nome que o leitor não tinha como saber. Em um método de 'dono', 'T' é o parâmetro do tipo. 'Tarefa' é o tipo
   da linguagem, a não ser que o arquivo em conferência declare outro com esse nome. */
static void resolver_nomes(Enlace *en, Tipo *t, Node *dono) {
    if (!t) return;
    for (int i = 0; dono && t->base == TB_NOMEADO && !t->n_args && i < dono->n_genericos; i++)
        if (strcmp(dono->genericos[i], t->nome) == 0) t->base = TB_PARAM;
    if (t->base == TB_NOMEADO && strcmp(t->nome, "Tarefa") == 0) {
        Node *decl = achar_tipo_decl(en, t->nome);
        if (!decl || decl->arquivo != en->arquivo_atual) { t->base = TB_TAREFA; t->p1 = t->n_args ? t->args[0] : NULL; }
    }
    for (int i = 0; i < t->n_args; i++) resolver_nomes(en, t->args[i], dono);
}

/* o tipo do valor lido de uma variável ou campo: o limite escrito na anotação vale para o que é guardado
   ali, e não acompanha o valor */
static Tipo *sem_limite(Enlace *en, Tipo *t) { return t && t->precisao ? tipo_new(en, t->base) : t; }

static void dizer_arquivo(char *out, const char *arquivo) {
    size_t len = strlen(out);
    if (arquivo) snprintf(out + len, TAM_NOME_TIPO - len, " (%s)", arquivo);
}
/* acrescenta a 'out' o tipo como se escreve no código, sem o apelido; o que não se sabe, ou está fundo demais, vira "..." */
static void escrever_tipo(Enlace *en, char *out, Tipo *t, int nivel) {
    char com_limite[24];
    const char *nome = "...", *arquivo = NULL;
    Tipo *p1 = NULL, *p2 = NULL;
    if (t && nivel < 5 && t->base == TB_FUNCAO && t->n_args) {
        size_t n = strlen(out);
        snprintf(out + n, TAM_NOME_TIPO - n, "func(");
        for (int i = 1; i < t->n_args; i++) {
            n = strlen(out);
            snprintf(out + n, TAM_NOME_TIPO - n, "%s%s", i > 1 ? ", " : "", t->variadico && i == t->n_args - 1 ? "..." : "");
            escrever_tipo(en, out, t->args[i], nivel + 1);
        }
        n = strlen(out);
        int devolve = t->args[0] && t->args[0]->base != TB_DESCONHECIDO;
        snprintf(out + n, TAM_NOME_TIPO - n, devolve ? ") -> " : ")");
        if (devolve) escrever_tipo(en, out, t->args[0], nivel + 1);
        return;
    }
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
        case TB_TAREFA: nome = "Tarefa"; p1 = t->p1; break;
        case TB_FUNCAO: nome = "Funcao"; break;
        case TB_NOMEADO: nome = nome_simples(t->nome); arquivo = arquivo_do_tipo(en, t->nome); break;
        case TB_PARAM: nome = t->nome; break;
        default: break;
    }
    int nomeado = nome[0] != '.' && t->base == TB_NOMEADO && t->n_args;
    int composto = nomeado || (nome[0] != '.' && (t->base == TB_LISTA || t->base == TB_OPCIONAL || t->base == TB_RESULTADO || t->base == TB_TAREFA));
    size_t len = strlen(out);
    snprintf(out + len, TAM_NOME_TIPO - len, "%s%s", nome, composto ? "<" : "");
    if (!composto) { dizer_arquivo(out, arquivo); return; }
    escrever_tipo(en, out, nomeado ? t->args[0] : p1, nivel + 1);
    for (int i = 1; nomeado && i < t->n_args; i++) {
        len = strlen(out); snprintf(out + len, TAM_NOME_TIPO - len, ", ");
        escrever_tipo(en, out, t->args[i], nivel + 1);
    }
    if (t->base == TB_RESULTADO) {
        len = strlen(out); snprintf(out + len, TAM_NOME_TIPO - len, ", ");
        escrever_tipo(en, out, p2, nivel + 1);
    }
    len = strlen(out); snprintf(out + len, TAM_NOME_TIPO - len, ">");
    dizer_arquivo(out, arquivo);
}
/* o texto vale como diz texto_de_tipo() */
const char *tipo_nome_legivel(Enlace *en, Tipo *t) {
    if (!t || t->base == TB_DESCONHECIDO) return "desconhecido";
    char *out = texto_de_tipo(en);
    out[0] = 0;
    escrever_tipo(en, out, t, 0);
    return out;
}

/* final da mensagem, quando 'esperado' é uma interface; vale até a próxima chamada */
static const char *porque(Enlace *en, Tipo *esperado, Tipo *real) {
    Node *di = achar_interface(en, esperado), *falta = NULL;
    Tipo *tem = NULL, *pede = NULL;
    en->texto_porque[0] = 0;
    if (real && real->base == TB_PARAM && exigencia_de(en, real)) real = exigencia_de(en, real);
    if (di && real && real->base == TB_NOMEADO) {
        cumpre(en, esperado, di, real, &(Encontro){ .guarda = 1 }, &falta, &tem, &pede);
        if (falta && tem) snprintf(en->texto_porque, sizeof en->texto_porque, "; '%s' é %s, e precisa ser %s", falta->str, tipo_nome_legivel(en, tem), tipo_nome_legivel(en, pede));
        else if (falta && achar_metodo(en, real->nome, falta->str) && !metodo_publico(en, real->nome, falta->str))
            snprintf(en->texto_porque, sizeof en->texto_porque, "; o método '%s' é privado", falta->str);
        else if (falta) snprintf(en->texto_porque, sizeof en->texto_porque, "; falta o método '%s', que é %s", falta->str, tipo_nome_legivel(en, pede));
    } else if (esperado && real && esperado->base == TB_LISTA && real->base == TB_LISTA && achar_interface(en, esperado->p1) && real->p1 && tipos_compativeis(en, esperado->p1, real->p1))
        snprintf(en->texto_porque, sizeof en->texto_porque, "; por ela, poderia entrar outro tipo. Uma função que declara <T: %s> e recebe Lista<T> aceita as duas", nome_mostrado(en, esperado->p1->nome));
    return en->texto_porque;
}

/* um valor do tipo 't' tem ou pode ter, em qualquer nível, uma função (1) ou uma tarefa (2)? Uma interface não diz: só ao executar */
typedef struct Visitado { Node *decl; struct Visitado *ant; } Visitado;
static int nao_copiavel(Enlace *en, Tipo *t, Visitado *abertos, int *passos) {
    if (!t || ++*passos > MAX_PASSOS_TIPO) return 0;
    if (t->base == TB_FUNCAO) return 1;
    if (t->base == TB_TAREFA) return 2;
    int achou = nao_copiavel(en, t->p1, abertos, passos);
    if (!achou) achou = nao_copiavel(en, t->p2, abertos, passos);
    for (int i = 0; !achou && i < t->n_args; i++) achou = nao_copiavel(en, t->args[i], abertos, passos);
    if (achou) return achou;
    Node *decl = t->base == TB_NOMEADO ? achar_tipo_decl(en, t->nome) : NULL;
    int nivel = 0;
    for (Visitado *a = abertos; a; a = a->ant) if (a->decl == decl || ++nivel > 100) return 0;
    Visitado este = { decl, abertos };
    for (int i = 0; decl && !achou && i < decl->names_len; i++) achou = nao_copiavel(en, decl->tipos_lista[i], &este, passos);
    return achou;
}
static int eh_funcao(Tipo *t) { return t && t->base == TB_FUNCAO; }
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
    resolver_nomes(en, t[0], en->tipo_do_metodo);
    if (j > 0 && t[0]->onde.linha == t[-1]->onde.linha && t[0]->onde.coluna == t[-1]->onde.coluna) return;
    checar_tipo_existe(en, *t);
}
/* cada T de 'decl' que tem uma exigência a cumpre? */
static void checar_exigencias(Enlace *en, Node *decl, const Troca *troca, Tipo **args, Lugar onde) {
    for (int i = 0; args && i < decl->n_genericos; i++) {
        if (!decl->exigencias[i] || !tipo_conhecido(args[i])) continue;
        Tipo *exigida = trocar_params(en, decl->exigencias[i], troca);
        if (!tipos_compativeis(en, exigida, args[i]))
            erro_tipo(en, "E4034", onde, "'%s' de '%s' precisa cumprir %s, e %s não cumpre%s", decl->genericos[i], nome_mostrado(en, decl->str),
                      tipo_nome_legivel(en, exigida), tipo_nome_legivel(en, args[i]), porque(en, exigida, args[i]));
    }
}
/* confere os nomes de tipo escritos numa anotação */
static void checar_tipo_existe(Enlace *en, Tipo *t) {
    if (!t) return;
    resolver_nomes(en, t, en->tipo_do_metodo);
    Node *decl = t->base == TB_NOMEADO ? achar_tipo_escrito(en, t->nome, en->arquivo_atual) : NULL;
    if (decl) usar_simbolo(en, decl->simbolo, t->onde);
    int funcao = t->base == TB_NOMEADO && strcmp(t->nome, "Funcao") == 0;   /* escrito 'Funcao<...>' */
    if (t->base == TB_NOMEADO && !funcao && !decl) {
        Node *dono = NULL;
        for (int i = 0; i < en->n_decls_tipos && !dono; i++)
            for (int k = 0; en->decls_tipos[i]->arquivo == en->arquivo_atual && k < en->decls_tipos[i]->n_genericos; k++)
                if (strcmp(en->decls_tipos[i]->genericos[k], t->nome) == 0) dono = en->decls_tipos[i];
        if (dono) erro_tipo(en, "E3021", t->onde, "'%s' só vale na declaração de '%s' e nos métodos dele", t->nome, nome_mostrado(en, dono->str));
        else erro_tipo(en, "E3002", t->onde, "tipo não existe: '%s'%s", como_escrito(t->nome),
                       voce_quis_dizer(en, parecido_visivel(en, NULL, t->nome, 0)));
    }
    int cabem = decl ? decl->n_genericos : t->base == TB_RESULTADO ? 2 : t->base == TB_LISTA || t->base == TB_OPCIONAL || t->base == TB_TAREFA ? 1 : funcao ? 0 : t->n_args;
    if (t->n_args > cabem || (decl && t->n_args && t->n_args < cabem)) {
        if (cabem) erro_tipo(en, "E4030", t->onde, "'%s' recebe %d tipo(s) entre '<' e '>', mas há %d", nome_mostrado(en, t->nome), cabem, t->n_args);
        else erro_tipo(en, "E4031", t->onde, "'%s' não recebe tipos entre '<' e '>'", nome_mostrado(en, t->nome));
    }
    Tipo **dentro = t->args;
    for (int i = 0; i < t->n_args; i++) {
        checar_tipo_existe(en, dentro[i]);
        if (t->base == TB_FUNCAO && dentro[i]->precisao)
            erro_tipo(en, "E4028", dentro[i]->onde, "%s não pode ser usado em um tipo de função; use %s", tipo_nome_legivel(en, dentro[i]),
                      dentro[i]->base == TB_INT ? "inteiro" : "decimal");
        else if (decl && decl->tipo == ND_INTERFACE_DECL && dentro[i]->limitado)
            erro_tipo(en, "E4036", dentro[i]->onde, "%s não pode ser usado em uma interface: o limite é de cada tipo que a cumpre", tipo_nome_legivel(en, dentro[i]));
    }
    if (decl && t->n_args == cabem) checar_exigencias(en, decl, &(Troca){ { decl }, { t->args } }, t->args, t->onde);
}

/* Confere os argumentos de uma chamada contra os parâmetros de 'decl' (função, método ou
   campos de um 'tipo'), do mesmo jeito que chamar_funcao os distribui. 'pula' é 1 em método:
   o primeiro parâmetro é a instância. */
static void checar_argumentos(Enlace *en, Node *n, EscopoTipo *esc, Node *decl, int pula, const char *oque, const char *nome, const Troca *troca) {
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
                          voce_quis_dizer(en, parecido_em(en, decl->names + pula, n_fixos - pula, argnome)));
                nomeado_errado = 1;
                checar_expr(en, n->list[i], esc);
                continue;
            }
            if (decl->simbolo_nomes) usar_simbolo(en, decl->simbolo_nomes + idx, n->names_onde[i]);
        } else if (pos < n_fixos) idx = pos++;
        else if (decl->variadico) idx = n_fixos;
        else { sobras++; checar_expr(en, n->list[i], esc); continue; }
        if (idx < n_fixos) {
            if (preenchido[idx]) erro_tipo(en, "E5001", n->list[i]->onde, "'%s' de '%s' informado duas vezes", decl->names[idx], nome);
            preenchido[idx] = 1;
        }
        Tipo *esperado = trocar_params(en, decl->tipos_lista[idx], troca);
        Tipo *arg = checar_esperando(en, n->list[i], esc, esperado);
        if (!tipos_compativeis(en, esperado, arg))
            erro_tipo(en, "E5002", n->list[i]->onde, "'%s' de '%s' espera %s, recebeu %s%s",
                      decl->names[idx], nome, tipo_nome_legivel(en, esperado), tipo_nome_legivel(en, arg), porque(en, esperado, arg));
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
    xfree(en, preenchido);
}

/* ---------------- funções como valores ---------------- */

/* O tipo de uma função, ou de um método sem a instância ('pula' 1). 'devolve' NULL: não se sabe. */
static Tipo *tipo_da_funcao(Enlace *en, Node *f, int pula, const Troca *troca, Tipo *devolve) {
    Tipo *r = tipo_new(en, TB_FUNCAO);
    list_add(en, (Node ***)&r->args, &r->n_args, (Node *)(devolve ? trocar_params(en, sem_limite(en, devolve), troca) : tipo_new(en, TB_DESCONHECIDO)));
    for (int i = pula; i < f->names_len; i++) {
        list_add(en, (Node ***)&r->args, &r->n_args, (Node *)trocar_params(en, sem_limite(en, f->tipos_lista[i]), troca));
        r->minimos += !(f->defaults && f->defaults[i]) && !(f->variadico && i == f->names_len - 1);
    }
    r->variadico = f->variadico;
    return r;
}
static Tipo *tipo_da_embutida(Enlace *en, const BuiltinDef *b) {
    Tipo *r = tipo_new(en, TB_FUNCAO), *nenhum[8] = {0};
    if (b->params[0] == '*') return r;
    int maximo = 0;
    r->minimos = (int)strcspn(b->params, "|");
    list_add(en, (Node ***)&r->args, &r->n_args, NULL);
    for (const char *p = b->params; *p; p++) {
        if (*p == '|') continue;
        maximo++;
        Tipo *t = *p == 'l' ? lista_de(en, NULL) : tipo_new(en, *p == 'i' ? TB_INT : *p == 't' ? TB_TEXTO : *p == 'd' ? TB_DATA : *p == 'T' ? TB_TAREFA : TB_DESCONHECIDO);
        list_add(en, (Node ***)&r->args, &r->n_args, (Node *)t);
    }
    Tipo *menos = b->checar(en, nenhum, r->minimos), *mais = b->checar(en, nenhum, maximo);
    r->args[0] = menos && mais && menos->base == mais->base ? menos : tipo_new(en, TB_DESCONHECIDO);
    return r;
}
/* a chamada de um valor do tipo 'f'; devolve o tipo do resultado */
static Tipo *checar_chamada_de_valor(Enlace *en, Node *n, Tipo **args, Tipo *f) {
    if (!f->n_args) return tipo_new(en, TB_DESCONHECIDO);
    for (int i = 0; i < n->list_len; i++)
        if (n->names && n->names[i]) {
            if (f->onde.linha) erro_tipo(en, "E5020", n->list[i]->onde, "uma função guardada como %s não aceita argumento nomeado", tipo_nome_legivel(en, f));
            return f->args[0];
        }
    int recebe = f->n_args - 1;
    if (n->list_len < f->minimos || (n->list_len > recebe && !f->variadico))
        erro_tipo(en, "E5018", n->onde, "%s não pode ser chamada com %d argumento(s)", tipo_nome_legivel(en, f), n->list_len);
    else for (int i = 0; i < n->list_len; i++) {
        Tipo *quer = f->args[1 + (i < recebe ? i : recebe - 1)];
        if (!tipos_compativeis(en, quer, args[i]))
            erro_tipo(en, "E5019", n->list[i]->onde, "o argumento %d de %s recebeu %s", i + 1, tipo_nome_legivel(en, f), tipo_nome_legivel(en, args[i]));
    }
    return sem_limite(en, f->args[0]);
}

/* a variável de onde sai 'x', 'x.campo' ou 'x[i]', se ela é 'fixo'; senão, NULL */
static const char *raiz_fixa(Node *n, EscopoTipo *esc) {
    while (n->tipo == ND_FIELD || n->tipo == ND_INDEX) n = n->a;
    int *fixo = n->tipo == ND_IDENT ? esc_fixo(esc, n->str) : NULL;
    return fixo && *fixo ? n->str : NULL;
}
static void acusar_conteudo_fixo(Enlace *en, const char *nome, Lugar onde) {
    erro_tipo(en, "E4033", onde, "'%s' é fixo, e o que ele guarda não pode ser alterado; copiar(%s) cria outro, que pode", nome, nome);
}

static Tipo *checar_builtin(Enlace *en, Node *n, Tipo **args, const BuiltinDef *b, EscopoTipo *esc) {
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
            case 'T': if (t != TB_TAREFA) quer = "Tarefa"; break;
        }
        if (quer) erro_tipo(en, "E5009", n->list[i]->onde, "argumento %d de '%s' espera %s, recebeu %s", i + 1, b->nome, quer, tipo_nome_legivel(en, args[i]));
    }
    const char *altera = strcmp(b->nome, "adicionar") == 0 || strcmp(b->nome, "remover") == 0 || strcmp(b->nome, "ordenar") == 0 ||
                         strcmp(b->nome, "inverter") == 0 ? raiz_fixa(n->list[0], esc) : NULL;
    if (altera) acusar_conteudo_fixo(en, altera, n->onde);
    if (b->fn == builtin_adicionar && args[0] && args[0]->base == TB_LISTA && !tipos_compativeis(en, args[0]->p1, args[1]))
        erro_tipo(en, "E4003", n->onde, "a lista guarda %s, mas recebeu %s%s", tipo_nome_legivel(en, args[0]->p1), tipo_nome_legivel(en, args[1]), porque(en, args[0]->p1, args[1]));
    if ((b->fn == builtin_minimo || b->fn == builtin_maximo) && !tipos_comparaveis(en, args[0], args[1]))
        erro_tipo(en, "E5010", n->onde, "'%s' precisa de dois números do mesmo tipo — use decimal(x)", b->nome);
    if (b->fn == builtin_copiar) return tipo_refeito(en, args[0], AFROUXAR_LIVRES);
    return b->checar(en, args, nargs);
}

static void checar_args(Enlace *en, Node *n, EscopoTipo *esc, Tipo **args) {
    for (int i = 0; i < n->list_len; i++) args[i] = checar_expr(en, n->list[i], esc);
}
/* 'esperado': o tipo do lugar onde o resultado será guardado, ou NULL */
static Tipo *checar_call(Enlace *en, Node *n, EscopoTipo *esc, Tipo *esperado) {
    if (n->a->tipo == ND_FIELD) {
        Tipo *alvo = checar_expr(en, n->a->a, esc);
        if (exigencia_de(en, alvo)) alvo = exigencia_de(en, alvo);
        Node *tdecl = alvo && alvo->base == TB_NOMEADO ? achar_tipo_decl(en, alvo->nome) : NULL;
        Tipo *campo = NULL;
        if (tdecl) for (int i = 0; i < tdecl->names_len; i++) if (strcmp(tdecl->names[i], n->a->str) == 0) {
            campo = trocar_params(en, tdecl->tipos_lista[i], &(Troca){ { tdecl }, { args_do_tipo(alvo, tdecl) } });
            if (tdecl->simbolo_nomes) usar_simbolo(en, tdecl->simbolo_nomes + i, n->a->onde);
        }
        Tipo **args = alloca((n->list_len + 1) * sizeof(Tipo *));
        if (campo) {
            checar_args(en, n, esc, args);
            if (eh_funcao(campo)) return checar_chamada_de_valor(en, n, args, campo);
            if (tipo_conhecido(campo)) erro_tipo(en, "E5012", n->onde, "valor do tipo %s não pode ser chamado como função", tipo_nome_legivel(en, campo));
        } else if (tipo_conhecido(alvo) && !eh_funcao(alvo)) {
            Node *m = alvo->base == TB_NOMEADO ? achar_metodo(en, alvo->nome, n->a->str) : NULL;
            for (int i = 0; tdecl && tdecl->tipo == ND_INTERFACE_DECL && i < tdecl->list_len; i++) {
                Node *quer = tdecl->list[i];
                if (strcmp(quer->str, n->a->str) != 0) continue;
                usar_simbolo(en, quer->simbolo, n->a->onde);
                Troca troca = { { tdecl }, { args_do_tipo(alvo, tdecl) } };
                for (int k = 0; k < n->list_len; k++)
                    if (n->names && n->names[k]) { erro_tipo(en, "E5021", n->list[k]->onde, "'%s' é chamado pela interface '%s', e não aceita argumento nomeado", quer->str, nome_mostrado(en, alvo->nome)); return tipo_new(en, TB_DESCONHECIDO); }
                checar_argumentos(en, n, esc, quer, 0, "método", quer->str, &troca);
                return quer->tipo1 ? trocar_params(en, quer->tipo1, &troca) : tipo_new(en, TB_DESCONHECIDO);
            }
            if (m) {
                if (m->bval && m->arquivo != en->arquivo_atual)
                    erro_tipo(en, "E3026", n->onde, "o método '%s' de '%s' é privado: só pode ser usado no arquivo dele", m->str, nome_mostrado(en, alvo->nome));
                usar_simbolo(en, m->simbolo, n->a->onde);
                Troca troca = { { tdecl, m }, { args_do_tipo(alvo, tdecl), params_abertos(en, m) } };
                Tipo *self = m->names_len ? trocar_params(en, m->tipos_lista[0], &troca) : NULL;
                if (self && self->n_args && self->base == TB_NOMEADO && strcmp(self->nome, alvo->nome) == 0 && !tipos_compativeis(en, self, alvo))
                    erro_tipo(en, "E5017", n->onde, "método '%s' é só de %s, não de %s", n->a->str, tipo_nome_legivel(en, self), tipo_nome_legivel(en, alvo));
                checar_argumentos(en, n, esc, m, 1, "método", n->a->str, &troca);
                checar_exigencias(en, m, &troca, troca.args[1], n->onde);
                /* o que o método cria com T não passou por anotação nenhuma que tenha limite */
                if (troca.args[0]) {
                    Tipo **soltos = xmalloc(en, (size_t)tdecl->n_genericos * sizeof(Tipo *));
                    for (int k = 0; k < tdecl->n_genericos; k++) soltos[k] = tipo_refeito(en, troca.args[0][k], AFROUXAR);
                    troca.args[0] = soltos;
                }
                return m->tipo1 ? trocar_params(en, m->tipo1, &troca) : tipo_new(en, TB_DESCONHECIDO);
            }
            checar_args(en, n, esc, args);
            erro_tipo(en, "E3004", n->onde, "tipo '%s' não tem campo nem método '%s'%s", tipo_nome_legivel(en, alvo), n->a->str, voce_quis_dizer(en, parecido_no_tipo(en, tdecl, n->a->str, 1)));
        } else checar_args(en, n, esc, args);
        return tipo_new(en, TB_DESCONHECIDO);
    }
    Tipo *alvo = n->a->tipo == ND_IDENT ? NULL : checar_expr(en, n->a, esc);
    Tipo **args = alloca((n->list_len + 1) * sizeof(Tipo *));
    if (n->a->tipo == ND_IDENT) {
        const char *nome = n->a->str;
        if (eh_tag_construtora(nome)) {
            int opcional = strcmp(nome, "Algo") == 0 || strcmp(nome, "Nada") == 0;
            int maximo = strcmp(nome, "Nada") != 0;
            if (n->list_len > maximo) erro_tipo(en, "E5011", n->onde, "'%s' aceita no máximo %d valor(es), recebeu %d", nome, maximo, n->list_len);
            Tipo *r = tipo_new(en, opcional ? TB_OPCIONAL : TB_RESULTADO);
            int erro = strcmp(nome, "Erro") == 0;
            Tipo *quer = esperado && esperado->base == r->base ? erro ? esperado->p2 : esperado->p1 : NULL;
            for (int i = 0; i < n->list_len; i++) args[i] = checar_esperando(en, n->list[i], esc, i ? NULL : quer);
            Tipo *conteudo = n->list_len ? tipo_refeito(en, args[0], AFROUXAR_ITENS) : NULL;
            if (n->list_len && tipo_conhecido(quer) && tipos_compativeis(en, quer, args[0])) conteudo = quer;
            if (erro) r->p2 = conteudo; else r->p1 = conteudo;
            return r;
        }
        Node *decl = achar_tipo_escrito(en, nome, en->arquivo_atual);
        if (decl) {
            usar_simbolo(en, decl->simbolo, n->a->onde);
            if (decl->tipo == ND_INTERFACE_DECL) {
                erro_tipo(en, "E5022", n->onde, "'%s' é uma interface, e não cria valores: chame um tipo que a cumpra", nome_mostrado(en, nome));
                checar_args(en, n, esc, args);
                return tipo_new(en, TB_DESCONHECIDO);
            }
            Tipo *r = tipo_new(en, TB_NOMEADO);
            r->nome = xstrdup(en, nome);
            r->n_args = decl->n_genericos;
            /* em 'var c: Caixa<Forma> = Caixa(...)', o T já se sabe */
            int sabe = esperado && esperado->base == TB_NOMEADO && strcmp(esperado->nome, nome) == 0 && args_do_tipo(esperado, decl);
            for (int i = 0; sabe && i < r->n_args; i++) sabe = tipo_conhecido(esperado->args[i]);
            r->args = sabe ? esperado->args : params_abertos(en, decl);
            if (sabe) r->limitado = esperado->limitado;
            Troca troca = { { decl }, { r->args } };
            checar_argumentos(en, n, esc, decl, 0, "tipo", nome_mostrado(en, nome), &troca);
            if (!sabe) checar_exigencias(en, decl, &troca, r->args, n->onde);   /* o tipo escrito já foi conferido */
            return r;
        }
        usar_simbolo(en, esc_simbolo(esc, nome), n->a->onde);
        notar_uso(esc, nome);
        alvo = esc_buscar(esc, nome);   /* variável local esconde função de mesmo nome */
        if (!alvo) {
            if ((decl = achar_funcao_decl(en, nome))) {
                usar_simbolo(en, decl->simbolo, n->a->onde);
                Troca troca = { { decl }, { params_abertos(en, decl) } };
                checar_argumentos(en, n, esc, decl, 0, "função", nome_mostrado(en, nome), &troca);
                checar_exigencias(en, decl, &troca, troca.args[0], n->onde);
                return decl->tipo1 ? trocar_params(en, decl->tipo1, &troca) : tipo_new(en, TB_DESCONHECIDO);
            }
            const BuiltinDef *b = achar_builtin(nome);
            if (b && b->fn == builtin_adicionar && n->list_len == 2) {
                args[0] = checar_expr(en, n->list[0], esc);
                args[1] = checar_esperando(en, n->list[1], esc, args[0] && args[0]->base == TB_LISTA ? args[0]->p1 : NULL);
            } else checar_args(en, n, esc, args);
            if (b) return checar_builtin(en, n, args, b, esc);
            erro_tipo(en, "E3005", n->onde, "função ou variável não definida: '%s'%s", como_escrito(nome), voce_quis_dizer(en, parecido_visivel(en, esc, nome, 0)));
            return tipo_new(en, TB_DESCONHECIDO);
        }
    }
    checar_args(en, n, esc, args);
    if (eh_funcao(alvo)) return checar_chamada_de_valor(en, n, args, alvo);
    if (tipo_conhecido(alvo)) erro_tipo(en, "E5012", n->onde, "valor do tipo %s não pode ser chamado como função", tipo_nome_legivel(en, alvo));
    return tipo_new(en, TB_DESCONHECIDO);
}

static Tipo *checar_expr_com_limite(Enlace *en, Node *n, EscopoTipo *esc, Tipo *esperado) {
    passo(en, NULL);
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
            if (t) notar_uso(esc, n->str);
            Node *f = t ? NULL : achar_funcao_decl(en, n->str);
            usar_simbolo(en, f ? f->simbolo : esc_simbolo(esc, n->str), n->onde);
            const BuiltinDef *b = t || f ? NULL : achar_builtin(n->str);
            if (!t && !f && !b)
                erro_tipo(en, "E3006", n->onde, "variável não definida: '%s'%s", como_escrito(n->str), voce_quis_dizer(en, parecido_visivel(en, esc, n->str, n->bval)));
            return t ? t : f ? tipo_da_funcao(en, f, 0, &(Troca){ { f }, { params_abertos(en, f) } }, f->tipo1) : b ? tipo_da_embutida(en, b) : tipo_new(en, TB_DESCONHECIDO);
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
                if (!(tipo_eh_numerico(a) && tipo_eh_numerico(b)) && !tipos_comparaveis(en, a, b))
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
            Tipo *elem = NULL, *quer = esperado && esperado->base == TB_LISTA && tipo_conhecido(esperado->p1) ? esperado->p1 : NULL;
            for (int i = 0; i < n->list_len; i++) {
                Tipo *t = checar_esperando(en, n->list[i], esc, quer);
                /* cada item é conferido com o tipo pedido; se já o primeiro não serve, o erro é da lista toda */
                if (quer && (i == 0 || elem == quer) && tipos_compativeis(en, quer, t)) { elem = quer; continue; }
                if (!elem) elem = t;
                else if (tipos_compativeis(en, elem, t)) continue;
                else if (eh_funcao(elem) && eh_funcao(t)) elem = tipo_new(en, TB_FUNCAO);
                else erro_tipo(en, "E4009", n->list[i]->onde, "lista de %s com um item %s%s", tipo_nome_legivel(en, elem), tipo_nome_legivel(en, t), porque(en, elem, t));
            }
            return elem && elem == quer ? esperado : lista_de(en, tipo_refeito(en, elem, AFROUXAR_ITENS));
        }
        case ND_FUNC_LIT: {
            /* corrente com 'esc' (não esc_new(NULL)) porque a closure pode referenciar
               variáveis do escopo que a envolve */
            EscopoTipo *local = esc_new(en, esc, n->fim);
            local->anonima = n;
            n->bval = 1;   /* não usa nada de fora, até prova em contrário */
            checar_corpo(en, n, local);
            return tipo_da_funcao(en, n, 0, &(Troca){0}, n->tipo1 ? n->tipo1 : en->tipo_devolvido);
        }
        case ND_CALL: return checar_call(en, n, esc, esperado);
        case ND_TASK: {
            int antes = en->em_tarefa;
            en->em_tarefa = 1;
            /* com o limite, se a função declara um: é o que o resultado terá */
            Tipo *t = checar_expr_com_limite(en, n->a, esc, esperado && esperado->base == TB_TAREFA ? esperado->p1 : NULL);
            en->em_tarefa = antes;
            Tipo *r = lista_de(en, t);
            r->base = TB_TAREFA;
            return r;
        }
        case ND_FIELD: {
            Tipo *alvo = checar_expr(en, n->a, esc);
            if (alvo && alvo->base == TB_NOMEADO) {
                Node *tdecl = achar_tipo_decl(en, alvo->nome);
                if (tdecl) {
                    for (int i = 0; i < tdecl->names_len; i++)
                        if (strcmp(tdecl->names[i], n->str) == 0) {
                            if (tdecl->simbolo_nomes) usar_simbolo(en, tdecl->simbolo_nomes + i, n->onde);
                            return trocar_params(en, tdecl->tipos_lista[i], &(Troca){ { tdecl }, { args_do_tipo(alvo, tdecl) } });
                        }
                    erro_tipo(en, "E3007", n->onde, "tipo '%s' não tem campo '%s'%s", nome_mostrado(en, alvo->nome), n->str,
                              voce_quis_dizer(en, parecido_no_tipo(en, tdecl, n->str, 0)));
                }
            } else if (alvo && alvo->base == TB_DATA &&
                       (strcmp(n->str, "ano") == 0 || strcmp(n->str, "mes") == 0 || strcmp(n->str, "dia") == 0 || strcmp(n->str, "dia_semana") == 0)) {
                n->bval = 1;   /* parte de uma data, que não pode receber valor */
                return tipo_new(en, TB_INT);
            } else if (tipo_conhecido(alvo)) {
                static char *const PARTES_DA_DATA[] = {"ano", "mes", "dia", "dia_semana"};
                erro_tipo(en, "E3008", n->onde, "%s não tem campo '%s'%s", tipo_nome_legivel(en, alvo), n->str,
                          alvo->base == TB_DATA ? voce_quis_dizer(en, parecido_em(en, (char **)PARTES_DA_DATA, 4, n->str)) : "");
            }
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
            if (!alvo || alvo->base != TB_LISTA) return tipo_new(en, TB_DESCONHECIDO);
            return lista_de(en, tipo_refeito(en, alvo->p1, AFROUXAR_ITENS));
        }
        case ND_PROPAGATE: {
            Tipo *alvo = checar_expr(en, n->a, esc);
            n->tipo1 = en->retorno_atual;   /* o avaliador aplica o limite */
            if (alvo && alvo->base != TB_DESCONHECIDO && alvo->base != TB_OPCIONAL && alvo->base != TB_RESULTADO) {
                erro_tipo(en, "E4012", n->onde, "operador '?' requer Opcional/Resultado, mas expressão é do tipo %s", tipo_nome_legivel(en, alvo));
                return tipo_new(en, TB_DESCONHECIDO);
            }
            if (en->em_tarefa) erro_tipo(en, "E4013", n->onde, "'?' não pode ser usado direto em 'tarefa': não há função de onde retornar");
            else if (tipo_conhecido(en->retorno_atual) && en->retorno_atual->base != TB_OPCIONAL && en->retorno_atual->base != TB_RESULTADO)
                erro_tipo(en, "E4014", n->onde, "'?' exige que a função devolva Opcional ou Resultado, mas ela declara -> %s", tipo_nome_legivel(en, en->retorno_atual));
            else if (tipo_conhecido(en->retorno_atual) && tipo_conhecido(alvo) &&
                     (en->retorno_atual->base != alvo->base || !tipos_comparaveis(en, en->retorno_atual->p2, alvo->p2)))
                erro_tipo(en, "E4015", n->onde, "'?' sobre %s numa função que devolve %s", tipo_nome_legivel(en, alvo), tipo_nome_legivel(en, en->retorno_atual));
            return alvo && alvo->p1 ? alvo->p1 : tipo_new(en, TB_DESCONHECIDO);
        }
        default: return tipo_new(en, TB_DESCONHECIDO);
    }
}

/* Uma lista escrita ali, um construtor e um 'tipo' recém-criado são conferidos com o tipo do lugar onde ficarão */
static Tipo *checar_esperando(Enlace *en, Node *n, EscopoTipo *esc, Tipo *esperado) { return sem_limite(en, checar_expr_com_limite(en, n, esc, esperado)); }
static Tipo *checar_expr(Enlace *en, Node *n, EscopoTipo *esc) { return checar_esperando(en, n, esc, NULL); }

/* 1 se o padrão casa com qualquer valor */
static int padrao_aceita_tudo(Node *pat) { return pat->tipo == ND_PAT_WILDCARD || pat->tipo == ND_PAT_BIND; }

/* confere os construtores de um padrão e define as variáveis que ele cria */
static void checar_padrao(Enlace *en, Node *pat, Tipo *alvo, EscopoTipo *esc) {
    if (pat->tipo == ND_PAT_BIND) { declarar_variavel(en, esc, pat->str, sem_limite(en, alvo), pat->onde, 0); return; }
    if (pat->tipo == ND_PAT_LITERAL) {
        Tipo *t = checar_expr(en, pat->a, esc);
        if (!tipos_comparaveis(en, alvo, t)) erro_tipo(en, "E4016", pat->onde, "caso %s nunca casa com %s", tipo_nome_legivel(en, t), tipo_nome_legivel(en, alvo));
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

/* Por onde a execução pode sair de uma instrução: SEGUE para a seguinte, ou PARA o laço em volta dela. Sem nenhum dos dois, todo
   caminho retorna, relança, volta ao começo do laço ou fica em um que não acaba. O que vem depois disso não é alcançado, e não
   conta. 'combinar' sem caso que sirva já é erro em execução, então basta olhar os casos. Um percurso só, para que o custo
   não cresça com os laços dentro de laços. */
enum { SEGUE = 1, PARA = 2 };
static int saidas(Node **stmts, int len) {
    int para = 0;
    for (int i = 0; i < len; i++) {
        Node *n = stmts[i];
        int s = SEGUE;
        switch (n->tipo) {
            case ND_RETURN: case ND_RELANCAR: case ND_CONTINUAR: s = 0; break;
            case ND_PARAR: s = PARA; break;
            case ND_WHILE: if (n->a->tipo == ND_LIT_BOOL && n->a->bval) s = saidas(n->list, n->list_len) & PARA ? SEGUE : 0; break;
            case ND_TRY: s = saidas(n->list, n->list_len) | saidas(n->b->list, n->b->list_len); break;
            case ND_IF:
                s = saidas(n->list, n->list_len) | (!n->b ? SEGUE : n->b->tipo == ND_IF ? saidas(&n->b, 1) : saidas(n->b->list, n->b->list_len));
                break;
            case ND_MATCH:
                if (n->list_len) s = 0;
                for (int j = 0; j < n->list_len; j++) s |= saidas(n->list[j]->list, n->list[j]->list_len);
                break;
            default: break;
        }
        para |= s & PARA;
        if (!(s & SEGUE)) return para;
    }
    return para | SEGUE;
}
static int sempre_termina(Node **stmts, int len) { return !(saidas(stmts, len) & SEGUE); }

static void checar_stmt(Enlace *en, Node *n, EscopoTipo *esc, Tipo *retorno_esperado) {
    passo(en, NULL);
    checar_aninhamento(en, n->onde);
    switch (n->tipo) {
        case ND_VAR_DECL: {
            checar_tipo_existe(en, n->tipo1);
            Tipo *vt = checar_esperando(en, n->a, esc, n->tipo1);
            if (n->tipo1 && !tipos_compativeis(en, n->tipo1, vt))
                erro_tipo(en, "E4019", n->onde, "'%s' declarada como %s, mas recebeu %s%s", n->str, tipo_nome_legivel(en, n->tipo1), tipo_nome_legivel(en, vt), porque(en, n->tipo1, vt));
            Tipo *t = n->tipo1 ? n->tipo1 : tipo_refeito(en, vt, n->bval ? FIRMAR_FIXO : FIRMAR);
            int passos = 0, impede = n->names_len ? nao_copiavel(en, t, NULL, &passos) : 0;
            if (impede) erro_tipo(en, "E4037", n->onde, "%s pode guardar uma %s, que não pode ser copiada para cada variável; declare uma de cada vez",
                                  tipo_nome_legivel(en, t), impede == 1 ? "função" : "tarefa");
            for (int i = 0; i < (n->names_len ? n->names_len : 1); i++) {
                const char *nome = n->names_len ? n->names[i] : n->str;
                int repetido = 0;
                for (int k = 0; k < i; k++) repetido |= strcmp(n->names[k], nome) == 0;
                if (repetido) { erro_tipo(en, "E3025", n->names_onde[i], "variável repetida na mesma declaração: '%s'", nome); continue; }
                declarar_variavel(en, esc, nome, t, n->names_len ? n->names_onde[i] : n->onde, 0);
                if (n->bval) {
                    *esc_fixo(esc, nome) = 1;
                    int s = esc_simbolo(esc, nome);
                    if (s) en->simbolos[s - 1].fixo = 1;
                }
            }
            return;
        }
        case ND_ASSIGN: {
            Tipo *alvo = checar_expr(en, n->a, esc), *valor = checar_esperando(en, n->b, esc, alvo);
            const char *fixo = raiz_fixa(n->a, esc);
            if (n->a->tipo == ND_IDENT) n->tipo1 = esc_buscar(esc, n->a->str);   /* o avaliador aplica o limite */
            if (n->a->tipo != ND_IDENT && n->a->tipo != ND_FIELD && n->a->tipo != ND_INDEX)
                erro_tipo(en, "E4020", n->onde, "só é possível atribuir a uma variável, um campo ou um item de lista");
            else if (n->a->tipo == ND_FIELD && n->a->bval)
                erro_tipo(en, "E4029", n->onde, "uma data não pode ser alterada; crie outra com data(ano, mes, dia)");
            else if (n->a->tipo == ND_IDENT && !esc_buscar(esc, n->a->str) && (achar_funcao_decl(en, n->a->str) || achar_builtin(n->a->str)))
                erro_tipo(en, "E3010", n->onde, "'%s' é uma função e não pode ser trocada", como_escrito(n->a->str));
            else if (fixo && n->a->tipo == ND_IDENT) erro_tipo(en, "E4032", n->onde, "'%s' é fixo e não pode receber outro valor", fixo);
            else if (fixo) acusar_conteudo_fixo(en, fixo, n->onde);
            else if (!tipos_compativeis(en, alvo, valor))
                erro_tipo(en, "E4021", n->onde, "%s%s%s é %s, mas recebeu %s%s", n->a->str ? "'" : "", n->a->str ? n->a->str : "o item", n->a->str ? "'" : "",
                          tipo_nome_legivel(en, alvo), tipo_nome_legivel(en, valor), porque(en, alvo, valor));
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
            Tipo *rt = n->a ? checar_esperando(en, n->a, esc, retorno_esperado) : tipo_new(en, TB_DESCONHECIDO);
            en->tipo_devolvido = rt;
            n->tipo1 = retorno_esperado;   /* o avaliador aplica o limite */
            if (retorno_esperado && n->a && !tipos_compativeis(en, retorno_esperado, rt))
                erro_tipo(en, "E4022", n->onde, "'retornar' devolve %s, mas a função declara -> %s%s", tipo_nome_legivel(en, rt), tipo_nome_legivel(en, retorno_esperado), porque(en, retorno_esperado, rt));
            if (retorno_esperado && !n->a)
                erro_tipo(en, "E4023", n->onde, "'retornar' sem valor, mas a função declara -> %s", tipo_nome_legivel(en, retorno_esperado));
            return;
        }
        case ND_WHILE:
            exigir_booleano(en, checar_expr(en, n->a, esc), n->onde, "a condição de 'enquanto'");
            en->em_laco++;
            checar_stmt_lista(en, n->list, n->list_len, esc_new(en, esc, n->fim), retorno_esperado);
            en->em_laco--;
            return;
        case ND_FOREACH: {
            Tipo *it = checar_expr(en, n->a, esc);
            if (tipo_conhecido(it) && it->base != TB_LISTA) erro_tipo(en, "E4027", n->onde, "'para cada' percorre uma lista, mas recebeu %s", tipo_nome_legivel(en, it));
            EscopoTipo *local = esc_new(en, esc, n->fim);
            declarar_variavel(en, local, n->str, it && it->base == TB_LISTA ? sem_limite(en, it->p1) : tipo_new(en, TB_DESCONHECIDO), n->onde_nome, 0);
            en->em_laco++;
            checar_stmt_lista(en, n->list, n->list_len, local, retorno_esperado);
            en->em_laco--;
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
        case ND_TASK: checar_expr(en, n, esc); return;
        case ND_CEDER: return;
        case ND_PARAR: case ND_CONTINUAR:
            if (!en->em_laco) erro_tipo(en, "E4038", n->onde, "'%s' só pode ser usado dentro de um laço, 'enquanto' ou 'para cada'", n->tipo == ND_PARAR ? "parar" : "continuar");
            return;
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
        Node *d = decls[i], *dono = d->dono ? achar_tipo_escrito(en, d->dono, d->arquivo) : NULL;
        en->arquivo_atual = d->arquivo;
        d->simbolo = criar_simbolo(en, d->tipo == ND_INTERFACE_DECL ? "interface" : classe, d->str, d->onde, dono ? dono->simbolo : 0);
        en->simbolos[d->simbolo - 1].privado = d->bval;
        if (dono) usar_simbolo(en, dono->simbolo, d->onde_nome);
        for (int k = 0; d->tipo == ND_INTERFACE_DECL && k < d->list_len; k++) {
            Node *m = d->list[k];
            m->simbolo = criar_simbolo(en, "metodo", m->str, m->onde, d->simbolo);
            int s = criar_simbolos_nomes(en, m, "parametro");
            for (int j = 0; j < m->names_len; j++) en->simbolos[s + j - 1].ate = m->fim;   /* sem corpo: só vale ali */
        }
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
            Tipo *t = checar_esperando(en, decl->defaults[j], esc, decl->tipos_lista[j]);
            if (!tipos_compativeis(en, decl->tipos_lista[j], t))
                erro_tipo(en, "E4025", decl->onde, "valor padrão de '%s' deveria ser %s, mas é %s", decl->names[j], tipo_nome_legivel(en, decl->tipos_lista[j]), tipo_nome_legivel(en, t));
        }
        Tipo *t = decl->tipos_lista[j];
        if (decl->variadico && j == decl->names_len - 1) { t = decl->tipo_variadico = lista_de(en, t); }
        declarar_variavel(en, esc, decl->names[j], t, decl->names_onde[j], simbolos ? simbolos + j : 0);
    }
}

/* parâmetros e corpo de uma função, método ou função anônima */
static void checar_corpo(Enlace *en, Node *f, EscopoTipo *esc) {
    Tipo *retorno_salvo = en->retorno_atual;
    int tarefa_salva = en->em_tarefa, capturar_salvo = en->em_capturar, laco_salvo = en->em_laco;
    en->retorno_atual = f->tipo1;
    en->em_tarefa = en->em_capturar = en->em_laco = 0;   /* daqui não se para um laço de quem chama */
    checar_tipo_existe(en, f->tipo1);
    simbolo_tipo(en, f->simbolo, f->tipo1);
    esc_definir_parametros(en, esc, f);
    checar_stmt_lista(en, f->list, f->list_len, esc, f->tipo1);
    if (f->tipo1 && !sempre_termina(f->list, f->list_len))
        erro_tipo(en, "E4026", f->onde, "função '%s' declara -> %s, mas pode terminar sem 'retornar'", f->str ? nome_mostrado(en, f->str) : "", tipo_nome_legivel(en, f->tipo1));
    en->retorno_atual = retorno_salvo;
    en->em_tarefa = tarefa_salva;
    en->em_capturar = capturar_salvo;
    en->em_laco = laco_salvo;
}

/* o mesmo nome declarado duas vezes (no programa inteiro a segunda venceria em silêncio) ou
   dois nomes que só diferem no acento */
static void checar_repetidos(Enlace *en, Node **decls, int n, const char *oque) {
    for (int i = 0; i < n; i++) {
        passo(en, NULL);
        en->arquivo_atual = decls[i]->arquivo;
        for (int k = 0; k < i; k++) {
            if (decls[i]->dono && strcmp(decls[i]->dono, decls[k]->dono) != 0) continue;
            if (strcmp(decls[i]->str, decls[k]->str) == 0)
                erro_tipo(en, "E3012", decls[i]->onde, "%s '%s' repete o nome usado na linha %d", oque, nome_mostrado(en, decls[i]->str), decls[k]->onde.linha);
            else if (so_muda_acento(decls[i]->str, decls[k]->str))
                erro_tipo(en, "E3013", decls[i]->onde, "%s '%s' só muda o acento de '%s', da linha %d", oque, nome_mostrado(en, decls[i]->str), nome_mostrado(en, decls[k]->str), decls[k]->onde.linha);
            else continue;
            break;
        }
    }
}

/* os nomes entre '<' e '>' na declaração de um tipo, função ou método; 'dono' é o tipo do método */
static void checar_params_de_tipo(Enlace *en, Node *t, Node *dono) {
    static const char *const DA_LINGUAGEM[] = {"inteiro", "inteiro32", "inteiro64", "decimal", "texto", "booleano", "data",
                                               "Lista", "Opcional", "Resultado", "Funcao", "Função"};
    for (int i = 0; i < t->n_genericos; i++) {
        const char *nome = t->genericos[i];
        int existe = tipo_do_arquivo(en, nome);
        for (size_t k = 0; k < sizeof DA_LINGUAGEM / sizeof *DA_LINGUAGEM; k++) if (strcmp(DA_LINGUAGEM[k], nome) == 0) existe = 1;
        if (existe) erro_tipo(en, "E3019", t->genericos_onde[i], "'%s' já é o nome de um tipo; escolha outro para o parâmetro", nome);
        for (int k = 0; k < i; k++)
            if (strcmp(t->genericos[k], nome) == 0) { erro_tipo(en, "E3020", t->genericos_onde[i], "parâmetro de tipo repetido em '%s': '%s'", nome_mostrado(en, t->str), nome); break; }
        for (int k = 0; dono && k < dono->n_genericos; k++)
            if (strcmp(dono->genericos[k], nome) == 0) { erro_tipo(en, "E3022", t->genericos_onde[i], "'%s' já é um parâmetro de '%s', e vale neste método sem ser declarado", nome, nome_mostrado(en, dono->str)); break; }
        checar_tipo_existe(en, t->exigencias[i]);
        if (t->exigencias[i] && !achar_interface(en, t->exigencias[i]))
            erro_tipo(en, "E4035", t->exigencias[i]->onde, "'%s' só pode exigir uma interface, e %s não é uma", nome, tipo_nome_legivel(en, t->exigencias[i]));
    }
}
/* os métodos que uma interface pede */
static void checar_interface(Enlace *en, Node *d) {
    for (int i = 0; i < d->list_len; i++) {
        Node *m = d->list[i];
        for (int j = 0; j < m->names_len; j++) {
            checar_tipo_do_nome(en, m, j);
            if (m->simbolo_nomes) simbolo_tipo(en, m->simbolo_nomes + j, m->tipos_lista[j]);
        }
        checar_tipo_existe(en, m->tipo1);
        simbolo_tipo(en, m->simbolo, m->tipo1);
        for (int k = 0; k < i; k++)
            if (strcmp(d->list[k]->str, m->str) == 0) { erro_tipo(en, "E3024", m->onde, "método repetido em '%s': '%s'", nome_mostrado(en, d->str), m->str); break; }
    }
}

/* os tipos escritos na declaração 'd', do tipo 'dono' ou de nenhum */
static void resolver_assinatura(Enlace *en, Node *d, Node *dono) {
    en->arquivo_atual = d->arquivo;
    for (int i = 0; i < d->tipos_lista_len; i++) resolver_nomes(en, d->tipos_lista[i], dono);
    for (int i = 0; i < d->n_genericos; i++) resolver_nomes(en, d->exigencias[i], dono);
    resolver_nomes(en, d->tipo1, dono);
}
void checar_programa(Enlace *en, Node *programa) {
    for (int i = 0; i < programa->list_len; i++)
        if (programa->list[i]->tipo == ND_FUNC_DECL && !programa->list[i]->dono) {
            CRESCER(en->funcoes_decls, en->n_funcoes_decls, en->cap_funcoes_decls);
            en->funcoes_decls[en->n_funcoes_decls++] = programa->list[i];
        }
    /* antes de qualquer chamada */
    for (int i = 0; i < en->n_metodos_decls; i++) resolver_assinatura(en, en->metodos_decls[i], achar_tipo_escrito(en, en->metodos_decls[i]->dono, en->metodos_decls[i]->arquivo));
    for (int i = 0; i < en->n_funcoes_decls; i++) resolver_assinatura(en, en->funcoes_decls[i], NULL);
    for (int i = 0; i < en->n_decls_tipos; i++) {
        Node *t = en->decls_tipos[i];
        resolver_assinatura(en, t, t);
        for (int k = 0; t->tipo == ND_INTERFACE_DECL && k < t->list_len; k++) resolver_assinatura(en, t->list[k], t);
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
        en->tipo_do_metodo = t;
        checar_params_de_tipo(en, t, NULL);
        checar_interface(en, t);
        for (int j = 0; j < t->names_len; j++) {
            passo(en, NULL);
            checar_tipo_do_nome(en, t, j);
            if (t->simbolo_nomes) simbolo_tipo(en, t->simbolo_nomes + j, t->tipos_lista[j]);
            for (int k = 0; k < j; k++)
                if (strcmp(t->names[k], t->names[j]) == 0) erro_tipo(en, "E3014", t->onde, "campo repetido em '%s': '%s'", nome_mostrado(en, t->str), t->names[j]);
                else if (so_muda_acento(t->names[k], t->names[j])) erro_tipo(en, "E3015", t->onde, "campos de '%s' só diferem no acento: '%s' e '%s'", nome_mostrado(en, t->str), t->names[k], t->names[j]);
        }
        en->tipo_do_metodo = NULL;
    }
    for (int i = 0; i < en->n_funcoes_decls; i++) {
        Node *f = en->funcoes_decls[i];
        en->arquivo_atual = f->arquivo;
        if (strcmp(f->str, "principal") == 0 && f->names_len > 0) erro_tipo(en, "E5014", f->onde, "'principal' não recebe parâmetros");
        en->funcao_atual = f;
        checar_params_de_tipo(en, f, NULL);
        checar_corpo(en, f, esc_new(en, NULL, f->fim));
    }
    /* métodos já foram coletados por main() */
    for (int i = 0; i < en->n_metodos_decls; i++) {
        Node *m = en->metodos_decls[i];
        en->arquivo_atual = m->arquivo;
        if (!achar_tipo_escrito(en, m->dono, m->arquivo))
            erro_tipo(en, "E3016", m->onde, "método '%s' declarado 'em %s', mas '%s' não é um tipo conhecido", m->str, m->dono, m->dono);
        if (m->names_len == 0) erro_tipo(en, "E5015", m->onde, "método '%s' precisa receber a instância como primeiro parâmetro", m->str);
        en->tipo_do_metodo = achar_tipo_escrito(en, m->dono, m->arquivo);
        en->funcao_atual = m;
        if (en->tipo_do_metodo && en->tipo_do_metodo->tipo == ND_INTERFACE_DECL)
            erro_tipo(en, "E3023", m->onde, "'%s' é uma interface, e não recebe métodos com 'em'", nome_mostrado(en, m->dono));
        checar_params_de_tipo(en, m, en->tipo_do_metodo);
        checar_corpo(en, m, esc_new(en, NULL, m->fim));
        en->tipo_do_metodo = NULL;
    }
    escrever_tipos_dos_simbolos(en);
}

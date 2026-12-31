/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* Execução da árvore: expressões, instruções, chamadas e erros. */

#include "enlace.h"

/* Como uma instrução terminou. PARAR e CONTINUAR sobem até o laço mais próximo, e cada bloco no caminho solta o que é dele. */
typedef enum { SEGUIR, PARAR, CONTINUAR } Fluxo;
static Fluxo executar_bloco(Enlace *en, Node **stmts, int len, Env *env);
static Fluxo executar(Enlace *en, Node *n, Env *env);

/* abre um escopo dentro de 'pai', solto por soltar_vivos() */
Env *abrir_escopo(Enlace *en, Env *pai) {
    Tarefa *t = en->tarefa_atual;
    Env *e = env_new(en, pai);
    CRESCER(t->vivos, t->n_vivos, t->cap_vivos);
    t->vivos[t->n_vivos++] = (Vivo){ .env = e };
    return e;
}
/* a posse de 'v' passa pra pilha de vivos. Por ponteiro: uma cópia engordaria o quadro de quem chama, que é recursivo */
static __attribute__((noinline)) void guardar_vivo(Enlace *en, const Value *v) {
    Tarefa *t = en->tarefa_atual;
    CRESCER(t->vivos, t->n_vivos, t->cap_vivos);
    t->vivos[t->n_vivos++] = (Vivo){ .valor = *v };
}
static void soltar_vivos_de(Enlace *en, Tarefa *t, int marca) {
    while (t->n_vivos > marca) {
        Vivo v = t->vivos[--t->n_vivos];
        if (v.env) env_release(en, v.env); else value_release(en, v.valor);
    }
}
void soltar_vivos(Enlace *en, int marca) { soltar_vivos_de(en, en->tarefa_atual, marca); }
/* Enquanto uma expressão calcula o resto, o que ela já calculou fica aqui: se um erro ou '?' a interromper, é solto.
   Depois de largar(), volta a ser de quem calculou. Um número não ocupa memória própria, e não custa nada. */
static inline void segurar(Enlace *en, const Value *v) {
    if (v->tipo >= V_STR && v->tipo != V_BUILTIN && (v->tipo == V_FUNC || v->tipo == V_STR || v->list)) guardar_vivo(en, v);
}
static inline void largar(Enlace *en, int marca) { en->tarefa_atual->n_vivos = marca; }
/* descarta os 'tentar' acima da marca, com o erro guardado pelos que estavam em 'capturar' */
static void soltar_tratadores_de(Enlace *en, Tarefa *t, int marca) {
    while (t->pilha_excecao_topo > marca) {
        int i = --t->pilha_excecao_topo;
        if (t->capturando[i]) { t->capturando[i] = 0; value_release(en, t->valor_excecao[i]); }
    }
}
static void soltar_tratadores(Enlace *en, int marca) { soltar_tratadores_de(en, en->tarefa_atual, marca); }
/* tudo que o código de 't' ainda usava, quando ela não volta a rodar */
void soltar_execucao(Enlace *en, Tarefa *t) {
    soltar_vivos_de(en, t, 0);
    soltar_tratadores_de(en, t, 0);
}

/* entrega 'v' (consumido) ao 'tentar' mais próximo que ainda não recebeu erro */
_Noreturn void lancar_valor(Enlace *en, Value v) {
    Tarefa *t = en->tarefa_atual;
    for (int i = t->pilha_excecao_topo - 1; i >= 0; i--)
        if (!t->capturando[i]) {
            t->valor_excecao[i] = v;
            longjmp(t->pilha_excecao[i], 1);
        }
    /* ninguém captura */
    t->saida = v;
    longjmp(t->falha, 1);
}
/* erro que 'tentar' captura, no lugar do código em que 'n' está */
static _Noreturn void lancar_erro(Enlace *en, const Node *n, const char *fmt, ...) {
    char corpo[512], buf[2048];
    va_list ap; va_start(ap, fmt); vsnprintf(corpo, sizeof corpo, fmt, ap); va_end(ap);
    escrever_lugar(en, buf, sizeof buf, n->arquivo, n->onde.linha, corpo);
    lancar_valor(en, v_str(en, buf));
}
/* erro que encerra o programa */
static _Noreturn void erro_fatal_em(Enlace *en, const Node *n, const char *fmt, ...) {
    char corpo[512], buf[2048];
    va_list ap; va_start(ap, fmt); vsnprintf(corpo, sizeof corpo, fmt, ap); va_end(ap);
    escrever_lugar(en, buf, sizeof buf, n->arquivo, n->onde.linha, corpo);
    erro_fatal(en, "%s", buf);
}

/* erro de quem foi chamado (função embutida, ou argumentos que não servem): o lugar é o da chamada */
const char VALOR_FIXO[] = "o valor é fixo e não pode ser alterado; copiar(x) cria outro, que pode";
_Noreturn void lancar_erro_na_chamada(Enlace *en, const char *fmt, ...) {
    char buf[512];
    va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    lancar_erro(en, en->tarefa_atual->no_chamada, "%s", buf);
}

Node *achar_tipo_decl(Enlace *en, const char *nome) {
    passo(en, NULL);
    for (int i = 0; i < en->n_decls_tipos; i++)
        if (strcmp(en->decls_tipos[i]->str, nome) == 0) return en->decls_tipos[i];
    return NULL;
}
/* Um arquivo só enxerga o que ele declara e o que importou, que tem um nome interno */
int visivel(Node *decl, int arquivo) { return decl->arquivo == arquivo || strpbrk(decl->str, ".:") != NULL; }
/* o tipo que um nome escrito em 'arquivo' indica */
Node *achar_tipo_escrito(Enlace *en, const char *nome, int arquivo) {
    Node *d = achar_tipo_decl(en, nome);
    return d && visivel(d, arquivo) ? d : NULL;
}
/* método de 'tipo_nome' chamado 'metodo_nome' (declarado com 'func ... em tipo_nome:') */
Node *achar_metodo(Enlace *en, const char *tipo_nome, const char *metodo_nome) {
    passo(en, NULL);
    for (int i = 0; i < en->n_metodos_decls; i++)
        if (strcmp(en->metodos_decls[i]->dono, tipo_nome) == 0 && strcmp(en->metodos_decls[i]->str, metodo_nome) == 0)
            return en->metodos_decls[i];
    return NULL;
}
/* As mesmas procuras, durante a execução, em que as declarações já não mudam: o nó lembra onde achou, para que o custo de uma
   chamada não cresça com o programa. O tipo escrito em um lugar é sempre o mesmo; o método depende do valor, e é conferido. */
static Node *tipo_chamado(Enlace *en, Node *n, const char *nome) {
    if (!n->achado) {
        Node *d = achar_tipo_escrito(en, nome, n->arquivo);
        n->achado = -1;
        for (int i = 0; d && i < en->n_decls_tipos; i++) if (en->decls_tipos[i] == d) n->achado = i + 1;
    }
    return n->achado > 0 ? en->decls_tipos[n->achado - 1] : NULL;
}
static Node *metodo_chamado(Enlace *en, Node *campo, const char *tipo_nome) {
    if (campo->achado) {
        Node *m = en->metodos_decls[campo->achado - 1];
        if (strcmp(m->str, campo->str) == 0 && strcmp(m->dono, tipo_nome) == 0) return m;
    }
    Node *m = achar_metodo(en, tipo_nome, campo->str);
    for (int i = 0; m && i < en->n_metodos_decls; i++) if (en->metodos_decls[i] == m) campo->achado = i + 1;
    return m;
}

int eh_tag_construtora(const char *nome) {
    return strcmp(nome, "Algo") == 0 || strcmp(nome, "Nada") == 0 ||
           strcmp(nome, "Ok") == 0 || strcmp(nome, "Erro") == 0;
}

/* ---------------- limites ----------------
   decimal(P, E) arredonda para E casas, e um valor que não cabe é erro. Um número se ajusta ao ser guardado. Uma
   lista ou um 'tipo' guarda o próprio limite, e tudo que entra ali depois passa por ele. */

/* os dois impõem os mesmos limites? O que não tem limite não conta: o T de um método serve para qualquer tipo. */
static int limites_iguais(const Tipo *a, const Tipo *b) {
    if (a == b || (!a->limitado && !b->limitado)) return 1;
    if (a->limitado != b->limitado || a->base != b->base || a->precisao != b->precisao || a->escala != b->escala || a->n_args != b->n_args) return 0;
    if (a->base == TB_NOMEADO && strcmp(a->nome, b->nome) != 0) return 0;
    for (int i = 0; i < a->n_args; i++) if (!limites_iguais(a->args[i], b->args[i])) return 0;
    return 1;
}
/* um só Tipo para cada limite do programa, onde ficam os tipos dos campos já calculados */
static Tipo *limite_canonico(Enlace *en, Tipo *t) {
    for (int i = 0; !t->canonico && i < en->n_limites; i++) if (limites_iguais(en->limites[i], t)) t->canonico = en->limites[i];
    if (!t->canonico) {
        CRESCER(en->limites, en->n_limites, en->cap_limites);
        t->canonico = en->limites[en->n_limites++] = t;
    }
    return t->canonico;
}
/* o que o limite diz do item ou campo 'i' */
static Tipo *limite_de_dentro(Enlace *en, Tipo *limite, Node *decl, int i) {
    if (limite->base == TB_LISTA) return limite->p1;
    if (!limite->campos) {
        limite->campos = xmalloc(en, (size_t)(decl->names_len + 1) * sizeof(Tipo *));
        for (int k = 0; k < decl->names_len; k++) limite->campos[k] = tipo_do_campo(en, decl, k, limite);
    }
    return limite->campos[i];
}

/* Listas e 'tipo's alcançados a partir de um valor que passa a ter limite. Sem recursão: uma estrutura
   encadeada pode ser longa. */
typedef struct { RcList **listas; Tipo **limites; Node **decls; int n, cap_listas, cap_limites, cap_decls; } Percurso;

/* 'muda' 0: só confere se cabe, e anota em 'p' o que mais há para conferir. Se não cabe, devolve 0 e o motivo. */
static int limitar(Enlace *en, Tipo *t, Value *v, int muda, Percurso *p, char *motivo, size_t tam) {
    char antes[DEC_TEXTO];
    if (!t || !t->limitado) return 1;
    if (t->base == TB_INT && v->tipo == V_INT && (v->ival < INT32_MIN || v->ival > INT32_MAX)) {
        snprintf(motivo, tam, "%lld não cabe em inteiro32", v->ival);
        return 0;
    }
    if (t->base == TB_DECIMAL && v->tipo == V_DEC) {
        Decimal d = v->dec;
        if (!dec_ajustar(&d, t->precisao, t->escala)) {
            dec_texto(v->dec, antes);
            snprintf(motivo, tam, "%s não cabe em decimal(%d, %d)", antes, t->precisao, t->escala);
            return 0;
        }
        if (muda) v->dec = d;
        return 1;
    }
    if ((t->base == TB_OPCIONAL || t->base == TB_RESULTADO) && v->tipo == V_TAGGED && v->list) {
        Tipo *dentro = strcmp(v->str, "Erro") == 0 ? t->p2 : t->p1;
        if (!dentro || !dentro->limitado) return 1;
        if (muda && v->list->rc > 1) {   /* o conteúdo não pode ser trocado por ninguém, e outra variável não deve ver a mudança */
            RcList *outra = rclist_new(en);
            value_retain(*v->list->itens[0]);
            rclist_push(en, outra, *v->list->itens[0]);
            rclist_release(en, v->list);
            v->list = outra;
        }
        return limitar(en, dentro, v->list->itens[0], muda, p, motivo, tam);
    }
    int lista = t->base == TB_LISTA && v->tipo == V_LIST;
    if (muda || !v->list || !(lista || (t->base == TB_NOMEADO && v->tipo == V_STRUCT && strcmp(t->nome, v->str) == 0))) return 1;
    Tipo *atual = v->list->marca ? p->limites[v->list->marca - 1] : v->list->limite;
    if (atual) {
        if (limites_iguais(atual, t)) return 1;
        snprintf(motivo, tam, "o valor já tem o limite de %s, e não pode ter o de %s", tipo_nome_legivel(en, atual), tipo_nome_legivel(en, t));
        return 0;
    }
    if (v->list->fixo) {
        snprintf(motivo, tam, "um valor fixo não pode receber o limite de %s; use uma cópia dele", tipo_nome_legivel(en, t));
        return 0;
    }
    CRESCER(p->listas, p->n, p->cap_listas);
    CRESCER(p->limites, p->n, p->cap_limites);
    CRESCER(p->decls, p->n, p->cap_decls);
    p->listas[p->n] = v->list;
    p->limites[p->n] = limite_canonico(en, t);
    p->decls[p->n++] = v->func_decl;
    v->list->marca = p->n;
    return 1;
}
/* se 'v' não couber, ele é solto */
__attribute__((noinline)) void aplicar_limite(Enlace *en, Tipo *t, Value *v, const Node *n) {
    char motivo[2 * TAM_NOME_TIPO + 100];
    Percurso p = {0};
    int cabe = limitar(en, t, v, 0, &p, motivo, sizeof motivo);
    for (int i = 0; cabe && i < p.n; i++)
        for (int k = 0; cabe && k < p.listas[i]->len; k++)
            cabe = limitar(en, limite_de_dentro(en, p.limites[i], p.decls[i], k), p.listas[i]->itens[k], 0, &p, motivo, sizeof motivo);
    /* nada muda se algum valor não couber */
    if (cabe) limitar(en, t, v, 1, &p, motivo, sizeof motivo);
    for (int i = 0; i < p.n; i++) {
        p.listas[i]->marca = 0;
        if (!cabe) continue;
        p.listas[i]->limite = p.limites[i];
        for (int k = 0; k < p.listas[i]->len; k++)
            limitar(en, limite_de_dentro(en, p.limites[i], p.decls[i], k), p.listas[i]->itens[k], 1, &p, motivo, sizeof motivo);
    }
    xfree(en, p.listas); xfree(en, p.limites); xfree(en, p.decls);
    if (!cabe) { value_release(en, *v); lancar_erro(en, n, "%s", motivo); }
}

/* os argumentos não servem: solta todos e lança o erro */
static _Noreturn __attribute__((noinline)) void recusar_argumentos(Enlace *en, Value *args, int nargs, const char *fmt, ...) {
    char buf[512];
    va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    for (int i = 0; i < nargs; i++) value_release(en, args[i]);
    lancar_erro_na_chamada(en, "%s", buf);
}

/* Liga 'args'/'arg_nomes' (paralelos — arg_nomes[j] é o nome usado em 'f(nome: valor)', ou
   NULL se posicional) aos parâmetros de 'decl'. Argumentos posicionais preenchem os
   parâmetros fixos na ordem; nomeados preenchem por nome (em qualquer posição); o que sobra
   sem valor usa o default declarado, se houver; se 'decl->variadico', tudo que sobra além
   dos parâmetros fixos vira uma Lista no último parâmetro (mesmo que zero itens). O checador
   já confere tudo isso quando sabe qual função está sendo chamada; os erros daqui cobrem
   funções guardadas em variáveis. A posse de 'args' é consumida, mesmo se houver erro. */
Value chamar_funcao(Enlace *en, Node *decl, Env *closure, Value *args, char **arg_nomes, int nargs) {
    checar_pilha(en);
    if (en->tarefa_atual->profundidade >= MAX_PROFUNDIDADE) erro_fatal(en, "pilha de chamadas excedida (recursão profunda demais)");
    /* 'volatile': lida no ramo pós-longjmp de 'retornar'/'?' mais abaixo — mesmo motivo do
       'volatile' em ND_TRY (ver comentário lá): sem isso, um longjmp encadeado (ex.:
       'relancar' saindo de dentro de uma chamada de função) podia corromper o valor em -O2. */
    volatile int minha_prof = en->tarefa_atual->profundidade++;
    volatile int vivos_marca = en->tarefa_atual->n_vivos;
    volatile int tratadores_marca = en->tarefa_atual->pilha_excecao_topo;
    Env *local = abrir_escopo(en, closure);

    int n_fixos = decl->variadico ? decl->names_len - 1 : decl->names_len;
    int cap = n_fixos > 0 ? n_fixos : 1;
    Value *resolved = alloca(cap * sizeof(Value));
    int *preenchido = alloca(cap * sizeof(int));
    for (int i = 0; i < n_fixos; i++) preenchido[i] = 0;

    const Node *no_chamada = en->tarefa_atual->no_chamada;
    int pos_fixo = 0;
    for (int j = 0; j < nargs; j++) {
        const char *nome = arg_nomes ? arg_nomes[j] : NULL;
        int idx = -1;
        if (nome) for (int i = 0; i < n_fixos; i++) if (strcmp(decl->names[i], nome) == 0) { idx = i; break; }
        if (nome) {
            if (idx < 0) recusar_argumentos(en, args, nargs, "argumento nomeado '%s' não existe nesta função", nome);
            if (preenchido[idx]) recusar_argumentos(en, args, nargs, "parâmetro '%s' informado duas vezes", nome);
            resolved[idx] = args[j]; preenchido[idx] = 1;
        } else if (pos_fixo < n_fixos) {
            if (preenchido[pos_fixo]) recusar_argumentos(en, args, nargs, "parâmetro '%s' informado duas vezes", decl->names[pos_fixo]);
            resolved[pos_fixo] = args[j]; preenchido[pos_fixo] = 1; pos_fixo++;
        } else if (!decl->variadico) recusar_argumentos(en, args, nargs, "função chamada com argumentos demais: espera %d, recebeu %d", n_fixos, nargs);
    }
    RcList *extra = NULL;
    if (decl->variadico) {
        extra = rclist_new(en);
        for (int j = 0, pos = 0; j < nargs; j++) if (!(arg_nomes && arg_nomes[j]) && pos++ >= n_fixos) rclist_push(en, extra, args[j]);
    }
    /* calcular um valor padrão ou aplicar um limite pode dar erro com os outros argumentos ainda fora do escopo */
    int marca_args = en->tarefa_atual->n_vivos, protege = decl->variadico;
    for (int i = 0; i < n_fixos; i++) protege |= !preenchido[i] || (decl->tipos_lista[i] && decl->tipos_lista[i]->limitado);
    if (protege) {
        for (int i = 0; i < n_fixos; i++) if (preenchido[i]) segurar(en, &resolved[i]);
        if (extra) guardar_vivo(en, &(Value){ .tipo = V_LIST, .list = extra });
    }
    for (int i = 0; i < n_fixos; i++) {
        if (!preenchido[i]) {
            en->tarefa_atual->no_chamada = no_chamada;   /* o valor padrão de outro parâmetro pode ter feito chamadas */
            if (decl->defaults && decl->defaults[i]) resolved[i] = avaliar(en, decl->defaults[i], local);
            else lancar_erro_na_chamada(en, "parâmetro '%s' não informado", decl->names[i]);
        } else if (protege) value_retain(resolved[i]);
        no_limite(en, decl->tipos_lista[i], &resolved[i], no_chamada);
        env_definir(en, local, decl->names[i], resolved[i]);
    }
    if (decl->variadico) {
        Value v = {0}; v.tipo = V_LIST; v.list = rclist_retain(extra);
        no_limite(en, decl->tipo_variadico, &v, no_chamada);
        env_definir(en, local, decl->names[decl->names_len - 1], v);
    }
    if (protege) soltar_vivos(en, marca_args);

    Value resultado = v_nulo();
    if (setjmp(en->tarefa_atual->pilha_retorno[minha_prof]) == 0) {
        executar_bloco(en, decl->list, decl->list_len, local);
    } else {
        resultado = en->tarefa_atual->valor_retorno[minha_prof];
        soltar_tratadores(en, tratadores_marca);   /* 'retornar' de dentro de 'tentar'/'capturar' */
    }
    soltar_vivos(en, vivos_marca);
    en->tarefa_atual->profundidade = minha_prof;
    return resultado;
}

static Value chamar_valor(Enlace *en, Value alvo, Value *args, char **arg_nomes, int nargs) {
    if (alvo.tipo == V_FUNC) return chamar_funcao(en, alvo.func_decl, alvo.closure, args, arg_nomes, nargs);
    if (alvo.tipo == V_BUILTIN) return alvo.builtin(en, args, nargs);
    lancar_erro_na_chamada(en, "valor não é chamável");
}

/* casamento de padrão: retorna 1 se casou (e liga variáveis em env). 'valor' é emprestado —
   quem chama continua dono; só o caso BIND retém sua própria cópia antes de guardar no env. */
static int casa_padrao(Enlace *en, Node *pat, Value valor, Env *env) {
    if (pat->tipo == ND_PAT_WILDCARD) return 1;
    if (pat->tipo == ND_PAT_BIND) { value_retain(valor); env_definir(en, env, pat->str, valor); return 1; }
    if (pat->tipo == ND_PAT_LITERAL) {
        Value lit = avaliar(en, pat->a, env);
        int casou = lit.tipo == valor.tipo && valores_iguais(en, lit, valor);
        value_release(en, lit);
        return casou;
    }
    if (pat->tipo == ND_PAT_CTOR) {
        if (valor.tipo != V_TAGGED || strcmp(valor.str, pat->str) != 0) return 0;
        if (pat->bval) return 1;   /* sem parênteses: qualquer conteúdo */
        if (pat->list_len != (valor.list ? valor.list->len : 0)) return 0;
        for (int i = 0; i < pat->list_len; i++)
            if (!casa_padrao(en, pat->list[i], *valor.list->itens[i], env)) return 0;
        return 1;
    }
    return 0;
}

/* consome 'v' */
static int condicao(Enlace *en, Value v, const Node *n) {
    if (v.tipo != V_BOOL) { value_release(en, v); lancar_erro(en, n, "a condição precisa ser booleana"); }
    return v.bval;
}
static long long indice(Enlace *en, Value v, const Node *n) {
    if (v.tipo != V_INT) { value_release(en, v); lancar_erro(en, n, "o índice precisa ser inteiro"); }
    return v.ival;
}
static _Noreturn void erro_limite(Enlace *en, const Node *n) {
    lancar_erro(en, n, "o resultado passa do limite de inteiro64");
}
/* fora do quadro de avaliar(), que é pago em cada nível de uma expressão */
static __attribute__((noinline)) Value conta_decimal(Enlace *en, char op, Decimal x, Decimal y, const Node *n) {
    Decimal r;
    int cabe = 1;
    if ((op == '/' || op == '%') && dec_zero(y)) lancar_erro(en, n, "divisão por zero");
    if (op == '%') r = dec_resto(x, y);
    else cabe = op == '*' ? dec_multiplicar(x, y, &r) : op == '/' ? dec_dividir(x, y, &r) : dec_somar(x, y, op == '-', &r);
    if (!cabe) lancar_erro(en, n, "o resultado passa do limite de decimal, que é de %d dígitos", DEC_DIGITOS);
    return v_dec(r);
}
static __attribute__((noinline)) Value campo_da_data(Enlace *en, long long numero, const Node *n) {
    int ano, mes, dia;
    data_partes(numero, &ano, &mes, &dia);
    if (strcmp(n->str, "ano") == 0) return v_int(ano);
    if (strcmp(n->str, "mes") == 0) return v_int(mes);
    if (strcmp(n->str, "dia") == 0) return v_int(dia);
    if (strcmp(n->str, "dia_semana") == 0) return v_int(data_dia_semana(numero));
    lancar_erro(en, n, "campo '%s' não encontrado", n->str);
}
static Value aritmetica(Enlace *en, char op, Value a, Value b, const Node *n) {
    if (!eh_numerico(a) || !eh_numerico(b)) {
        value_release(en, a); value_release(en, b);
        lancar_erro(en, n, "'%c' só se aplica a números", op);
    }
    if (a.tipo == V_DEC || b.tipo == V_DEC) return conta_decimal(en, op, em_decimal(a), em_decimal(b), n);
    long long x = a.ival, y = b.ival, res = 0;
    int passou = 0;
    switch (op) {
        case '+': passou = __builtin_add_overflow(x, y, &res); break;
        case '-': passou = __builtin_sub_overflow(x, y, &res); break;
        case '*': passou = __builtin_mul_overflow(x, y, &res); break;
        default:
            if (y == 0) lancar_erro(en, n, "divisão por zero");
            if (op == '%') res = y == -1 ? 0 : x % y;
            else if (x == LLONG_MIN && y == -1) passou = 1;
            else res = x / y;
    }
    if (passou) erro_limite(en, n);
    return v_int(res);
}

/* fora de avaliar() para não aumentar o quadro que toda expressão paga */
static __attribute__((noinline)) Value texto_com_valores(Enlace *en, Node *n, Env *env) {
    /* o texto cresce já no formato de um V_STR, depois do cabeçalho dele, que as cópias de 'buf' levam junto */
    size_t len = sizeof(StrHdr), cap = len + 32;
    char *buf = xmalloc(en, cap);
    ((StrHdr *)(void *)buf)->rc = 1;
    buf[len] = 0;
    int marca = en->tarefa_atual->n_vivos;
    guardar_vivo(en, &(Value){ .tipo = V_STR, .str = buf + sizeof(StrHdr) });
    for (int i = 0; i < n->list_len; i++) {
        if (n->list[i]->tipo == ND_LIT_STR_PART) sb_append(en, &buf, &len, &cap, n->list[i]->str);
        else {
            Value v = avaliar(en, n->list[i], env);
            valor_para_texto_sb(en, v, &buf, &len, &cap);
            value_release(en, v);
        }
        en->tarefa_atual->vivos[marca].valor.str = buf + sizeof(StrHdr);
    }
    largar(en, marca);
    buf = xrealloc(en, buf, len + 1);
    return (Value){ .tipo = V_STR, .str = buf + sizeof(StrHdr) };
}
static __attribute__((noinline)) Value fatiar(Enlace *en, Node *n, Env *env) {
    Value alvo = avaliar(en, n->a, env);
    if (alvo.tipo != V_LIST) { value_release(en, alvo); lancar_erro(en, n, "slice requer lista"); }
    int marca = en->tarefa_atual->n_vivos;
    segurar(en, &alvo);
    long long n_itens = alvo.list ? alvo.list->len : 0;
    long long ini = 0, fim = n_itens;
    if (n->b) { Value vi = avaliar(en, n->b, env); ini = indice(en, vi, n); }
    if (n->list_len) { Value vf = avaliar(en, n->list[0], env); fim = indice(en, vf, n); }
    if (ini < 0) ini = 0;
    if (fim > n_itens) fim = n_itens;
    if (ini > fim) ini = fim;
    Value r = {0}; r.tipo = V_LIST; r.list = rclist_new(en);
    for (long long i = ini; i < fim; i++) {
        Value item = *alvo.list->itens[i];
        value_retain(item);
        rclist_push(en, r.list, item);
    }
    soltar_vivos(en, marca);
    return r;
}
/* 'n' chama 'alvo', cuja posse é consumida. Entra no quadro de avaliar(), que assim não ganha outro nível por chamada. */
static inline __attribute__((always_inline)) void calcular_argumentos(Enlace *en, Node *n, Env *env, Value *args, char **arg_nomes) {
    for (int i = 0; i < n->list_len; i++) {
        args[i] = avaliar(en, n->list[i], env);
        arg_nomes[i] = n->names ? n->names[i] : NULL;
        segurar(en, &args[i]);
    }
}
static inline __attribute__((always_inline)) Value chamar_alvo(Enlace *en, Node *n, Env *env, Value alvo, Value *args, char **arg_nomes) {
    int marca = en->tarefa_atual->n_vivos;
    if (alvo.tipo == V_FUNC && alvo.closure == en->globais) env_release(en, en->globais);   /* dura até o fim do programa */
    else segurar(en, &alvo);
    int marca_args = en->tarefa_atual->n_vivos;
    calcular_argumentos(en, n, env, args, arg_nomes);
    en->tarefa_atual->no_chamada = n;
    if (alvo.tipo == V_FUNC) largar(en, marca_args);   /* chamar_funcao fica com eles; uma função embutida, não */
    Value r = chamar_valor(en, alvo, args, arg_nomes, n->list_len);
    soltar_vivos(en, marca);
    return r;
}
/* Os vetores de argumentos de ND_CALL usam alloca, com o tamanho exato da chamada: um vetor
   fixo aqui entraria no quadro de TODA avaliação recursiva (já foi assim: ~12 KB por nível),
   e malloc vazaria quando uma exceção pula este quadro via longjmp. */
Value avaliar(Enlace *en, Node *n, Env *env) {
    checar_pilha(en);
    switch (n->tipo) {
        case ND_LIT_INT: return v_int(n->ival);
        case ND_LIT_DEC: return v_dec(n->dec);
        case ND_LIT_BOOL: return v_bool(n->bval);
        case ND_LIT_STR_PART: return v_str(en, n->str);
        case ND_STR_INTERP: return texto_com_valores(en, n, env);
        case ND_IDENT: {
            if (eh_tag_construtora(n->str)) { Value v = {0}; v.tipo = V_TAGGED; v.str = n->str; return v; }
            Value v;
            if (!env_obter(env, n->str, &v, &n->achado)) erro_fatal_em(en, n, "variável não definida: %s", n->str);
            return v;
        }
        case ND_BINARY: {
            const char *op = n->str;
            Value a = avaliar(en, n->a, env);
            if (strcmp(op, "e") == 0) return v_bool(condicao(en, a, n) && condicao(en, avaliar(en, n->b, env), n));
            if (strcmp(op, "ou") == 0) return v_bool(condicao(en, a, n) || condicao(en, avaliar(en, n->b, env), n));
            int marca = en->tarefa_atual->n_vivos;
            segurar(en, &a);
            Value b = avaliar(en, n->b, env);
            largar(en, marca);
            Value r;
            if (strcmp(op, "==") == 0) r = v_bool(valores_iguais(en, a, b));
            else if (strcmp(op, "!=") == 0) r = v_bool(!valores_iguais(en, a, b));
            else if (op[0] == '<' || op[0] == '>') {
                int c;
                if ((eh_numerico(a) && eh_numerico(b)) || (a.tipo == b.tipo && (a.tipo == V_STR || a.tipo == V_DATA))) c = comparar_valores(a, b);
                else {
                    value_release(en, a); value_release(en, b);
                    lancar_erro(en, n, "'%s' só compara números, textos ou datas entre si", op);
                }
                r = v_bool(op[0] == '<' ? (op[1] ? c <= 0 : c < 0) : (op[1] ? c >= 0 : c > 0));
            }
            else if (op[0] == '+' && (a.tipo == V_STR) != (b.tipo == V_STR)) {
                value_release(en, a); value_release(en, b);
                lancar_erro(en, n, "'+' só junta texto com texto; para juntar outro valor, use \"{valor}\"");
            }
            else if (op[0] == '+' && a.tipo == V_STR) {
                char *sa = valor_para_texto(en, a), *sb = valor_para_texto(en, b);
                size_t na = strlen(sa), nb = strlen(sb);
                sa = xrealloc(en, sa, na + nb + 1);
                memcpy(sa + na, sb, nb + 1);
                r = v_str(en, sa); xfree(en, sa); xfree(en, sb);
            }
            else return aritmetica(en, op[0], a, b, n);
            value_release(en, a); value_release(en, b);
            return r;
        }
        case ND_UNARY: {
            Value a = avaliar(en, n->a, env);
            if (n->str[0] != '-') return v_bool(!condicao(en, a, n));
            return aritmetica(en, '-', v_int(0), a, n);
        }
        case ND_LIST_LIT: {
            Value v = {0}; v.tipo = V_LIST; v.list = rclist_new(en);
            int marca = en->tarefa_atual->n_vivos;
            guardar_vivo(en, &v);
            for (int i = 0; i < n->list_len; i++) rclist_push(en, v.list, avaliar(en, n->list[i], env));
            largar(en, marca);
            return v;
        }
        case ND_FUNC_LIT: {
            /* fecha sobre 'env' vivo (mesmo mecanismo de closure que as funções de topo já
               usavam) — precisa reter porque este Value é uma referência nova sendo criada. A que não usa
               variável de fora (bval, ver notar_uso) não guarda o lugar onde nasceu, o que formaria um círculo
               quando ela própria é guardada ali */
            if (n->bval) env = en->globais;
            Value v = {0}; v.tipo = V_FUNC; v.func_decl = n; v.closure = env; env_retain(env);
            acompanhar_env(en, env);
            return v;
        }
        case ND_TASK: return agendar_tarefa(en, n, env);   /* enfileira, não roda na hora — ver escalonador */
        case ND_CALL: {
            if (n->a->tipo == ND_IDENT) {
                const char *nome = n->a->str;
                if (eh_tag_construtora(nome)) {
                    for (int i = 0; i < n->list_len; i++)
                        if (n->names && n->names[i]) erro_fatal_em(en, n, "'%s' não aceita argumento nomeado", nome);
                    Value v = {0}; v.tipo = V_TAGGED; v.str = n->a->str;
                    if (n->list_len) v.list = rclist_new(en);
                    int marca = en->tarefa_atual->n_vivos;
                    segurar(en, &v);
                    for (int i = 0; i < n->list_len; i++) rclist_push(en, v.list, avaliar(en, n->list[i], env));
                    largar(en, marca);
                    return v;
                }
                Node *tdecl = tipo_chamado(en, n, nome);
                if (tdecl) {
                    Value v = {0}; v.tipo = V_STRUCT; v.str = tdecl->str;
                    v.field_names = tdecl->names; v.func_decl = tdecl;
                    int marca = en->tarefa_atual->n_vivos;
                    int cap = tdecl->names_len ? tdecl->names_len : 1;
                    Value *campos = alloca(cap * sizeof(Value));
                    int *preenchido = alloca(cap * sizeof(int));
                    for (int i = 0; i < tdecl->names_len; i++) preenchido[i] = 0;
                    int pos = 0;
                    for (int i = 0; i < n->list_len; i++) {
                        Value val = avaliar(en, n->list[i], env);
                        const char *argnome = n->names ? n->names[i] : NULL;
                        int idx;
                        if (argnome) {
                            idx = -1;
                            for (int k = 0; k < tdecl->names_len; k++) if (strcmp(tdecl->names[k], argnome) == 0) { idx = k; break; }
                            if (idx < 0) erro_fatal_em(en, n, "'%s' não tem campo '%s'", nome_mostrado(en, nome), argnome);
                        } else idx = pos++;
                        if (idx >= tdecl->names_len) erro_fatal_em(en, n, "'%s' recebeu argumentos demais", nome_mostrado(en, nome));
                        if (preenchido[idx]) erro_fatal_em(en, n, "campo '%s' de '%s' informado duas vezes", tdecl->names[idx], nome_mostrado(en, nome));
                        campos[idx] = val; preenchido[idx] = 1;
                        no_limite(en, tdecl->tipos_lista[idx], &campos[idx], n);
                        segurar(en, &campos[idx]);
                    }
                    largar(en, marca);
                    if (tdecl->names_len) v.list = rclist_new(en);
                    for (int i = 0; i < tdecl->names_len; i++) {
                        if (!preenchido[i]) erro_fatal_em(en, n, "'%s' faltam campo(s)", nome_mostrado(en, nome));
                        rclist_push(en, v.list, campos[i]);
                    }
                    return v;
                }
            }
            if (n->a->tipo == ND_FIELD) {
                /* 'receptor.nome(args)' — se 'nome' não é um campo de dado do struct, mas
                   bate com um método declarado 'em TipoDono', despacha como método (self =
                   receptor). Avalia o receptor UMA vez só aqui — não reavalia via ND_FIELD
                   normal depois, pra não duplicar efeito colateral. */
                Value alvo = avaliar(en, n->a->a, env);
                if (alvo.tipo == V_STRUCT) {
                    int n_campos = alvo.list ? alvo.list->len : 0;
                    int idx_campo = -1;
                    for (int i = 0; i < n_campos; i++) if (strcmp(alvo.field_names[i], n->a->str) == 0) { idx_campo = i; break; }
                    if (idx_campo < 0) {
                        Node *m = metodo_chamado(en, n->a, alvo.str);
                        if (!m) { value_release(en, alvo); lancar_erro(en, n, "'%s' não tem campo nem método '%s'", nome_mostrado(en, alvo.str), n->a->str); }
                        if (m->bval && m->arquivo != n->arquivo) { value_release(en, alvo); lancar_erro(en, n, "o método '%s' de '%s' é privado", m->str, nome_mostrado(en, m->dono)); }
                        int nargs = n->list_len;
                        Value *args = alloca((nargs + 1) * sizeof(Value));
                        char **arg_nomes = alloca((nargs + 1) * sizeof(char *));
                        args[0] = alvo; arg_nomes[0] = NULL;
                        int marca = en->tarefa_atual->n_vivos;
                        segurar(en, &alvo);
                        calcular_argumentos(en, n, env, args + 1, arg_nomes + 1);
                        largar(en, marca);
                        en->tarefa_atual->no_chamada = n;
                        return chamar_funcao(en, m, en->globais, args, arg_nomes, nargs + 1);
                    }
                    /* é campo de dado normal — extrai o valor chamável sem reavaliar o receptor */
                    Value alvo_chamavel = *alvo.list->itens[idx_campo];
                    value_retain(alvo_chamavel);
                    value_release(en, alvo);
                    int nargs = n->list_len;
                    return chamar_alvo(en, n, env, alvo_chamavel, alloca((nargs + 1) * sizeof(Value)), alloca((nargs + 1) * sizeof(char *)));
                }
                value_release(en, alvo);
                lancar_erro(en, n, "campo '%s' não encontrado", n->a->str);
            }
            Value alvo = avaliar(en, n->a, env);
            int nargs = n->list_len;
            /* +1: alloca(0) não é portável */
            return chamar_alvo(en, n, env, alvo, alloca((nargs + 1) * sizeof(Value)), alloca((nargs + 1) * sizeof(char *)));
        }
        case ND_FIELD: {
            Value alvo = avaliar(en, n->a, env);
            if (alvo.tipo == V_STRUCT) {
                int n_campos = alvo.list ? alvo.list->len : 0;
                for (int i = 0; i < n_campos; i++)
                    if (strcmp(alvo.field_names[i], n->str) == 0) {
                        Value r = *alvo.list->itens[i];
                        value_retain(r);
                        value_release(en, alvo);
                        return r;
                    }
            }
            if (alvo.tipo == V_DATA) return campo_da_data(en, alvo.ival, n);
            value_release(en, alvo);
            lancar_erro(en, n, "campo '%s' não encontrado", n->str);
        }
        case ND_INDEX: {
            Value alvo = avaliar(en, n->a, env);
            int marca = en->tarefa_atual->n_vivos;
            segurar(en, &alvo);
            Value idx = avaliar(en, n->b, env);
            largar(en, marca);
            int n_itens = alvo.list ? alvo.list->len : 0;
            if (idx.tipo != V_INT) value_release(en, alvo);
            indice(en, idx, n);
            if (alvo.tipo == V_LIST && idx.ival >= 0 && idx.ival < n_itens) {
                Value r = *alvo.list->itens[idx.ival];
                value_retain(r);
                value_release(en, alvo);
                return r;
            }
            value_release(en, alvo);
            lancar_erro(en, n, "índice fora dos limites");
        }
        case ND_SLICE: return fatiar(en, n, env);
        case ND_PROPAGATE: {
            Value v = avaliar(en, n->a, env);
            if (v.tipo != V_TAGGED) { value_release(en, v); lancar_erro(en, n, "operador '?' requer Opcional/Resultado"); }
            if (strcmp(v.str, "Ok") == 0 || strcmp(v.str, "Algo") == 0) {
                Value r = (v.list && v.list->len) ? *v.list->itens[0] : v_nulo();
                value_retain(r);
                value_release(en, v);
                return r;
            }
            /* Erro/Nada: propaga como retorno imediato da função atual — 'v' é consumido pelo mecanismo de retorno */
            if (en->tarefa_atual->profundidade == 0) { value_release(en, v); lancar_erro(en, n, "'?' só pode ser usado dentro de uma função"); }
            no_limite(en, n->tipo1, &v, n);
            en->tarefa_atual->valor_retorno[en->tarefa_atual->profundidade - 1] = v;
            longjmp(en->tarefa_atual->pilha_retorno[en->tarefa_atual->profundidade - 1], 1);
        }
        default:
            erro_fatal(en, "nó de expressão inesperado (tipo %d)", n->tipo);
    }
}

static Fluxo executar_bloco(Enlace *en, Node **stmts, int len, Env *env) {
    Fluxo f = SEGUIR;
    for (int i = 0; i < len && f == SEGUIR; i++) f = executar(en, stmts[i], env);
    return f;
}

/* ---------------- instruções ---------------- */

/* fora do quadro de executar(), que é recursivo */
static __attribute__((noinline)) void agendar_sem_guardar(Enlace *en, Node *n, Env *env) { value_release(en, agendar_tarefa(en, n, env)); }

/* Escopos de bloco são abertos e soltos aqui mesmo, logo após o uso, então um laço longo não
   acumula um Env por iteração. Quando o bloco é abandonado por longjmp, quem recebe o salto
   os solta (ver Vivo). */
static Fluxo executar(Enlace *en, Node *n, Env *env) {
    checar_pilha(en);
    passo(en, n);
    talvez_liberar_ciclos(en);
    switch (n->tipo) {
        case ND_VAR_DECL: {
            Value v = avaliar(en, n->a, env);
            no_limite(en, n->tipo1, &v, n);
            if (n->names_len) {   /* cada variável recebe uma cópia só sua; nenhuma existe antes de todas estarem prontas */
                Value *copias = alloca((size_t)n->names_len * sizeof(Value));
                int dividido = 0;
                for (int i = 0; i < n->names_len; i++) copias[i] = copiar_valor(en, v, &dividido);
                value_release(en, v);
                if (dividido) {
                    for (int i = 0; i < n->names_len; i++) value_release(en, copias[i]);
                    lancar_erro(en, n, "o valor tem uma %s, que não pode ser copiada para cada variável; declare uma de cada vez", dividido == 1 ? "função" : "tarefa");
                }
                for (int i = 0; i < n->names_len; i++) env_definir(en, env, n->names[i], n->bval ? congelar(en, copias[i]) : copias[i]);
                return SEGUIR;
            }
            if (n->bval) v = congelar(en, v);
            env_definir(en, env, n->str, v);
            return SEGUIR;
        }
        case ND_ASSIGN: {
            Value v = avaliar(en, n->b, env);
            if (n->a->tipo == ND_IDENT) {
                no_limite(en, n->tipo1, &v, n);   /* o checador deixou aqui o tipo declarado da variável */
                if (!env_atribuir(en, env, n->a->str, v)) erro_fatal_em(en, n, "variável não definida: %s", n->a->str);
            } else if (n->a->tipo == ND_FIELD) {
                int marca = en->tarefa_atual->n_vivos;
                segurar(en, &v);
                Value alvo = avaliar(en, n->a->a, env);
                largar(en, marca);
                segurar(en, &alvo);
                int n_campos = alvo.list ? alvo.list->len : 0;
                int achou = 0;
                for (int i = 0; i < n_campos; i++)
                    if (strcmp(alvo.field_names[i], n->a->str) == 0) {
                        if (alvo.list->fixo) { value_release(en, v); lancar_erro(en, n, "%s", VALOR_FIXO); }
                        no_limite(en, alvo.list->limite ? limite_de_dentro(en, alvo.list->limite, alvo.func_decl, i) : alvo.func_decl->tipos_lista[i], &v, n);
                        rclist_trocar(en, alvo.list, i, v);
                        achou = 1;
                        break;
                    }
                soltar_vivos(en, marca);
                if (!achou) { value_release(en, v); lancar_erro(en, n, "campo '%s' não encontrado", n->a->str); }
            } else if (n->a->tipo == ND_INDEX) {
                int marca = en->tarefa_atual->n_vivos;
                segurar(en, &v);
                Value alvo = avaliar(en, n->a->a, env);
                segurar(en, &alvo);
                Value idx = avaliar(en, n->a->b, env);
                largar(en, marca);
                segurar(en, &alvo);
                int n_itens = alvo.list ? alvo.list->len : 0;
                if (idx.tipo != V_INT) value_release(en, v);
                indice(en, idx, n);
                if (alvo.tipo != V_LIST || idx.ival < 0 || idx.ival >= n_itens) {
                    value_release(en, v);
                    lancar_erro(en, n, "índice fora dos limites");
                }
                if (alvo.list->fixo) { value_release(en, v); lancar_erro(en, n, "%s", VALOR_FIXO); }
                if (alvo.list->limite) no_limite(en, alvo.list->limite->p1, &v, n);
                rclist_trocar(en, alvo.list, (int)idx.ival, v);
                soltar_vivos(en, marca);
            } else { value_release(en, v); erro_fatal_em(en, n, "alvo de atribuição inválido"); }
            return SEGUIR;
        }
        case ND_IF: {
            int marca = en->tarefa_atual->n_vivos;
            Fluxo f = SEGUIR;
            if (condicao(en, avaliar(en, n->a, env), n)) f = executar_bloco(en, n->list, n->list_len, abrir_escopo(en, env));
            else if (n->b && n->b->tipo == ND_IF) f = executar(en, n->b, env);
            else if (n->b) f = executar_bloco(en, n->b->list, n->b->list_len, abrir_escopo(en, env));
            soltar_vivos(en, marca);
            return f;
        }
        case ND_MATCH: {
            int marca = en->tarefa_atual->n_vivos;
            Value alvo = avaliar(en, n->a, env);
            guardar_vivo(en, &alvo);
            for (int i = 0; i < n->list_len; i++) {
                Node *clausula = n->list[i];
                Env *local = abrir_escopo(en, env);
                if (casa_padrao(en, clausula->a, alvo, local) &&
                    (!clausula->b || condicao(en, avaliar(en, clausula->b, local), clausula))) {
                    Fluxo f = executar_bloco(en, clausula->list, clausula->list_len, local);
                    soltar_vivos(en, marca);
                    return f;
                }
                soltar_vivos(en, marca + 1);
            }
            soltar_vivos(en, marca);
            lancar_erro(en, n, "'combinar' não exaustivo");
        }
        case ND_RETURN: {
            Tarefa *t = en->tarefa_atual;
            Value v = n->a ? avaliar(en, n->a, env) : v_nulo();
            no_limite(en, n->tipo1, &v, n);
            t->valor_retorno[t->profundidade - 1] = v;
            longjmp(t->pilha_retorno[t->profundidade - 1], 1);
        }
        case ND_WHILE:
            while (condicao(en, avaliar(en, n->a, env), n)) {
                int marca = en->tarefa_atual->n_vivos;
                Fluxo f = executar_bloco(en, n->list, n->list_len, abrir_escopo(en, env));
                soltar_vivos(en, marca);
                if (f == PARAR) break;
            }
            return SEGUIR;
        case ND_FOREACH: {
            int marca = en->tarefa_atual->n_vivos;
            Value it = avaliar(en, n->a, env);
            if (it.tipo != V_LIST) { value_release(en, it); lancar_erro(en, n, "'para cada' requer uma lista"); }
            guardar_vivo(en, &it);
            /* Itens acrescentados durante o laço ficam de fora. Se um sair ou mudar de posição, o laço pularia ou repetiria itens: é erro
               no fim da volta, inclusive da última, a não ser que ela saia do laço. */
            int n_itens = it.list ? it.list->len : 0;
            unsigned mudancas = it.list ? it.list->mudancas : 0;
            for (int i = 0; i < n_itens; i++) {
                Env *local = abrir_escopo(en, env);
                Value item = *it.list->itens[i]; value_retain(item);
                env_definir(en, local, n->str, item);
                Fluxo f = executar_bloco(en, n->list, n->list_len, local);
                soltar_vivos(en, marca + 1);
                if (f == PARAR) break;
                if (it.list->mudancas != mudancas)
                    lancar_erro(en, n, "a lista percorrida por 'para cada' perdeu itens ou mudou de ordem durante o laço; percorra uma cópia dela, ou saia com 'parar'");
            }
            soltar_vivos(en, marca);
            return SEGUIR;
        }
        case ND_TRY: {
            Tarefa *const volatile t = en->tarefa_atual;
            if (t->pilha_excecao_topo >= MAX_PROFUNDIDADE) erro_fatal(en, "pilha de tratamento de erro excedida");
            /* 'volatile': lidas depois do longjmp, quando o padrão C só garante o valor de
               variáveis automáticas voláteis */
            volatile int minha_exc = t->pilha_excecao_topo++;
            volatile int prof_salva = t->profundidade;
            volatile int marca = t->n_vivos;
            Node *const volatile n_v = n;
            Env *const volatile env_v = env;
            volatile Fluxo f = SEGUIR;
            t->capturando[minha_exc] = 0;
            if (setjmp(t->pilha_excecao[minha_exc]) == 0) {
                f = executar_bloco(en, n_v->list, n_v->list_len, abrir_escopo(en, env_v));
            } else {
                /* o salto pode ter abandonado chamadas, blocos e outros 'tentar' */
                soltar_tratadores(en, minha_exc + 1);
                soltar_vivos(en, marca);
                t->profundidade = prof_salva;
                /* este 'tentar' continua na pilha durante o 'capturar', marcado: assim um
                   'tentar' aninhado ali usa a posição seguinte, em vez de sobrescrever esta */
                t->capturando[minha_exc] = 1;
                Env *local = abrir_escopo(en, env_v);
                value_retain(t->valor_excecao[minha_exc]);
                env_definir(en, local, n_v->str, t->valor_excecao[minha_exc]);
                f = executar_bloco(en, n_v->b->list, n_v->b->list_len, local);
            }
            soltar_vivos(en, marca);
            soltar_tratadores(en, minha_exc);
            return f;
        }
        case ND_PARAR: return PARAR;
        case ND_CONTINUAR: return CONTINUAR;
        case ND_TASK: agendar_sem_guardar(en, n, env); return SEGUIR;
        case ND_CEDER: trocar_para_escalonador(en); return SEGUIR;
        case ND_RELANCAR: {
            Tarefa *t = en->tarefa_atual;
            for (int i = t->pilha_excecao_topo - 1; i >= 0; i--)
                if (t->capturando[i]) { value_retain(t->valor_excecao[i]); lancar_valor(en, t->valor_excecao[i]); }
            erro_fatal_em(en, n, "'relancar' só pode ser usado dentro de um bloco 'capturar'");
        }
        case ND_EXPR_STMT: { Value v = avaliar(en, n->a, env); value_release(en, v); return SEGUIR; }
        default: erro_fatal_em(en, n, "instrução inesperada (tipo %d)", n->tipo);
    }
}

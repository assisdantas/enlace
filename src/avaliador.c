/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* Execução da árvore: expressões, instruções, chamadas e erros. */

#include "enlace.h"

static void executar_bloco(Enlace *en, Node **stmts, int len, Env *env);
static void executar(Enlace *en, Node *n, Env *env);

/* abre um escopo dentro de 'pai', solto por soltar_vivos() */
Env *abrir_escopo(Enlace *en, Env *pai) {
    Tarefa *t = en->tarefa_atual;
    Env *e = env_new(en, pai);
    CRESCER(t->vivos, t->n_vivos, t->cap_vivos);
    t->vivos[t->n_vivos++] = (Vivo){ .env = e };
    return e;
}
/* a posse de 'v' passa pra pilha de vivos */
static void guardar_vivo(Enlace *en, Value v) {
    Tarefa *t = en->tarefa_atual;
    CRESCER(t->vivos, t->n_vivos, t->cap_vivos);
    t->vivos[t->n_vivos++] = (Vivo){ .valor = v };
}
void soltar_vivos(Enlace *en, int marca) {
    Tarefa *t = en->tarefa_atual;
    while (t->n_vivos > marca) {
        Vivo v = t->vivos[--t->n_vivos];
        if (v.env) env_release(en, v.env); else value_release(en, v.valor);
    }
}
/* descarta os 'tentar' acima da marca, com o erro guardado pelos que estavam em 'capturar' */
static void soltar_tratadores(Enlace *en, int marca) {
    Tarefa *t = en->tarefa_atual;
    while (t->pilha_excecao_topo > marca) {
        int i = --t->pilha_excecao_topo;
        if (t->capturando[i]) { t->capturando[i] = 0; value_release(en, t->valor_excecao[i]); }
    }
}

/* entrega 'v' (consumido) ao 'tentar' mais próximo que ainda não recebeu erro */
static _Noreturn void lancar_valor(Enlace *en, Value v) {
    Tarefa *t = en->tarefa_atual;
    for (int i = t->pilha_excecao_topo - 1; i >= 0; i--)
        if (!t->capturando[i]) {
            t->valor_excecao[i] = v;
            longjmp(t->pilha_excecao[i], 1);
        }
    erro_fatal(en, "%s", v.str);   /* ninguém captura */
}
static _Noreturn void lancar_erro(Enlace *en, const char *fmt, ...) {
    char buf[512];
    va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    lancar_valor(en, v_str(en, buf));
}

/* erro de quem foi chamado (função embutida, ou argumentos que não servem): a linha é a da chamada */
_Noreturn void lancar_erro_na_chamada(Enlace *en, const char *fmt, ...) {
    char buf[512];
    va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    lancar_erro(en, "linha %d: %s", en->tarefa_atual->linha_chamada, buf);
}

Node *achar_tipo_decl(Enlace *en, const char *nome) {
    for (int i = 0; i < en->n_decls_tipos; i++)
        if (strcmp(en->decls_tipos[i]->str, nome) == 0) return en->decls_tipos[i];
    return NULL;
}
/* método de 'tipo_nome' chamado 'metodo_nome' (declarado com 'func ... em tipo_nome:') */
Node *achar_metodo(Enlace *en, const char *tipo_nome, const char *metodo_nome) {
    for (int i = 0; i < en->n_metodos_decls; i++)
        if (strcmp(en->metodos_decls[i]->dono, tipo_nome) == 0 && strcmp(en->metodos_decls[i]->str, metodo_nome) == 0)
            return en->metodos_decls[i];
    return NULL;
}

int eh_tag_construtora(const char *nome) {
    return strcmp(nome, "Algo") == 0 || strcmp(nome, "Nada") == 0 ||
           strcmp(nome, "Ok") == 0 || strcmp(nome, "Erro") == 0;
}

/* Liga 'args'/'arg_nomes' (paralelos — arg_nomes[j] é o nome usado em 'f(nome: valor)', ou
   NULL se posicional) aos parâmetros de 'decl'. Argumentos posicionais preenchem os
   parâmetros fixos na ordem; nomeados preenchem por nome (em qualquer posição); o que sobra
   sem valor usa o default declarado, se houver; se 'decl->variadico', tudo que sobra além
   dos parâmetros fixos vira uma Lista no último parâmetro (mesmo que zero itens). O checador
   já confere tudo isso quando sabe qual função está sendo chamada; os erros daqui cobrem
   funções guardadas em variáveis. */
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
    RcList *extra = decl->variadico ? rclist_new(en) : NULL;

    int linha = en->tarefa_atual->linha_chamada;
    int pos_fixo = 0;
    for (int j = 0; j < nargs; j++) {
        const char *nome = arg_nomes ? arg_nomes[j] : NULL;
        int idx = -1;
        if (nome) for (int i = 0; i < n_fixos; i++) if (strcmp(decl->names[i], nome) == 0) { idx = i; break; }
        if (nome) {
            if (idx < 0) lancar_erro_na_chamada(en, "argumento nomeado '%s' não existe nesta função", nome);
            if (preenchido[idx]) lancar_erro_na_chamada(en, "parâmetro '%s' informado duas vezes", nome);
            resolved[idx] = args[j]; preenchido[idx] = 1;
        } else if (pos_fixo < n_fixos) {
            if (preenchido[pos_fixo]) lancar_erro_na_chamada(en, "parâmetro '%s' informado duas vezes", decl->names[pos_fixo]);
            resolved[pos_fixo] = args[j]; preenchido[pos_fixo] = 1; pos_fixo++;
        } else if (decl->variadico) {
            rclist_push(en, extra, args[j]);
        } else lancar_erro_na_chamada(en, "função chamada com argumentos demais: espera %d, recebeu %d", n_fixos, nargs);
    }
    for (int i = 0; i < n_fixos; i++) {
        if (!preenchido[i]) {
            en->tarefa_atual->linha_chamada = linha;   /* o valor padrão de outro parâmetro pode ter feito chamadas */
            if (decl->defaults && decl->defaults[i]) resolved[i] = avaliar(en, decl->defaults[i], local);
            else lancar_erro_na_chamada(en, "parâmetro '%s' não informado", decl->names[i]);
        }
        env_definir(en, local, decl->names[i], resolved[i]);
    }
    if (decl->variadico) {
        Value v = {0}; v.tipo = V_LIST; v.list = extra;
        env_definir(en, local, decl->names[decl->names_len - 1], v);
    }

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
static int condicao(Enlace *en, Value v, int linha) {
    if (v.tipo != V_BOOL) { value_release(en, v); lancar_erro(en, "linha %d: a condição precisa ser booleana", linha); }
    return v.bval;
}
static long long indice(Enlace *en, Value v, int linha) {
    if (v.tipo != V_INT) { value_release(en, v); lancar_erro(en, "linha %d: o índice precisa ser inteiro", linha); }
    return v.ival;
}
static _Noreturn void erro_limite(Enlace *en, int linha) {
    lancar_erro(en, "linha %d: o resultado passa do limite de inteiro64", linha);
}
static Value aritmetica(Enlace *en, char op, Value a, Value b, int linha) {
    if (!eh_numerico(a) || !eh_numerico(b)) {
        value_release(en, a); value_release(en, b);
        lancar_erro(en, "linha %d: '%c' só se aplica a números", linha, op);
    }
    if (a.tipo == V_DEC || b.tipo == V_DEC) {
        double x = to_double(a), y = to_double(b);
        if ((op == '/' || op == '%') && y == 0) lancar_erro(en, "linha %d: divisão por zero", linha);
        return v_dec(op == '+' ? x + y : op == '-' ? x - y : op == '*' ? x * y : op == '/' ? x / y : fmod(x, y));
    }
    long long x = a.ival, y = b.ival, res = 0;
    int passou = 0;
    switch (op) {
        case '+': passou = __builtin_add_overflow(x, y, &res); break;
        case '-': passou = __builtin_sub_overflow(x, y, &res); break;
        case '*': passou = __builtin_mul_overflow(x, y, &res); break;
        default:
            if (y == 0) lancar_erro(en, "linha %d: divisão por zero", linha);
            if (op == '%') res = y == -1 ? 0 : x % y;
            else if (x == LLONG_MIN && y == -1) passou = 1;
            else res = x / y;
    }
    if (passou) erro_limite(en, linha);
    return v_int(res);
}

/* Os vetores de argumentos de ND_CALL usam alloca, com o tamanho exato da chamada: um vetor
   fixo aqui entraria no quadro de TODA avaliação recursiva (já foi assim: ~12 KB por nível),
   e malloc vazaria quando uma exceção pula este quadro via longjmp. */
Value avaliar(Enlace *en, Node *n, Env *env) {
    checar_pilha(en);
    switch (n->tipo) {
        case ND_LIT_INT: return v_int(n->ival);
        case ND_LIT_DEC: return v_dec(n->dval);
        case ND_LIT_BOOL: return v_bool(n->bval);
        case ND_LIT_STR_PART: return v_str(en, n->str);
        case ND_STR_INTERP: {
            char *acc = xstrdup(en, "");
            for (int i = 0; i < n->list_len; i++) {
                Value v = avaliar(en, n->list[i], env);
                char *parte = valor_para_texto(en, v);
                value_release(en, v);
                size_t nl = strlen(acc) + strlen(parte) + 1;
                char *novo = xmalloc(en, nl);
                snprintf(novo, nl, "%s%s", acc, parte);
                xfree(acc); xfree(parte);
                acc = novo;
            }
            Value v = v_str(en, acc);
            xfree(acc);
            return v;
        }
        case ND_IDENT: {
            if (eh_tag_construtora(n->str)) { Value v = {0}; v.tipo = V_TAGGED; v.str = n->str; return v; }
            Value v;
            if (!env_obter(env, n->str, &v)) erro_fatal(en, "linha %d: variável não definida: %s", n->linha, n->str);
            return v;
        }
        case ND_BINARY: {
            const char *op = n->str;
            Value a = avaliar(en, n->a, env);
            if (strcmp(op, "e") == 0) return v_bool(condicao(en, a, n->linha) && condicao(en, avaliar(en, n->b, env), n->linha));
            if (strcmp(op, "ou") == 0) return v_bool(condicao(en, a, n->linha) || condicao(en, avaliar(en, n->b, env), n->linha));
            Value b = avaliar(en, n->b, env);
            Value r;
            if (strcmp(op, "==") == 0) r = v_bool(valores_iguais(en, a, b));
            else if (strcmp(op, "!=") == 0) r = v_bool(!valores_iguais(en, a, b));
            else if (op[0] == '<' || op[0] == '>') {
                int c;
                if (eh_numerico(a) && eh_numerico(b)) c = comparar_numeros(a, b);
                else if (a.tipo == V_STR && b.tipo == V_STR) c = strcmp(a.str, b.str);
                else {
                    value_release(en, a); value_release(en, b);
                    lancar_erro(en, "linha %d: '%s' só compara números entre si ou textos entre si", n->linha, op);
                }
                r = v_bool(op[0] == '<' ? (op[1] ? c <= 0 : c < 0) : (op[1] ? c >= 0 : c > 0));
            }
            else if (op[0] == '+' && (a.tipo == V_STR) != (b.tipo == V_STR)) {
                value_release(en, a); value_release(en, b);
                lancar_erro(en, "linha %d: '+' só junta texto com texto; para juntar outro valor, use \"{valor}\"", n->linha);
            }
            else if (op[0] == '+' && a.tipo == V_STR) {
                char *sa = valor_para_texto(en, a), *sb = valor_para_texto(en, b);
                size_t na = strlen(sa), nb = strlen(sb);
                sa = xrealloc(en, sa, na + nb + 1);
                memcpy(sa + na, sb, nb + 1);
                r = v_str(en, sa); xfree(sa); xfree(sb);
            }
            else return aritmetica(en, op[0], a, b, n->linha);
            value_release(en, a); value_release(en, b);
            return r;
        }
        case ND_UNARY: {
            Value a = avaliar(en, n->a, env);
            if (n->str[0] != '-') return v_bool(!condicao(en, a, n->linha));
            return a.tipo == V_DEC ? v_dec(-a.dval) : aritmetica(en, '-', v_int(0), a, n->linha);
        }
        case ND_LIST_LIT: {
            Value v = {0}; v.tipo = V_LIST; v.list = rclist_new(en);
            for (int i = 0; i < n->list_len; i++) rclist_push(en, v.list, avaliar(en, n->list[i], env));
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
                        if (n->names && n->names[i]) erro_fatal(en, "linha %d: '%s' não aceita argumento nomeado", n->linha, nome);
                    Value v = {0}; v.tipo = V_TAGGED; v.str = n->a->str;
                    if (n->list_len) v.list = rclist_new(en);
                    for (int i = 0; i < n->list_len; i++) rclist_push(en, v.list, avaliar(en, n->list[i], env));
                    return v;
                }
                Node *tdecl = achar_tipo_decl(en, nome);
                if (tdecl) {
                    Value v = {0}; v.tipo = V_STRUCT; v.str = tdecl->str;
                    v.field_names = tdecl->names;
                    if (tdecl->names_len) v.list = rclist_new(en);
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
                            if (idx < 0) erro_fatal(en, "linha %d: '%s' não tem campo '%s'", n->linha, nome, argnome);
                        } else idx = pos++;
                        if (idx >= tdecl->names_len) erro_fatal(en, "linha %d: '%s' recebeu argumentos demais", n->linha, nome);
                        if (preenchido[idx]) erro_fatal(en, "linha %d: campo '%s' de '%s' informado duas vezes", n->linha, tdecl->names[idx], nome);
                        campos[idx] = val; preenchido[idx] = 1;
                    }
                    for (int i = 0; i < tdecl->names_len; i++) {
                        if (!preenchido[i]) erro_fatal(en, "linha %d: '%s' faltam campo(s)", n->linha, nome);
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
                        Node *m = achar_metodo(en, alvo.str, n->a->str);
                        if (!m) { value_release(en, alvo); lancar_erro(en, "linha %d: '%s' não tem campo nem método '%s'", n->linha, alvo.str, n->a->str); }
                        int nargs = n->list_len;
                        Value *args = alloca((nargs + 1) * sizeof(Value));
                        char **arg_nomes = alloca((nargs + 1) * sizeof(char *));
                        args[0] = alvo; arg_nomes[0] = NULL;
                        for (int i = 0; i < nargs; i++) { args[i + 1] = avaliar(en, n->list[i], env); arg_nomes[i + 1] = n->names ? n->names[i] : NULL; }
                        en->tarefa_atual->linha_chamada = n->linha;
                        return chamar_funcao(en, m, en->globais, args, arg_nomes, nargs + 1);
                    }
                    /* é campo de dado normal — extrai o valor chamável sem reavaliar o receptor */
                    Value alvo_chamavel = *alvo.list->itens[idx_campo];
                    value_retain(alvo_chamavel);
                    value_release(en, alvo);
                    int nargs = n->list_len;
                    Value *args = alloca((nargs + 1) * sizeof(Value));
                    char **arg_nomes = alloca((nargs + 1) * sizeof(char *));
                    for (int i = 0; i < nargs; i++) { args[i] = avaliar(en, n->list[i], env); arg_nomes[i] = n->names ? n->names[i] : NULL; }
                    en->tarefa_atual->linha_chamada = n->linha;
                    Value r = chamar_valor(en, alvo_chamavel, args, arg_nomes, nargs);
                    if (alvo_chamavel.tipo == V_BUILTIN) for (int i = 0; i < nargs; i++) value_release(en, args[i]);
                    value_release(en, alvo_chamavel);
                    return r;
                }
                value_release(en, alvo);
                lancar_erro(en, "linha %d: campo '%s' não encontrado", n->linha, n->a->str);
            }
            Value alvo = avaliar(en, n->a, env);
            int nargs = n->list_len;
            Value *args = alloca((nargs + 1) * sizeof(Value));   /* +1: alloca(0) não é portável */
            char **arg_nomes = alloca((nargs + 1) * sizeof(char *));
            for (int i = 0; i < nargs; i++) { args[i] = avaliar(en, n->list[i], env); arg_nomes[i] = n->names ? n->names[i] : NULL; }
            en->tarefa_atual->linha_chamada = n->linha;
            Value r = chamar_valor(en, alvo, args, arg_nomes, nargs);
            /* chamadas de função definida pelo usuário consomem args via env_definir dentro de
               chamar_funcao; builtins não guardam args em lugar nenhum, então a chamada aqui é
               que precisa devolver essas referências */
            if (alvo.tipo == V_BUILTIN) for (int i = 0; i < nargs; i++) value_release(en, args[i]);
            value_release(en, alvo);
            return r;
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
            value_release(en, alvo);
            lancar_erro(en, "linha %d: campo '%s' não encontrado", n->linha, n->str);
        }
        case ND_INDEX: {
            Value alvo = avaliar(en, n->a, env);
            Value idx = avaliar(en, n->b, env);
            int n_itens = alvo.list ? alvo.list->len : 0;
            if (idx.tipo != V_INT) value_release(en, alvo);
            indice(en, idx, n->linha);
            if (alvo.tipo == V_LIST && idx.ival >= 0 && idx.ival < n_itens) {
                Value r = *alvo.list->itens[idx.ival];
                value_retain(r);
                value_release(en, alvo);
                return r;
            }
            value_release(en, alvo);
            lancar_erro(en, "linha %d: índice fora dos limites", n->linha);
        }
        case ND_SLICE: {
            Value alvo = avaliar(en, n->a, env);
            if (alvo.tipo != V_LIST) { value_release(en, alvo); lancar_erro(en, "linha %d: slice requer lista", n->linha); }
            long long n_itens = alvo.list ? alvo.list->len : 0;
            long long ini = 0, fim = n_itens;
            if (n->b) { Value vi = avaliar(en, n->b, env); ini = indice(en, vi, n->linha); }
            if (n->list_len) { Value vf = avaliar(en, n->list[0], env); fim = indice(en, vf, n->linha); }
            if (ini < 0) ini = 0;
            if (fim > n_itens) fim = n_itens;
            if (ini > fim) ini = fim;
            Value r = {0}; r.tipo = V_LIST; r.list = rclist_new(en);
            for (long long i = ini; i < fim; i++) {
                Value item = *alvo.list->itens[i];
                value_retain(item);
                rclist_push(en, r.list, item);
            }
            value_release(en, alvo);
            return r;
        }
        case ND_PROPAGATE: {
            Value v = avaliar(en, n->a, env);
            if (v.tipo != V_TAGGED) { value_release(en, v); lancar_erro(en, "linha %d: operador '?' requer Opcional/Resultado", n->linha); }
            if (strcmp(v.str, "Ok") == 0 || strcmp(v.str, "Algo") == 0) {
                Value r = (v.list && v.list->len) ? *v.list->itens[0] : v_nulo();
                value_retain(r);
                value_release(en, v);
                return r;
            }
            /* Erro/Nada: propaga como retorno imediato da função atual — 'v' é consumido pelo mecanismo de retorno */
            if (en->tarefa_atual->profundidade == 0) { value_release(en, v); lancar_erro(en, "linha %d: '?' só pode ser usado dentro de uma função", n->linha); }
            en->tarefa_atual->valor_retorno[en->tarefa_atual->profundidade - 1] = v;
            longjmp(en->tarefa_atual->pilha_retorno[en->tarefa_atual->profundidade - 1], 1);
        }
        default:
            erro_fatal(en, "nó de expressão inesperado (tipo %d)", n->tipo);
    }
}

static void executar_bloco(Enlace *en, Node **stmts, int len, Env *env) {
    for (int i = 0; i < len; i++) executar(en, stmts[i], env);
}

/* ---------------- instruções ---------------- */

/* Escopos de bloco são abertos e soltos aqui mesmo, logo após o uso, então um laço longo não
   acumula um Env por iteração. Quando o bloco é abandonado por longjmp, quem recebe o salto
   os solta (ver Vivo). */
static void executar(Enlace *en, Node *n, Env *env) {
    checar_pilha(en);
    switch (n->tipo) {
        case ND_VAR_DECL: env_definir(en, env, n->str, avaliar(en, n->a, env)); return;
        case ND_ASSIGN: {
            Value v = avaliar(en, n->b, env);
            if (n->a->tipo == ND_IDENT) {
                if (!env_atribuir(en, env, n->a->str, v)) erro_fatal(en, "linha %d: variável não definida: %s", n->linha, n->a->str);
            } else if (n->a->tipo == ND_FIELD) {
                Value alvo = avaliar(en, n->a->a, env);
                int n_campos = alvo.list ? alvo.list->len : 0;
                int achou = 0;
                for (int i = 0; i < n_campos; i++)
                    if (strcmp(alvo.field_names[i], n->a->str) == 0) {
                        Value velho = *alvo.list->itens[i];
                        *alvo.list->itens[i] = v;
                        value_release(en, velho);
                        achou = 1;
                        break;
                    }
                value_release(en, alvo);
                if (!achou) { value_release(en, v); lancar_erro(en, "linha %d: campo '%s' não encontrado", n->linha, n->a->str); }
            } else if (n->a->tipo == ND_INDEX) {
                Value alvo = avaliar(en, n->a->a, env);
                Value idx = avaliar(en, n->a->b, env);
                int n_itens = alvo.list ? alvo.list->len : 0;
                if (idx.tipo != V_INT) { value_release(en, alvo); value_release(en, v); }
                indice(en, idx, n->linha);
                if (alvo.tipo != V_LIST || idx.ival < 0 || idx.ival >= n_itens) {
                    value_release(en, alvo); value_release(en, v);
                    lancar_erro(en, "linha %d: índice fora dos limites", n->linha);
                }
                Value velho = *alvo.list->itens[idx.ival];
                *alvo.list->itens[idx.ival] = v;
                value_release(en, velho);
                value_release(en, alvo);
            } else { value_release(en, v); erro_fatal(en, "linha %d: alvo de atribuição inválido", n->linha); }
            return;
        }
        case ND_IF: {
            int marca = en->tarefa_atual->n_vivos;
            if (condicao(en, avaliar(en, n->a, env), n->linha)) executar_bloco(en, n->list, n->list_len, abrir_escopo(en, env));
            else if (n->b && n->b->tipo == ND_IF) executar(en, n->b, env);
            else if (n->b) executar_bloco(en, n->b->list, n->b->list_len, abrir_escopo(en, env));
            soltar_vivos(en, marca);
            return;
        }
        case ND_MATCH: {
            int marca = en->tarefa_atual->n_vivos;
            Value alvo = avaliar(en, n->a, env);
            guardar_vivo(en, alvo);
            for (int i = 0; i < n->list_len; i++) {
                Node *clausula = n->list[i];
                Env *local = abrir_escopo(en, env);
                if (casa_padrao(en, clausula->a, alvo, local) &&
                    (!clausula->b || condicao(en, avaliar(en, clausula->b, local), clausula->linha))) {
                    executar_bloco(en, clausula->list, clausula->list_len, local);
                    soltar_vivos(en, marca);
                    return;
                }
                soltar_vivos(en, marca + 1);
            }
            soltar_vivos(en, marca);
            lancar_erro(en, "linha %d: 'combinar' não exaustivo", n->linha);
        }
        case ND_RETURN: {
            en->tarefa_atual->valor_retorno[en->tarefa_atual->profundidade - 1] = n->a ? avaliar(en, n->a, env) : v_nulo();
            longjmp(en->tarefa_atual->pilha_retorno[en->tarefa_atual->profundidade - 1], 1);
        }
        case ND_WHILE:
            while (condicao(en, avaliar(en, n->a, env), n->linha)) {
                int marca = en->tarefa_atual->n_vivos;
                executar_bloco(en, n->list, n->list_len, abrir_escopo(en, env));
                soltar_vivos(en, marca);
            }
            return;
        case ND_FOREACH: {
            int marca = en->tarefa_atual->n_vivos;
            Value it = avaliar(en, n->a, env);
            if (it.tipo != V_LIST) { value_release(en, it); lancar_erro(en, "linha %d: 'para cada' requer uma lista", n->linha); }
            guardar_vivo(en, it);
            /* itens acrescentados durante o laço ficam de fora; removidos encurtam o laço */
            int n_itens = it.list ? it.list->len : 0;
            for (int i = 0; i < n_itens && i < it.list->len; i++) {
                Env *local = abrir_escopo(en, env);
                Value item = *it.list->itens[i]; value_retain(item);
                env_definir(en, local, n->str, item);
                executar_bloco(en, n->list, n->list_len, local);
                soltar_vivos(en, marca + 1);
            }
            soltar_vivos(en, marca);
            return;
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
            t->capturando[minha_exc] = 0;
            if (setjmp(t->pilha_excecao[minha_exc]) == 0) {
                executar_bloco(en, n_v->list, n_v->list_len, abrir_escopo(en, env_v));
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
                executar_bloco(en, n_v->b->list, n_v->b->list_len, local);
            }
            soltar_vivos(en, marca);
            soltar_tratadores(en, minha_exc);
            return;
        }
        case ND_TASK: agendar_tarefa(en, n, env); return;   /* enfileira, não roda na hora — ver escalonador */
        case ND_CEDER: trocar_para_escalonador(en); return;
        case ND_RELANCAR: {
            Tarefa *t = en->tarefa_atual;
            for (int i = t->pilha_excecao_topo - 1; i >= 0; i--)
                if (t->capturando[i]) { value_retain(t->valor_excecao[i]); lancar_valor(en, t->valor_excecao[i]); }
            erro_fatal(en, "linha %d: 'relancar' só pode ser usado dentro de um bloco 'capturar'", n->linha);
        }
        case ND_EXPR_STMT: { Value v = avaliar(en, n->a, env); value_release(en, v); return; }
        default: erro_fatal(en, "linha %d: instrução inesperada (tipo %d)", n->linha, n->tipo);
    }
}

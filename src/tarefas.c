/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "enlace.h"

/* ============================================================
   TAREFAS / ESCALONADOR COOPERATIVO
   'tarefa expr' cria uma nova tarefa (com pilha C própria) e ENFILEIRA, sem rodar na hora.
   'ceder' devolve o processador de vez pro
   escalonador, que roda a próxima tarefa pronta (round-robin simples). Uma tarefa também
   cede implicitamente ao terminar. Cooperativo, não paralelo de verdade — só uma tarefa
   roda por vez, o que é exatamente por que o reference counting (Fase 1) continua seguro
   sem operações atômicas nem lock: nunca há duas tarefas mutando o mesmo Value ao mesmo
   tempo, só entrelaçadas em pontos bem definidos (chamadas de 'ceder').

   A função 'principal()' também roda em uma tarefa. Quando ela termina, as que sobraram são canceladas: nada espera
   por elas.

   O valor de 'tarefa f()' é um Registro, que passa da execução para quem quiser o resultado. Toda execução acaba em
   terminar(), por qualquer motivo: função que terminou, erro, cancelamento ou fim de 'principal'.
   ============================================================ */
/* Espaço RESERVADO por tarefa; memória física só é ocupada conforme a pilha é usada. */
#ifdef __SANITIZE_ADDRESS__
#define TAREFA_TAM_PILHA (32 * 1024 * 1024)   /* o detector de erros de memória multiplica o gasto de cada chamada */
#else
#define TAREFA_TAM_PILHA (8 * 1024 * 1024)
#endif
#define TAREFA_PILHA_INICIAL (64 * 1024)   /* parte já comprometida na criação (só Windows) */
#define TAREFA_FOLGA_PILHA (128 * 1024)    /* sobra pra builtins, libc e pro próprio erro */

static void entrar_na_fila(Fila *f, Tarefa *t) {
    t->fila = f; t->prox = NULL; t->ant = f->fim;
    if (f->fim) f->fim->prox = t; else f->ini = t;
    f->fim = t;
}
static void sair_da_fila(Tarefa *t) {
    Fila *f = t->fila;
    if (!f) return;
    if (t->ant) t->ant->prox = t->prox; else f->ini = t->prox;
    if (t->prox) t->prox->ant = t->ant; else f->fim = t->ant;
    t->fila = NULL; t->ant = t->prox = NULL;
}

/* Três implementações da mesma interface:
     trocar_para(t)               escalonador -> tarefa
     trocar_para_escalonador()    tarefa atual -> escalonador
     contexto_criar/liberar(t)    prepara/desfaz t->ctx; a tarefa começa em tarefa_corpo()
     escalonador_preparar()       chamada uma vez, antes de tudo */

static void tarefa_corpo(Enlace *en);

#if defined(TAREFAS_FIBER)

static void trocar_para(Enlace *en, Tarefa *t) { (void)en; SwitchToFiber(t->ctx); }
void trocar_para_escalonador(Enlace *en) { SwitchToFiber(en->ctx_escalonador); }
static VOID CALLBACK tarefa_entrada(LPVOID param) {
    Enlace *en = param;
    tarefa_corpo(en);
    for (;;) trocar_para_escalonador(en);   /* uma fiber que retorna encerraria a thread */
}
static void contexto_criar(Enlace *en, Tarefa *t) {
    /* CreateFiber só recebe o tamanho inicial; o reservado viria do cabeçalho do .exe */
    t->ctx = CreateFiberEx(TAREFA_PILHA_INICIAL, TAREFA_TAM_PILHA, 0, tarefa_entrada, (void *)en);
    if (!t->ctx) erro_fatal(en, "falha ao criar fiber pra tarefa");
}
void contexto_liberar(Enlace *en, Tarefa *t) { (void)en; DeleteFiber(t->ctx); }
void escalonador_preparar(Enlace *en) {
    en->converteu_thread = !IsThreadAFiber();
    en->ctx_escalonador = en->converteu_thread ? ConvertThreadToFiber(NULL) : GetCurrentFiber();
    if (!en->ctx_escalonador) { en->converteu_thread = 0; erro_fatal(en, "falha ao converter thread principal em fiber"); }
}
void escalonador_desfazer(Enlace *en) { if (en->converteu_thread) ConvertFiberToThread(); }

#elif defined(TAREFAS_ASM)
/* Empilha os registradores que a convenção de chamada manda preservar, guarda o topo da pilha
   em *salvo e continua na pilha 'nova', desempilhando os dela. Pro compilador é uma chamada
   de função comum: tudo que não é salvo aqui ele já considera perdido. */
void enlace_trocar_pilha(void **salvo, void *nova) __asm__("enlace_trocar_pilha");
/* Primeira instrução de uma tarefa: chama a função guardada num registrador com o argumento
   guardado em outro. Os dois vêm do quadro que contexto_criar() monta. */
void enlace_iniciar_pilha(void) __asm__("enlace_iniciar_pilha");

/* na biblioteca, só o que está em enlace_api.h é visível */
#ifdef __APPLE__
__asm__(".private_extern enlace_trocar_pilha\n.private_extern enlace_iniciar_pilha\n");
#else
__asm__(".hidden enlace_trocar_pilha\n.hidden enlace_iniciar_pilha\n");
#endif

#if defined(__x86_64__)   /* System V: rbp, rbx, r12-r15 e os controles de ponto flutuante */
__asm__(
    ".text\n"
    ".p2align 4\n"
    ".globl enlace_trocar_pilha\n"
    "enlace_trocar_pilha:\n"
    "    pushq %rbp\n"
    "    pushq %rbx\n"
    "    pushq %r12\n"
    "    pushq %r13\n"
    "    pushq %r14\n"
    "    pushq %r15\n"
    "    subq $8, %rsp\n"
    "    stmxcsr (%rsp)\n"
    "    fnstcw 4(%rsp)\n"
    "    movq %rsp, (%rdi)\n"
    "    movq %rsi, %rsp\n"
    "    ldmxcsr (%rsp)\n"
    "    fldcw 4(%rsp)\n"
    "    addq $8, %rsp\n"
    "    popq %r15\n"
    "    popq %r14\n"
    "    popq %r13\n"
    "    popq %r12\n"
    "    popq %rbx\n"
    "    popq %rbp\n"
    "    ret\n"
    ".globl enlace_iniciar_pilha\n"
    "enlace_iniciar_pilha:\n"
    "    movq %r12, %rdi\n"
    "    jmp *%r13\n"
);
/* controles FP, 6 registradores, endereço de entrada e um "endereço de retorno" nulo: ao
   entrar em enlace_iniciar_pilha, rsp fica em 8 (mod 16), como depois de um call de verdade */
#define QUADRO_PALAVRAS 9
#define QUADRO_ENTRADA 7
#define QUADRO_ARGUMENTO 4   /* r12 */
#define QUADRO_FUNCAO 3      /* r13 */
#else                     /* AAPCS64: x19-x30 e d8-d15 */
__asm__(
    ".text\n"
    ".p2align 4\n"
    ".globl enlace_trocar_pilha\n"
    "enlace_trocar_pilha:\n"
    "    sub sp, sp, #160\n"
    "    stp x19, x20, [sp, #0]\n"
    "    stp x21, x22, [sp, #16]\n"
    "    stp x23, x24, [sp, #32]\n"
    "    stp x25, x26, [sp, #48]\n"
    "    stp x27, x28, [sp, #64]\n"
    "    stp x29, x30, [sp, #80]\n"
    "    stp d8, d9, [sp, #96]\n"
    "    stp d10, d11, [sp, #112]\n"
    "    stp d12, d13, [sp, #128]\n"
    "    stp d14, d15, [sp, #144]\n"
    "    mov x9, sp\n"
    "    str x9, [x0]\n"
    "    mov sp, x1\n"
    "    ldp x19, x20, [sp, #0]\n"
    "    ldp x21, x22, [sp, #16]\n"
    "    ldp x23, x24, [sp, #32]\n"
    "    ldp x25, x26, [sp, #48]\n"
    "    ldp x27, x28, [sp, #64]\n"
    "    ldp x29, x30, [sp, #80]\n"
    "    ldp d8, d9, [sp, #96]\n"
    "    ldp d10, d11, [sp, #112]\n"
    "    ldp d12, d13, [sp, #128]\n"
    "    ldp d14, d15, [sp, #144]\n"
    "    add sp, sp, #160\n"
    "    ret\n"
    ".globl enlace_iniciar_pilha\n"
    "enlace_iniciar_pilha:\n"
    "    mov x0, x19\n"
    "    br x20\n"
);
#define QUADRO_PALAVRAS 20
#define QUADRO_ENTRADA 11   /* x30, pra onde o ret salta */
#define QUADRO_ARGUMENTO 0  /* x19 */
#define QUADRO_FUNCAO 1     /* x20 */
#endif

static void trocar_para(Enlace *en, Tarefa *t) { enlace_trocar_pilha(&en->ctx_escalonador, t->ctx); }
void trocar_para_escalonador(Enlace *en) { enlace_trocar_pilha(&en->tarefa_atual->ctx, en->ctx_escalonador); }
static void tarefa_entrada(Enlace *en) {
    tarefa_corpo(en);
    for (;;) trocar_para_escalonador(en);   /* não há pra onde retornar */
}
static void contexto_criar(Enlace *en, Tarefa *t) {
    t->pilha_c = xmalloc_pilha(en, TAREFA_TAM_PILHA);
    uintptr_t topo = ((uintptr_t)t->pilha_c + TAREFA_TAM_PILHA) & ~(uintptr_t)15;
    uint64_t *quadro = (uint64_t *)topo - QUADRO_PALAVRAS;
    memset(quadro, 0, QUADRO_PALAVRAS * sizeof *quadro);
#if defined(__x86_64__)
    /* a tarefa herda os controles de ponto flutuante de quem a criou */
    uint32_t mxcsr; uint16_t fcw;
    __asm__ volatile("stmxcsr %0\n\tfnstcw %1" : "=m"(mxcsr), "=m"(fcw));
    quadro[0] = mxcsr | (uint64_t)fcw << 32;
#endif
    quadro[QUADRO_ENTRADA] = (uint64_t)(uintptr_t)enlace_iniciar_pilha;
    quadro[QUADRO_ARGUMENTO] = (uint64_t)(uintptr_t)en;
    quadro[QUADRO_FUNCAO] = (uint64_t)(uintptr_t)tarefa_entrada;
    t->ctx = quadro;
}
void contexto_liberar(Enlace *en, Tarefa *t) { (void)en; xfree(en, t->pilha_c); }
void escalonador_preparar(Enlace *en) { (void)en; }
void escalonador_desfazer(Enlace *en) { (void)en; }

#else /* TAREFAS_PTHREAD */
/* Uma thread por tarefa, mas só a dona da 'vez' anda; as outras (e o escalonador) dormem.
   Continua cooperativo: o mutex serve pra passar a vez, não pra dividir trabalho. */
typedef struct { Enlace *en; Tarefa *tarefa; pthread_t thread; pthread_cond_t acorda; int morrer; jmp_buf fim; } TarefaThread;

/* com a trava; uma tarefa abandonada no meio volta para o começo da sua thread, que termina */
static void esperar_vez(Enlace *en, Tarefa *t) {
    TarefaThread *tt = t->ctx;
    while (en->vez != t && !tt->morrer) pthread_cond_wait(&tt->acorda, &en->trava_vez);
    if (tt->morrer) { pthread_mutex_unlock(&en->trava_vez); longjmp(tt->fim, 1); }
}
static void trocar_para(Enlace *en, Tarefa *t) {
    pthread_mutex_lock(&en->trava_vez);
    en->vez = t;
    pthread_cond_signal(&((TarefaThread *)t->ctx)->acorda);
    while (en->vez) pthread_cond_wait(&en->acorda_escalonador, &en->trava_vez);
    pthread_mutex_unlock(&en->trava_vez);
}
void trocar_para_escalonador(Enlace *en) {
    Tarefa *eu = en->tarefa_atual;
    pthread_mutex_lock(&en->trava_vez);
    en->vez = NULL;
    pthread_cond_signal(&en->acorda_escalonador);
    esperar_vez(en, eu);
    pthread_mutex_unlock(&en->trava_vez);
}
static void *tarefa_entrada(void *param) {
    TarefaThread *tt = param;
    Enlace *en = tt->en;
    if (setjmp(tt->fim) != 0) return NULL;
    pthread_mutex_lock(&en->trava_vez);
    esperar_vez(en, tt->tarefa);
    pthread_mutex_unlock(&en->trava_vez);
    tarefa_corpo(en);
    pthread_mutex_lock(&en->trava_vez);
    en->vez = NULL;
    pthread_cond_signal(&en->acorda_escalonador);
    pthread_mutex_unlock(&en->trava_vez);
    return NULL;
}
static void contexto_criar(Enlace *en, Tarefa *t) {
    TarefaThread *tt = xmalloc(en, sizeof *tt);
    pthread_attr_t attr;
    tt->en = en; tt->tarefa = t; tt->morrer = 0;
    t->ctx = tt;
    pthread_cond_init(&tt->acorda, NULL);
    pthread_attr_init(&attr);
    int falhou = pthread_attr_setstacksize(&attr, TAREFA_TAM_PILHA) != 0 ||
                 pthread_create(&tt->thread, &attr, tarefa_entrada, tt) != 0;
    pthread_attr_destroy(&attr);
    if (falhou) { pthread_cond_destroy(&tt->acorda); erro_fatal(en, "falha ao criar thread pra tarefa"); }
}
void contexto_liberar(Enlace *en, Tarefa *t) {
    TarefaThread *tt = t->ctx;
    pthread_mutex_lock(&en->trava_vez);
    tt->morrer = 1;   /* sem efeito se a tarefa já terminou */
    pthread_cond_signal(&tt->acorda);
    pthread_mutex_unlock(&en->trava_vez);
    pthread_join(tt->thread, NULL);
    pthread_cond_destroy(&tt->acorda);
    xfree(en, tt);
}
void escalonador_preparar(Enlace *en) {
    pthread_mutex_init(&en->trava_vez, NULL);
    pthread_cond_init(&en->acorda_escalonador, NULL);
}
void escalonador_desfazer(Enlace *en) {
    pthread_cond_destroy(&en->acorda_escalonador);
    pthread_mutex_destroy(&en->trava_vez);
}
#endif

/* roda a chamada guardada na tarefa (setada pelo escalonador em 'tarefa_atual' logo antes
   de trocar pra cá — tanto na primeira vez quanto em toda retomada depois de um 'ceder')
   até ela terminar; quem chama (tarefa_entrada) devolve o controle pro escalonador */
static void tarefa_corpo(Enlace *en) {
    Tarefa *t = en->tarefa_atual;
    t->limite_pilha = AQUI_NA_PILHA - TAREFA_TAM_PILHA + TAREFA_FOLGA_PILHA;
    if (setjmp(t->falha) == 0) {
        Value v = v_nulo();
        if (t->fazer) t->fazer(en, t->dado);
        else v = t->eh_principal ? chamar_funcao(en, t->chamada, en->globais, NULL, NULL, 0)
                                 : avaliar(en, t->chamada, t->env);
        en->tarefa_atual->saida = v;
        en->tarefa_atual->estado = CONCLUIDA;
    } else en->tarefa_atual->estado = FALHOU;   /* lancar_valor() deixou o erro em 'saida' */
}

static Tarefa *tarefa_alocar_base(Enlace *en) {
    Tarefa *t = xmalloc(en, sizeof(Tarefa));
    memset(t, 0, sizeof(Tarefa));
    t->pilha_retorno = xmalloc(en, MAX_PROFUNDIDADE * sizeof(jmp_buf));
    t->valor_retorno = xmalloc(en, MAX_PROFUNDIDADE * sizeof(Value));
    t->pilha_excecao = xmalloc(en, MAX_PROFUNDIDADE * sizeof(jmp_buf));
    t->capturando = xmalloc(en, MAX_PROFUNDIDADE);
    t->valor_excecao = xmalloc(en, MAX_PROFUNDIDADE * sizeof(Value));
    contexto_criar(en, t);   /* por último: só uma tarefa com contexto entra na lista */
    t->seguinte = en->tarefas;
    if (en->tarefas) en->tarefas->anterior = t;
    en->tarefas = t;
    return t;
}
/* devolve uma referência para quem a criou */
static Value tarefa_criar(Enlace *en, const Node *onde, Node *chamada, Env *env) {
    Tarefa *t = tarefa_alocar_base(en);
    t->chamada = chamada;
    t->env = env;
    env_retain(env); /* a tarefa pode rodar bem depois de quem a criou já ter saído de escopo */
    t->registro = registro_new(en);
    t->registro->tarefa = t;
    t->registro->onde = onde;
    entrar_na_fila(&en->prontas, t);
    return (Value){ .tipo = V_TAREFA, .list = rclist_retain(&t->registro->caixa) };
}
static Node *ident_oculto(Enlace *en, int i, Lugar onde) {
    char nome[24];
    snprintf(nome, sizeof nome, "tarefa:%d", i);   /* ':' não existe em nome de variável */
    Node *n = node_new(en, ND_IDENT, onde);
    n->str = xstrdup(en, nome);
    return n;
}
/* 'tarefa f(x)' calcula 'f' e 'x' já, e deixa pra depois só a chamada: a tarefa recebe os
   valores de quando foi agendada. Eles ficam num escopo próprio dela, e 'n->b' é a mesma chamada
   lendo desse escopo (montada uma vez por 'tarefa' do código). */
Value agendar_tarefa(Enlace *en, Node *n, Env *env) {
    Node *c = n->a;
    if (c->tipo != ND_CALL) return tarefa_criar(en, n, c, env);
    int construtor = c->a->tipo == ND_IDENT && (eh_tag_construtora(c->a->str) || achar_tipo_escrito(en, c->a->str, c->arquivo));
    int metodo = c->a->tipo == ND_FIELD;
    if (!n->b) {
        en->arquivo_atual = c->arquivo;   /* os nós novos ficam no lugar da chamada */
        Node *d = node_new(en, ND_CALL, c->onde);
        d->names = c->names;
        for (int i = 0; i < c->list_len; i++) list_add(en, &d->list, &d->list_len, ident_oculto(en, i, c->onde));
        Node *alvo = construtor ? c->a : ident_oculto(en, -1, c->onde);
        if (metodo) {
            d->a = node_new(en, ND_FIELD, c->a->onde);
            d->a->str = c->a->str;
            d->a->a = alvo;
        } else d->a = alvo;
        n->b = d;
    }
    int marca = en->tarefa_atual->n_vivos;
    Env *valores = abrir_escopo(en, en->globais);   /* não o de quem cria: as variáveis de lá durariam tanto quanto a tarefa */
    if (!construtor) env_definir(en, valores, "tarefa:-1", avaliar(en, metodo ? c->a->a : c->a, env));
    for (int i = 0; i < c->list_len; i++) env_definir(en, valores, n->b->list[i]->str, avaliar(en, c->list[i], env));
    Value r = tarefa_criar(en, n, n->b, valores);
    soltar_vivos(en, marca);
    return r;
}
/* roda 'decl_principal' ou, na biblioteca, 'fazer' */
Tarefa *tarefa_criar_principal(Enlace *en, Node *decl_principal, void (*fazer)(Enlace *, void *), void *dado) {
    Tarefa *t = tarefa_alocar_base(en);
    t->chamada = decl_principal;
    t->fazer = fazer; t->dado = dado;
    t->eh_principal = 1;
    return t;
}
static void tarefa_liberar(Enlace *en, Tarefa *t) {
    if (t->anterior) t->anterior->seguinte = t->seguinte; else en->tarefas = t->seguinte;
    if (t->seguinte) t->seguinte->anterior = t->anterior;
    xfree(en, t->pilha_retorno); xfree(en, t->valor_retorno);
    xfree(en, t->pilha_excecao); xfree(en, t->valor_excecao); xfree(en, t->capturando);
    xfree(en, t->vivos);
    env_release(en, t->env);
    contexto_liberar(en, t);
    xfree(en, t);
}

/* Devolve as pilhas e threads das tarefas de uma instância que terminou no meio. O resto do que elas tinham sai com a instância. */
void abandonar_tarefas(Enlace *en) {
    for (Tarefa *t = en->tarefas; t; t = t->seguinte) contexto_liberar(en, t);
    en->tarefas = NULL;
}

/* ---- falhas que ninguém observou ---- */

static void tirar_das_falhas(Enlace *en, Registro *r) {
    if (r->ant_falha) r->ant_falha->prox_falha = r->prox_falha; else en->falhas = r->prox_falha;
    if (r->prox_falha) r->prox_falha->ant_falha = r->ant_falha; else en->ultima_falha = r->ant_falha;
    r->na_lista = 0;
}
/* 'r' ficou sem referências antes de alguém observar a falha: dura até o relato, com a referência da lista */
void relatar_depois(Enlace *en, Registro *r) {
    r->caixa.rc = 1;
    r->perdida = 1;
    en->n_perdidas++;
}
/* Escreve as que ninguém mais pode observar, ou todas, no fim. Não pede memória: também é usada quando ela acabou. */
void relatar_falhas(Enlace *en, int todas) {
    if (!todas && !en->n_perdidas) return;
    for (Registro *r = en->falhas, *prox; r; r = prox) {
        prox = r->prox_falha;
        if (!todas && !r->perdida) continue;
        tirar_das_falhas(en, r);
        escrever_erros(en, "erro na tarefa da %s%slinha %d: %s\n", r->onde->arquivo ? en->arquivos[r->onde->arquivo].caminho : "",
                r->onde->arquivo ? ", " : "", r->onde->onde.linha, r->caixa.itens[0]->str);
        if (!en->codigo) en->codigo = 1;
        if (r->perdida) rclist_release(en, &r->caixa);
    }
    en->n_perdidas = 0;
}

/* ---- fim de uma execução ---- */

/* O único lugar em que uma tarefa acaba, nunca a que está rodando. 'saida' é consumida. Nada aqui executa código do programa: se
   um dia houver um bloco de limpeza, é daqui que ele será chamado. */
static void terminar(Enlace *en, Tarefa *t, Estado estado, Value saida) {
    Registro *r = t->registro;
    sair_da_fila(t);
    if (estado != CANCELADA) rclist_push(en, &r->caixa, saida);
    r->estado = estado;
    r->tarefa = NULL;
    if (estado == FALHOU) {
        r->ant_falha = en->ultima_falha;
        if (en->ultima_falha) en->ultima_falha->prox_falha = r; else en->falhas = r;
        en->ultima_falha = r;
        r->na_lista = 1;
    }
    for (Tarefa *e; (e = t->espera_por_ela.ini); ) {
        sair_da_fila(e);
        e->esperando = NULL;
        entrar_na_fila(&en->prontas, e);
    }
    soltar_execucao(en, t);
    tarefa_liberar(en, t);
    rclist_release(en, &r->caixa);
}

static Registro *tarefa_do_argumento(Enlace *en, Value *args, int nargs, const char *nome) {
    if (nargs != 1 || args[0].tipo != V_TAREFA) lancar_erro_na_chamada(en, "%s() espera 1 argumento Tarefa", nome);
    return (Registro *)(void *)args[0].list;
}
Value builtin_esperar(Enlace *en, Value *args, int nargs) {
    Registro *r = tarefa_do_argumento(en, args, nargs, "esperar");
    Tarefa *eu = en->tarefa_atual;
    if (r->tarefa) {
        for (Tarefa *t = r->tarefa; t; t = t->esperando) {
            passo(en, NULL);
            if (t == eu) lancar_erro_na_chamada(en, r->tarefa == eu ? "uma tarefa não pode esperar por ela mesma"
                                                                    : "esta tarefa já é esperada, direta ou indiretamente, pela que ela quer esperar");
        }
        eu->esperando = r->tarefa;
        entrar_na_fila(&r->tarefa->espera_por_ela, eu);
        trocar_para_escalonador(en);
    }
    if (r->estado == CANCELADA) lancar_erro_na_chamada(en, "a tarefa foi cancelada");
    Value v = *r->caixa.itens[0];
    value_retain(v);
    if (r->estado == CONCLUIDA) return v;
    if (r->na_lista) tirar_das_falhas(en, r);   /* observada a partir daqui */
    lancar_valor(en, v);
}
Value builtin_cancelar(Enlace *en, Value *args, int nargs) {
    Registro *r = tarefa_do_argumento(en, args, nargs, "cancelar");
    if (r->tarefa == en->tarefa_atual) lancar_erro_na_chamada(en, "uma tarefa não pode cancelar ela mesma");
    if (r->tarefa) terminar(en, r->tarefa, CANCELADA, v_nulo());
    return v_nulo();
}

/* Laço principal do escalonador: roda até a tarefa 'principal' terminar, cancela as que sobraram e relata as falhas que ninguém
   observou. Um erro que a 'principal' não capturou é o último, porque aconteceu depois delas. */
void escalonador_rodar(Enlace *en, Tarefa *principal) {
    entrar_na_fila(&en->prontas, principal);
    while (principal->estado == EM_ANDAMENTO) {
        Tarefa *vez = en->prontas.ini;   /* sempre há: ninguém espera por quem, no fim, espera por ele */
        sair_da_fila(vez);
        en->tarefa_atual = vez;
        trocar_para(en, vez);
        en->tarefa_atual = NULL;
        if (en->encerrando) { relatar_falhas(en, 1); return; }
        if (vez->estado == EM_ANDAMENTO) { if (!vez->fila) entrar_na_fila(&en->prontas, vez); }   /* em 'esperar', já está em outra */
        else if (vez != principal) terminar(en, vez, vez->estado, vez->saida);
        if (principal->estado == EM_ANDAMENTO) relatar_falhas(en, 0);   /* no fim, todas juntas, na ordem em que ocorreram */
    }
    while (en->tarefas != principal) terminar(en, en->tarefas, CANCELADA, v_nulo());   /* a 'principal' foi a primeira a entrar na lista */
    relatar_falhas(en, 1);
    if (principal->estado == FALHOU) { escrever_erros(en, "erro: %s\n", principal->saida.str); en->codigo = 1; }
    value_release(en, principal->saida);
    soltar_execucao(en, principal);
    tarefa_liberar(en, principal);
}

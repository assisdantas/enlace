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

   A tarefa "principal" (que roda a função 'principal()') passa a rodar dentro desse mesmo
   mecanismo, como só mais uma tarefa — quando ela termina, o processo sai imediatamente;
   tarefas ainda pendentes na fila são abandonadas (mesmo comportamento de goroutines em Go
   sem 'sync.WaitGroup': nada espera por elas por padrão).
   ============================================================ */
/* Espaço RESERVADO por tarefa; memória física só é ocupada conforme a pilha é usada. */
#ifdef __SANITIZE_ADDRESS__
#define TAREFA_TAM_PILHA (32 * 1024 * 1024)   /* o detector de erros de memória multiplica o gasto de cada chamada */
#else
#define TAREFA_TAM_PILHA (8 * 1024 * 1024)
#endif
#define TAREFA_PILHA_INICIAL (64 * 1024)   /* parte já comprometida na criação (só Windows) */
#define TAREFA_FOLGA_PILHA (128 * 1024)    /* sobra pra builtins, libc e pro próprio erro */

static void enfileirar_tarefa(Enlace *en, Tarefa *t) {
    t->prox = NULL;
    if (en->fila_pronta_fim) en->fila_pronta_fim->prox = t; else en->fila_pronta_ini = t;
    en->fila_pronta_fim = t;
}
static Tarefa *desenfileirar_tarefa(Enlace *en) {
    if (!en->fila_pronta_ini) return NULL;
    Tarefa *t = en->fila_pronta_ini;
    en->fila_pronta_ini = t->prox;
    if (!en->fila_pronta_ini) en->fila_pronta_fim = NULL;
    t->prox = NULL;
    return t;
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
    Value v = t->eh_principal ? chamar_funcao(en, t->chamada, en->globais, NULL, NULL, 0)
                               : avaliar(en, t->chamada, t->env);
    value_release(en, v);
    t->concluida = 1;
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
static Tarefa *tarefa_criar(Enlace *en, Node *chamada, Env *env) {
    Tarefa *t = tarefa_alocar_base(en);
    t->chamada = chamada;
    t->env = env;
    env_retain(env); /* a tarefa pode rodar bem depois de quem a criou já ter saído de escopo */
    return t;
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
void agendar_tarefa(Enlace *en, Node *n, Env *env) {
    Node *c = n->a;
    if (c->tipo != ND_CALL) { enfileirar_tarefa(en, tarefa_criar(en, c, env)); return; }
    int construtor = c->a->tipo == ND_IDENT && (eh_tag_construtora(c->a->str) || achar_tipo_decl(en, c->a->str));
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
    Env *valores = abrir_escopo(en, env);
    if (!construtor) env_definir(en, valores, "tarefa:-1", avaliar(en, metodo ? c->a->a : c->a, env));
    for (int i = 0; i < c->list_len; i++) env_definir(en, valores, n->b->list[i]->str, avaliar(en, c->list[i], env));
    enfileirar_tarefa(en, tarefa_criar(en, n->b, valores));
    soltar_vivos(en, marca);
}
Tarefa *tarefa_criar_principal(Enlace *en, Node *decl_principal) {
    Tarefa *t = tarefa_alocar_base(en);
    t->chamada = decl_principal;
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

/* laço principal do escalonador: roda até a tarefa 'principal' terminar. Tarefas que cedem
   voltam pro fim da fila; tarefas que terminam são liberadas. As que sobram, inclusive a
   'principal', são de fechar(). */
void escalonador_rodar(Enlace *en, Tarefa *principal) {
    enfileirar_tarefa(en, principal);
    while (!principal->concluida) {
        Tarefa *prox = desenfileirar_tarefa(en);
        if (!prox) break; /* fila vazia sem 'principal' concluída não deveria acontecer */
        en->tarefa_atual = prox;
        trocar_para(en, prox);
        en->tarefa_atual = NULL;
        if (en->encerrando) return;
        if (prox->concluida) { if (prox != principal) tarefa_liberar(en, prox); }
        else enfileirar_tarefa(en, prox);
    }
}

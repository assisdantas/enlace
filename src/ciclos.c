/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* Libera valores que se referem em círculo, que a contagem de referências sozinha não solta.

   Não procura raízes: de cada lista ou escopo acompanhado, desconta as referências que vêm de outros
   acompanhados. O que ainda tem alguma, de uma variável, da pilha C ou de onde for, está em uso, com tudo que
   alcança. O resto só existe para si mesmo. Uma referência que ninguém soltou por engano apenas mantém o valor
   vivo; nunca o contrário. Não aloca memória nem usa recursão.

   Acompanhados são só os que podem formar um círculo: listas e 'tipo's que já guardaram outra lista, outro 'tipo'
   ou uma função com variáveis; e os escopos que uma função guarda. Uma lista de números não custa nada aqui. */

#include "enlace.h"

/* ENLACE_CICLOS_SEMPRE procura a cada instrução, para os testes; só espaça as procuras em estruturas grandes. */
#ifdef ENLACE_CICLOS_SEMPRE
#define ESPERA_MINIMA 0
#define BYTES_POR_REFERENCIA 10
#else
#define ESPERA_MINIMA (16u << 20)
/* A espera cresce com o que sobreviveu à última procura, para que cada uma custe uma pequena fração do que o programa
   gastou para pedir essa memória. O que foi liberado não conta, ou a espera cresceria sem parar. */
#define BYTES_POR_REFERENCIA 200
#endif

static void pendurar(Elo *cabeca, Elo *e) {
    e->prox = cabeca; e->ant = cabeca->ant;
    cabeca->ant->prox = e; cabeca->ant = e;
}
static void desligar(Elo *e) { e->ant->prox = e->prox; e->prox->ant = e->ant; }

void acompanhar(Enlace *en, Elo *e) {
    if (!en->acompanhados) {
        en->acompanhados = xmalloc(en, sizeof(Elo));
        en->acompanhados->ant = en->acompanhados->prox = en->acompanhados;
    }
    pendurar(en->acompanhados, e);
}
/* 'e' e os escopos em volta, até um que já é acompanhado. Os globais duram até o fim do programa. */
void acompanhar_env(Enlace *en, Env *e) {
    for (; e != en->globais && !e->elo.ant; e = e->pai) acompanhar(en, &e->elo);
}

static Elo *elo_de(Value v) {
    Elo *e = NULL;
    if (v.tipo == V_LIST || v.tipo == V_TAGGED || v.tipo == V_STRUCT || v.tipo == V_TAREFA) e = v.list ? &v.list->elo : NULL;
    else if (v.tipo == V_FUNC) e = &v.closure->elo;
    return e && e->ant ? e : NULL;
}
/* chama 'f' para cada referência contada de 'e' a outro acompanhado, e devolve quantas olhou */
static uint64_t referencias(Elo *e, void (*f)(Elo *cabeca, Elo *alvo), Elo *cabeca) {
    if (!e->eh_env) {
        RcList *l = (RcList *)e;
        for (int i = 0; i < l->len; i++) { Elo *alvo = elo_de(*l->itens[i]); if (alvo) f(cabeca, alvo); }
        return (uint64_t)l->len + 1;
    }
    Env *env = (Env *)e;
    for (int i = 0; i < env->len; i++) {
        Elo *alvo = elo_de(env->entradas[i].valor);
        if (alvo && alvo != e) f(cabeca, alvo);   /* a função guardada no próprio escopo não é contada: ver desfaz_autorreferencia() */
    }
    if (env->pai && env->pai->elo.ant) f(cabeca, &env->pai->elo);
    return (uint64_t)env->len + 1;
}
static void descontar(Elo *cabeca, Elo *alvo) { (void)cabeca; alvo->de_fora--; }
static void salvar(Elo *vivos, Elo *alvo) {
    if (alvo->de_fora) return;
    alvo->de_fora = 1;
    desligar(alvo);
    pendurar(vivos, alvo);
}
static int *contagem(Elo *e) { return e->eh_env ? &((Env *)e)->rc : &((RcList *)e)->rc; }

void liberar_ciclos(Enlace *en) {
    Elo *todos = en->acompanhados, vivos, lixo;
    uint64_t trabalho = 0;
    if (todos && todos->prox != todos) {
        for (Elo *e = todos->prox; e != todos; e = e->prox) e->de_fora = *contagem(e);
        for (Elo *e = todos->prox; e != todos; e = e->prox) referencias(e, descontar, NULL);

        vivos.ant = vivos.prox = &vivos;
        for (Elo *e = todos->prox, *prox; e != todos; e = prox) {
            prox = e->prox;
            if (e->de_fora) { desligar(e); pendurar(&vivos, e); }
        }
        for (Elo *e = vivos.prox; e != &vivos; e = e->prox) trabalho += referencias(e, salvar, &vivos);

        /* os que sobraram em 'todos' passam para 'lixo', e os vivos voltam */
        lixo.ant = lixo.prox = &lixo;
        if (todos->prox != todos) { lixo = *todos; lixo.prox->ant = lixo.ant->prox = &lixo; }
        todos->ant = todos->prox = todos;
        if (vivos.prox != &vivos) { *todos = vivos; todos->prox->ant = todos->ant->prox = todos; }

        /* com uma referência a mais, nenhum some enquanto os outros são esvaziados */
        for (Elo *e = lixo.prox; e != &lixo; e = e->prox) ++*contagem(e);
        for (Elo *e = lixo.prox; e != &lixo; e = e->prox) if (e->eh_env) esvaziar_env(en, (Env *)e); else esvaziar_lista(en, (RcList *)e);
        while (lixo.prox != &lixo) { Elo *e = lixo.prox; if (e->eh_env) env_release(en, (Env *)e); else rclist_release(en, (RcList *)e); }
    }
    uint64_t espera = trabalho * BYTES_POR_REFERENCIA;
    espera = espera > ESPERA_MINIMA ? espera : ESPERA_MINIMA;
    if (en->uso.memoria_mb) {   /* antes de chegar ao limite, mas sem passar o tempo todo procurando */
        uint64_t limite = en->uso.memoria_mb << 20, metade = en->em_uso < limite ? (limite - en->em_uso) / 2 : 0;
        uint64_t minimo = 4096 + trabalho * (BYTES_POR_REFERENCIA / 10);
        if (metade < espera) espera = metade > minimo ? metade : minimo;
    }
    en->procurar_em = en->alocado + espera;
}

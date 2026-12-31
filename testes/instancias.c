/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* Vários programas Enlace no mesmo processo, sem um interferir no outro.

   Uso: instancias <pasta temporária> < lista de programas   (testes/instancias.sh compila e chama)

   Roda todos os programas em sequência e depois em várias threads ao mesmo tempo, metade delas com limites folgados, cada uma começando
   por um programa diferente. Cada resultado precisa ser igual ao esperado, que veio de um processo só para
   aquele programa e fica ao lado dele, no ERP Lab, ou em testes/esperado/. No fim, toda a memória pedida precisa ter sido devolvida. */
#ifndef _WIN32
#define _DEFAULT_SOURCE 1
#endif
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static atomic_long blocos_vivos;
static void *contar_novo(void *p) { if (p) atomic_fetch_add(&blocos_vivos, 1); return p; }
static void contar_free(void *p) { if (p) atomic_fetch_sub(&blocos_vivos, 1); free(p); }
static void *contar_malloc(size_t n) { return contar_novo(malloc(n)); }
static void *contar_calloc(size_t n, size_t t) { return contar_novo(calloc(n, t)); }
#define malloc contar_malloc
#define calloc contar_calloc
#define free contar_free
/* tudo menos main.c, num arquivo só, para trocar as funções de memória */
#include "../src/base.c"
#include "../src/permissoes.c"
#include "../src/analise.c"
#include "../src/formatador.c"
#include "../src/datas.c"
#include "../src/decimal.c"
#include "../src/lexador.c"
#include "../src/parser.c"
#include "../src/modulos.c"
#include "../src/valores.c"
#include "../src/ciclos.c"
#include "../src/avaliador.c"
#include "../src/biblioteca.c"
#include "../src/sugestoes.c"
#include "../src/checador.c"
#include "../src/tarefas.c"
#include "../src/instancia.c"
#undef malloc
#undef calloc
#undef free

#ifndef _WIN32
#include <pthread.h>
#endif

#define THREADS 8
#define VOLTAS 3
#define TAM_RESULTADO (256 * 1024)

static char programas[2000][256]; static int n_programas;
static const char *pasta;
static atomic_int falhas;

/* acrescenta o arquivo sem os '\r' nem, como faz o rodar.sh, as quebras de linha do fim */
static size_t juntar(char *buf, size_t len, FILE *f) {
    size_t inicio = len;
    int c;
    rewind(f);
    while ((c = fgetc(f)) != EOF) if (c != '\r' && len < TAM_RESULTADO - 64) buf[len++] = (char)c;
    while (len > inicio && buf[len - 1] == '\n') len--;
    return len;
}
static void conferir_programa(const char *programa, int id) {
    char caminho[1024], nome[256], *obtido = malloc(TAM_RESULTADO), *esperado = malloc(TAM_RESULTADO);
    const char *barra = strrchr(programa, '/');
    snprintf(nome, sizeof nome, "%s", barra ? barra + 1 : programa);
    *strrchr(nome, '.') = 0;
    snprintf(caminho, sizeof caminho, "%s/saida%d", pasta, id); FILE *saida = fopen(caminho, "w+b");
    snprintf(caminho, sizeof caminho, "%s/erros%d", pasta, id); FILE *erros = fopen(caminho, "w+b");
    snprintf(caminho, sizeof caminho, "%.*s.txt", (int)(strrchr(programa, '.') - programa), programa); FILE *f = fopen(caminho, "rb");
    if (!f) { snprintf(caminho, sizeof caminho, "testes/esperado/%s.txt", nome); f = fopen(caminho, "rb"); }
    if (!obtido || !esperado || !saida || !erros || !f) { fprintf(stderr, "não foi possível preparar '%s'\n", nome); exit(2); }
    esperado[juntar(esperado, 0, f)] = 0;
    int codigo = enlace_rodar(programa, EXECUTAR, 0, id % 2 ? &(LimitesDeUso){ .memoria_mb = 4096, .segundos = 600, .restrito = 1, .ler = (const char *[]){"."}, .n_ler = 1 } : NULL, NULL, saida, erros);
    size_t len = juntar(obtido, 0, saida);
    len += (size_t)sprintf(obtido + len, "\n--- erros\n");
    len = juntar(obtido, len, erros);
    sprintf(obtido + len, "\n--- codigo %d", codigo);
    if (strcmp(obtido, esperado) != 0) {
        if (atomic_fetch_add(&falhas, 1) < 5) fprintf(stderr, "FALHOU %s (thread %d)\n--- obtido:\n%.600s\n", nome, id, obtido);
    }
    fclose(saida); fclose(erros); fclose(f);
    free(obtido); free(esperado);
}
static void rodar_todos(int id) {
    for (int v = 0; v < VOLTAS; v++)
        for (int i = 0; i < n_programas; i++) conferir_programa(programas[(i + id * 7) % n_programas], id);
}

#ifdef _WIN32
static DWORD WINAPI corpo_da_thread(LPVOID id) { rodar_todos((int)(intptr_t)id); return 0; }
#else
static void *corpo_da_thread(void *id) { rodar_todos((int)(intptr_t)id); return NULL; }
#endif

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    pasta = argv[1];
    while (n_programas < 2000 && scanf("%255s", programas[n_programas]) == 1) n_programas++;
    if (n_programas == 0) return 2;
    rodar_todos(0);
    printf("em sequência: %d execuções, %d falha(s)\n", VOLTAS * n_programas, atomic_load(&falhas));
    /* 2 MB de pilha, a menor que o interpretador encontra num processo comum */
#ifdef _WIN32
    HANDLE t[THREADS];
    for (int i = 0; i < THREADS; i++) t[i] = CreateThread(NULL, 2 * 1024 * 1024, corpo_da_thread, (LPVOID)(intptr_t)(i + 1), STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    WaitForMultipleObjects(THREADS, t, TRUE, INFINITE);
#else
    pthread_t t[THREADS];
    pthread_attr_t attr;
    pthread_attr_init(&attr); pthread_attr_setstacksize(&attr, 2 * 1024 * 1024);
    for (int i = 0; i < THREADS; i++) if (pthread_create(&t[i], &attr, corpo_da_thread, (void *)(intptr_t)(i + 1)) != 0) return 2;
    for (int i = 0; i < THREADS; i++) pthread_join(t[i], NULL);
#endif
    printf("em %d threads: %d execuções, %d falha(s) no total\n", THREADS, THREADS * VOLTAS * n_programas, atomic_load(&falhas));
    printf("memória não devolvida: %ld bloco(s)\n", atomic_load(&blocos_vivos));
    return atomic_load(&falhas) || atomic_load(&blocos_vivos) ? 1 : 0;
}

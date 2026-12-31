/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* Programas malformados aos milhares, e falta de memória e de tempo em cada ponto possível.

   Uso: malformados <segundos> <semente> <programa.enlace>...   (testes/malformados.sh compila e chama)

   Primeiro, cada programa roda uma vez para cada pedido de memória que ele faz, com aquele pedido
   recusado: precisa terminar com o erro "sem memória". O mesmo com o tempo, que acaba em cada passo da carga e da
   execução. Depois, até acabar o tempo, trechos dos programas
   são apagados, repetidos, trocados e misturados; cada resultado é conferido e executado.

   Em todos os casos o interpretador precisa devolver um código de saída conhecido e toda a memória. O
   programa em teste fica em 'atual.enlace', na pasta atual: se o processo cair, é ele o culpado. */
#ifndef _WIN32
#define _DEFAULT_SOURCE 1
#endif
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ---------------- memória contada e recusada ---------------- */

static atomic_long blocos_vivos;
static long pedidos, bytes_pedidos;
static long recusar_pedido;                /* 0 = nenhum */
static int recusar_seguintes;              /* recusa também todos os que vêm depois */
/* Também encerram um laço sem fim, porque cada volta de um laço pede memória para o seu escopo. */
#define LIMITE_PEDIDOS 60000
#define LIMITE_BYTES (64L * 1024 * 1024)

static int recusado(size_t n) {
    pedidos++;
    bytes_pedidos += n >= 8 * 1024 * 1024 ? 64 * 1024 : (long)n;   /* pilha de tarefa: quase toda só reservada */
    if (recusar_pedido && (pedidos == recusar_pedido || (recusar_seguintes && pedidos > recusar_pedido))) return 1;
    return pedidos > LIMITE_PEDIDOS || bytes_pedidos > LIMITE_BYTES;
}
static void *contar_novo(void *p) { if (p) atomic_fetch_add(&blocos_vivos, 1); return p; }
static void contar_free(void *p) { if (p) atomic_fetch_sub(&blocos_vivos, 1); free(p); }
static void *contar_malloc(size_t n) { return recusado(n) ? NULL : contar_novo(malloc(n)); }
static void *contar_calloc(size_t n, size_t t) { return recusado(n * t) ? NULL : contar_novo(calloc(n, t)); }
static void *contar_realloc(void *p, size_t n) { return recusado(n) ? NULL : realloc(p, n); }

/* 'atual.enlace' fica aberto o tempo todo: reabrir um arquivo recém-gravado é lento com antivírus */
#ifdef _WIN32
#include <io.h>
#include <wchar.h>
#define cortar_arquivo(f) _chsize(_fileno(f), 0)
#else
#include <unistd.h>
#define cortar_arquivo(f) ftruncate(fileno(f), 0)
#endif
static FILE *atual;
#ifdef _WIN32
static FILE *abrir_teste(const wchar_t *c, const wchar_t *m) {
    if (atual && wcscmp(c, L"atual.enlace") == 0) { rewind(atual); return atual; }
    return _wfopen(c, m);
}
#define _wfopen abrir_teste
#else
static FILE *abrir_teste(const char *c, const char *m) {
    if (atual && strcmp(c, "atual.enlace") == 0) { rewind(atual); return atual; }
    return fopen(c, m);
}
#define fopen abrir_teste
#endif
static int fechar_teste(FILE *f) { return f == atual ? 0 : fclose(f); }
#define fclose fechar_teste
#define malloc contar_malloc
#define calloc contar_calloc
#define realloc contar_realloc
#define free contar_free
/* um relógio que só anda quando o teste manda, e que o interpretador olha a cada passo */
#define PASSOS_ENTRE_CONFERENCIAS 1
#define LIMITE_PASSOS 60000
static long olhadas, acabar_na;            /* em que olhada o tempo acaba; 0 = nunca */
static uint64_t relogio_do_teste(void) { olhadas++; return (acabar_na && olhadas > acabar_na) || olhadas > LIMITE_PASSOS ? 1000000 : 0; }
#ifdef _WIN32
#include <windows.h>
#define GetTickCount64 relogio_do_teste
#else
static int ler_relogio(clockid_t qual, struct timespec *ts) {
    if (qual != CLOCK_MONOTONIC) return clock_gettime(qual, ts);
    *ts = (struct timespec){ (time_t)(relogio_do_teste() / 1000), 0 };
    return 0;
}
#define clock_gettime ler_relogio
#endif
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
#undef _wfopen
#undef fopen
#undef fclose
#undef malloc
#undef calloc
#undef realloc
#undef free
#undef GetTickCount64
#undef clock_gettime

/* ---------------- execução ---------------- */

static FILE *saida, *erros;
static char texto_erros[64 * 1024];
static long falhas;

static const char *aqui[] = {"."};   /* com permissões, para que a conferência dos caminhos também fique sem memória */
static LimitesDeUso limites = {.restrito = 1, .ler = aqui, .n_ler = 1, .gravar = aqui, .n_gravar = 1};   /* só ao executar */
static int rodar_programa(const char *arquivo, Modo modo) {
    rewind(saida); rewind(erros);
    pedidos = bytes_pedidos = olhadas = 0;
    int codigo = enlace_rodar(arquivo, modo, modo != EXECUTAR, modo == EXECUTAR ? &limites : NULL, NULL, saida, erros);
    long n = ftell(erros);
    if (n > (long)sizeof texto_erros - 1) n = (long)sizeof texto_erros - 1;
    rewind(erros);
    texto_erros[fread(texto_erros, 1, (size_t)n, erros)] = 0;
    return codigo;
}
static void falhou(const char *motivo, const char *arquivo, int codigo) {
    printf("FALHOU %s: %s (código %d, pedido %ld recusado, %ld bloco(s) não devolvidos)\n%.500s\n",
           arquivo, motivo, codigo, recusar_pedido, atomic_load(&blocos_vivos), texto_erros);
    atomic_store(&blocos_vivos, 0);
    if (++falhas >= 5) { printf("muitas falhas; interrompido\n"); exit(1); }
}

/* ---------------- falta de memória ---------------- */

static uint64_t estado;
static uint64_t acaso(uint64_t n) {   /* SplitMix64, de Sebastiano Vigna (domínio público) */
    uint64_t z = (estado += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return (z ^ (z >> 31)) % n;
}
#define PONTOS_POR_PROGRAMA 1500
/* malformados.sh divide o trabalho entre processos: cada um interrompe todos os programas, em uma parte dos pontos, e
   depois sorteia outros. Dividir os programas deixaria um processo só com os mais demorados. */
static int parte, partes;

static long faltar_memoria(const char *arquivo) {
    recusar_pedido = 0;
    rodar_programa(arquivo, EXECUTAR);
    long total = pedidos < LIMITE_PEDIDOS ? pedidos : LIMITE_PEDIDOS, passo = total / PONTOS_POR_PROGRAMA + 1, feitos = 0, vez = 0;
    for (long k = 1 + (passo > 1 ? (long)acaso((uint64_t)passo) : 0); k <= total; k += passo) {
        if (vez++ % partes != parte) continue;
        recusar_pedido = k;
        recusar_seguintes = k & 1;
        int codigo = rodar_programa(arquivo, EXECUTAR);
        if (atomic_load(&blocos_vivos) != 0) falhou("memória não devolvida", arquivo, codigo);
        /* um programa que sorteia valores pode pedir menos desta vez */
        else if (pedidos >= k && (codigo != 1 || !strstr(texto_erros, "erro: sem memória\n"))) falhou("falta de memória não percebida", arquivo, codigo);
        feitos++;
    }
    recusar_pedido = recusar_seguintes = 0;
    return feitos;
}

/* ---------------- falta de tempo ---------------- */

static long faltar_tempo(const char *arquivo, long *na_carga) {
    limites.segundos = 1;   /* acabar_na = 0: só para contar */
    rodar_programa(arquivo, EXECUTAR);
    long total = olhadas < LIMITE_PASSOS ? olhadas : LIMITE_PASSOS, passo = total / PONTOS_POR_PROGRAMA + 1, feitos = 0, vez = 0;
    /* a primeira olhada é a que marca o começo */
    for (long k = 1 + (passo > 1 ? (long)acaso((uint64_t)passo) : 0); k < total; k += passo) {
        if (vez++ % partes != parte) continue;
        acabar_na = k;
        int codigo = rodar_programa(arquivo, EXECUTAR);
        const char *erro = strstr(texto_erros, "o programa passou do limite de 1 segundo");
        if (atomic_load(&blocos_vivos) != 0) falhou("memória não devolvida, sem tempo", arquivo, codigo);
        else if (olhadas > k && (codigo != CODIGO_LIMITE || !erro)) falhou("falta de tempo não percebida", arquivo, codigo);
        *na_carga += erro && strstr(erro, "ao carregar");
        feitos++;
    }
    limites.segundos = acabar_na = 0;
    return feitos;
}

/* ---------------- programas malformados ---------------- */

typedef struct { const char *ini; int len; } Pedaco;
typedef struct { Pedaco *itens; int len; } Programa;
static Programa *corpus; static int n_corpus;
static Pedaco trabalho[200000]; static int n_trabalho;

static int de_nome(int c) { return c == '_' || c >= 0x80 || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
/* corta o texto em nomes, números, textos, espaços, quebras de linha e sinais */
static Programa cortar(const char *s) {
    Programa p = { malloc((strlen(s) + 1) * sizeof(Pedaco)), 0 };
    while (*s) {
        const char *ini = s;
        if (de_nome((unsigned char)*s)) while (de_nome((unsigned char)*s)) s++;
        else if (*s == ' ') while (*s == ' ') s++;
        else if (*s == '"') { s++; while (*s && *s != '"' && *s != '\n') s += s[0] == '\\' && s[1] ? 2 : 1; if (*s == '"') s++; }
        else s++;
        p.itens[p.len++] = (Pedaco){ ini, (int)(s - ini) };
    }
    return p;
}
static void abrir_espaco(int pos, int n) {
    if (n_trabalho + n > (int)(sizeof trabalho / sizeof *trabalho)) return;
    memmove(trabalho + pos + n, trabalho + pos, (size_t)(n_trabalho - pos) * sizeof *trabalho);
    n_trabalho += n;
}
static void tirar(int pos, int n) {
    if (pos + n > n_trabalho) n = n_trabalho - pos;
    memmove(trabalho + pos, trabalho + pos + n, (size_t)(n_trabalho - pos - n) * sizeof *trabalho);
    n_trabalho -= n;
}
static Pedaco qualquer_pedaco(void) {
    static const char *const ESTRANHOS[] = {
        "9223372036854775807", "9223372036854775808", "-9223372036854775808", "0", "1.5", "1e9", "99999999999999999999.9",
        "\"\"", "\"{\"", "\"{x\"", "\"{1 / 0}\"", "\"\\\\\"", "\"", "{", "}", "...", "?", "\t", "\r", "\xC3", "\xFF", "//", "[", "]", "(", ")",
        "retornar", "relancar", "ceder", "tarefa ", "importar ", "combinar ", "caso ", "senao", "func ", "Nada", "Algo", "principal", "\n    ", "\n        ", "\n" };
    if (acaso(4) == 0) { const char *e = ESTRANHOS[acaso(sizeof ESTRANHOS / sizeof *ESTRANHOS)]; return (Pedaco){ e, (int)strlen(e) }; }
    Programa *p = &corpus[acaso((uint64_t)n_corpus)];
    return p->itens[acaso((uint64_t)p->len)];
}
static void estragar(void) {
    if (n_trabalho < 2) return;
    int i = (int)acaso((uint64_t)n_trabalho), j = (int)acaso((uint64_t)n_trabalho), n = 1 + (int)acaso(30);
    switch (acaso(10)) {
        case 0: tirar(i, 1); break;
        case 1: tirar(i, n); break;
        case 2: { Pedaco t = trabalho[i]; trabalho[i] = trabalho[j]; trabalho[j] = t; break; }
        case 3: case 4: trabalho[i] = qualquer_pedaco(); break;
        case 5: abrir_espaco(i, 1); trabalho[i] = qualquer_pedaco(); break;
        case 6: {   /* um trecho de outro programa */
            Programa *p = &corpus[acaso((uint64_t)n_corpus)];
            int de = (int)acaso((uint64_t)p->len);
            if (n > p->len - de) n = p->len - de;
            abrir_espaco(i, n);
            memcpy(trabalho + i, p->itens + de, (size_t)n * sizeof *trabalho);
            break;
        }
        case 7: if (acaso(4) == 0) n_trabalho = i; break;   /* arquivo cortado no meio */
        case 8: {   /* escada: um bloco dentro do outro, muitas vezes */
            static char degraus[400 * 402];
            if (acaso(8)) break;
            int niveis = 1 + (int)acaso(400), pos = 0;
            for (int k = 1; k <= niveis; k++) { degraus[pos++] = '\n'; memset(degraus + pos, ' ', (size_t)k); pos += k; degraus[pos++] = 'x'; }
            abrir_espaco(i, 1);
            trabalho[i] = (Pedaco){ degraus, pos };
            break;
        }
        default: {   /* o mesmo pedaço muitas vezes: aninhamento, linhas enormes */
            if (acaso(8)) break;
            n = 1 << acaso(13);
            Pedaco t = trabalho[i];
            abrir_espaco(i, n);
            for (int k = 0; k < n; k++) trabalho[i + k] = t;
        }
    }
}
static void gerar(void) {
    Programa *p = &corpus[acaso((uint64_t)n_corpus)];
    n_trabalho = p->len;
    memcpy(trabalho, p->itens, (size_t)p->len * sizeof *trabalho);
    for (int k = 1 + (int)acaso(1 + acaso(6)); k > 0; k--) estragar();
    rewind(atual);
    if (cortar_arquivo(atual) != 0) { printf("não foi possível gravar 'atual.enlace'\n"); exit(2); }
    for (int i = 0; i < n_trabalho; i++) fwrite(trabalho[i].ini, 1, (size_t)trabalho[i].len, atual);
    fflush(atual);
}
static char *ler_programa(const char *arquivo) {
    FILE *f = fopen(arquivo, "rb");
    if (!f) { printf("não foi possível abrir '%s'\n", arquivo); exit(2); }
    fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
    char *s = malloc((size_t)n + 1);
    s[fread(s, 1, (size_t)n, f)] = 0;
    fclose(f);
    return s;
}

int main(int argc, char **argv) {
    if (argc < 6) return 2;
    long segundos = atol(argv[1]);
    uint64_t semente = strtoull(argv[2], NULL, 10);
    parte = atoi(argv[3]); partes = atoi(argv[4]);
    if (partes < 1 || parte < 0 || parte >= partes) return 2;
    argv += 5; argc -= 5;
    setvbuf(stdout, NULL, _IONBF, 0);
    saida = fopen("saida", "w+b"); erros = fopen("erros", "w+b");
    atual = fopen("atual.enlace", "w+b");
    if (!saida || !erros || !atual) return 2;
    n_corpus = argc;
    corpus = malloc((size_t)n_corpus * sizeof *corpus);

    long pontos = 0, paradas = 0, na_carga = 0;
    time_t inicio = time(NULL);
    for (int i = 0; i < n_corpus; i++) {
        corpus[i] = cortar(ler_programa(argv[i]));
        estado = semente + (uint64_t)i;
        pontos += faltar_memoria(argv[i]);
        paradas += faltar_tempo(argv[i], &na_carga);
    }
    printf("falta de memória: %ld pontos em %d programas, %ld falha(s)\n", pontos, n_corpus, falhas);
    printf("falta de tempo: %ld pontos, %ld na carga; as duas em %ld s\n", paradas, na_carga, (long)(time(NULL) - inicio));
    if (na_carga < paradas / 10) { printf("quase nada parou na carga: o teste não testou\n"); return 1; }

    time_t fim = time(NULL) + segundos;
    long feitos = 0, aceitos = 0, interrompidos = 0;
    while (time(NULL) < fim) {
        for (int k = 0; k < 50; k++) {
            estado = semente + (uint64_t)(feitos++ * partes + parte);   /* cada programa depende só do seu número */
            gerar();
            int conferido = rodar_programa("atual.enlace", VERIFICAR_JSON);
            int acabou = strstr(texto_erros, "erro: sem memória\n") != NULL;
            if (atomic_load(&blocos_vivos) != 0 || !(conferido == 0 || conferido == 1 || (acabou && conferido == 2))) falhou("ao conferir", "atual.enlace", conferido);
            int analisado = rodar_programa("atual.enlace", ANALISAR);
            if (atomic_load(&blocos_vivos) != 0 || (analisado != conferido && !acabou && !strstr(texto_erros, "sem memória"))) falhou("ao analisar", "atual.enlace", analisado);
            int formatado = rodar_programa("atual.enlace", CONFERIR_FORMATO);
            if (atomic_load(&blocos_vivos) != 0 || strstr(texto_erros, "avise o projeto") || (conferido == 0 && formatado > 1 && !strstr(texto_erros, "sem memória"))) falhou("ao formatar", "atual.enlace", formatado);
            limites.memoria_mb = acaso(2) ? 1 + acaso(4) : 0;
            int codigo = rodar_programa("atual.enlace", EXECUTAR), limitado = strstr(texto_erros, "MB de memória\n") != NULL;
            if (atomic_load(&blocos_vivos) != 0 || (codigo != 0 && codigo != 1 && codigo != CODIGO_LIMITE) || limitado != (codigo == CODIGO_LIMITE)) falhou("ao executar", "atual.enlace", codigo);
            int recusado_antes = strstr(texto_erros, "o programa não foi executado") != NULL;
            if (!acabou && conferido == 0 && recusado_antes) falhou("a conferência aceitou, e a execução recusou", "atual.enlace", codigo);
            if (falhas) { printf("semente %llu\n", (unsigned long long)estado); return 1; }
            aceitos += conferido == 0;
            interrompidos += limitado || strstr(texto_erros, "erro: sem memória\n") != NULL;
        }
    }
    printf("malformados: %ld programas, %ld ainda válidos, %ld parados pelo limite, %ld falha(s)\n", feitos, aceitos, interrompidos, falhas);
    return falhas ? 1 : 0;
}

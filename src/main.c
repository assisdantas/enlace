/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* Linha de comando. Não faz parte da biblioteca. */

#include "enlace.h"
#ifndef ENLACE_BIBLIOTECA
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#ifdef _WIN32
/* troca os argumentos, que chegam na página de código do sistema, pelos originais em UTF-8 */
static void argumentos_utf8(int argc, char **argv) {
    int n = 0;
    wchar_t **w = CommandLineToArgvW(GetCommandLineW(), &n);
    if (!w) return;
    for (int i = 0; n == argc && i < n; i++) {   /* n difere se a libc expandiu um '*' */
        int tam = WideCharToMultiByte(CP_UTF8, 0, w[i], -1, NULL, 0, NULL, NULL);
        if (tam <= 0) continue;
        char *utf8 = malloc((size_t)tam);
        if (!utf8) break;
        argv[i] = utf8;
        WideCharToMultiByte(CP_UTF8, 0, w[i], -1, argv[i], tam, NULL, NULL);
    }
    LocalFree(w);
}
#endif

static int uso(const char *programa, int codigo) {
    fprintf(stderr, "uso: %s [--memoria MB] [--tempo SEGUNDOS] [--restrito] [--ler PASTA] [--gravar PASTA] <arquivo.enlace>\n"
                    "     %s --verificar [--biblioteca] [--formato json] <arquivo.enlace>\n"
                    "     %s --formatar [--conferir] <arquivos>\n"
                    "     %s --formatar --entrada\n"
                    "     %s --analisar [--biblioteca] [--abertos] <arquivo.enlace>\n"
                    "     %s --descrever-linguagem\n"
                    "     %s --versao\n", programa, programa, programa, programa, programa, programa, programa);
    return codigo;
}

/* --formatar: vale para vários arquivos, e um com erro não impede os outros */
static int formatar(int argc, char **argv) {
    if (argc == 3 && strcmp(argv[2], "--entrada") == 0) {
#ifdef _WIN32
        _setmode(_fileno(stdin), _O_BINARY);
        _setmode(_fileno(stdout), _O_BINARY);
#endif
        return enlace_rodar("entrada", FORMATAR, 1, NULL, stdin, stdout, stderr);
    }
    int conferir = argc > 2 && strcmp(argv[2], "--conferir") == 0, primeiro = conferir ? 3 : 2, codigo = 0;
    if (primeiro >= argc) return uso(argv[0], 2);
    for (int i = primeiro; i < argc; i++) if (strncmp(argv[i], "--", 2) == 0) return uso(argv[0], 2);
    for (int i = primeiro; i < argc; i++) {
        int c = enlace_rodar(argv[i], conferir ? CONFERIR_FORMATO : FORMATAR, 1, NULL, NULL, stdout, stderr);
        if (c > codigo) codigo = c;
    }
    return codigo;
}

/* O valor de '--memoria' ou '--tempo', a partir de 1. O teto, de cerca de um milhão, evita que a conversão para bytes ou milissegundos dê a volta. */
static int ler_limite(const char *s, uint64_t *limite) {
    size_t n = strspn(s, "0123456789");
    *limite = n && n < 7 && !s[n] ? strtoull(s, NULL, 10) : 0;
    return *limite > 0;
}

int main(int argc, char **argv) {
#ifdef _WIN32
    /* sem isso, o console do Windows mostra acentos como lixo (Ã©, Ã¡ etc.)
       porque o cmd/PowerShell por padrão usa CP850/1252, não UTF-8 */
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    argumentos_utf8(argc, argv);
#endif
    Modo modo = EXECUTAR;
    const char *arquivo = NULL;
    LimitesDeUso limites = {0};
    int biblioteca = 0;   /* conferir um módulo, que não precisa de 'principal' */
    FILE *abertos = NULL;
    if (argc == 2 && (strcmp(argv[1], "--versao") == 0 || strcmp(argv[1], "--versão") == 0)) { printf("Enlace " ENLACE_VERSAO "\n"); return 0; }
    if (argc == 2 && strcmp(argv[1], "--descrever-linguagem") == 0) return enlace_rodar(NULL, DESCREVER, 0, NULL, NULL, stdout, stderr);
    if (argc >= 2 && strcmp(argv[1], "--formatar") == 0) return formatar(argc, argv);
    if (argc >= 2 && (strcmp(argv[1], "--verificar") == 0 || strcmp(argv[1], "--analisar") == 0)) {
        modo = argv[1][2] == 'v' ? VERIFICAR_TEXTO : ANALISAR;
        arquivo = NULL;
        for (int i = 2; i < argc; i++) {
            if (strcmp(argv[i], "--biblioteca") == 0) biblioteca = 1;
            else if (modo == ANALISAR && strcmp(argv[i], "--abertos") == 0) abertos = stdin;
            else if (modo != ANALISAR && strcmp(argv[i], "--formato") == 0 && i + 1 < argc && strcmp(argv[i + 1], "json") == 0) { modo = VERIFICAR_JSON; i++; }
            else if (strncmp(argv[i], "--", 2) == 0 || arquivo) return uso(argv[0], 2);
            else arquivo = argv[i];
        }
    }
    if (modo == EXECUTAR) {
        int i = 1;
        limites.ler = alloca((size_t)(argc + 1) * sizeof *limites.ler);
        limites.gravar = alloca((size_t)(argc + 1) * sizeof *limites.gravar);
        for (; i < argc && strncmp(argv[i], "--", 2) == 0; i += 2) {
            int ler = strcmp(argv[i], "--ler") == 0;
            if (strcmp(argv[i], "--restrito") == 0) { limites.restrito = 1; i--; continue; }
            if (ler || strcmp(argv[i], "--gravar") == 0) {
                if (i + 1 >= argc || !argv[i + 1][0]) { fprintf(stderr, "erro: %s espera uma pasta\n", argv[i]); return 2; }
                limites.restrito = 1;
                if (ler) limites.ler[limites.n_ler++] = argv[i + 1];
                else limites.gravar[limites.n_gravar++] = argv[i + 1];
                continue;
            }
            int memoria = strcmp(argv[i], "--memoria") == 0 || strcmp(argv[i], "--memória") == 0;
            if (!memoria && strcmp(argv[i], "--tempo") != 0) return uso(argv[0], 2);
            if (i + 1 >= argc || !ler_limite(argv[i + 1], memoria ? &limites.memoria_mb : &limites.segundos)) {
                fprintf(stderr, "erro: %s espera um número inteiro de %s, de 1 a 999999\n", argv[i], memoria ? "MB" : "segundos");
                return 2;
            }
        }
        if (i == argc - 1) arquivo = argv[i];
    }
    if (!arquivo) return uso(argv[0], modo == EXECUTAR ? 1 : 2);
#ifdef _WIN32
    if (abertos) _setmode(_fileno(stdin), _O_BINARY);   /* o tamanho informado conta cada byte */
#endif
    return enlace_rodar(arquivo, modo, biblioteca, modo == EXECUTAR ? &limites : NULL, abertos, stdout, stderr);
}
#endif

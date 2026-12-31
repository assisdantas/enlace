/* This Source Code Form is subject to the terms of the Mozilla Public
   License, v. 2.0. If a copy of the MPL was not distributed with this
   file, You can obtain one at https://mozilla.org/MPL/2.0/. */

/* O interpretador inteiro, que ao sair diz em "erros" quantos arquivos abriu. testes/modulos.sh compila, e testes/modulos.py usa. */
#ifndef _WIN32
#define _DEFAULT_SOURCE 1
#define _GNU_SOURCE 1
#endif
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <io.h>
#include <wchar.h>
#else
#include <unistd.h>
#endif
static int leituras;
#ifdef _WIN32
#define _wfopen(...) (leituras++, _wfopen(__VA_ARGS__))
#define _fdopen(...) (leituras++, _fdopen(__VA_ARGS__))
#else
#define fopen(...) (leituras++, fopen(__VA_ARGS__))
#define fdopen(...) (leituras++, fdopen(__VA_ARGS__))
#endif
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
#define main principal_do_enlace
#define formatar formatar_arquivos
#include "../src/main.c"
#undef main
#undef formatar

int main(int argc, char **argv) {
    int codigo = principal_do_enlace(argc, argv);
    fflush(stdout);
    fprintf(stderr, "leituras: %d\n", leituras);
    return codigo;
}
